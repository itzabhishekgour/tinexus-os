// SPDX-License-Identifier: GPL-2.0-or-later
#include "CalcBridge.hpp"
#include "CalcEngine.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QTimer>
#include <QVariantMap>
#include <utility>

namespace tinexus::calc {

namespace {
bool is_binary_op_char(QChar ch) {
    return ch == QLatin1Char('+') || ch == QLatin1Char('-') ||
           ch == QLatin1Char('*') || ch == QLatin1Char('/') ||
           ch == QLatin1Char('^') || ch == QChar(0x00D7) ||
           ch == QChar(0x00F7) || ch == QChar(0x2212);
}

bool is_digit_or_dot(QChar ch) {
    return ch.isDigit() || ch == QLatin1Char('.');
}
} // namespace

CalcBridge::CalcBridge(QObject* parent)
    : QObject(parent)
{
    m_copyTimer.setSingleShot(true);
    m_copyTimer.setInterval(1400);
    connect(&m_copyTimer, &QTimer::timeout, this, [this]() {
        if (m_copiedFeedback) {
            m_copiedFeedback = false;
            emit copiedFeedbackChanged();
        }
    });

    loadThemeConfig();
    const QString cfgPath = QString::fromStdString(tinexus::common::settings_toml_path());
    if (QFileInfo::exists(cfgPath)) {
        m_settingsWatcher.addPath(cfgPath);
    }
    const QString cfgDir = QFileInfo(cfgPath).absolutePath();
    if (QDir(cfgDir).exists()) {
        m_settingsWatcher.addPath(cfgDir);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const QString primarySvc = tinexus::common::dbus::qservice::Settings();
        const QString primaryPath = tinexus::common::dbus::qpath::Settings();
        const QString primaryIface = tinexus::common::dbus::qinterface::Settings();
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
        const QString legacySvc = tinexus::common::dbus::qservice::legacy::Settings();
        const QString legacyPath = tinexus::common::dbus::qpath::legacy::Settings();
        const QString legacyIface = tinexus::common::dbus::qinterface::legacy::Settings();
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
    }
}

void CalcBridge::loadThemeConfig() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString newAccent = QString::fromStdString(st.accent_color);
    const int newIndex = st.accent_index;
    const QString newBtnText = QString::fromStdString(st.accent_btn_text);
    const bool newDark = st.dark_mode;
    if (newAccent != m_accentColor || newIndex != m_accentIndex ||
        newBtnText != m_accentBtnText || newDark != m_darkMode) {
        m_accentColor = newAccent;
        m_accentIndex = newIndex;
        m_accentBtnText = newBtnText;
        m_darkMode = newDark;
        emit themeChanged();
    }
}

void CalcBridge::setExpression(const QString& expr) {
    if (m_expression != expr) {
        m_expression = expr;
        m_justEvaluated = false;
        updateLivePreview();
        emit displayChanged();
    }
}

void CalcBridge::setHistoryOpen(bool open) {
    if (m_historyOpen != open) {
        m_historyOpen = open;
        emit historyOpenChanged();
    }
}

void CalcBridge::updateLivePreview() {
    m_errorText.clear();
    if (m_expression.trimmed().isEmpty()) {
        m_preview.clear();
        return;
    }
    const EvalResult res = CalcEngine::evaluate(m_expression.toStdString(), m_degreesMode);
    if (res.ok) {
        const QString valStr = QString::fromStdString(res.formatted);
        m_preview = (valStr != m_expression.trimmed()) ? valStr : QString();
    } else {
        m_preview.clear();
    }
}

void CalcBridge::appendToken(const QString& token) {
    if (token.isEmpty()) return;

    const bool tokenIsOp = (token.size() == 1 && is_binary_op_char(token.at(0)));
    const bool tokenIsDot = (token == QStringLiteral("."));
    const bool tokenIsPostfix = (token == QStringLiteral(")") || token == QStringLiteral("%") || token == QStringLiteral("!"));
    const bool tokenStartsNumber = tokenIsDot || (token.size() == 1 && token.at(0).isDigit());

    // Clear broken error state before accepting new input
    if (!m_errorText.isEmpty() || m_result == QStringLiteral("Error")) {
        m_errorText.clear();
        m_expression.clear();
        m_result = QStringLiteral("0");
        m_justEvaluated = false;
    }

    // Wrap operand for 1/x (inv() button)
    if (token == QStringLiteral("inv(")) {
        if (m_justEvaluated) {
            m_justEvaluated = false;
            if (!m_result.isEmpty() && m_result != QStringLiteral("Error")) {
                m_expression = QStringLiteral("inv(") + m_result + QLatin1Char(')');
                updateLivePreview();
                m_result = m_preview.isEmpty() ? m_expression : m_preview;
                emit displayChanged();
                return;
            }
        }
        if (!m_expression.isEmpty() && !is_binary_op_char(m_expression.back()) &&
            !m_expression.endsWith(QLatin1Char('('))) {
            int start = static_cast<int>(m_expression.size()) - 1;
            int depth = 0;
            while (start >= 0) {
                const QChar c = m_expression.at(start);
                if (c == QLatin1Char(')')) ++depth;
                else if (c == QLatin1Char('(')) {
                    if (depth == 0) { ++start; break; }
                    --depth;
                } else if (depth == 0 && is_binary_op_char(c)) {
                    ++start;
                    break;
                }
                --start;
            }
            if (start < 0) start = 0;
            const QString operand = m_expression.mid(start);
            if (!operand.isEmpty()) {
                m_expression = m_expression.left(start) + QStringLiteral("inv(") + operand + QLatin1Char(')');
                updateLivePreview();
                m_result = m_preview.isEmpty() ? m_expression : m_preview;
                emit displayChanged();
                return;
            }
        }
    }

    if (m_justEvaluated) {
        m_justEvaluated = false;
        if (tokenStartsNumber || token.endsWith(QLatin1Char('(')) ||
            token == QStringLiteral("π") || token == QStringLiteral("pi") || token == QStringLiteral("e")) {
            m_expression.clear();
        } else if (m_result != QStringLiteral("Error")) {
            m_expression = m_result;
        }
    }

    // Reject leading postfix tokens on empty expression
    if (m_expression.isEmpty() && tokenIsPostfix) {
        return;
    }

    // Prevent consecutive duplicate decimal dots in the active numeric segment
    if (tokenIsDot) {
        int pos = static_cast<int>(m_expression.size()) - 1;
        bool hasDot = false;
        while (pos >= 0 && is_digit_or_dot(m_expression.at(pos))) {
            if (m_expression.at(pos) == QLatin1Char('.')) {
                hasDot = true;
                break;
            }
            --pos;
        }
        if (hasDot) return;
        if (m_expression.isEmpty() || !m_expression.back().isDigit()) {
            m_expression.append(QStringLiteral("0."));
            updateLivePreview();
            emit displayChanged();
            return;
        }
    }

    // Replace trailing binary operator(s) if another binary operator is entered (allow unary minus after non-minus op)
    if (tokenIsOp && !m_expression.isEmpty() && is_binary_op_char(m_expression.back())) {
        if (token == QStringLiteral("-") && m_expression.back() != QLatin1Char('-')) {
            // Allow e.g. 5*-3
        } else {
            while (!m_expression.isEmpty() && is_binary_op_char(m_expression.back())) {
                m_expression.chop(1);
            }
        }
    }

    if (tokenIsOp && m_expression.isEmpty() && token != QStringLiteral("-")) {
        m_expression = (m_result == QStringLiteral("Error")) ? QStringLiteral("0") : m_result;
    }

    m_expression.append(token);
    updateLivePreview();
    if (!m_preview.isEmpty()) {
        m_result = m_preview;
    } else if (!m_expression.isEmpty()) {
        m_result = m_expression;
    }
    emit displayChanged();
}

void CalcBridge::backspace() {
    m_justEvaluated = false;
    if (m_expression.isEmpty()) {
        m_result = QStringLiteral("0");
        m_preview.clear();
        m_errorText.clear();
        emit displayChanged();
        return;
    }
    static const QStringList kFuncSuffixes = {
        QStringLiteral("floor("), QStringLiteral("asin("), QStringLiteral("acos("),
        QStringLiteral("atan("), QStringLiteral("sinh("), QStringLiteral("cosh("),
        QStringLiteral("tanh("), QStringLiteral("sqrt("), QStringLiteral("cbrt("),
        QStringLiteral("ceil("), QStringLiteral("log("), QStringLiteral("sin("),
        QStringLiteral("cos("), QStringLiteral("tan("), QStringLiteral("inv("),
        QStringLiteral("mod("), QStringLiteral("ln("), QStringLiteral("abs("),
        QStringLiteral("exp(")
    };
    bool choppedFunc = false;
    for (const QString& fn : kFuncSuffixes) {
        if (m_expression.endsWith(fn)) {
            m_expression.chop(fn.size());
            choppedFunc = true;
            break;
        }
    }
    if (!choppedFunc) {
        m_expression.chop(1);
    }
    updateLivePreview();
    if (m_expression.isEmpty()) {
        m_result = QStringLiteral("0");
    } else if (!m_preview.isEmpty()) {
        m_result = m_preview;
    } else {
        m_result = m_expression;
    }
    emit displayChanged();
}

void CalcBridge::clearAll() {
    m_expression.clear();
    m_result = QStringLiteral("0");
    m_preview.clear();
    m_errorText.clear();
    m_justEvaluated = false;
    emit displayChanged();
}

void CalcBridge::clearEntry() {
    m_justEvaluated = false;
    m_errorText.clear();
    if (m_expression.isEmpty()) {
        m_result = QStringLiteral("0");
        emit displayChanged();
        return;
    }
    while (!m_expression.isEmpty() && is_digit_or_dot(m_expression.back())) {
        m_expression.chop(1);
    }
    updateLivePreview();
    m_result = m_expression.isEmpty() ? QStringLiteral("0") : (m_preview.isEmpty() ? m_expression : m_preview);
    emit displayChanged();
}

void CalcBridge::toggleSign() {
    if (m_justEvaluated && !m_result.isEmpty() && m_result != QStringLiteral("Error")) {
        m_justEvaluated = false;
        if (m_result == QStringLiteral("0")) {
            return;
        }
        if (m_result.startsWith(QLatin1Char('-'))) {
            m_result.remove(0, 1);
        } else {
            m_result.prepend(QLatin1Char('-'));
        }
        m_expression = m_result;
        updateLivePreview();
        emit displayChanged();
        return;
    }
    if (m_expression.isEmpty()) {
        if (m_result != QStringLiteral("0") && m_result != QStringLiteral("Error") && !m_result.isEmpty()) {
            if (m_result.startsWith(QLatin1Char('-'))) {
                m_result.remove(0, 1);
            } else {
                m_result.prepend(QLatin1Char('-'));
            }
            m_expression = m_result;
            updateLivePreview();
            emit displayChanged();
        }
        return;
    }
    if (m_expression == QStringLiteral("0")) {
        return;
    }
    // Check if the entire expression is wrapped as -(<balanced>)
    bool wrappedAll = false;
    if (m_expression.startsWith(QStringLiteral("-(")) && m_expression.endsWith(QLatin1Char(')'))) {
        int depth = 0;
        wrappedAll = true;
        for (qsizetype i = 1; i < m_expression.size() - 1; ++i) {
            if (m_expression.at(i) == QLatin1Char('(')) ++depth;
            else if (m_expression.at(i) == QLatin1Char(')')) {
                --depth;
                if (depth == 0) {
                    wrappedAll = false;
                    break;
                }
            }
        }
    }
    if (wrappedAll) {
        m_expression = m_expression.mid(2, m_expression.size() - 3);
    } else {
        bool hasBinaryOp = false;
        const qsizetype startIdx = (m_expression.startsWith(QLatin1Char('-')) ||
                                    m_expression.startsWith(QChar(0x2212))) ? 1 : 0;
        for (qsizetype i = startIdx; i < m_expression.size(); ++i) {
            if (is_binary_op_char(m_expression.at(i))) {
                hasBinaryOp = true;
                break;
            }
        }
        if (!hasBinaryOp) {
            if (startIdx == 1) {
                m_expression.remove(0, 1);
            } else {
                m_expression.prepend(QLatin1Char('-'));
            }
        } else {
            m_expression = QStringLiteral("-(") + m_expression + QLatin1Char(')');
        }
    }
    updateLivePreview();
    if (!m_preview.isEmpty()) m_result = m_preview;
    else m_result = m_expression;
    emit displayChanged();
}

void CalcBridge::evaluate() {
    const QString exprToEval = m_expression.trimmed().isEmpty() ? m_result : m_expression.trimmed();
    if (exprToEval.isEmpty() || exprToEval == QStringLiteral("Error")) return;

    const EvalResult res = CalcEngine::evaluate(exprToEval.toStdString(), m_degreesMode);
    if (!res.ok) {
        m_errorText = QString::fromStdString(res.error);
        m_result = QStringLiteral("Error");
        m_preview.clear();
        m_justEvaluated = true;
        emit displayChanged();
        return;
    }

    const QString formatted = QString::fromStdString(res.formatted);
    const bool alreadyEvaluatedSame = m_justEvaluated && !m_history.isEmpty() &&
        m_history.first().toMap().value(QStringLiteral("expr")).toString() == exprToEval &&
        m_history.first().toMap().value(QStringLiteral("result")).toString() == formatted;
    m_errorText.clear();
    m_preview.clear();
    m_result = formatted;
    m_justEvaluated = true;

    if (!alreadyEvaluatedSame) {
        QVariantMap row;
        row[QStringLiteral("expr")] = exprToEval;
        row[QStringLiteral("result")] = formatted;
        row[QStringLiteral("time")] = QDateTime::currentDateTime().toString(QStringLiteral("h:mm AP"));
        m_history.prepend(row);
        if (m_history.size() > 50) {
            m_history.removeLast();
        }
        emit historyChanged();
    }
    emit displayChanged();
}

void CalcBridge::useHistoryEntry(int index) {
    if (index < 0 || index >= m_history.size()) return;
    const QVariantMap row = m_history.at(index).toMap();
    const QString expr = row.value(QStringLiteral("expr")).toString();
    const QString res = row.value(QStringLiteral("result")).toString();
    m_expression = expr;
    m_result = res;
    m_errorText.clear();
    m_justEvaluated = false;
    updateLivePreview();
    emit displayChanged();
}

void CalcBridge::clearHistory() {
    if (!m_history.isEmpty()) {
        m_history.clear();
        emit historyChanged();
    }
}

void CalcBridge::copyResult() {
    const QString textToCopy = (!m_result.isEmpty() && m_result != QStringLiteral("Error"))
        ? m_result
        : m_expression;
    if (textToCopy.isEmpty()) return;
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(textToCopy);
        m_copiedFeedback = true;
        emit copiedFeedbackChanged();
        m_copyTimer.start();
    }
}

void CalcBridge::pasteFromClipboard() {
    auto* cb = QGuiApplication::clipboard();
    if (!cb) return;
    QString raw = cb->text().trimmed();
    if (raw.isEmpty()) return;
    // Strip grouping spaces/underscores and normalize unicode operators
    QString clean;
    clean.reserve(raw.size());
    for (const QChar ch : std::as_const(raw)) {
        if (ch.isSpace() || ch == QLatin1Char('_')) continue;
        if (ch.isDigit() || ch == QLatin1Char('.') || ch == QLatin1Char('+') ||
            ch == QLatin1Char('-') || ch == QLatin1Char('*') || ch == QLatin1Char('/') ||
            ch == QLatin1Char('^') || ch == QLatin1Char('(') || ch == QLatin1Char(')') ||
            ch == QLatin1Char('%') || ch == QLatin1Char('!') || ch == QLatin1Char(',') ||
            ch == QChar(0x00D7) || ch == QChar(0x00F7) || ch == QChar(0x2212) ||
            ch == QChar(0x03C0) || ch == QChar(0x221A) ||
            (ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
            (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'))) {
            clean.append(ch);
        }
    }
    if (clean.isEmpty()) return;
    if (!m_errorText.isEmpty() || m_justEvaluated) {
        m_expression.clear();
        m_errorText.clear();
        m_justEvaluated = false;
    }
    m_expression.append(clean);
    updateLivePreview();
    if (!m_preview.isEmpty()) m_result = m_preview;
    else m_result = m_expression;
    emit displayChanged();
}

void CalcBridge::memoryClear() {
    if (m_hasMemory || m_memoryValue != 0.0) {
        m_hasMemory = false;
        m_memoryValue = 0.0;
        emit memoryChanged();
    }
}

void CalcBridge::memoryRecall() {
    if (!m_hasMemory) return;
    const QString memStr = QString::fromStdString(CalcEngine::format_number(m_memoryValue));
    if (!m_errorText.isEmpty() || m_justEvaluated) {
        m_expression = memStr;
        m_errorText.clear();
        m_justEvaluated = false;
    } else {
        m_expression.append(memStr);
    }
    updateLivePreview();
    m_result = m_preview.isEmpty() ? m_expression : m_preview;
    emit displayChanged();
}

void CalcBridge::memoryStore() {
    const QString src = m_expression.trimmed().isEmpty() ? m_result : m_expression.trimmed();
    const EvalResult res = CalcEngine::evaluate(src.toStdString(), m_degreesMode);
    if (!res.ok) return;
    m_memoryValue = res.value;
    m_hasMemory = true;
    emit memoryChanged();
}

void CalcBridge::memoryAdd() {
    const QString src = m_expression.trimmed().isEmpty() ? m_result : m_expression.trimmed();
    const EvalResult res = CalcEngine::evaluate(src.toStdString(), m_degreesMode);
    if (!res.ok) return;
    m_memoryValue = (m_hasMemory ? m_memoryValue : 0.0) + res.value;
    m_hasMemory = true;
    emit memoryChanged();
}

void CalcBridge::memorySubtract() {
    const QString src = m_expression.trimmed().isEmpty() ? m_result : m_expression.trimmed();
    const EvalResult res = CalcEngine::evaluate(src.toStdString(), m_degreesMode);
    if (!res.ok) return;
    m_memoryValue = (m_hasMemory ? m_memoryValue : 0.0) - res.value;
    m_hasMemory = true;
    emit memoryChanged();
}

QString CalcBridge::appVersion() const {
    QFile f(QStringLiteral("/etc/tinexus/release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("VERSION="))) {
                QString val = line.mid(8).trimmed();
                if (val.size() >= 2 && val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) {
                    val = val.mid(1, val.size() - 2);
                }
                if (!val.isEmpty()) return val;
            }
        }
    }
    const QString v = QCoreApplication::applicationVersion();
    return v.isEmpty() ? QStringLiteral("0.1.0") : v;
}

QVariantList CalcBridge::whatsNewEntries() const {
    QStringList candidates;
    if (qEnvironmentVariableIsSet("TINEXUS_CALC_WHATS_NEW")) {
        candidates.append(qEnvironmentVariable("TINEXUS_CALC_WHATS_NEW"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates.append(appDir + QStringLiteral("/../share/tinexus/calc/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus/calc/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus-calc/whats-new.json"));
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
    candidates.append(appDir + QStringLiteral("/../src/calc/data/whats-new.json"));
    candidates.append(appDir + QStringLiteral("/../../src/calc/data/whats-new.json"));
    candidates.append(QStringLiteral("src/calc/data/whats-new.json"));
#endif
    for (const QString& path : std::as_const(candidates)) {
        if (path.isEmpty() || !QFileInfo::exists(path)) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isArray()) continue;
        QVariantList out;
        for (const QJsonValue& val : doc.array()) {
            if (val.isObject()) out.append(val.toObject().toVariantMap());
        }
        return out;
    }
    return {};
}

void CalcBridge::toggleScientificMode() {
    m_scientificMode = !m_scientificMode;
    emit modeChanged();
}

void CalcBridge::toggleDegreesMode() {
    m_degreesMode = !m_degreesMode;
    updateLivePreview();
    if (!m_expression.trimmed().isEmpty()) {
        const EvalResult res = CalcEngine::evaluate(m_expression.toStdString(), m_degreesMode);
        if (res.ok) {
            m_result = QString::fromStdString(res.formatted);
            m_errorText.clear();
        } else if (m_justEvaluated) {
            m_errorText = QString::fromStdString(res.error);
            m_result = QStringLiteral("Error");
        }
    }
    emit modeChanged();
    emit displayChanged();
}

} // namespace tinexus::calc

#include "moc_CalcBridge.cpp"
