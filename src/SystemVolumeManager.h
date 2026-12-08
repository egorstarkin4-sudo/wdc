#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functional>
#include <mutex>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

/**
 * @class AudioEndpointVolumeCallback
 * @brief Колбэк для отслеживания аппаратных изменений системной громкости в реальном времени.
 */
class AudioEndpointVolumeCallback : public IAudioEndpointVolumeCallback {
public:
    AudioEndpointVolumeCallback(std::function<void(float, bool)> onVolumeChange)
        : m_refCount(1), m_callback(std::move(onVolumeChange)) {}

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *ppv = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return InterlockedIncrement(&m_refCount);
    }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG ulRef = InterlockedDecrement(&m_refCount);
        if (ulRef == 0) {
            delete this;
        }
        return ulRef;
    }

    // IAudioEndpointVolumeCallback
    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA pNotify) override {
        if (pNotify && m_callback) {
            try {
                m_callback(pNotify->fMasterVolume, pNotify->bMuted == TRUE);
            } catch (...) {}
        }
        return S_OK;
    }

private:
    LONG m_refCount;
    std::function<void(float, bool)> m_callback;
};

/**
 * @class SystemVolumeManager
 * @brief Менеджер системного звука через Windows Core Audio API (IAudioEndpointVolume).
 */
class SystemVolumeManager {
public:
    static SystemVolumeManager& Instance() {
        static SystemVolumeManager instance;
        return instance;
    }

    // Инициализация менеджера и подписка на события громкости
    bool Initialize(std::function<void(int, bool)> onVolumeChanged);
    void Shutdown();

    // Получение текущего уровня громкости (0-100) и статуса отключения звука
    int GetVolume();
    bool IsMuted();

    // Установка уровня громкости (0-100)
    bool SetVolume(int volumePercent);

    // Изменение громкости на дельту (+/- 5%)
    bool AdjustVolume(int deltaPercent);

    // Включение / отключение звука (Mute)
    bool ToggleMute();
    bool SetMute(bool mute);

private:
    SystemVolumeManager() = default;
    ~SystemVolumeManager() { Shutdown(); }

    ComPtr<IAudioEndpointVolume> m_endpointVolume;
    ComPtr<AudioEndpointVolumeCallback> m_volumeCallback;
    std::function<void(int, bool)> m_onVolumeChanged;
    std::recursive_mutex m_mutex;
    bool m_initialized = false;
};
