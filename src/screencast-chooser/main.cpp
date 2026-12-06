// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/AppearanceUtils.hpp>
#include <common/logger.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariant>
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>

#include <iostream>
#include <string>
#include <vector>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

namespace {

struct ChooserItem {
    QString raw;
    QString kind; // "screen" or "window"
    QString title;
    QString subtitle;
};

ChooserItem parseChooserLine(const QString& line) {
    ChooserItem item;
    item.raw = line;
    if (line.startsWith(QStringLiteral("Monitor:"), Qt::CaseInsensitive)) {
        QString rest = line.mid(8).trimmed();
        item.kind = QStringLiteral("screen");
        item.title = rest.isEmpty() ? QStringLiteral("Entire Screen") : QStringLiteral("Screen: %1").arg(rest);
        item.subtitle = QStringLiteral("Share entire display output");
    } else if (line.startsWith(QStringLiteral("Window:"), Qt::CaseInsensitive)) {
        QString rest = line.mid(7).trimmed();
        item.kind = QStringLiteral("window");
        item.title = rest.isEmpty() ? QStringLiteral("Application Window") : rest;
        item.subtitle = QStringLiteral("Share specific application window");
    } else {
        item.kind = QStringLiteral("screen");
        item.title = line;
        item.subtitle = QStringLiteral("Share selected source");
    }
    return item;
}

} // namespace

class ScreencastChooserBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode CONSTANT)
    Q_PROPERTY(int accentIndex READ accentIndex CONSTANT)
    Q_PROPERTY(QString selectedRaw READ selectedRaw NOTIFY selectionFinished)

public:
    explicit ScreencastChooserBridge(const std::vector<ChooserItem>& parsed,
                                     bool darkMode,
                                     int accentIndex,
                                     QObject* parent = nullptr)
        : QObject(parent)
        , m_darkMode(darkMode)
        , m_accentIndex(accentIndex)
    {
        for (const auto& entry : parsed) {
            QVariantMap m;
            m.insert(QStringLiteral("raw"), entry.raw);
            m.insert(QStringLiteral("kind"), entry.kind);
            m.insert(QStringLiteral("title"), entry.title);
            m.insert(QStringLiteral("subtitle"), entry.subtitle);
            m_items.append(m);
        }
    }

    QVariantList items() const { return m_items; }
    bool darkMode() const { return m_darkMode; }
    int accentIndex() const { return m_accentIndex; }
    QString selectedRaw() const { return m_selectedRaw; }
    bool accepted() const { return m_accepted; }

    Q_INVOKABLE void acceptIndex(int index) {
        if (index < 0 || index >= m_items.size()) {
            return;
        }
        const QVariantMap row = m_items.at(index).toMap();
        m_selectedRaw = row.value(QStringLiteral("raw")).toString();
        m_accepted = !m_selectedRaw.isEmpty();
        emit selectionFinished();
        QCoreApplication::exit(m_accepted ? 0 : 1);
    }

    Q_INVOKABLE void cancel() {
        m_accepted = false;
        m_selectedRaw.clear();
        emit selectionFinished();
        QCoreApplication::exit(1);
    }

signals:
    void selectionFinished();

private:
    QVariantList m_items;
    bool m_darkMode{true};
    int m_accentIndex{0};
    QString m_selectedRaw;
    bool m_accepted{false};
};

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("screencast-chooser");

    QStringList rawLines;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromUtf8(argv[i]);
        if (arg == QStringLiteral("--test-items") && (i + 1) < argc) {
            const QString spec = QString::fromUtf8(argv[++i]);
            for (const QString& part : spec.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
                const QString trimmed = part.trimmed();
                if (!trimmed.isEmpty()) {
                    rawLines.append(trimmed);
                }
            }
        }
    }

    if (rawLines.isEmpty()) {
        std::string line;
        while (std::getline(std::cin, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
                line.pop_back();
            }
            if (!line.empty()) {
                rawLines.append(QString::fromUtf8(line.c_str()));
            }
        }
    }

    if (rawLines.isEmpty()) {
        tinexus::log::warn("[ScreencastChooser] No candidate sources received on stdin; aborting.");
        return 1;
    }

    std::vector<ChooserItem> parsed;
    parsed.reserve(static_cast<size_t>(rawLines.size()));
    for (const QString& rl : rawLines) {
        parsed.push_back(parseChooserLine(rl));
    }

    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QGuiApplication app(argc, argv);
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    app.setApplicationName(QStringLiteral("tinexus-screencast-chooser"));
    app.setDesktopFileName(QStringLiteral("tinexus-screencast-chooser"));

    const QStringList fontPaths = {
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Regular.ttf"),
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Bold.ttf"),
        QStringLiteral("assets/fonts/Inter-Regular.ttf"),
        QStringLiteral("assets/fonts/Inter-Bold.ttf")
    };
    for (const auto& fp : fontPaths) {
        if (QFileInfo::exists(fp)) {
            QFontDatabase::addApplicationFont(fp);
        }
    }
    QFont defaultFont(QStringLiteral("Inter"));
    defaultFont.setPixelSize(12);
    app.setFont(defaultFont);

    const auto appearance = tinexus::common::load_appearance_settings();
    ScreencastChooserBridge bridge(parsed, appearance.dark_mode, appearance.accent_index);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/ScreencastChooserWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/screencast-chooser/qml/ScreencastChooserWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/screencast-chooser/qml/ScreencastChooserWindow.qml"),
        QStringLiteral("src/screencast-chooser/qml/ScreencastChooserWindow.qml"),
        QStringLiteral("/usr/share/tinexus/screencast-chooser/qml/ScreencastChooserWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        tinexus::log::error("[ScreencastChooser] Could not locate ScreencastChooserWindow.qml");
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        tinexus::log::error("[ScreencastChooser] Failed to load ScreencastChooserWindow.qml");
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window) {
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        if (auto* lsWin = LayerShellQt::Window::get(window)) {
            lsWin->setLayer(LayerShellQt::Window::LayerOverlay);
            lsWin->setExclusiveZone(-1);
            lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
            lsWin->setAnchors(LayerShellQt::Window::Anchors{});
            lsWin->setScope(QStringLiteral("tinexus-screencast-chooser"));
        }
#endif
        window->show();
        window->requestActivate();
    }

    const int rc = app.exec();
    if (rc == 0 && bridge.accepted() && !bridge.selectedRaw().isEmpty()) {
        std::cout << bridge.selectedRaw().toUtf8().constData() << '\n' << std::flush;
        return 0;
    }
    return 1;
}

#include "main.moc"
