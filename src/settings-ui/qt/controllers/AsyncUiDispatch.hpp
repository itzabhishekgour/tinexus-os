// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMetaObject>
#include <QObject>
#include <memory>
#include <mutex>
#include <utility>

namespace tinexus::settings_ui {

// Thread-safe UI dispatcher for detached background workers.
// Workers capture ONLY std::shared_ptr<AsyncUiDispatch> (never QPointer or raw this).
// The owning QObject calls invalidate() at the top of its destructor under the mutex,
// so queued UI updates never race with teardown or touch the owner on worker threads.
class AsyncUiDispatch {
public:
    explicit AsyncUiDispatch(QObject* target) : m_target(target) {}

    void invalidate() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_target = nullptr;
    }

    template <typename Owner, typename Fn>
    void post(Fn&& fn) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_target) return;
        auto* owner = static_cast<Owner*>(m_target);
        QMetaObject::invokeMethod(m_target, [owner, fn = std::forward<Fn>(fn)]() mutable {
            fn(owner);
        }, Qt::QueuedConnection);
    }

private:
    std::mutex m_mutex;
    QObject* m_target{nullptr};
};

} // namespace tinexus::settings_ui
