#include "SystemVolumeManager.h"
#include "Logger.h"
#include <algorithm>
#include <cmath>

bool SystemVolumeManager::Initialize(std::function<void(int, bool)> onVolumeChanged) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_initialized) return true;

    m_onVolumeChanged = std::move(onVolumeChanged);

    try {
        ComPtr<IMMDeviceEnumerator> deviceEnumerator;
        HRESULT hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            NULL,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&deviceEnumerator)
        );

        if (FAILED(hr) || !deviceEnumerator) {
            LOG_WARN(L"SystemVolumeManager: MMDeviceEnumerator недоступен, hr=" + std::to_wstring(hr));
            return false;
        }

        ComPtr<IMMDevice> defaultDevice;
        hr = deviceEnumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice);
        if (FAILED(hr) || !defaultDevice) {
            LOG_WARN(L"SystemVolumeManager: DefaultAudioEndpoint не найден (нет активных аудиоустройств), hr=" + std::to_wstring(hr));
            return false;
        }

        hr = defaultDevice->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, (void**)m_endpointVolume.GetAddressOf());
        if (FAILED(hr) || !m_endpointVolume) {
            LOG_WARN(L"SystemVolumeManager: Не удалось активировать IAudioEndpointVolume, hr=" + std::to_wstring(hr));
            return false;
        }

        // Регистрируем колбэк
        m_volumeCallback = new AudioEndpointVolumeCallback([this](float volume, bool isMuted) {
            int volPercent = static_cast<int>(std::round(volume * 100.0f));
            volPercent = std::clamp(volPercent, 0, 100);
            if (m_onVolumeChanged) {
                try {
                    m_onVolumeChanged(volPercent, isMuted);
                } catch (...) {}
            }
        });

        hr = m_endpointVolume->RegisterControlChangeNotify(m_volumeCallback.Get());
        if (FAILED(hr)) {
            LOG_WARN(L"SystemVolumeManager: RegisterControlChangeNotify не удался, hr=" + std::to_wstring(hr));
        }

        m_initialized = true;

        float currentVolume = 0.5f;
        m_endpointVolume->GetMasterVolumeLevelScalar(&currentVolume);
        int volPercent = std::clamp(static_cast<int>(std::round(currentVolume * 100.0f)), 0, 100);
        LOG_INFO(L"SystemVolumeManager успешно инициализирован. Текущая громкость: " + std::to_wstring(volPercent) + L"%");
        return true;
    } catch (...) {
        LOG_WARN(L"SystemVolumeManager: Исключение при инициализации звука.");
        return false;
    }
}

void SystemVolumeManager::Shutdown() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_initialized) return;

    try {
        if (m_endpointVolume && m_volumeCallback) {
            m_endpointVolume->UnregisterControlChangeNotify(m_volumeCallback.Get());
        }
    } catch (...) {}

    m_volumeCallback = nullptr;
    m_endpointVolume = nullptr;
    m_initialized = false;
}

int SystemVolumeManager::GetVolume() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_endpointVolume) return 50;

    try {
        float currentVolume = 0.5f;
        HRESULT hr = m_endpointVolume->GetMasterVolumeLevelScalar(&currentVolume);
        if (FAILED(hr)) return 50;

        return std::clamp(static_cast<int>(std::round(currentVolume * 100.0f)), 0, 100);
    } catch (...) {
        return 50;
    }
}

bool SystemVolumeManager::IsMuted() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_endpointVolume) return false;

    try {
        BOOL muted = FALSE;
        HRESULT hr = m_endpointVolume->GetMute(&muted);
        if (FAILED(hr)) return false;

        return (muted == TRUE);
    } catch (...) {
        return false;
    }
}

bool SystemVolumeManager::SetVolume(int volumePercent) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_endpointVolume) return false;

    try {
        volumePercent = std::clamp(volumePercent, 0, 100);
        float scalar = static_cast<float>(volumePercent) / 100.0f;

        HRESULT hr = m_endpointVolume->SetMasterVolumeLevelScalar(scalar, NULL);
        if (SUCCEEDED(hr)) {
            // Если звук был выключен и пользователь увеличил громкость — автоматически включаем звук
            BOOL muted = FALSE;
            m_endpointVolume->GetMute(&muted);
            if (muted && volumePercent > 0) {
                m_endpointVolume->SetMute(FALSE, NULL);
            }
            return true;
        }
    } catch (...) {}
    return false;
}

bool SystemVolumeManager::AdjustVolume(int deltaPercent) {
    int current = GetVolume();
    return SetVolume(current + deltaPercent);
}

bool SystemVolumeManager::ToggleMute() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_endpointVolume) return false;

    try {
        BOOL muted = FALSE;
        m_endpointVolume->GetMute(&muted);
        HRESULT hr = m_endpointVolume->SetMute(!muted, NULL);
        return SUCCEEDED(hr);
    } catch (...) {
        return false;
    }
}

bool SystemVolumeManager::SetMute(bool mute) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_endpointVolume) return false;

    try {
        HRESULT hr = m_endpointVolume->SetMute(mute ? TRUE : FALSE, NULL);
        return SUCCEEDED(hr);
    } catch (...) {
        return false;
    }
}
