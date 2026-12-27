// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace tinexus::calc {

class CalcBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString expression READ expression WRITE setExpression NOTIFY displayChanged)
    Q_PROPERTY(QString result READ result NOTIFY displayChanged)
    Q_PROPERTY(QString preview READ preview NOTIFY displayChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY displayChanged)
    Q_PROPERTY(bool scientificMode READ scientificMode NOTIFY modeChanged)
    Q_PROPERTY(bool degreesMode READ degreesMode NOTIFY modeChanged)
    Q_PROPERTY(bool historyOpen READ historyOpen WRITE setHistoryOpen NOTIFY historyOpenChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(bool copiedFeedback READ copiedFeedback NOTIFY copiedFeedbackChanged)
    Q_PROPERTY(bool hasMemory READ hasMemory NOTIFY memoryChanged)
    Q_PROPERTY(double memoryValue READ memoryValue NOTIFY memoryChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QVariantList whatsNewEntries READ whatsNewEntries CONSTANT)

    Q_PROPERTY(QString accentColor READ accentColor NOTIFY themeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY themeChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY themeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)

public:
    explicit CalcBridge(QObject* parent = nullptr);
    ~CalcBridge() override = default;

    [[nodiscard]] QString expression() const noexcept { return m_expression; }
    [[nodiscard]] QString result() const noexcept { return m_result; }
    [[nodiscard]] QString preview() const noexcept { return m_preview; }
    [[nodiscard]] QString errorText() const noexcept { return m_errorText; }
    [[nodiscard]] bool scientificMode() const noexcept { return m_scientificMode; }
    [[nodiscard]] bool degreesMode() const noexcept { return m_degreesMode; }
    [[nodiscard]] bool historyOpen() const noexcept { return m_historyOpen; }
    [[nodiscard]] QVariantList history() const noexcept { return m_history; }
    [[nodiscard]] bool copiedFeedback() const noexcept { return m_copiedFeedback; }
    [[nodiscard]] bool hasMemory() const noexcept { return m_hasMemory; }
    [[nodiscard]] double memoryValue() const noexcept { return m_memoryValue; }
    [[nodiscard]] QString appVersion() const;
    [[nodiscard]] QVariantList whatsNewEntries() const;

    [[nodiscard]] QString accentColor() const noexcept { return m_accentColor; }
    [[nodiscard]] int accentIndex() const noexcept { return m_accentIndex; }
    [[nodiscard]] QString accentBtnText() const noexcept { return m_accentBtnText; }
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }

    void setExpression(const QString& expr);
    void setHistoryOpen(bool open);

public slots:
    void loadThemeConfig();

    Q_INVOKABLE void appendToken(const QString& token);
    Q_INVOKABLE void backspace();
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE void clearEntry();
    Q_INVOKABLE void toggleSign();
    Q_INVOKABLE void evaluate();
    Q_INVOKABLE void useHistoryEntry(int index);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void copyResult();
    Q_INVOKABLE void pasteFromClipboard();
    Q_INVOKABLE void memoryClear();
    Q_INVOKABLE void memoryRecall();
    Q_INVOKABLE void memoryStore();
    Q_INVOKABLE void memoryAdd();
    Q_INVOKABLE void memorySubtract();
    Q_INVOKABLE void toggleScientificMode();
    Q_INVOKABLE void toggleDegreesMode();

signals:
    void displayChanged();
    void modeChanged();
    void historyOpenChanged();
    void historyChanged();
    void copiedFeedbackChanged();
    void memoryChanged();
    void themeChanged();

private:
    void updateLivePreview();

    QString m_expression;
    QString m_result{QStringLiteral("0")};
    QString m_preview;
    QString m_errorText;
    bool m_justEvaluated{false};
    bool m_scientificMode{false};
    bool m_degreesMode{true};
    bool m_historyOpen{false};
    bool m_copiedFeedback{false};
    bool m_hasMemory{false};
    double m_memoryValue{0.0};
    QVariantList m_history;

    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool m_darkMode{true};
    QTimer m_copyTimer;
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::calc
