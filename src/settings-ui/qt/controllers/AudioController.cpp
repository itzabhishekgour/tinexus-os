// SPDX-License-Identifier: GPL-2.0-or-later
#include "AudioController.hpp"
#include <common/AudioUtils.hpp>
#include <common/logger.hpp>
#include <QMetaObject>
#include <QPointer>
#include <algorithm>
#include <thread>

namespace tinexus::settings_ui {

AudioController::AudioController(QObject* parent)
    : QObject(parent)
{
    m_outputDevices.append(QStringLiteral("Detecting Audio Devices..."));
    m_inputDevices.append(QStringLiteral("Detecting Input Devices..."));

    QTimer::singleShot(0, this, [this]() {
        refreshAudioDevices();
        syncAudioState();
    });

    m_volumeApplyTimer.setSingleShot(true);
    m_volumeApplyTimer.setInterval(45);
    connect(&m_volumeApplyTimer, &QTimer::timeout, this, [this]() {
        if (m_pendingVolume < 0 || m_audioBusy->exchange(true)) {
            if (m_pendingVolume >= 0 && !m_volumeApplyTimer.isActive()) {
                m_volumeApplyTimer.start(45);
            }
            return;
        }
        const int target = m_pendingVolume;
        m_pendingVolume = -1;
        auto dispatch = m_uiDispatch;
        auto busy = m_audioBusy;
        std::thread([dispatch, busy, target]() {
            hardware::AudioUtils::set_volume_percent(target, /*persist=*/true, /*throttle=*/false);
            busy->store(false);
            dispatch->post<AudioController>([](AudioController* s) {
                if (s->m_pendingVolume >= 0) {
                    s->m_volumeApplyTimer.start(0);
                }
            });
        }).detach();
    });

    connect(&m_syncTimer, &QTimer::timeout, this, &AudioController::syncAudioState);
    m_syncTimer.start(3000);
}

void AudioController::setVolume(int vol) {
    vol = std::clamp(vol, 0, 100);
    const bool newMuted = (vol == 0);
    if (m_volume != vol || m_muted != newMuted) {
        m_volume = vol;
        m_muted = newMuted;
        emit volumeChanged();
        emit mutedChanged();
        emit settingModified(QStringLiteral("volume"), vol);
    }
    m_pendingVolume = vol;
    if (!m_volumeApplyTimer.isActive()) {
        m_volumeApplyTimer.start(45);
    }
}

void AudioController::setMuted(bool isMuted) {
    if (m_muted == isMuted) return;
    m_muted = isMuted;
    emit mutedChanged();
    emit toastRequested(m_muted ? QStringLiteral("Audio output muted") : QStringLiteral("Audio output unmuted"), false);
    emit settingModified(QStringLiteral("muted"), isMuted);

    auto dispatch = m_uiDispatch;
    std::thread([dispatch, isMuted]() {
        if (hardware::AudioUtils::is_muted() != isMuted) {
            hardware::AudioUtils::toggle_mute(/*persist=*/true);
        }
        const bool actualMuted = hardware::AudioUtils::is_muted();
        dispatch->post<AudioController>([actualMuted](AudioController* s) {
            if (s->m_muted != actualMuted) {
                s->m_muted = actualMuted;
                emit s->mutedChanged();
            }
        });
    }).detach();
}

void AudioController::setOutputDevice(int index) {
    if (index < 0 || index >= m_outputDevices.size()) return;
    m_currentOutputIndex = index;
    emit outputDeviceChanged();
    emit toastRequested(QStringLiteral("Audio output routed to: ") + m_outputDevices.at(index), false);
    emit settingModified(QStringLiteral("output_device_index"), index);

    auto dispatch = m_uiDispatch;
    std::thread([dispatch, index]() {
        hardware::AudioUtils::set_output_device_by_index(index);
        const int curVol = hardware::AudioUtils::get_volume_percent();
        const bool curMuted = hardware::AudioUtils::is_muted();
        dispatch->post<AudioController>([curVol, curMuted](AudioController* s) {
            if (s->m_volume != curVol) { s->m_volume = curVol; emit s->volumeChanged(); }
            if (s->m_muted != curMuted) { s->m_muted = curMuted; emit s->mutedChanged(); }
        });
    }).detach();
}

void AudioController::setInputVolume(int vol) {
    vol = std::clamp(vol, 0, 100);
    if (m_inputVolume != vol) {
        m_inputVolume = vol;
        emit inputVolumeChanged();
    }
    std::thread([vol]() {
        hardware::AudioUtils::set_input_volume_percent(vol);
    }).detach();
}

void AudioController::setInputMuted(bool isMuted) {
    if (m_inputMuted == isMuted) return;
    m_inputMuted = isMuted;
    emit inputMutedChanged();
    auto dispatch = m_uiDispatch;
    std::thread([dispatch, isMuted]() {
        if (hardware::AudioUtils::is_input_muted() != isMuted) {
            hardware::AudioUtils::toggle_input_mute();
        }
        const bool actual = hardware::AudioUtils::is_input_muted();
        dispatch->post<AudioController>([actual](AudioController* s) {
            if (s->m_inputMuted != actual) {
                s->m_inputMuted = actual;
                emit s->inputMutedChanged();
            }
        });
    }).detach();
}

void AudioController::setInputDevice(int index) {
    if (index < 0 || index >= m_inputDevices.size()) return;
    m_currentInputIndex = index;
    emit inputDeviceChanged();
    emit toastRequested(QStringLiteral("Input source: ") + m_inputDevices.at(index), false);
    std::thread([index]() {
        hardware::AudioUtils::set_input_device_by_index(index);
    }).detach();
}

void AudioController::refreshAudioDevices() {
    auto dispatch = m_uiDispatch;
    std::thread([dispatch]() {
        auto outDevs = hardware::AudioUtils::get_output_devices();
        int outIdx = hardware::AudioUtils::get_current_output_device_index();
        auto inDevs = hardware::AudioUtils::get_input_devices();
        int inIdx = hardware::AudioUtils::get_current_input_device_index();

        dispatch->post<AudioController>([outDevs, outIdx, inDevs, inIdx](AudioController* s) {
            QStringList outList;
            for (const auto& d : outDevs) outList.append(QString::fromStdString(d));
            s->m_hasOutputDevices = !outList.isEmpty();
            if (outList.isEmpty()) outList.append(QStringLiteral("Default Audio Output"));
            s->m_outputDevices = outList;
            s->m_currentOutputIndex = std::clamp(outIdx, 0, static_cast<int>(outList.size() - 1));
            emit s->outputDevicesChanged();
            emit s->outputDeviceChanged();

            QStringList inList;
            for (const auto& d : inDevs) inList.append(QString::fromStdString(d));
            s->m_hasInputDevices = !inList.isEmpty();
            if (inList.isEmpty()) inList.append(QStringLiteral("No Audio Input Devices Available"));
            s->m_inputDevices = inList;
            s->m_currentInputIndex = std::clamp(inIdx, 0, static_cast<int>(inList.size() - 1));
            emit s->inputDevicesChanged();
            emit s->inputDeviceChanged();
        });
    }).detach();
}

void AudioController::syncAudioState() {
    if (m_audioBusy->exchange(true)) return;
    auto dispatch = m_uiDispatch;
    auto busy = m_audioBusy;
    std::thread([dispatch, busy]() {
        const int curVol = hardware::AudioUtils::get_volume_percent();
        const bool curMuted = hardware::AudioUtils::is_muted();
        const int curInVol = hardware::AudioUtils::get_input_volume_percent();
        const bool curInMuted = hardware::AudioUtils::is_input_muted();
        busy->store(false);
        dispatch->post<AudioController>([curVol, curMuted, curInVol, curInMuted](AudioController* s) {
            if (s->m_pendingVolume < 0) {
                if (s->m_volume != curVol) { s->m_volume = curVol; emit s->volumeChanged(); }
                if (s->m_muted != curMuted) { s->m_muted = curMuted; emit s->mutedChanged(); }
            }
            if (s->m_inputVolume != curInVol) { s->m_inputVolume = curInVol; emit s->inputVolumeChanged(); }
            if (s->m_inputMuted != curInMuted) { s->m_inputMuted = curInMuted; emit s->inputMutedChanged(); }
        });
    }).detach();
}

void AudioController::playTestSound() {
    playSoundPreview(0);
}

void AudioController::playSoundPreview(int index) {
    struct PreviewItem {
        const char* file;
        const char* label;
    };
    static constexpr PreviewItem kPreviews[] = {
        { "notification.wav",      "Notification"      },
        { "device_connected.wav",  "Device connected"  },
        { "phone_connected.wav",   "Phone connected"   },
        { "charger_connected.wav", "Charger connected" },
        { "error.wav",             "Error alert"       }
    };
    const int safeIdx = std::clamp(index, 0, static_cast<int>(std::size(kPreviews)) - 1);
    hardware::AudioUtils::play_chime(kPreviews[safeIdx].file);
    emit toastRequested(QStringLiteral("Playing %1 sound").arg(QString::fromLatin1(kPreviews[safeIdx].label)), false);
}

} // namespace tinexus::settings_ui
