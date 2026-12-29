// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace tinexus::settings_ui {

class ShortcutsController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QString recordingAction READ recordingAction NOTIFY recordingChanged)
    Q_PROPERTY(QString numLockStartup READ numLockStartup WRITE setNumLockStartup NOTIFY numLockStartupChanged)
    Q_PROPERTY(bool disableWhileTyping READ disableWhileTyping WRITE setDisableWhileTyping NOTIFY disableWhileTypingChanged)

public:
    explicit ShortcutsController(QObject* parent = nullptr);
    ~ShortcutsController() override;

    QVariantList shortcuts() const { return m_shortcuts; }
    QString recordingAction() const { return m_recordingAction; }
    QString numLockStartup() const { return m_numLockStartup; }
    bool disableWhileTyping() const { return m_disableWhileTyping; }

public slots:
    void beginRecording(const QString& action);
    void cancelRecording();
    bool applyShortcut(const QString& action, int qtKey, int qtModifiers);
    void resetDefaults();
    void loadShortcuts();
    void setNumLockStartup(const QString& mode);
    void setNumLockStartupSilent(const QString& mode);
    void setDisableWhileTyping(bool enabled);
    void setDisableWhileTypingSilent(bool enabled);

signals:
    void shortcutsChanged();
    void recordingChanged();
    void numLockStartupChanged();
    void disableWhileTypingChanged();
    void settingModified(const QString& key, const QVariant& value);
    void toastRequested(const QString& message, bool isError);

private:
    struct Entry {
        QString action;
        QString category;
        QString description;
        QString defaultCombo;
        QString currentCombo;
    };

    void rebuildVariantList();
    bool saveShortcutsAtomic() const;
    void sendIpcReload() const;
    void sendIpcInhibit(bool inhibited) const;

    std::vector<Entry> m_entries;
    QVariantList m_shortcuts;
    QString m_recordingAction;
    QString m_numLockStartup{QStringLiteral("last")};
    bool m_disableWhileTyping{true};
    mutable int m_ipcFd{-1};
};

} // namespace tinexus::settings_ui
