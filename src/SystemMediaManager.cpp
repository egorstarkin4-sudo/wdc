#include "SystemMediaManager.h"
#include "ShortcutScanner.h"
#include "Logger.h"
#include <thread>
#include <atomic>
#include <vector>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt;
using namespace Windows::Media::Control;

static std::atomic<bool> s_isRefreshing(false);

GlobalSystemMediaTransportControlsSession SystemMediaManager::GetActiveSession() {
    if (!m_sessionManager) return nullptr;
    try {
        // 1. Проверяем текущую назначенную сессию
        auto session = m_sessionManager.GetCurrentSession();
        if (session) return session;

        // 2. Если GetCurrentSession() вернул nullptr, проверяем список всех активных сессий (Spotify, Yandex, браузеры)
        auto sessions = m_sessionManager.GetSessions();
        if (sessions && sessions.Size() > 0) {
            // Приоритет сессии со статусом Playing
            for (uint32_t i = 0; i < sessions.Size(); ++i) {
                try {
                    auto s = sessions.GetAt(i);
                    if (s) {
                        auto pb = s.GetPlaybackInfo();
                        if (pb && pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) {
                            return s;
                        }
                    }
                } catch (...) {}
            }
            // Если сейчас ничего не играет, сохраняем ранее привязанную сессию (чтобы не терять плеер при паузе!)
            if (m_activeSession) {
                return m_activeSession;
            }
            // Фолбэк к первой доступной сессии
            try {
                return sessions.GetAt(0);
            } catch (...) {}
        }
    } catch (...) {}
    return nullptr;
}

bool SystemMediaManager::Initialize(std::function<void(const MediaTrackInfo&)> onMediaChanged) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (m_initialized) return true;

    m_onMediaChanged = std::move(onMediaChanged);
    m_initialized = true;

    // Запускаем инициализацию WinRT SMTC в фоновом MTA потоке
    std::thread([this]() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {}

        try {
            auto sessionManager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
            if (sessionManager) {
                std::lock_guard<std::recursive_mutex> lk(m_mutex);
                m_sessionManager = sessionManager;

                // 1. Подписка на смену текущего активного плеера / трека
                m_currentSessionChangedToken = m_sessionManager.CurrentSessionChanged(
                    [this](GlobalSystemMediaTransportControlsSessionManager const&, CurrentSessionChangedEventArgs const&) {
                        RefreshMediaInfo();
                    }
                );

                // 2. Подписка на появление или закрытие медиа-плееров (Spotify, браузер, Яндекс.Музыка)
                m_sessionsChangedToken = m_sessionManager.SessionsChanged(
                    [this](GlobalSystemMediaTransportControlsSessionManager const&, SessionsChangedEventArgs const&) {
                        RefreshMediaInfo();
                    }
                );

                LOG_INFO(L"SystemMediaManager: WinRT SMTC успешно инициализирован (CurrentSessionChanged + SessionsChanged).");
            }
        } catch (const winrt::hresult_error& ex) {
            LOG_WARN(L"SystemMediaManager: SMTC недоступен (код " + std::to_wstring(ex.code()) + L"): " + ex.message().c_str());
        } catch (...) {
            LOG_WARN(L"SystemMediaManager: Исключение при инициализации WinRT SMTC.");
        }

        try {
            RefreshMediaInfo();
        } catch (...) {}
    }).detach();

    return true;
}

void SystemMediaManager::BindSessionEvents(const GlobalSystemMediaTransportControlsSession& session) {
    if (!session) return;
    try {
        std::wstring newSessionId = L"";
        try { newSessionId = session.SourceAppUserModelId().c_str(); } catch (...) {}

        if (m_boundSessionId != newSessionId || !m_activeSession) {
            UnbindSessionEvents();
            m_activeSession = session;
            m_boundSessionId = newSessionId;

            m_playbackInfoChangedToken = session.PlaybackInfoChanged([this](auto const&, auto const&) {
                RefreshMediaInfo();
            });
            m_mediaPropertiesChangedToken = session.MediaPropertiesChanged([this](auto const&, auto const&) {
                RefreshMediaInfo();
            });
            m_timelinePropertiesChangedToken = session.TimelinePropertiesChanged([this](auto const&, auto const&) {
                RefreshMediaInfo();
            });
            LOG_INFO(L"SystemMediaManager: Успешно привязаны события сессии: " + newSessionId);
        }
    } catch (...) {}
}

void SystemMediaManager::UnbindSessionEvents() {
    if (m_activeSession) {
        try {
            if (m_playbackInfoChangedToken.value != 0) {
                m_activeSession.PlaybackInfoChanged(m_playbackInfoChangedToken);
                m_playbackInfoChangedToken = {};
            }
            if (m_mediaPropertiesChangedToken.value != 0) {
                m_activeSession.MediaPropertiesChanged(m_mediaPropertiesChangedToken);
                m_mediaPropertiesChangedToken = {};
            }
            if (m_timelinePropertiesChangedToken.value != 0) {
                m_activeSession.TimelinePropertiesChanged(m_timelinePropertiesChangedToken);
                m_timelinePropertiesChangedToken = {};
            }
        } catch (...) {}
        m_activeSession = nullptr;
        m_boundSessionId = L"";
    }
}

void SystemMediaManager::Shutdown() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_initialized) return;

    try {
        UnbindSessionEvents();
        if (m_sessionManager) {
            if (m_currentSessionChangedToken.value != 0) {
                m_sessionManager.CurrentSessionChanged(m_currentSessionChangedToken);
                m_currentSessionChangedToken = {};
            }
            if (m_sessionsChangedToken.value != 0) {
                m_sessionManager.SessionsChanged(m_sessionsChangedToken);
                m_sessionsChangedToken = {};
            }
            m_sessionManager = nullptr;
        }
    } catch (...) {}

    m_initialized = false;
}

void SystemMediaManager::RefreshMediaInfo() {
    if (s_isRefreshing.exchange(true)) {
        return; // Уже выполняется обновление, избегаем шторма потоков
    }

    std::thread([this]() {
        try {
            try {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            } catch (...) {}

            MediaTrackInfo info;
            try {
                GlobalSystemMediaTransportControlsSession session = nullptr;
                {
                    std::lock_guard<std::recursive_mutex> lk(m_mutex);
                    session = GetActiveSession();
                }

                if (session) {
                    BindSessionEvents(session);
                    info.hasMedia = true;

                    // Получаем статус воспроизведения (Playing / Paused)
                    try {
                        auto playback = session.GetPlaybackInfo();
                        if (playback) {
                            info.isPlaying = (playback.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing);
                        }
                    } catch (...) {}

                    // Получаем метаданные трека
                    try {
                        auto props = session.TryGetMediaPropertiesAsync().get();
                        if (props) {
                            info.title = props.Title().c_str();
                            info.artist = props.Artist().c_str();
                            info.album = props.AlbumTitle().c_str();

                            // Извлечение обложки трека (Thumbnail) через WinRT Stream
                            try {
                                auto thumbRef = props.Thumbnail();
                                if (thumbRef) {
                                    auto stream = thumbRef.OpenReadAsync().get();
                                    if (stream) {
                                        uint64_t size = 0;
                                        try { size = stream.Size(); } catch (...) {}
                                        if (size > 0 && size < 12 * 1024 * 1024) {
                                            winrt::Windows::Storage::Streams::DataReader reader(stream);
                                            uint32_t loaded = reader.LoadAsync(static_cast<uint32_t>(size)).get();
                                            if (loaded > 0) {
                                                std::vector<uint8_t> bytes(loaded);
                                                reader.ReadBytes(bytes);

                                                std::string b64 = ShortcutScanner::Base64Encode(bytes.data(), bytes.size());
                                                std::string cType = "image/jpeg";
                                                try {
                                                    std::string ct = winrt::to_string(stream.ContentType());
                                                    if (!ct.empty()) cType = ct;
                                                } catch (...) {}
                                                info.thumbnailBase64 = "data:" + cType + ";base64," + b64;
                                                LOG_INFO(L"SystemMediaManager: Обложка альбома успешно загружена (" + std::to_wstring(bytes.size()) + L" байт).");
                                            }
                                        }
                                    }
                                }
                            } catch (const winrt::hresult_error& err) {
                                LOG_WARN(L"SystemMediaManager: Сбой чтения Thumbnail (HRESULT 0x" + std::to_wstring(err.code()) + L"): " + err.message().c_str());
                            } catch (...) {
                                LOG_WARN(L"SystemMediaManager: Обложка альбома недоступна.");
                            }
                        }
                    } catch (...) {}

                    // Получаем таймлайн с экстраполяцией текущей позиции
                    try {
                        auto timeline = session.GetTimelineProperties();
                        if (timeline) {
                            int64_t pos100ns = timeline.Position().count();
                            int64_t end100ns = timeline.EndTime().count();

                            if (info.isPlaying) {
                                try {
                                    auto lastUpdated = timeline.LastUpdatedTime();
                                    auto now = winrt::clock::now();
                                    auto elapsed = std::chrono::duration_cast<std::chrono::duration<int64_t, std::ratio<1, 10000000>>>(now - lastUpdated).count();
                                    if (elapsed > 0) {
                                        pos100ns += elapsed;
                                    }
                                } catch (...) {}
                            }

                            if (end100ns > 0 && pos100ns > end100ns) {
                                pos100ns = end100ns;
                            }

                            info.positionSeconds = static_cast<int>(pos100ns / 10000000LL);
                            info.durationSeconds = static_cast<int>(end100ns / 10000000LL);
                        }
                    } catch (...) {}
                }
            } catch (...) {
                // В случае любого сбоя WinRT безопасно сохраняем состояние
            }

            if (info.title.empty()) {
                info.title = L"Нет активного трека";
                info.artist = L"WDC Media";
                info.hasMedia = false;
            }

            {
                std::lock_guard<std::recursive_mutex> lock(m_mutex);
                m_currentTrack = info;
            }

            s_isRefreshing.store(false);

            try {
                if (m_onMediaChanged) {
                    m_onMediaChanged(info);
                }
            } catch (...) {}
        } catch (...) {
            s_isRefreshing.store(false);
            LOG_ERROR(L"SystemMediaManager: Необработанное исключение в RefreshMediaInfo.");
        }
    }).detach();
}

MediaTrackInfo SystemMediaManager::GetCurrentTrackInfo() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    return m_currentTrack;
}

bool SystemMediaManager::GetPlaybackPosition(int& outPosition, int& outDuration, bool& outIsPlaying) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_currentTrack.hasMedia) return false;

    // Сверяем реальный статус воспроизведения напрямую из SMTC сессии, если она доступна
    if (m_activeSession) {
        try {
            auto pb = m_activeSession.GetPlaybackInfo();
            if (pb) {
                m_currentTrack.isPlaying = (pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing);
            }
        } catch (...) {}
    }

    outIsPlaying = m_currentTrack.isPlaying;
    outDuration = m_currentTrack.durationSeconds;

    if (m_currentTrack.isPlaying) {
        m_currentTrack.positionSeconds++;
        if (m_currentTrack.durationSeconds > 0 && m_currentTrack.positionSeconds > m_currentTrack.durationSeconds) {
            m_currentTrack.positionSeconds = m_currentTrack.durationSeconds;
        }
    }
    outPosition = m_currentTrack.positionSeconds;
    return true;
}

bool SystemMediaManager::GetPlaybackPosition(int& outPosition, int& outDuration) {
    bool dummy = false;
    return GetPlaybackPosition(outPosition, outDuration, dummy);
}

void SystemMediaManager::Seek(int positionSeconds) {
    if (positionSeconds < 0) positionSeconds = 0;
    std::thread([this, positionSeconds]() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {}

        try {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            auto session = GetActiveSession();
            if (session) {
                int64_t target100ns = static_cast<int64_t>(positionSeconds) * 10000000LL;
                auto asyncOp = session.TryChangePlaybackPositionAsync(target100ns);
                asyncOp.Completed([](auto&&, auto&&) {});
                LOG_INFO(L"SystemMediaManager: Перемотка трека на " + std::to_wstring(positionSeconds) + L" сек.");
            }
        } catch (...) {}

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        RefreshMediaInfo();
    }).detach();
}

void SystemMediaManager::PlayPause() {
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        m_currentTrack.isPlaying = !m_currentTrack.isPlaying;
    }
    std::thread([this]() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {}

        bool sentViaSMTC = false;
        try {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            auto session = GetActiveSession();
            if (session) {
                session.TryTogglePlayPauseAsync();
                sentViaSMTC = true;
            }
        } catch (...) {}

        if (!sentViaSMTC) {
            // Аппаратная эмуляция мультимедийной кнопки Play/Pause
            keybd_event(VK_MEDIA_PLAY_PAUSE, 0, KEYEVENTF_EXTENDEDKEY, 0);
            keybd_event(VK_MEDIA_PLAY_PAUSE, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
        }

        // Мгновенное асинхронное обновление данных для подтверждения статуса воспроизведения
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        RefreshMediaInfo();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        RefreshMediaInfo();
    }).detach();
}

void SystemMediaManager::NextTrack() {
    std::thread([this]() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {}

        bool sentViaSMTC = false;
        try {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            auto session = GetActiveSession();
            if (session) {
                session.TrySkipNextAsync();
                sentViaSMTC = true;
            }
        } catch (...) {}

        if (!sentViaSMTC) {
            keybd_event(VK_MEDIA_NEXT_TRACK, 0, KEYEVENTF_EXTENDEDKEY, 0);
            keybd_event(VK_MEDIA_NEXT_TRACK, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        RefreshMediaInfo();
    }).detach();
}

void SystemMediaManager::PreviousTrack() {
    std::thread([this]() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {}

        bool sentViaSMTC = false;
        try {
            std::lock_guard<std::recursive_mutex> lock(m_mutex);
            auto session = GetActiveSession();
            if (session) {
                session.TrySkipPreviousAsync();
                sentViaSMTC = true;
            }
        } catch (...) {}

        if (!sentViaSMTC) {
            keybd_event(VK_MEDIA_PREV_TRACK, 0, KEYEVENTF_EXTENDEDKEY, 0);
            keybd_event(VK_MEDIA_PREV_TRACK, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        RefreshMediaInfo();
    }).detach();
}
