#pragma once
#include <windows.h>
#include <string>
#include <functional>
#include <mutex>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>

/**
 * @struct MediaTrackInfo
 * @brief Описание текущего воспроизводимого трека.
 */
struct MediaTrackInfo {
    std::wstring title = L"Нет воспроизведения";
    std::wstring artist = L"WDC Media";
    std::wstring album = L"";
    std::string thumbnailBase64 = ""; // Data URL (data:image/jpeg;base64,...)
    bool isPlaying = false;
    bool hasMedia = false;
    int positionSeconds = 0;
    int durationSeconds = 0;
};

/**
 * @class SystemMediaManager
 * @brief Менеджер управления воспроизведением через Windows SMTC (System Media Transport Controls)
 * и аппаратные мультимедийные клавиши.
 */
class SystemMediaManager {
public:
    static SystemMediaManager& Instance() {
        static SystemMediaManager instance;
        return instance;
    }

    // Инициализация SMTC и подписка на события плееров (Spotify, YouTube, Яндекс.Музыка и др.)
    bool Initialize(std::function<void(const MediaTrackInfo&)> onMediaChanged);
    void Shutdown();

    // Получение информации о текущем треке
    MediaTrackInfo GetCurrentTrackInfo();

    // Получение текущей позиции, общей длительности и статуса воспроизведения
    bool GetPlaybackPosition(int& outPosition, int& outDuration, bool& outIsPlaying);
    bool GetPlaybackPosition(int& outPosition, int& outDuration);

    // Управление воспроизведением
    void PlayPause();
    void NextTrack();
    void PreviousTrack();
    void Seek(int positionSeconds);

    // Принудительное обновление состояния
    void RefreshMediaInfo();

private:
    SystemMediaManager() = default;
    ~SystemMediaManager() { Shutdown(); }

    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession GetActiveSession();
    void BindSessionEvents(const winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession& session);
    void UnbindSessionEvents();

    std::function<void(const MediaTrackInfo&)> m_onMediaChanged;
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager m_sessionManager{ nullptr };
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession m_activeSession{ nullptr };
    winrt::event_token m_currentSessionChangedToken;
    winrt::event_token m_sessionsChangedToken;
    winrt::event_token m_playbackInfoChangedToken;
    winrt::event_token m_mediaPropertiesChangedToken;
    winrt::event_token m_timelinePropertiesChangedToken;
    std::wstring m_boundSessionId = L"";
    
    MediaTrackInfo m_currentTrack;
    std::recursive_mutex m_mutex;
    bool m_initialized = false;
};
