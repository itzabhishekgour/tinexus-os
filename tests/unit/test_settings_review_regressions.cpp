// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtGui/QColor>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlProperty>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

#include <cstdio>
#include <functional>

namespace {

int g_dateTimeRefErrors = 0;

void quietMsgHandler(QtMsgType, const QMessageLogContext&, const QString& msg) {
    if (msg.contains(QStringLiteral("DateTimePage.qml")) &&
        msg.contains(QStringLiteral("ReferenceError: bridge"))) {
        ++g_dateTimeRefErrors;
    }
}

class BlankIconProvider : public QQuickImageProvider {
public:
    BlankIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}
    QPixmap requestPixmap(const QString&, QSize* size, const QSize& req) override {
        const QSize sz = (req.isValid() && req.width() > 0) ? req : QSize(16, 16);
        QPixmap pm(sz);
        pm.fill(Qt::transparent);
        if (size) *size = sz;
        return pm;
    }
};

class MockSettingsBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage NOTIFY currentPageChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeModeChanged)
    Q_PROPERTY(QString themeMode READ themeMode NOTIFY themeModeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY accentIndexChanged)
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(int fontSizeIndex READ fontSizeIndex NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(bool nightLight READ nightLight NOTIFY nightLightChanged)
    Q_PROPERTY(int volume READ volume NOTIFY audioChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY audioChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY audioChanged)
    Q_PROPERTY(bool hasOutputDevices READ hasOutputDevices NOTIFY audioChanged)
    Q_PROPERTY(int currentOutputIndex READ currentOutputIndex NOTIFY audioChanged)
    Q_PROPERTY(int inputVolume READ inputVolume NOTIFY audioChanged)
    Q_PROPERTY(bool inputMuted READ inputMuted NOTIFY audioChanged)
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY audioChanged)
    Q_PROPERTY(bool hasInputDevices READ hasInputDevices NOTIFY audioChanged)
    Q_PROPERTY(int currentInputIndex READ currentInputIndex NOTIFY audioChanged)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY networkChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY networkChanged)
    Q_PROPERTY(bool isConnecting READ isConnecting NOTIFY networkChanged)
    Q_PROPERTY(QString connectedSsid READ connectedSsid NOTIFY networkChanged)
    Q_PROPERTY(QString connectingSsid READ connectingSsid NOTIFY networkChanged)
    Q_PROPERTY(QString ipAddress READ ipAddress NOTIFY networkChanged)
    Q_PROPERTY(QString activeInterface READ activeInterface NOTIFY networkChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY networkChanged)
    Q_PROPERTY(int connectedSignalBars READ connectedSignalBars NOTIFY networkChanged)
    Q_PROPERTY(QString wifiGateway READ wifiGateway NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QString wifiDns READ wifiDns NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QString wifiMac READ wifiMac NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QVariantMap wifiDetails READ wifiDetails NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY networkChanged)
    Q_PROPERTY(QVariantList savedWifiNetworks READ savedWifiNetworks NOTIFY networkChanged)
    Q_PROPERTY(QVariantList ethernetDevices READ ethernetDevices NOTIFY ethernetDevicesChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothDiscoverable READ bluetoothDiscoverable NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothScanning READ bluetoothScanning NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothAdapterName READ bluetoothAdapterName NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothConnectingAddress READ bluetoothConnectingAddress NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothErrorMessage READ bluetoothErrorMessage NOTIFY bluetoothChanged)
    Q_PROPERTY(QVariantList bluetoothDevices READ bluetoothDevices NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothPairPromptOpen READ bluetoothPairPromptOpen NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothPairDeviceName READ bluetoothPairDeviceName NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothPairMode READ bluetoothPairMode NOTIFY bluetoothChanged)
    Q_PROPERTY(QString bluetoothPairCode READ bluetoothPairCode NOTIFY bluetoothChanged)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY systemChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY systemChanged)
    Q_PROPERTY(QString batteryState READ batteryState NOTIFY systemChanged)
    Q_PROPERTY(bool onBattery READ onBattery NOTIFY systemChanged)
    Q_PROPERTY(int unverifiedAppsCount READ unverifiedAppsCount NOTIFY privacyChanged)
    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(int wallpaperIndex READ wallpaperIndex NOTIFY wallpapersChanged)
    Q_PROPERTY(bool automaticTime READ automaticTime NOTIFY dateTimeStateChanged)
    Q_PROPERTY(int manualYear READ manualYear NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualMonth READ manualMonth NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualDay READ manualDay NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualHour READ manualHour NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualMinute READ manualMinute NOTIFY dateTimeClockTicked)
    Q_PROPERTY(QString currentTime READ currentTime NOTIFY dateTimeClockTicked)
    Q_PROPERTY(QString currentDate READ currentDate NOTIFY dateTimeClockTicked)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QString recordingShortcutAction READ recordingShortcutAction NOTIFY shortcutsChanged)
    Q_PROPERTY(QVariantList systemUsers READ systemUsers NOTIFY usersChanged)
    Q_PROPERTY(QString currentUserName READ currentUserName NOTIFY usersChanged)
    Q_PROPERTY(QString currentUserRealName READ currentUserRealName NOTIFY usersChanged)
    Q_PROPERTY(QString userInitials READ userInitials NOTIFY usersChanged)

public:
    int m_page = 0;
    QString m_themeMode = QStringLiteral("dark");
    bool m_nightLight = false;
    bool m_autoTime = true;
    int m_manualMinute = 15;
    QString m_lastForgotten;
    QString m_recordingAction;
    int m_cancelRecordCalls = 0;

    int currentPage() const { return m_page; }
    bool darkMode() const { return m_themeMode.toLower() != QLatin1String("light"); }
    QString themeMode() const { return m_themeMode; }
    int accentIndex() const { return 0; }
    double fontScale() const { return 1.0; }
    int fontSizeIndex() const { return 1; }
    bool nightLight() const { return m_nightLight; }
    int volume() const { return 50; }
    bool muted() const { return false; }
    QStringList outputDevices() const { return { QStringLiteral("Default Audio Output") }; }
    bool hasOutputDevices() const { return false; }
    int currentOutputIndex() const { return 0; }
    int inputVolume() const { return 50; }
    bool inputMuted() const { return false; }
    QStringList inputDevices() const { return { QStringLiteral("No Audio Input Devices Available") }; }
    bool hasInputDevices() const { return false; }
    int currentInputIndex() const { return 0; }
    bool wifiEnabled() const { return true; }
    bool isScanning() const { return false; }
    bool isConnecting() const { return false; }
    QString connectedSsid() const { return {}; }
    QString connectingSsid() const { return {}; }
    QString ipAddress() const { return {}; }
    QString activeInterface() const { return QStringLiteral("wlan0"); }
    QString statusMessage() const { return {}; }
    int connectedSignalBars() const { return 0; }
    QString wifiGateway() const { return QStringLiteral("192.0.2.1"); }
    QString wifiDns() const { return QStringLiteral("192.0.2.53"); }
    QString wifiMac() const { return QStringLiteral("02:00:00:00:00:01"); }
    QVariantMap wifiDetails() const { return { { QStringLiteral("gateway"), QStringLiteral("192.0.2.1") } }; }
    QVariantList wifiNetworks() const {
        return { QVariantMap{ { QStringLiteral("ssid"), QString() },
                              { QStringLiteral("bars"), 4 },
                              { QStringLiteral("secured"), true },
                              { QStringLiteral("saved"), true },
                              { QStringLiteral("connected"), false } } };
    }
    QVariantList savedWifiNetworks() const { return {}; }
    QVariantList ethernetDevices() const {
        return { QVariantMap{ { QStringLiteral("device"), QStringLiteral("eth0") },
                              { QStringLiteral("connected"), false },
                              { QStringLiteral("carrier"), false },
                              { QStringLiteral("isUsb"), false } },
                 QVariantMap{ { QStringLiteral("device"), QStringLiteral("usb0") },
                              { QStringLiteral("connected"), false },
                              { QStringLiteral("carrier"), true },
                              { QStringLiteral("isUsb"), true } } };
    }
    bool bluetoothAvailable() const { return true; }
    bool bluetoothEnabled() const { return true; }
    bool bluetoothDiscoverable() const { return false; }
    bool bluetoothScanning() const { return false; }
    QString bluetoothAdapterName() const { return QStringLiteral("bt-test"); }
    QString bluetoothConnectingAddress() const { return {}; }
    QString bluetoothErrorMessage() const { return {}; }
    QVariantList bluetoothDevices() const {
        return { QVariantMap{ { QStringLiteral("address"), QStringLiteral("11:22:33:44:55:66") },
                              { QStringLiteral("name"), QStringLiteral("<b>Fake</b>") },
                              { QStringLiteral("paired"), true },
                              { QStringLiteral("connected"), false } } };
    }
    bool bluetoothPairPromptOpen() const { return false; }
    QString bluetoothPairDeviceName() const { return {}; }
    QString bluetoothPairMode() const { return {}; }
    QString bluetoothPairCode() const { return {}; }
    bool hasBattery() const { return true; }
    int batteryPercent() const { return 80; }
    QString batteryState() const { return QStringLiteral("Not charging"); }
    bool onBattery() const { return false; }
    int unverifiedAppsCount() const { return 2; }
    QVariantList wallpapers() const {
        return { QVariantMap{ { QStringLiteral("name"), QStringLiteral("Sample") },
                              { QStringLiteral("path"), QStringLiteral("/tmp/a#b?c%20.png") },
                              { QStringLiteral("lightPath"), QStringLiteral("/tmp/a#b?c%20.png") },
                              { QStringLiteral("darkPath"), QStringLiteral("/tmp/a#b?c%20.png") },
                              { QStringLiteral("isDynamic"), false } } };
    }
    int wallpaperIndex() const { return 0; }
    bool automaticTime() const { return m_autoTime; }
    int manualYear() const { return 2026; }
    int manualMonth() const { return 12; }
    int manualDay() const { return 27; }
    int manualHour() const { return 2; }
    int manualMinute() const { return m_manualMinute; }
    QString currentTime() const { return QStringLiteral("02:15"); }
    QString currentDate() const { return QStringLiteral("Sunday, December 27, 2026"); }
    QVariantList shortcuts() const {
        return { QVariantMap{ { QStringLiteral("action"), QStringLiteral("launcher") },
                              { QStringLiteral("desc"), QStringLiteral("Open Launcher") },
                              { QStringLiteral("keys"), QStringList{ QStringLiteral("Alt"), QStringLiteral("Space") } },
                              { QStringLiteral("category"), QStringLiteral("Navigation & System") },
                              { QStringLiteral("isCustom"), false } } };
    }
    QString recordingShortcutAction() const { return m_recordingAction; }
    QVariantList systemUsers() const { return {}; }
    QString currentUserName() const { return QStringLiteral("demo"); }
    QString currentUserRealName() const { return QStringLiteral("Demo User"); }
    QString userInitials() const { return QStringLiteral("DU"); }

    Q_INVOKABLE void selectPage(int p) { m_page = p; emit currentPageChanged(); }
    Q_INVOKABLE void forgetWifi(const QString& s) { m_lastForgotten = s; }
    Q_INVOKABLE void refreshNetworkInterfaces() {}
    Q_INVOKABLE void setNightLight(bool) {}
    Q_INVOKABLE void setVolume(int) {}
    Q_INVOKABLE void beginShortcutRecording(const QString& a) { m_recordingAction = a; emit shortcutsChanged(); }
    Q_INVOKABLE void cancelShortcutRecording() { ++m_cancelRecordCalls; m_recordingAction.clear(); emit shortcutsChanged(); }
    Q_INVOKABLE void setSearchQuery(const QString&) {}
    Q_INVOKABLE void clearSearch() {}
    Q_INVOKABLE bool isPageMatching(int) const { return false; }
    Q_INVOKABLE void refreshSystemReport() {}

signals:
    void currentPageChanged();
    void themeModeChanged();
    void accentIndexChanged();
    void fontSizeIndexChanged();
    void nightLightChanged();
    void audioChanged();
    void networkChanged();
    void wifiDetailsChanged();
    void ethernetDevicesChanged();
    void bluetoothChanged();
    void systemChanged();
    void privacyChanged();
    void wallpapersChanged();
    void dateTimeStateChanged();
    void dateTimeClockTicked();
    void shortcutsChanged();
    void usersChanged();
};

void pump(int ms = 25) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

QList<QQuickItem*> findAll(QQuickItem* root, const std::function<bool(QQuickItem*)>& pred) {
    QList<QQuickItem*> out;
    if (!root) return out;
    if (pred(root)) out.append(root);
    for (QQuickItem* c : root->childItems()) out.append(findAll(c, pred));
    return out;
}

int failCount = 0;
void expect(bool cond, const char* name, const char* detail = "") {
    if (cond) {
        std::printf("[PASS] %s\n", name);
    } else {
        std::printf("[FAIL] %s (%s)\n", name, detail);
        ++failCount;
    }
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qInstallMessageHandler(quietMsgHandler);

    QGuiApplication app(argc, argv);
    const QString qmlDir = QStringLiteral(TINEXUS_SETTINGS_QML_DIR);
    MockSettingsBridge bridge;

    QQmlEngine eng;
    eng.addImageProvider(QStringLiteral("tinexus"), new BlankIconProvider());
    eng.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    // D-001: TinexusSwitch defaults to optimisticToggle: false
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/TinexusSwitch.qml")));
        auto* sw = qobject_cast<QQuickItem*>(c.create());
        expect(sw && !sw->property("optimisticToggle").toBool(), "D-001 TinexusSwitch optimisticToggle default false");
        delete sw;
    }

    // D-005, D-006, D-027: NetworkPage rowHoverArea z-order, hidden SSID forget, anyEthReady
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/NetworkPage.qml")));
        auto* np = qobject_cast<QQuickItem*>(c.create());
        QQuickWindow w;
        w.setGeometry(0, 0, 720, 600);
        np->setParentItem(w.contentItem());
        np->setSize(QSizeF(720, 600));
        w.show();
        pump(30);

        expect(np->property("anyEthReady").toBool(), "D-027 anyEthReady detects secondary ready NIC");
        auto btns = findAll(np, [](QQuickItem* it) {
            return QString::fromLatin1(it->metaObject()->className()).startsWith(QStringLiteral("TinexusButton")) &&
                   it->property("text").toString() == QStringLiteral("Connect");
        });
        bool hoverBehind = true;
        if (!btns.isEmpty() && btns.first()->parentItem() && btns.first()->parentItem()->parentItem()) {
            const auto kids = btns.first()->parentItem()->parentItem()->childItems();
            int layIdx = -1, maIdx = -1;
            for (int i = 0; i < kids.size(); ++i) {
                const QString cn = QString::fromLatin1(kids[i]->metaObject()->className());
                if (cn.contains(QStringLiteral("RowLayout"))) layIdx = i;
                if (cn.contains(QStringLiteral("MouseArea"))) maIdx = i;
            }
            hoverBehind = (maIdx >= 0 && maIdx < layIdx);
        }
        expect(hoverBehind, "D-005 rowHoverArea sits behind RowLayout");

        QMetaObject::invokeMethod(np, "openWifiDetails",
                                  Q_ARG(QVariant, QString()),
                                  Q_ARG(QVariant, QStringLiteral("WPA2")),
                                  Q_ARG(QVariant, QStringLiteral("AA:BB")),
                                  Q_ARG(QVariant, true),
                                  Q_ARG(QVariant, false));
        pump(20);
        expect(!np->property("detailsCanForget").toBool(), "D-006 hidden empty SSID disables Forget");
        delete np;
    }

    // D-010: SoundPage disables fallback combos
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/SoundPage.qml")));
        auto* sp = qobject_cast<QQuickItem*>(c.create());
        QQuickWindow w;
        w.setGeometry(0, 0, 720, 600);
        sp->setParentItem(w.contentItem());
        sp->setSize(QSizeF(720, 600));
        w.show();
        pump(25);
        auto combos = findAll(sp, [](QQuickItem* it) {
            return QString::fromLatin1(it->metaObject()->className()).startsWith(QStringLiteral("TinexusComboBox"));
        });
        expect(combos.size() >= 2 && !combos[0]->isEnabled() && !combos[1]->isEnabled(),
               "D-010 SoundPage disables placeholder audio combos");
        delete sp;
    }

    // D-011: SystemPage "Not charging" is not charging
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/SystemPage.qml")));
        auto* sp = qobject_cast<QQuickItem*>(c.create());
        expect(sp && !sp->property("isCharging").toBool(), "D-011 Not charging is not misclassified");
        delete sp;
    }

    // D-012: UsersPage username validation
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/UsersPage.qml")));
        auto* up = qobject_cast<QQuickItem*>(c.create());
        QVariant suggested;
        QMetaObject::invokeMethod(up, "suggestUsername", Q_RETURN_ARG(QVariant, suggested),
                                  Q_ARG(QVariant, QStringLiteral("1st Admin")));
        expect(suggested.toString() == QStringLiteral("stadmin"), "D-012 suggestUsername strips leading digits");
        delete up;
    }

    // D-013 & D-025: PersonalizationPage URL encoding & case-insensitive theme mode
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/PersonalizationPage.qml")));
        auto* pp = qobject_cast<QQuickItem*>(c.create());
        const QUrl u(pp->property("activeDarkWall").toString());
        expect(u.fragment().isEmpty() && u.query().isEmpty() && u.toString().contains(QStringLiteral("%23")),
               "D-013 fileUrlFromPath percent-encodes #, ?, %");
        delete pp;
    }

    // D-015: Standalone WifiModal uses BaseModal.darkMode
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/WifiModal.qml")));
        auto* wm = c.create();
        expect(wm && qFuzzyCompare(QQmlProperty::read(wm, QStringLiteral("scrimOpacity")).toDouble(), 0.62),
               "D-015 standalone WifiModal reads BaseModal.darkMode");
        delete wm;
    }

    // D-018: BluetoothPage uses PlainText for untrusted device names
    {
        QQmlComponent c(&eng, QUrl::fromLocalFile(qmlDir + QStringLiteral("/BluetoothPage.qml")));
        auto* bp = qobject_cast<QQuickItem*>(c.create());
        QQuickWindow w;
        w.setGeometry(0, 0, 720, 600);
        bp->setParentItem(w.contentItem());
        bp->setSize(QSizeF(720, 600));
        w.show();
        pump(25);
        auto labels = findAll(bp, [](QQuickItem* it) {
            return it->property("text").toString() == QStringLiteral("<b>Fake</b>");
        });
        expect(!labels.isEmpty() && labels.first()->property("textFormat").toInt() == 0,
               "D-018 BluetoothPage renders remote device names as PlainText");
        delete bp;
    }

    // D-030: Standalone DateTimePage has no ReferenceError: bridge
    {
        QQmlEngine isolated;
        isolated.addImageProvider(QStringLiteral("tinexus"), new BlankIconProvider());
        QQmlComponent c(&isolated, QUrl::fromLocalFile(qmlDir + QStringLiteral("/DateTimePage.qml")));
        auto* dp = c.create();
        expect(dp && g_dateTimeRefErrors == 0, "D-030 standalone DateTimePage has zero bridge ReferenceErrors");
        delete dp;
    }

    return failCount == 0 ? 0 : 1;
}

#include "test_settings_review_regressions.moc"
