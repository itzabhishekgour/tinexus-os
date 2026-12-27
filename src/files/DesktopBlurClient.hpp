// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <atomic>
#include <cstdint>
#include <string>

namespace tinexus::files {

class DesktopBlurClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool compositorBlurActive READ compositorBlurActive NOTIFY compositorBlurActiveChanged)

public:
    explicit DesktopBlurClient(QObject* parent = nullptr);
    ~DesktopBlurClient() override;

    bool compositorBlurActive() const { return m_blurActive; }

    Q_INVOKABLE void refreshBlurState();
    Q_INVOKABLE void updateMenuBlurRegion(bool visible, int x, int y, int w, int h,
                                          double cornerRadius = 11.0, double opacity = 1.0);
    Q_INVOKABLE void updateMenuBlurRegions(bool mainVisible, int mx, int my, int mw, int mh,
                                           double mainCornerRadius, double mainOpacity,
                                           bool subVisible, int sx, int sy, int sw, int sh,
                                           double subCornerRadius, double subOpacity);

signals:
    void compositorBlurActiveChanged();

private:
    bool ensureConnected();
    void closeSocket();

    int m_ipcFd{-1};
    bool m_blurActive{false};
    std::atomic<uint32_t> m_seq{0};
};

} // namespace tinexus::files
