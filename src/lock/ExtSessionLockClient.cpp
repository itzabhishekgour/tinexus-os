// SPDX-License-Identifier: GPL-2.0-or-later
#include "ExtSessionLockClient.hpp"
#include "LockBridge.hpp"
#include <common/logger.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QSocketNotifier>
#include <QtCore/QUrl>
#include <QtGui/QImage>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

extern "C" {
#include "ext-session-lock-v1-client-protocol.h"
}

namespace tinexus::lock {

namespace {

int create_shm_fd(size_t size) {
    int fd = ::memfd_create("tinexus-lock-shm", MFD_CLOEXEC);
    if (fd < 0) return -1;
    if (::ftruncate(fd, static_cast<off_t>(size)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

Qt::Key xkb_keysym_to_qt_key(xkb_keysym_t sym) {
    if (sym >= XKB_KEY_space && sym <= XKB_KEY_asciitilde) {
        return static_cast<Qt::Key>(sym >= 'a' && sym <= 'z' ? (sym - 32) : sym);
    }
    switch (sym) {
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:   return Qt::Key_Return;
    case XKB_KEY_BackSpace:  return Qt::Key_Backspace;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete:  return Qt::Key_Delete;
    case XKB_KEY_Escape:     return Qt::Key_Escape;
    case XKB_KEY_Tab:        return Qt::Key_Tab;
    case XKB_KEY_ISO_Left_Tab: return Qt::Key_Backtab;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left:    return Qt::Key_Left;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right:   return Qt::Key_Right;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:      return Qt::Key_Up;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:    return Qt::Key_Down;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home:    return Qt::Key_Home;
    case XKB_KEY_End:
    case XKB_KEY_KP_End:     return Qt::Key_End;
    case XKB_KEY_Caps_Lock:  return Qt::Key_CapsLock;
    case XKB_KEY_Num_Lock:   return Qt::Key_NumLock;
    default:                 return Qt::Key_unknown;
    }
}

void draw_secondary_lock_surface(QImage& img, const LockBridge* bridge, bool showSecondaryHint = true) {
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.fillRect(img.rect(), QColor(12, 16, 24));

    if (bridge && !bridge->wallpaperPath().isEmpty()) {
        QImage wp(bridge->wallpaperPath());
        if (!wp.isNull()) {
            const QImage scaled = wp.scaled(img.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            const int ox = (scaled.width() - img.width()) / 2;
            const int oy = (scaled.height() - img.height()) / 2;
            p.drawImage(0, 0, scaled, ox, oy, img.width(), img.height());
        }
    }
    p.fillRect(img.rect(), QColor(8, 12, 20, 155));

    if (bridge) {
        QFont tf = p.font();
        tf.setPixelSize(std::max(44, img.height() / 11));
        tf.setWeight(QFont::DemiBold);
        p.setFont(tf);
        p.setPen(QColor(245, 247, 250, 238));
        p.drawText(QRect(0, img.height() / 2 - 90, img.width(), 110), Qt::AlignCenter, bridge->currentTime());

        QFont df = p.font();
        df.setPixelSize(std::max(16, img.height() / 46));
        df.setWeight(QFont::Normal);
        p.setFont(df);
        p.setPen(QColor(220, 226, 235, 205));
        p.drawText(QRect(0, img.height() / 2 + 12, img.width(), 44), Qt::AlignCenter, bridge->currentDate());

        if (showSecondaryHint) {
            QFont sf = p.font();
            sf.setPixelSize(13);
            p.setFont(sf);
            p.setPen(QColor(210, 218, 230, 175));
            p.drawText(QRect(0, img.height() - 60, img.width(), 32), Qt::AlignCenter,
                       QStringLiteral("Locked — unlock on primary display"));
        }
    }
}

void registry_global_cb(void* data, struct wl_registry*, uint32_t name, const char* iface, uint32_t ver) {
    static_cast<ExtSessionLockClient*>(data)->handleGlobal(name, iface, ver);
}
void registry_remove_cb(void* data, struct wl_registry*, uint32_t name) {
    static_cast<ExtSessionLockClient*>(data)->handleGlobalRemove(name);
}
const struct wl_registry_listener kRegistryListener = {
    .global = registry_global_cb,
    .global_remove = registry_remove_cb,
};

void lock_locked_cb(void* data, struct ext_session_lock_v1*) {
    static_cast<ExtSessionLockClient*>(data)->handleLockLocked();
}
void lock_finished_cb(void* data, struct ext_session_lock_v1*) {
    static_cast<ExtSessionLockClient*>(data)->handleLockFinished();
}
const struct ext_session_lock_v1_listener kLockListener = {
    .locked = lock_locked_cb,
    .finished = lock_finished_cb,
};

void lock_surface_configure_cb(void* data, struct ext_session_lock_surface_v1*, uint32_t serial, uint32_t w, uint32_t h) {
    auto* entry = static_cast<ExtSessionLockClient::OutputEntry*>(data);
    if (entry && entry->owner) entry->owner->handleSurfaceConfigure(entry, serial, w, h);
}
const struct ext_session_lock_surface_v1_listener kLockSurfaceListener = {
    .configure = lock_surface_configure_cb,
};

void output_geom_cb(void*, struct wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {}
void output_mode_cb(void*, struct wl_output*, uint32_t, int32_t, int32_t, int32_t) {}
void output_done_cb(void*, struct wl_output*) {}
void output_scale_cb(void*, struct wl_output*, int32_t) {}
void output_name_cb(void* data, struct wl_output*, const char* name) {
    auto* entry = static_cast<ExtSessionLockClient::OutputEntry*>(data);
    if (entry && entry->owner) entry->owner->handleOutputName(entry, name);
}
void output_desc_cb(void*, struct wl_output*, const char*) {}
const struct wl_output_listener kOutputListener = {
    .geometry = output_geom_cb,
    .mode = output_mode_cb,
    .done = output_done_cb,
    .scale = output_scale_cb,
    .name = output_name_cb,
    .description = output_desc_cb,
};

void kbd_keymap_cb(void* data, struct wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
    static_cast<ExtSessionLockClient*>(data)->handleKeymap(format, fd, size);
}
void kbd_enter_cb(void* data, struct wl_keyboard*, uint32_t, struct wl_surface* surf, struct wl_array*) {
    static_cast<ExtSessionLockClient*>(data)->handleKeyEnter(surf);
}
void kbd_leave_cb(void* data, struct wl_keyboard*, uint32_t, struct wl_surface*) {
    static_cast<ExtSessionLockClient*>(data)->handleKeyLeave();
}
void kbd_key_cb(void* data, struct wl_keyboard*, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    static_cast<ExtSessionLockClient*>(data)->handleKey(serial, time, key, state);
}
void kbd_mods_cb(void* data, struct wl_keyboard*, uint32_t, uint32_t dep, uint32_t lat, uint32_t locked, uint32_t group) {
    static_cast<ExtSessionLockClient*>(data)->handleModifiers(dep, lat, locked, group);
}
void kbd_repeat_cb(void*, struct wl_keyboard*, int32_t, int32_t) {}
const struct wl_keyboard_listener kKeyboardListener = {
    .keymap = kbd_keymap_cb,
    .enter = kbd_enter_cb,
    .leave = kbd_leave_cb,
    .key = kbd_key_cb,
    .modifiers = kbd_mods_cb,
    .repeat_info = kbd_repeat_cb,
};

void ptr_enter_cb(void* data, struct wl_pointer*, uint32_t, struct wl_surface* surf, wl_fixed_t x, wl_fixed_t y) {
    static_cast<ExtSessionLockClient*>(data)->handlePointerEnter(surf, wl_fixed_to_double(x), wl_fixed_to_double(y));
}
void ptr_leave_cb(void*, struct wl_pointer*, uint32_t, struct wl_surface*) {}
void ptr_motion_cb(void* data, struct wl_pointer*, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    static_cast<ExtSessionLockClient*>(data)->handlePointerMotion(time, wl_fixed_to_double(x), wl_fixed_to_double(y));
}
void ptr_button_cb(void* data, struct wl_pointer*, uint32_t serial, uint32_t time, uint32_t btn, uint32_t state) {
    static_cast<ExtSessionLockClient*>(data)->handlePointerButton(serial, time, btn, state);
}
void ptr_axis_cb(void*, struct wl_pointer*, uint32_t, uint32_t, wl_fixed_t) {}
void ptr_frame_cb(void*, struct wl_pointer*) {}
void ptr_axis_source_cb(void*, struct wl_pointer*, uint32_t) {}
void ptr_axis_stop_cb(void*, struct wl_pointer*, uint32_t, uint32_t) {}
void ptr_axis_discrete_cb(void*, struct wl_pointer*, uint32_t, int32_t) {}
const struct wl_pointer_listener kPointerListener = {
    .enter = ptr_enter_cb,
    .leave = ptr_leave_cb,
    .motion = ptr_motion_cb,
    .button = ptr_button_cb,
    .axis = ptr_axis_cb,
    .frame = ptr_frame_cb,
    .axis_source = ptr_axis_source_cb,
    .axis_stop = ptr_axis_stop_cb,
    .axis_discrete = ptr_axis_discrete_cb,
    .axis_value120 = nullptr,
    .axis_relative_direction = nullptr,
};

void seat_caps_cb(void* data, struct wl_seat*, uint32_t caps) {
    static_cast<ExtSessionLockClient*>(data)->handleSeatCapabilities(caps);
}
void seat_name_cb(void*, struct wl_seat*, const char*) {}
const struct wl_seat_listener kSeatListener = {
    .capabilities = seat_caps_cb,
    .name = seat_name_cb,
};

} // namespace

ExtSessionLockClient::ExtSessionLockClient(LockBridge* bridge, const QString& qmlPath, QObject* parent)
    : QObject(parent), m_bridge(bridge), m_qmlPath(qmlPath) {
    m_xkbCtx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    m_renderTimer.setSingleShot(true);
    m_renderTimer.setInterval(16);
    connect(&m_renderTimer, &QTimer::timeout, this, [this]() {
        if (m_renderDirty) {
            m_renderDirty = false;
            renderAllOutputs();
        }
    });
    if (m_bridge) {
        auto schedule = [this]() {
            m_renderDirty = true;
            if (!m_renderTimer.isActive()) m_renderTimer.start();
        };
        connect(m_bridge, &LockBridge::timeChanged, this, schedule);
        connect(m_bridge, &LockBridge::wallpaperPathChanged, this, schedule);
        connect(m_bridge, &LockBridge::appearanceChanged, this, schedule);
        connect(m_bridge, &LockBridge::authStateChanged, this, schedule);
        connect(m_bridge, &LockBridge::authFailedChanged, this, schedule);
        connect(m_bridge, &LockBridge::lockKeyStateChanged, this, schedule);
        connect(m_bridge, &LockBridge::remainingLockoutSecondsChanged, this, schedule);
        connect(m_bridge, &LockBridge::actionErrorChanged, this, schedule);
        connect(m_bridge, &LockBridge::promptMessageChanged, this, schedule);
    }
}

ExtSessionLockClient::~ExtSessionLockClient() {
    cleanup();
}

void ExtSessionLockClient::cleanup() {
    delete m_wlNotifier;
    m_wlNotifier = nullptr;
    m_rootItem = nullptr;
    m_qmlRootOwner.reset();
    m_qmlComponent.reset();
    m_qmlEngine.reset();
    m_quickWindow.reset();

    for (auto& o : m_outputs) {
        if (o->lockSurface) ext_session_lock_surface_v1_destroy(o->lockSurface);
        if (o->surface) wl_surface_destroy(o->surface);
        if (o->wlOutput) wl_output_destroy(o->wlOutput);
    }
    m_outputs.clear();

    if (m_lock) {
        ext_session_lock_v1_destroy(m_lock);
        m_lock = nullptr;
    }
    if (m_keyboard) { wl_keyboard_destroy(m_keyboard); m_keyboard = nullptr; }
    if (m_pointer) { wl_pointer_destroy(m_pointer); m_pointer = nullptr; }
    if (m_seat) { wl_seat_destroy(m_seat); m_seat = nullptr; }
    if (m_lockMgr) { ext_session_lock_manager_v1_destroy(m_lockMgr); m_lockMgr = nullptr; }
    if (m_shm) { wl_shm_destroy(m_shm); m_shm = nullptr; }
    if (m_compositor) { wl_compositor_destroy(m_compositor); m_compositor = nullptr; }
    if (m_registry) { wl_registry_destroy(m_registry); m_registry = nullptr; }
    if (m_display) { wl_display_disconnect(m_display); m_display = nullptr; }
    if (m_xkbState) { xkb_state_unref(m_xkbState); m_xkbState = nullptr; }
    if (m_xkbKeymap) { xkb_keymap_unref(m_xkbKeymap); m_xkbKeymap = nullptr; }
    if (m_xkbCtx) { xkb_context_unref(m_xkbCtx); m_xkbCtx = nullptr; }
}

bool ExtSessionLockClient::connectAndProbe() {
    m_display = wl_display_connect(nullptr);
    if (!m_display) {
        return false;
    }
    m_registry = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registry, &kRegistryListener, this);
    if (wl_display_roundtrip(m_display) < 0 || wl_display_roundtrip(m_display) < 0) {
        tinexus::log::error("[lock] wl_display_roundtrip failed during probe (errno={}: {})",
                            errno, std::strerror(errno));
        return false;
    }
    return m_compositor && m_shm && m_lockMgr;
}

bool ExtSessionLockClient::startLock() {
    if (!m_display || !m_compositor || !m_shm || !m_lockMgr) return false;
    m_lock = ext_session_lock_manager_v1_lock(m_lockMgr);
    if (!m_lock) return false;
    ext_session_lock_v1_add_listener(m_lock, &kLockListener, this);
    assignPrimaryOutput();
    for (auto& out : m_outputs) {
        createLockSurfaceForOutput(out.get());
    }
    if (wl_display_flush(m_display) < 0 &&
        errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        handleDisplayError("wl_display_flush(startLock)", errno);
        return false;
    }

    const int fd = wl_display_get_fd(m_display);
    m_wlNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_wlNotifier, &QSocketNotifier::activated, this, &ExtSessionLockClient::processWaylandEvents);
    processWaylandEvents();
    return !m_displayFailed;
}

void ExtSessionLockClient::unlockAndExit() {
    if (m_unlockRequested) return;
    m_unlockRequested = true;
    if (m_lock && m_display) {
        ext_session_lock_v1_unlock_and_destroy(m_lock);
        m_lock = nullptr;
        if (wl_display_roundtrip(m_display) < 0) {
            tinexus::log::warn("[lock] wl_display_roundtrip failed during unlock (errno={}: {})",
                               errno, std::strerror(errno));
        }
    }
    m_locked = false;
    QCoreApplication::quit();
}

void ExtSessionLockClient::handleGlobal(uint32_t name, const char* iface, uint32_t ver) {
    if (std::strcmp(iface, wl_compositor_interface.name) == 0) {
        m_compositor = static_cast<wl_compositor*>(wl_registry_bind(m_registry, name, &wl_compositor_interface, std::min<uint32_t>(ver, 4)));
    } else if (std::strcmp(iface, wl_shm_interface.name) == 0) {
        m_shm = static_cast<wl_shm*>(wl_registry_bind(m_registry, name, &wl_shm_interface, 1));
    } else if (std::strcmp(iface, wl_seat_interface.name) == 0) {
        m_seat = static_cast<wl_seat*>(wl_registry_bind(m_registry, name, &wl_seat_interface, std::min<uint32_t>(ver, 5)));
        wl_seat_add_listener(m_seat, &kSeatListener, this);
    } else if (std::strcmp(iface, ext_session_lock_manager_v1_interface.name) == 0) {
        m_lockMgr = static_cast<ext_session_lock_manager_v1*>(wl_registry_bind(m_registry, name, &ext_session_lock_manager_v1_interface, 1));
    } else if (std::strcmp(iface, wl_output_interface.name) == 0) {
        auto out = std::make_unique<OutputEntry>();
        out->globalName = name;
        out->owner = this;
        out->wlOutput = static_cast<wl_output*>(wl_registry_bind(m_registry, name, &wl_output_interface, std::min<uint32_t>(ver, 4)));
        if (ver >= 4) {
            wl_output_add_listener(out->wlOutput, &kOutputListener, out.get());
        }
        OutputEntry* raw = out.get();
        m_outputs.push_back(std::move(out));
        if (m_lock) {
            assignPrimaryOutput();
            createLockSurfaceForOutput(raw);
            wl_display_flush(m_display);
        }
    }
}

void ExtSessionLockClient::handleGlobalRemove(uint32_t name) {
    bool removedPrimary = false;
    for (auto it = m_outputs.begin(); it != m_outputs.end(); ++it) {
        if ((*it)->globalName == name) {
            removedPrimary = (*it)->isPrimary;
            if ((*it)->lockSurface) ext_session_lock_surface_v1_destroy((*it)->lockSurface);
            if ((*it)->surface) wl_surface_destroy((*it)->surface);
            if ((*it)->wlOutput) wl_output_destroy((*it)->wlOutput);
            m_outputs.erase(it);
            break;
        }
    }
    if (removedPrimary && !m_outputs.empty()) {
        assignPrimaryOutput();
        renderAllOutputs();
    }
}

void ExtSessionLockClient::assignPrimaryOutput() {
    if (m_outputs.empty()) return;
    size_t primIdx = 0;
    for (size_t i = 0; i < m_outputs.size(); ++i) {
        const auto& n = m_outputs[i]->name;
        if (n.rfind("eDP", 0) == 0 || n.rfind("LVDS", 0) == 0 || n.rfind("DSI", 0) == 0) {
            primIdx = i;
            break;
        }
    }
    for (size_t i = 0; i < m_outputs.size(); ++i) {
        m_outputs[i]->isPrimary = (i == primIdx);
    }
}

void ExtSessionLockClient::createLockSurfaceForOutput(OutputEntry* out) {
    if (!out || !m_lock || !m_compositor || !out->wlOutput || out->lockSurface) return;
    out->surface = wl_compositor_create_surface(m_compositor);
    out->lockSurface = ext_session_lock_v1_get_lock_surface(m_lock, out->surface, out->wlOutput);
    ext_session_lock_surface_v1_add_listener(out->lockSurface, &kLockSurfaceListener, out);
    // Do NOT commit before receiving configure + attaching a real buffer:
    // ext-session-lock-v1 forbids committing a null buffer on a lock surface.
}

void ExtSessionLockClient::handleLockLocked() {
    m_locked = true;
    tinexus::log::info("[lock] ext-session-lock-v1 locked across {} output(s)", m_outputs.size());
}

void ExtSessionLockClient::handleLockFinished() {
    if (!m_unlockRequested) {
        tinexus::log::warn("[lock] ext-session-lock-v1 finished by compositor");
        emit finishedByCompositor();
        QCoreApplication::quit();
    }
}

void ExtSessionLockClient::handleSurfaceConfigure(OutputEntry* out, uint32_t serial, uint32_t w, uint32_t h) {
    if (!out || !out->lockSurface || m_displayFailed) return;
    const uint32_t nextW = w > 0 ? w : 1280;
    const uint32_t nextH = h > 0 ? h : 720;
    const bool needImmediateRender = (!out->configured || out->width != nextW || out->height != nextH);
    out->width = nextW;
    out->height = nextH;
    out->configured = true;
    ext_session_lock_surface_v1_ack_configure(out->lockSurface, serial);
    if (needImmediateRender) {
        renderOutput(out);
    } else {
        m_renderDirty = true;
        if (!m_renderTimer.isActive()) m_renderTimer.start();
    }
}

void ExtSessionLockClient::handleOutputName(OutputEntry* out, const char* name) {
    if (!out || !name) return;
    out->name = name;
    assignPrimaryOutput();
}

void ExtSessionLockClient::ensureQmlPrimary(uint32_t w, uint32_t h) {
    if (m_qmlPrimaryFailed) return;
    if (!m_quickWindow) {
        m_quickWindow = std::make_unique<QQuickWindow>();
        m_quickWindow->setColor(QColor(12, 16, 24));
        m_quickWindow->setGeometry(0, 0, static_cast<int>(w), static_cast<int>(h));
        m_qmlEngine = std::make_unique<QQmlEngine>();
        if (m_bridge) {
            m_qmlEngine->rootContext()->setContextProperty(QStringLiteral("bridge"), m_bridge);
        }
        m_qmlComponent = std::make_unique<QQmlComponent>(m_qmlEngine.get(), QUrl::fromLocalFile(m_qmlPath));
        QObject* obj = m_qmlComponent->create();
        if (!obj || m_qmlComponent->isError()) {
            for (const auto& e : m_qmlComponent->errors()) {
                tinexus::log::warn("[lock] QML load error: {}", e.toString().toStdString());
            }
            tinexus::log::warn("[lock] LockWindow.qml failed to load; using interactive QPainter fallback");
            delete obj;
            m_qmlPrimaryFailed = true;
            m_qmlComponent.reset();
            m_qmlEngine.reset();
            m_quickWindow.reset();
            return;
        }
        m_qmlRootOwner.reset(obj);
        if (auto* item = qobject_cast<QQuickItem*>(obj)) {
            item->setParentItem(m_quickWindow->contentItem());
            item->setPosition(QPointF(0, 0));
            item->setSize(QSizeF(w, h));
            m_rootItem = item;
        } else if (auto* win = qobject_cast<QQuickWindow*>(obj)) {
            // Keep LockWindow.qml's root Window object alive (unshown) so all rootWindow.*
            // QML bindings (pal, acc, isDark, showPassword, confirmAction) stay valid after
            // reparenting its content children into the offscreen software QQuickWindow.
            win->setGeometry(0, 0, static_cast<int>(w), static_cast<int>(h));
            const QList<QQuickItem*> children = win->contentItem()->childItems();
            for (QQuickItem* c : children) {
                c->setParentItem(m_quickWindow->contentItem());
                c->setPosition(QPointF(0, 0));
                c->setSize(QSizeF(w, h));
            }
            m_rootItem = m_quickWindow->contentItem();
        } else {
            tinexus::log::warn("[lock] Unexpected LockWindow.qml root type; using interactive QPainter fallback");
            m_qmlPrimaryFailed = true;
            m_qmlRootOwner.reset();
            m_qmlComponent.reset();
            m_qmlEngine.reset();
            m_quickWindow.reset();
            return;
        }
        m_quickWindow->show();
        m_quickWindow->requestActivate();
        tinexus::log::info("[lock] JellyFluid LockWindow.qml active via offscreen software Qt Quick (no QRhi)");
        connect(m_quickWindow.get(), &QQuickWindow::sceneGraphError, this,
                [this](QQuickWindow::SceneGraphError, const QString& msg) {
                    tinexus::log::warn("[lock] Qt Quick scene graph error ({}); falling back to QPainter UI",
                                       msg.toStdString());
                    m_qmlPrimaryFailed = true;
                });
        // Re-grab once async wallpaper decode and initial layout polish settle.
        for (int delayMs : {80, 250, 600}) {
            QTimer::singleShot(delayMs, this, [this]() {
                m_renderDirty = true;
                if (!m_renderTimer.isActive()) m_renderTimer.start();
            });
        }
    }
    if (m_quickWindow) {
        m_quickWindow->setGeometry(0, 0, static_cast<int>(w), static_cast<int>(h));
        if (auto* win = qobject_cast<QQuickWindow*>(m_qmlRootOwner.get())) {
            win->setGeometry(0, 0, static_cast<int>(w), static_cast<int>(h));
        }
        if (m_quickWindow->contentItem()) {
            m_quickWindow->contentItem()->setSize(QSizeF(w, h));
            for (QQuickItem* c : m_quickWindow->contentItem()->childItems()) {
                c->setPosition(QPointF(0, 0));
                c->setSize(QSizeF(w, h));
            }
        }
    }
}

void ExtSessionLockClient::drawPrimaryFallback(QImage& img) {
    draw_secondary_lock_surface(img, m_bridge, false);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    const int cx = img.width() / 2;
    const int baseY = img.height() / 2 + 86;

    // Cover bottom secondary hint
    p.fillRect(QRect(0, img.height() - 80, img.width(), 80), QColor(8, 12, 20, 0));

    // User name
    const QString user = m_bridge ? m_bridge->username() : QStringLiteral("User");
    QFont uf = p.font();
    uf.setPixelSize(15);
    uf.setWeight(QFont::DemiBold);
    p.setFont(uf);
    p.setPen(QColor(242, 245, 250, 235));
    p.drawText(QRect(cx - 160, baseY - 34, 320, 26), Qt::AlignCenter, user);

    // Password pill
    const QRect pill(cx - 140, baseY, 280, 42);
    p.setBrush(QColor(20, 26, 38, 210));
    const bool failed = m_bridge && m_bridge->authFailed();
    p.setPen(QPen(failed ? QColor(239, 68, 68, 220) : QColor(255, 255, 255, 72), failed ? 2 : 1));
    p.drawRoundedRect(pill, 21, 21);

    QFont pf = p.font();
    pf.setPixelSize(14);
    pf.setWeight(QFont::Normal);
    p.setFont(pf);
    if (m_typedPassword.isEmpty()) {
        p.setPen(QColor(200, 208, 222, 165));
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("Enter password"));
    } else {
        const QString dots(std::min<int>(static_cast<int>(m_typedPassword.size()), 24), QChar(0x2022));
        p.setPen(QColor(248, 250, 252, 245));
        p.drawText(pill, Qt::AlignCenter, dots);
    }

    // Status / error / lockout line
    QString status;
    QColor statusColor(220, 226, 235, 195);
    if (m_bridge) {
        if (m_bridge->remainingLockoutSeconds() > 0) {
            status = QStringLiteral("Too many attempts. Try again in %1s").arg(m_bridge->remainingLockoutSeconds());
            statusColor = QColor(252, 165, 165, 235);
        } else if (m_bridge->isAuthenticating()) {
            status = QStringLiteral("Unlocking…");
        } else if (m_bridge->authFailed()) {
            status = QStringLiteral("Incorrect password");
            statusColor = QColor(252, 165, 165, 235);
        } else if (!m_bridge->actionError().isEmpty()) {
            status = m_bridge->actionError();
            statusColor = QColor(252, 165, 165, 235);
        } else {
            status = QStringLiteral("Press Enter to unlock");
        }
    }
    QFont sf = p.font();
    sf.setPixelSize(12);
    p.setFont(sf);
    p.setPen(statusColor);
    p.drawText(QRect(cx - 220, baseY + 50, 440, 24), Qt::AlignCenter, status);

    // Caps Lock / Num Lock warnings (matching Decision from lock-key work)
    QStringList warns;
    if (m_bridge && m_bridge->capsLockOn()) warns << QStringLiteral("Caps Lock is on");
    if (m_bridge && m_bridge->hasNumpad() && !m_bridge->numLockOn()) warns << QStringLiteral("Num Lock is off");
    if (!warns.isEmpty()) {
        const QString wt = warns.join(QStringLiteral("  ·  "));
        p.setPen(QColor(253, 224, 71, 235));
        p.drawText(QRect(cx - 240, baseY + 76, 480, 24), Qt::AlignCenter, wt);
    }
}

bool ExtSessionLockClient::commitShmImage(OutputEntry* out, const QImage& img) {
    if (!out || !out->surface || !m_shm || img.isNull()) return false;
    const QImage argb = (img.format() == QImage::Format_ARGB32_Premultiplied)
        ? img
        : img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = argb.width();
    const int h = argb.height();
    const int stride = w * 4;
    const size_t size = static_cast<size_t>(stride) * static_cast<size_t>(h);
    const int fd = create_shm_fd(size);
    if (fd < 0) return false;
    void* map = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        ::close(fd);
        return false;
    }
    auto* dst = static_cast<uint8_t*>(map);
    for (int y = 0; y < h; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * static_cast<size_t>(stride),
                    argb.constScanLine(y), static_cast<size_t>(stride));
    }
    ::munmap(map, size);

    struct wl_shm_pool* pool = wl_shm_create_pool(m_shm, fd, static_cast<int32_t>(size));
    struct wl_buffer* buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    ::close(fd);
    if (!buf) return false;

    wl_surface_attach(out->surface, buf, 0, 0);
    wl_surface_damage_buffer(out->surface, 0, 0, w, h);
    wl_surface_commit(out->surface);
    wl_buffer_destroy(buf);
    if (wl_display_flush(m_display) < 0 &&
        errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        handleDisplayError("wl_display_flush(commitShmImage)", errno);
        return false;
    }
    return true;
}

void ExtSessionLockClient::renderOutput(OutputEntry* out) {
    if (!out || !out->configured || out->width == 0 || out->height == 0 || m_displayFailed) return;
    QImage img(static_cast<int>(out->width), static_cast<int>(out->height), QImage::Format_ARGB32_Premultiplied);
    img.fill(QColor(12, 16, 24));
    if (out->isPrimary) {
        ensureQmlPrimary(out->width, out->height);
        if (m_quickWindow && !m_qmlPrimaryFailed) {
            const QImage grabbed = m_quickWindow->grabWindow();
            if (!grabbed.isNull()) {
                img = grabbed.scaled(static_cast<int>(out->width), static_cast<int>(out->height),
                                     Qt::IgnoreAspectRatio, Qt::FastTransformation);
            } else {
                tinexus::log::warn("[lock] grabWindow() returned null image; falling back to QPainter UI");
                drawPrimaryFallback(img);
            }
        } else {
            drawPrimaryFallback(img);
        }
    } else {
        draw_secondary_lock_surface(img, m_bridge);
    }
    commitShmImage(out, img);
}

void ExtSessionLockClient::renderAllOutputs() {
    if (m_displayFailed) return;
    for (auto& out : m_outputs) {
        if (m_displayFailed) return;
        renderOutput(out.get());
    }
}

void ExtSessionLockClient::handleSeatCapabilities(uint32_t caps) {
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !m_keyboard) {
        m_keyboard = wl_seat_get_keyboard(m_seat);
        wl_keyboard_add_listener(m_keyboard, &kKeyboardListener, this);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !m_pointer) {
        m_pointer = wl_seat_get_pointer(m_seat);
        wl_pointer_add_listener(m_pointer, &kPointerListener, this);
    }
}

void ExtSessionLockClient::handleKeymap(uint32_t format, int32_t fd, uint32_t size) {
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || !m_xkbCtx) {
        ::close(fd);
        return;
    }
    char* map = static_cast<char*>(::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0));
    if (map != MAP_FAILED) {
        if (m_xkbState) { xkb_state_unref(m_xkbState); m_xkbState = nullptr; }
        if (m_xkbKeymap) { xkb_keymap_unref(m_xkbKeymap); m_xkbKeymap = nullptr; }
        m_xkbKeymap = xkb_keymap_new_from_string(m_xkbCtx, map, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
        ::munmap(map, size);
        if (m_xkbKeymap) {
            m_xkbState = xkb_state_new(m_xkbKeymap);
        }
    }
    ::close(fd);
}

void ExtSessionLockClient::handleKeyEnter(struct wl_surface* surf) {
    m_kbdOnPrimary = false;
    for (const auto& o : m_outputs) {
        if (o->surface == surf && o->isPrimary) { m_kbdOnPrimary = true; break; }
    }
}
void ExtSessionLockClient::handleKeyLeave() { m_kbdOnPrimary = false; }

void ExtSessionLockClient::handleModifiers(uint32_t dep, uint32_t lat, uint32_t locked, uint32_t group) {
    if (m_xkbState) {
        xkb_state_update_mask(m_xkbState, dep, lat, locked, 0, 0, group);
        m_keyMods = locked;
    }
}

void ExtSessionLockClient::handleKey(uint32_t, uint32_t, uint32_t key, uint32_t state) {
    if (!m_xkbState) return;
    const uint32_t xkb_key = key + 8;
    const bool pressed = (state == WL_KEYBOARD_KEY_STATE_PRESSED);
    const xkb_keysym_t sym = xkb_state_key_get_one_sym(m_xkbState, xkb_key);
    char utf8[64]{};
    if (pressed) {
        xkb_state_key_get_utf8(m_xkbState, xkb_key, utf8, sizeof(utf8) - 1);
    }

    if (!m_quickWindow) {
        if (!pressed || !m_bridge) return;
        const Qt::Key qk = xkb_keysym_to_qt_key(sym);
        if (qk == Qt::Key_Return || sym == XKB_KEY_KP_Enter) {
            if (!m_typedPassword.isEmpty()) {
                const QString pw = m_typedPassword;
                m_typedPassword.fill(QChar(0));
                m_typedPassword.clear();
                m_bridge->authenticate(pw);
            }
        } else if (qk == Qt::Key_Backspace) {
            if (!m_typedPassword.isEmpty()) {
                m_typedPassword.chop(1);
                m_bridge->resetAuthFailed();
            }
        } else if (qk == Qt::Key_Escape) {
            m_typedPassword.fill(QChar(0));
            m_typedPassword.clear();
            m_bridge->resetAuthFailed();
        } else if (utf8[0] != '\0' && static_cast<unsigned char>(utf8[0]) >= 0x20) {
            m_typedPassword.append(QString::fromUtf8(utf8));
            m_bridge->resetAuthFailed();
        }
        m_renderDirty = true;
        if (!m_renderTimer.isActive()) m_renderTimer.start();
        return;
    }

    Qt::KeyboardModifiers mods = Qt::NoModifier;
    if (xkb_state_mod_name_is_active(m_xkbState, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0) mods |= Qt::ShiftModifier;
    if (xkb_state_mod_name_is_active(m_xkbState, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) mods |= Qt::ControlModifier;
    if (xkb_state_mod_name_is_active(m_xkbState, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0) mods |= Qt::AltModifier;

    QKeyEvent ev(pressed ? QEvent::KeyPress : QEvent::KeyRelease,
                 xkb_keysym_to_qt_key(sym), mods, QString::fromUtf8(utf8));
    QCoreApplication::sendEvent(m_quickWindow.get(), &ev);
    m_renderDirty = true;
    if (!m_renderTimer.isActive()) m_renderTimer.start();
}

void ExtSessionLockClient::handlePointerEnter(struct wl_surface* surf, double x, double y) {
    m_ptrX = x;
    m_ptrY = y;
    m_ptrOnPrimary = false;
    for (const auto& o : m_outputs) {
        if (o->surface == surf && o->isPrimary) { m_ptrOnPrimary = true; break; }
    }
}

void ExtSessionLockClient::handlePointerMotion(uint32_t, double x, double y) {
    m_ptrX = x;
    m_ptrY = y;
    if (!m_ptrOnPrimary || !m_quickWindow) return;
    QMouseEvent ev(QEvent::MouseMove, QPointF(x, y), QPointF(x, y), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(m_quickWindow.get(), &ev);
}

void ExtSessionLockClient::handlePointerButton(uint32_t, uint32_t, uint32_t button, uint32_t state) {
    if (!m_ptrOnPrimary || !m_quickWindow) return;
    const Qt::MouseButton qtBtn = (button == BTN_RIGHT) ? Qt::RightButton
                                : (button == BTN_MIDDLE) ? Qt::MiddleButton : Qt::LeftButton;
    const bool down = (state == WL_POINTER_BUTTON_STATE_PRESSED);
    QMouseEvent ev(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease,
                   QPointF(m_ptrX, m_ptrY), QPointF(m_ptrX, m_ptrY), qtBtn,
                   down ? qtBtn : Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(m_quickWindow.get(), &ev);
    m_renderDirty = true;
    if (!m_renderTimer.isActive()) m_renderTimer.start();
}

void ExtSessionLockClient::handleDisplayError(const char* where, int err) noexcept {
    if (m_displayFailed) return;
    m_displayFailed = true;
    m_renderTimer.stop();
    if (m_wlNotifier) {
        m_wlNotifier->setEnabled(false);
        m_wlNotifier->deleteLater();
        m_wlNotifier = nullptr;
    }
    tinexus::log::error("[lock] Fatal Wayland display error in {} (err={}: {}); exiting without unlocking.",
                        where ? where : "event-loop", err, std::strerror(err > 0 ? err : EIO));
    QCoreApplication::exit(1);
}

void ExtSessionLockClient::processWaylandEvents() {
    if (!m_display || m_displayFailed) return;
    const int ret = wl_display_dispatch(m_display);
    if (ret < 0) {
        int err = wl_display_get_error(m_display);
        if (err == 0) err = errno;
        handleDisplayError("wl_display_dispatch", err);
        return;
    }
    if (const int derr = wl_display_get_error(m_display); derr != 0) {
        handleDisplayError("wl_display_get_error", derr);
        return;
    }
    if (wl_display_flush(m_display) < 0 &&
        errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        handleDisplayError("wl_display_flush", errno);
    }
}

} // namespace tinexus::lock
