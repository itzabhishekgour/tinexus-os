// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVariantList>
#include <cstdint>
#include <memory>
#include <vector>

namespace tinexus::settings_ui {

class DisplayController : public QObject {
    Q_OBJECT

    Q_PROPERTY(int displayScaleIndex READ displayScaleIndex WRITE setDisplayScaleIndex NOTIFY displayScaleIndexChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(bool nightLight READ nightLight WRITE setNightLight NOTIFY nightLightChanged)
    Q_PROPERTY(int nightLightTemp READ nightLightTemp WRITE setNightLightTemp NOTIFY nightLightTempChanged)
    Q_PROPERTY(bool vrrEnabled READ vrrEnabled WRITE setVrrEnabled NOTIFY vrrEnabledChanged)
    Q_PROPERTY(bool vrrSupported READ vrrSupported NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString compositorInfo READ compositorInfo NOTIFY compositorInfoChanged)
    Q_PROPERTY(QString displayTitle READ displayTitle NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString resolution READ resolution NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString refreshRate READ refreshRate NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString connectorName READ connectorName NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString displaySubtitle READ displaySubtitle NOTIFY displayHardwareChanged)
    Q_PROPERTY(QVariantList displays READ displays NOTIFY displayHardwareChanged)
    Q_PROPERTY(int selectedDisplayIndex READ selectedDisplayIndex WRITE selectDisplay NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool isExternalSelected READ isExternalSelected NOTIFY displayHardwareChanged)
    Q_PROPERTY(int projectionMode READ projectionMode WRITE setProjectionMode NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayEnabled READ currentDisplayEnabled NOTIFY displayHardwareChanged)
    Q_PROPERTY(int enabledDisplayCount READ enabledDisplayCount NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayPrimary READ currentDisplayPrimary NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentDisplayTransform READ currentDisplayTransform NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayHasBrightness READ currentDisplayHasBrightness NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool pendingConfirm READ pendingConfirm NOTIFY confirmStateChanged)
    Q_PROPERTY(int revertSecondsRemaining READ revertSecondsRemaining NOTIFY confirmStateChanged)
    Q_PROPERTY(QStringList availableResolutions READ availableResolutions NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentResolutionIndex READ currentResolutionIndex WRITE setResolutionIndex NOTIFY displayHardwareChanged)
    Q_PROPERTY(QStringList availableRefreshRates READ availableRefreshRates NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentRefreshIndex READ currentRefreshIndex WRITE setRefreshIndex NOTIFY displayHardwareChanged)

public:
    explicit DisplayController(QObject* parent = nullptr);
    ~DisplayController() override;

    int displayScaleIndex() const { return m_displayScaleIndex; }
    int brightness() const { return m_brightness; }
    bool nightLight() const { return m_nightLight; }
    int nightLightTemp() const { return m_nightLightTemp; }
    bool vrrEnabled() const { return m_vrrEnabled; }
    bool vrrSupported() const { return m_vrrSupported; }
    QString compositorInfo() const { return m_compositorInfo; }
    QString displayTitle() const { return m_displayTitle; }
    QString resolution() const { return m_resolution; }
    QString refreshRate() const { return m_refreshRate; }
    QString connectorName() const { return m_connectorName; }
    QString displaySubtitle() const { return m_displaySubtitle; }
    QVariantList displays() const;
    int selectedDisplayIndex() const { return m_selectedDisplayIndex; }
    bool isExternalSelected() const { return m_isExternalSelected; }
    int projectionMode() const { return m_projectionMode; }
    bool currentDisplayEnabled() const { return m_currentDisplayEnabled; }
    int enabledDisplayCount() const;
    bool currentDisplayPrimary() const { return m_currentDisplayPrimary; }
    int currentDisplayTransform() const { return m_currentDisplayTransform; }
    bool currentDisplayHasBrightness() const { return !m_isExternalSelected; }
    bool pendingConfirm() const { return m_pendingConfirm; }
    int revertSecondsRemaining() const { return m_revertSecondsRemaining; }
    QStringList availableResolutions() const { return m_availableResolutions; }
    int currentResolutionIndex() const { return m_currentResolutionIndex; }
    QStringList availableRefreshRates() const { return m_availableRefreshRates; }
    int currentRefreshIndex() const { return m_currentRefreshIndex; }

public slots:
    void selectDisplay(int index);
    void setProjectionMode(int mode);
    void setSingleDisplayOnly(int index);
    void setOutputEnabled(int index, bool enabled);
    void setOutputPrimary(int index);
    void setOutputTransform(int index, int transform);
    void setOutputPosition(int index, int x, int y);
    void applyFullLayout(bool requireConfirm = true);
    void keepDisplayChanges();
    void revertDisplayChanges();
    void identifyDisplays();
    void setDisplayScaleIndex(int index);
    void applyLoadedScaleIndex(int index);
    [[nodiscard]] int committedScaleIndex() const noexcept { return m_committedScaleIndex; }
    [[nodiscard]] bool hasOutputsTelemetry() const noexcept { return m_hasOutputsTelemetry; }
    void setResolutionIndex(int index);
    void setRefreshIndex(int index);
    void setBrightness(int percent);
    void setNightLight(bool enabled);
    void setNightLightSilent(bool enabled);
    void setNightLightDragging(bool dragging);
    void previewNightLightTemp(int kelvin);
    void setNightLightTemp(int kelvin);
    void setNightLightTempSilent(int kelvin);
    void setVrrEnabled(bool enabled);
    void setVrrEnabledSilent(bool enabled);
    void applyLoadedMode(const QString& resolution, int refreshMhz);
    void refreshHardware();

signals:
    void displayScaleIndexChanged();
    void brightnessChanged();
    void nightLightChanged();
    void nightLightTempChanged();
    void vrrEnabledChanged();
    void compositorInfoChanged();
    void displayHardwareChanged();
    void confirmStateChanged();
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private:
    struct ModeInfo {
        int width{1920};
        int height{1080};
        int refresh_mhz{60000};
    };

    struct OutputSnapshot {
        QString connector;
        QString title;
        int width{1920};
        int height{1080};
        int refreshMhz{60000};
        int scaleIndex{0};
        bool vrrSupported{false};
        bool vrrEnabled{false};
        bool isBuiltIn{true};
        bool isPrimary{false};
        bool enabled{true};
        int x{0};
        int y{0};
        int transform{0};
        QString mirrorOf;
        int prefWidth{0};
        int prefHeight{0};
        int prefRefreshMhz{0};
        std::vector<ModeInfo> modes;
    };

    bool sendIpcPacket(const void* data, size_t len);
    void closeIpcSocket();
    void readIpcResponses();
    void handleDisplayConfigResult(bool ok,
                                   bool pendingConfirm,
                                   int revertSecs,
                                   bool reverted,
                                   const QString& message);
    void sendDisplayIpc(uint8_t flags);
    void ensureOutputsWatcher();
    QString resolvedOutputsPath() const;
    void handleOutputsPathEvent();
    void parseOutputsTelemetry();
    void applySelectedOutput(bool emitSideSignals);
    void rebuildModeLists(int activeW, int activeH, int activeMhz);

    int m_displayScaleIndex{0};
    int m_committedScaleIndex{0};
    bool m_hasOutputsTelemetry{false};
    int m_brightness{100};
    bool m_nightLight{false};
    int m_nightLightTemp{4000};
    bool m_vrrEnabled{false};
    bool m_vrrSupported{false};
    QString m_compositorInfo;
    QString m_displayTitle{"Built-in Display"};
    QString m_resolution{"1920 × 1080"};
    QString m_refreshRate{"60 Hz"};
    QString m_connectorName{"eDP-1"};
    QString m_displaySubtitle{"eDP-1 · 1920 × 1080 · 60 Hz"};

    std::vector<OutputSnapshot> m_outputs;
    int m_selectedDisplayIndex{0};
    bool m_isExternalSelected{false};
    int m_projectionMode{0};
    bool m_currentDisplayEnabled{true};
    bool m_currentDisplayPrimary{true};
    int m_currentDisplayTransform{0};
    bool m_pendingConfirm{false};
    int m_revertSecondsRemaining{0};
    QTimer* m_confirmPollTimer{nullptr};
    QFileSystemWatcher* m_outputsWatcher{nullptr};
    QTimer* m_outputsDebounceTimer{nullptr};
    QByteArray m_lastOutputsBytes;
    std::vector<ModeInfo> m_modes;
    std::vector<std::pair<int, int>> m_uniqueResolutions;
    std::vector<int> m_availableRatesMhz;
    QStringList m_availableResolutions;
    int m_currentResolutionIndex{0};
    QStringList m_availableRefreshRates;
    int m_currentRefreshIndex{0};
    int m_curWidth{1920};
    int m_curHeight{1080};
    int m_curRefreshMhz{60000};
    int m_prefWidth{0};
    int m_prefHeight{0};
    int m_prefRefreshMhz{0};
    bool m_pendingVerifyRefresh{false};
    int m_requestedWidth{0};
    int m_requestedHeight{0};
    int m_requestedRefreshMhz{0};
    mutable int m_ipcFd{-1};
    std::unique_ptr<QSocketNotifier> m_ipcNotifier;
    QByteArray m_ipcRxBuffer;
    bool m_keepAwaitingResult{false};
    QTimer* m_keepTimeoutTimer{nullptr};
    bool m_nightLightDragging{false};
    qint64 m_nightLightSuppressUntilMs{0};
    QTimer* m_nightLightPreviewTimer{nullptr};
    bool m_nightLightPreviewPending{false};
};

} // namespace tinexus::settings_ui
