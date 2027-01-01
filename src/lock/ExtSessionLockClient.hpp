// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <memory>
#include <string>
#include <vector>

class QSocketNotifier;
class QQuickWindow;
class QQuickRenderControl;
class QQmlEngine;
class QQmlComponent;
struct wl_display;
struct wl_registry;
struct wl_compositor;
struct wl_shm;
struct wl_seat;
struct wl_keyboard;
struct wl_pointer;
struct wl_output;
struct wl_surface;
struct ext_session_lock_manager_v1;
struct ext_session_lock_v1;
struct ext_session_lock_surface_v1;
struct xkb_context;
struct xkb_keymap;
struct xkb_state;

namespace tinexus::lock {

class LockBridge;

class ExtSessionLockClient : public QObject {
    Q_OBJECT
public:
    explicit ExtSessionLockClient(LockBridge* bridge, const QString& qmlPath, QObject* parent = nullptr);
    ~ExtSessionLockClient() override;

    // Connects to WAYLAND_DISPLAY and checks whether ext_session_lock_manager_v1 exists.
    bool connectAndProbe();
    // Acquires session lock and binds lock surfaces on all current and future wl_outputs.
    bool startLock();
    // Unlocks and destroys the session lock after verified PAM authentication.
    void unlockAndExit();

    [[nodiscard]] bool isAvailable() const noexcept { return m_lockMgr != nullptr; }
    [[nodiscard]] bool isLocked() const noexcept { return m_locked; }
    [[nodiscard]] size_t outputCount() const noexcept { return m_outputs.size(); }

signals:
    void finishedByCompositor();

public:
    struct OutputEntry {
        uint32_t globalName{0};
        struct wl_output* wlOutput{nullptr};
        struct wl_surface* surface{nullptr};
        struct ext_session_lock_surface_v1* lockSurface{nullptr};
        uint32_t width{0};
        uint32_t height{0};
        bool configured{false};
        bool isPrimary{false};
        std::string name;
        ExtSessionLockClient* owner{nullptr};
    };

    void handleGlobal(uint32_t name, const char* iface, uint32_t ver);
    void handleGlobalRemove(uint32_t name);
    void handleLockLocked();
    void handleLockFinished();
    void handleSurfaceConfigure(OutputEntry* out, uint32_t serial, uint32_t w, uint32_t h);
    void handleOutputName(OutputEntry* out, const char* name);
    void handleSeatCapabilities(uint32_t caps);
    void handleKeymap(uint32_t format, int32_t fd, uint32_t size);
    void handleKeyEnter(struct wl_surface* surf);
    void handleKeyLeave();
    void handleKey(uint32_t serial, uint32_t time, uint32_t key, uint32_t state);
    void handleModifiers(uint32_t dep, uint32_t lat, uint32_t locked, uint32_t group);
    void handlePointerEnter(struct wl_surface* surf, double x, double y);
    void handlePointerMotion(uint32_t time, double x, double y);
    void handlePointerButton(uint32_t serial, uint32_t time, uint32_t button, uint32_t state);

private:
    void createLockSurfaceForOutput(OutputEntry* out);
    void assignPrimaryOutput();
    void renderOutput(OutputEntry* out);
    void renderAllOutputs();
    void ensureQmlPrimary(uint32_t w, uint32_t h);
    void drawPrimaryFallback(QImage& img);
    bool commitShmImage(OutputEntry* out, const QImage& img);
    void processWaylandEvents();
    void handleDisplayError(const char* where, int err) noexcept;
    void cleanup();

    LockBridge* m_bridge{nullptr};
    QString m_qmlPath;
    QString m_typedPassword;
    bool m_qmlPrimaryFailed{false};

    struct wl_display* m_display{nullptr};
    struct wl_registry* m_registry{nullptr};
    struct wl_compositor* m_compositor{nullptr};
    struct wl_shm* m_shm{nullptr};
    struct wl_seat* m_seat{nullptr};
    struct wl_keyboard* m_keyboard{nullptr};
    struct wl_pointer* m_pointer{nullptr};
    struct ext_session_lock_manager_v1* m_lockMgr{nullptr};
    struct ext_session_lock_v1* m_lock{nullptr};

    struct xkb_context* m_xkbCtx{nullptr};
    struct xkb_keymap* m_xkbKeymap{nullptr};
    struct xkb_state* m_xkbState{nullptr};
    uint32_t m_keyMods{0};

    QSocketNotifier* m_wlNotifier{nullptr};
    QTimer m_renderTimer;
    bool m_renderDirty{false};
    bool m_locked{false};
    bool m_unlockRequested{false};
    bool m_displayFailed{false};
    double m_ptrX{0.0};
    double m_ptrY{0.0};
    bool m_ptrOnPrimary{false};
    bool m_kbdOnPrimary{false};

    std::vector<std::unique_ptr<OutputEntry>> m_outputs;
    std::unique_ptr<QQuickWindow> m_quickWindow;
    std::unique_ptr<QQmlEngine> m_qmlEngine;
    std::unique_ptr<QQmlComponent> m_qmlComponent;
    std::unique_ptr<QObject> m_qmlRootOwner;
    QObject* m_rootItem{nullptr};
};

} // namespace tinexus::lock
