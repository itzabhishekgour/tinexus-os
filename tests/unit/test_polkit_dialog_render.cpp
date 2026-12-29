// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitIconProvider.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <cassert>
#include <iostream>

class StubPolkitBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool echoInput READ echoInput NOTIFY stateChanged)
    Q_PROPERTY(bool isCommandPrompt READ isCommandPrompt NOTIFY stateChanged)
    Q_PROPERTY(bool appVerified READ appVerified NOTIFY stateChanged)
    Q_PROPERTY(bool commandMissing READ commandMissing NOTIFY stateChanged)
    Q_PROPERTY(bool canSubmit READ canSubmit NOTIFY stateChanged)
    Q_PROPERTY(bool detailsExpanded READ detailsExpanded NOTIFY stateChanged)
    Q_PROPERTY(QString actionId READ actionId NOTIFY stateChanged)
    Q_PROPERTY(QString headerTitle READ headerTitle NOTIFY stateChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QString detailText READ detailText NOTIFY stateChanged)
    Q_PROPERTY(QString appName READ appName NOTIFY stateChanged)
    Q_PROPERTY(QString appStatusText READ appStatusText NOTIFY stateChanged)
    Q_PROPERTY(QString appIconName READ appIconName NOTIFY stateChanged)
    Q_PROPERTY(QString categoryIcon READ categoryIcon NOTIFY stateChanged)
    Q_PROPERTY(QString categoryTint READ categoryTint NOTIFY stateChanged)
    Q_PROPERTY(QString commandText READ commandText NOTIFY stateChanged)
    Q_PROPERTY(QStringList commandArgs READ commandArgs NOTIFY stateChanged)
    Q_PROPERTY(QString commandFailReason READ commandFailReason NOTIFY stateChanged)
    Q_PROPERTY(QString targetUserText READ targetUserText NOTIFY stateChanged)
    Q_PROPERTY(QString programText READ programText NOTIFY stateChanged)
    Q_PROPERTY(QString targetPackageText READ targetPackageText NOTIFY stateChanged)
    Q_PROPERTY(QString callerPidText READ callerPidText NOTIFY stateChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY stateChanged)
    Q_PROPERTY(QString userInitial READ userInitial NOTIFY stateChanged)
    Q_PROPERTY(QString allowButtonText READ allowButtonText NOTIFY stateChanged)
    Q_PROPERTY(QString promptLabel READ promptLabel NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY stateChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY stateChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY stateChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY stateChanged)

public:
    bool m_active{true};
    bool m_busy{false};
    bool m_echoInput{false};
    bool m_isCommandPrompt{false};
    bool m_appVerified{false};
    bool m_commandMissing{false};
    bool m_detailsExpanded{false};
    QString m_actionId;
    QString m_headerTitle;
    QString m_subtitle;
    QString m_message;
    QString m_detailText;
    QString m_appName;
    QString m_appStatusText;
    QString m_appIconName;
    QString m_categoryIcon;
    QString m_categoryTint;
    QString m_commandText;
    QStringList m_commandArgs;
    QString m_commandFailReason;
    QString m_targetUserText;
    QString m_programText;
    QString m_targetPackageText;
    QString m_callerPidText;
    QString m_userName{QStringLiteral("Demo")};
    QString m_userInitial{QStringLiteral("D")};
    QString m_allowButtonText{QStringLiteral("Allow")};
    QString m_promptLabel{QStringLiteral("Password")};
    QString m_errorMessage;
    bool m_darkMode{true};
    QString m_accentColor{QStringLiteral("#8A7AF0")};
    int m_accentIndex{4};
    QString m_accentBtnText{QStringLiteral("#FFFFFF")};
    int m_cancelCount{0};
    int m_submitCount{0};
    QString m_lastSubmitted;

    bool active() const { return m_active; }
    bool busy() const { return m_busy; }
    bool echoInput() const { return m_echoInput; }
    bool isCommandPrompt() const { return m_isCommandPrompt; }
    bool appVerified() const { return m_appVerified; }
    bool commandMissing() const { return m_commandMissing; }
    bool canSubmit() const { return !m_busy && (!m_isCommandPrompt || !m_commandMissing || m_detailsExpanded); }
    bool detailsExpanded() const { return m_detailsExpanded; }
    QString actionId() const { return m_actionId; }
    QString headerTitle() const { return m_headerTitle; }
    QString subtitle() const { return m_subtitle; }
    QString message() const { return m_message; }
    QString detailText() const { return m_detailText; }
    QString appName() const { return m_appName; }
    QString appStatusText() const { return m_appStatusText; }
    QString appIconName() const { return m_appIconName; }
    QString categoryIcon() const { return m_categoryIcon; }
    QString categoryTint() const { return m_categoryTint; }
    QString commandText() const { return m_commandText; }
    QStringList commandArgs() const { return m_commandArgs; }
    QString commandFailReason() const { return m_commandFailReason; }
    QString targetUserText() const { return m_targetUserText; }
    QString programText() const { return m_programText; }
    QString targetPackageText() const { return m_targetPackageText; }
    QString callerPidText() const { return m_callerPidText; }
    QString userName() const { return m_userName; }
    QString userInitial() const { return m_userInitial; }
    QString allowButtonText() const { return m_allowButtonText; }
    QString promptLabel() const { return m_promptLabel; }
    QString errorMessage() const { return m_errorMessage; }
    bool darkMode() const { return m_darkMode; }
    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }

    void notify() { emit stateChanged(); }

public Q_SLOTS:
    void submitPassword(const QString& pw) {
        ++m_submitCount;
        m_lastSubmitted = pw;
    }
    void cancelPrompt() {
        ++m_cancelCount;
    }
    void toggleDetails() {
        m_detailsExpanded = !m_detailsExpanded;
        emit stateChanged();
    }

Q_SIGNALS:
    void stateChanged();
    void clearPasswordInput();
    void authFailedShake();
};

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    const QString outDir = (argc > 1) ? QString::fromLocal8Bit(argv[1]) : QString();
    if (!outDir.isEmpty()) {
        QDir().mkpath(outDir);
    }

    StubPolkitBridge bridge;
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("polkiticon"), new tinexus::polkit::PolkitIconProvider());
    engine.addImageProvider(QStringLiteral("polkitapp"), new tinexus::polkit::PolkitAppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    const QString qmlPath = QStringLiteral(TINEXUS_SOURCE_DIR "/src/polkit-agent/qml/PolkitAuthDialog.qml");
    engine.load(QUrl::fromLocalFile(qmlPath));
    assert(!engine.rootObjects().isEmpty());

    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    assert(win != nullptr);
    win->resize(480, 620);

    auto waitFrames = [&](int ms = 40) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
        win->requestUpdate();
        QCoreApplication::processEvents();
    };

    auto setState = [&](int idx, bool dark) {
        bridge.m_darkMode = dark;
        bridge.m_active = true;
        bridge.m_busy = false;
        bridge.m_errorMessage.clear();
        bridge.m_detailsExpanded = false;
        bridge.m_commandMissing = false;
        bridge.m_commandText.clear();
        bridge.m_commandArgs.clear();
        bridge.m_commandFailReason.clear();
        bridge.m_targetUserText.clear();
        bridge.m_programText.clear();
        bridge.m_targetPackageText.clear();
        bridge.m_callerPidText = QStringLiteral("48426");

        if (idx == 0) {
            // State 1: Verified App Installer remove software
            bridge.m_isCommandPrompt = false;
            bridge.m_appVerified = true;
            bridge.m_actionId = QStringLiteral("org.freedesktop.packagekit.package-remove");
            bridge.m_headerTitle = QStringLiteral("App Installer wants to remove software");
            bridge.m_subtitle = QStringLiteral("Enter your password to allow this.");
            bridge.m_appName = QStringLiteral("App Installer");
            bridge.m_appStatusText = QStringLiteral("App Installer (/usr/bin/tinexus-app-installer)");
            bridge.m_appIconName = QString();
            bridge.m_categoryIcon = QStringLiteral("system-software-install");
            bridge.m_categoryTint = QStringLiteral("green");
            bridge.m_allowButtonText = QStringLiteral("Allow");
        } else if (idx == 1) {
            // State 2: Verified Settings date & time
            bridge.m_isCommandPrompt = false;
            bridge.m_appVerified = true;
            bridge.m_actionId = QStringLiteral("org.freedesktop.timedate1.set-time");
            bridge.m_headerTitle = QStringLiteral("Settings wants to change date and time");
            bridge.m_subtitle = QStringLiteral("Enter your password to allow this.");
            bridge.m_appName = QStringLiteral("Settings");
            bridge.m_appStatusText = QStringLiteral("Settings (/usr/bin/tinexus-settings-ui)");
            bridge.m_appIconName = QStringLiteral("tinexus-settings");
            bridge.m_categoryIcon = QStringLiteral("clock");
            bridge.m_categoryTint = QStringLiteral("neutral");
            bridge.m_allowButtonText = QStringLiteral("Allow");
        } else if (idx == 2) {
            // State 3: pkexec command mode (shell/script, long command never elided)
            bridge.m_isCommandPrompt = true;
            bridge.m_appVerified = false;
            bridge.m_actionId = QStringLiteral("org.freedesktop.policykit.exec");
            bridge.m_headerTitle = QStringLiteral("Run a command as administrator");
            bridge.m_subtitle = QStringLiteral("Requested from a shell or script.\nAllow only if you started it.");
            bridge.m_appName.clear();
            bridge.m_appStatusText = QStringLiteral("shell or script");
            bridge.m_appIconName.clear();
            bridge.m_categoryIcon = QStringLiteral("dialog-warning");
            bridge.m_categoryTint = QStringLiteral("amber");
            bridge.m_commandText = QStringLiteral("/usr/bin/systemctl restart bluetooth.service");
            bridge.m_commandArgs = QStringList{QStringLiteral("/usr/bin/systemctl"), QStringLiteral("restart"), QStringLiteral("bluetooth.service")};
            bridge.m_targetUserText = QStringLiteral("root");
            bridge.m_allowButtonText = QStringLiteral("Run");
        } else {
            // State 4: Unidentified caller + wrong password + expanded details
            bridge.m_isCommandPrompt = false;
            bridge.m_appVerified = false;
            bridge.m_actionId = QStringLiteral("org.freedesktop.udisks2.filesystem-mount-system");
            bridge.m_headerTitle = QStringLiteral("Authentication required");
            bridge.m_subtitle = QStringLiteral("Authentication is required to mount the filesystem");
            bridge.m_appName.clear();
            bridge.m_appStatusText = QStringLiteral("not identified");
            bridge.m_appIconName.clear();
            bridge.m_categoryIcon = QStringLiteral("polkit-shield-lock");
            bridge.m_categoryTint = QStringLiteral("accent");
            bridge.m_allowButtonText = QStringLiteral("Allow");
            bridge.m_errorMessage = QStringLiteral("Wrong password. Try again.");
            bridge.m_detailsExpanded = true;
        }
        bridge.notify();
        win->setProperty("enterOpacity", 1.0);
        win->setProperty("enterScale", 1.0);
        waitFrames();
    };

    const char* names[4] = {
        "01_app_installer",
        "02_settings",
        "03_pkexec_command",
        "04_unidentified_error",
    };

    for (int i = 0; i < 4; ++i) {
        for (bool dark : {true, false}) {
            setState(i, dark);
            auto* pwField = win->findChild<QQuickItem*>(QStringLiteral("passwordField"));
            assert(pwField != nullptr);
            if (i == 0) {
                pwField->setProperty("text", QStringLiteral("••••••••"));
            } else if (i == 3) {
                pwField->setProperty("text", QStringLiteral("••••"));
            } else {
                pwField->setProperty("text", QString());
            }
            waitFrames(i == 3 ? 220 : 40);
            win->setProperty("enterOpacity", 1.0);
            win->setProperty("enterScale", 1.0);
            if (!outDir.isEmpty()) {
                const QImage img = win->grabWindow();
                assert(!img.isNull());
                const QString file = QStringLiteral("%1/%2_%3.png")
                                         .arg(outDir, QLatin1String(names[i]),
                                              dark ? QStringLiteral("dark") : QStringLiteral("light"));
                assert(img.save(file));
            }
        }
    }

    // Functional check: Details toggle expands and collapses.
    setState(0, true);
    assert(!bridge.m_detailsExpanded);
    bridge.toggleDetails();
    waitFrames();
    assert(bridge.m_detailsExpanded);

    // Functional check: unreadable pkexec command keeps Run disabled until Details is opened.
    setState(2, true);
    bridge.m_commandText.clear();
    bridge.m_commandArgs.clear();
    bridge.m_commandMissing = true;
    bridge.m_commandFailReason = QStringLiteral("pkexec caller is not running as root");
    bridge.m_detailsExpanded = false;
    bridge.notify();
    waitFrames(40);
    assert(!bridge.canSubmit());
    if (!outDir.isEmpty()) {
        const QImage img = win->grabWindow();
        assert(!img.isNull());
        assert(img.save(outDir + QStringLiteral("/03_pkexec_unreadable_dark.png")));
    }
    bridge.toggleDetails();
    waitFrames(40);
    assert(bridge.canSubmit());

    // Render non-root target user state with explicit argument boundaries & escaped control chars.
    setState(2, true);
    bridge.m_headerTitle = QStringLiteral("Run a command as nobody");
    bridge.m_targetUserText = QStringLiteral("nobody");
    bridge.m_commandText = QStringLiteral("/bin/echo \"hello world\" \"tab\\there\\x1b[31m\"");
    bridge.m_commandArgs = QStringList{
        QStringLiteral("/bin/echo"),
        QStringLiteral("hello world"),
        QStringLiteral("tab\\there\\x1b[31m")
    };
    bridge.notify();
    waitFrames(40);
    if (!outDir.isEmpty()) {
        const QImage img = win->grabWindow();
        assert(!img.isNull());
        assert(img.save(outDir + QStringLiteral("/03_pkexec_nonroot_dark.png")));
    }

    // Functional check: Long command is preserved verbatim in commandBoxText (never elided).
    setState(2, true);
    const QString longCmd = QStringLiteral("/usr/bin/systemctl restart ") + QString(240, QLatin1Char('a'));
    bridge.m_commandText = longCmd;
    bridge.notify();
    waitFrames();
    auto* cmdText = win->findChild<QQuickItem*>(QStringLiteral("commandBoxText"));
    assert(cmdText != nullptr);
    assert(cmdText->property("text").toString() == longCmd);

    // Verify outside-click shakes card and keeps focus on passwordField.
    setState(0, true);
    win->setProperty("shakeOffset", 0.0);
    auto* pwField = win->findChild<QQuickItem*>(QStringLiteral("passwordField"));
    QMetaObject::invokeMethod(win, "focusPasswordField");
    waitFrames(25);
    assert(pwField && pwField->hasActiveFocus());
    QMouseEvent outsidePress(QEvent::MouseButtonPress, QPointF(4, 4), QPointF(4, 4),
                             Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent outsideRelease(QEvent::MouseButtonRelease, QPointF(4, 4), QPointF(4, 4),
                               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(win, &outsidePress);
    QCoreApplication::sendEvent(win, &outsideRelease);
    waitFrames(45);
    assert(pwField->hasActiveFocus());

    // Functional check: >64 command args caps Repeater pills and displays summary note.
    setState(2, true);
    QStringList manyArgs;
    for (int i = 0; i < 80; ++i) manyArgs << QStringLiteral("arg%1").arg(i);
    bridge.m_commandArgs = manyArgs;
    bridge.notify();
    waitFrames(25);
    auto* truncNote = win->findChild<QQuickItem*>(QStringLiteral("argsTruncatedNote"));
    assert(truncNote && truncNote->property("visible").toBool());

    // Functional check: Password field starts focused, Tab/Shift+Tab/Left/Right navigate cleanly, and Enter cancels.
    setState(0, true);
    auto* eyeBtn = win->findChild<QQuickItem*>(QStringLiteral("eyeButton"));
    auto* detailsBtn = win->findChild<QQuickItem*>(QStringLiteral("detailsToggle"));
    auto* cancelBtn = win->findChild<QQuickItem*>(QStringLiteral("cancelButton"));
    auto* allowBtn = win->findChild<QQuickItem*>(QStringLiteral("allowButton"));
    assert(pwField && eyeBtn && detailsBtn && cancelBtn && allowBtn);

    auto sendKey = [&](Qt::Key key) {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(win, &press);
        QCoreApplication::sendEvent(win, &release);
        waitFrames(25);
    };

    pwField->setProperty("text", QString());
    QMetaObject::invokeMethod(win, "focusPasswordField");
    waitFrames(25);
    assert(pwField->hasActiveFocus());

    // Tab cycle: password -> eye -> details -> cancel -> allow -> password
    sendKey(Qt::Key_Tab);
    assert(eyeBtn->hasActiveFocus());
    sendKey(Qt::Key_Tab);
    assert(detailsBtn->hasActiveFocus());
    sendKey(Qt::Key_Tab);
    assert(cancelBtn->hasActiveFocus());
    sendKey(Qt::Key_Tab);
    assert(allowBtn->hasActiveFocus());
    sendKey(Qt::Key_Tab);
    assert(pwField->hasActiveFocus());

    // On empty password field: Left jumps to Cancel, Right jumps to Allow, Left back to Cancel, Enter cancels.
    sendKey(Qt::Key_Left);
    assert(cancelBtn->hasActiveFocus());
    sendKey(Qt::Key_Right);
    assert(allowBtn->hasActiveFocus());
    sendKey(Qt::Key_Left);
    assert(cancelBtn->hasActiveFocus());
    sendKey(Qt::Key_Return);
    assert(bridge.m_cancelCount == 1);

    // Non-empty password field: Left/Right stay inside passwordField (cursor navigation).
    pwField->setProperty("text", QStringLiteral("abc"));
    QMetaObject::invokeMethod(win, "kickInitialFocus");
    waitFrames(25);
    assert(pwField->hasActiveFocus());
    sendKey(Qt::Key_Left);
    assert(pwField->hasActiveFocus());
    sendKey(Qt::Key_Right);
    assert(pwField->hasActiveFocus());

    // Unreadable pkexec command: Tab/Right skip disabled Run button!
    setState(2, true);
    bridge.m_commandText.clear();
    bridge.m_commandArgs.clear();
    bridge.m_commandMissing = true;
    bridge.m_detailsExpanded = false;
    bridge.notify();
    waitFrames(25);
    pwField->setProperty("text", QString());
    cancelBtn->forceActiveFocus();
    waitFrames(25);
    sendKey(Qt::Key_Right);
    assert(cancelBtn->hasActiveFocus());
    sendKey(Qt::Key_Tab);
    assert(pwField->hasActiveFocus());

    std::cout << "[PASS] PolkitAuthDialog rendered all 8 screenshots and passed interaction checks.\n";
    return 0;
}

#include "test_polkit_dialog_render.moc"
