#pragma once
#include <windows.h>
#include <wrl.h>
#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include "WebView2.h"
#include "json.hpp"

using Microsoft::WRL::ComPtr;

#define WM_WDC_TASKBAR_DISPATCH_WEB (WM_USER + 201)
#define TIMER_ID_TASKBAR_POLL       3001
#define TIMER_ID_TASKBAR_SYSTEM     3002
#define TIMER_ID_AUTOHIDE_EDGE      3003
#define TIMER_ID_TASKBAR_HOVER      3004

struct RunningAppItem {
    HWND hWnd = NULL;
    std::string hwndStr;
    std::string title;
    std::string exePath;
    std::string iconBase64;
    bool isActive = false;
    bool isMinimized = false;
};

/**
 * @class TaskbarHost
 * @brief Кастомная плавающая панель задач WDC в стиле Glassmorphism (Windows 11).
 * Размещается внизу экрана (HWND_TOPMOST), отображает кнопку "Пуск", закрепленные
 * и запущенные приложения, системный трей, часы, громкость и статус батареи.
 */
class TaskbarHost {
public:
    static TaskbarHost& Instance();

    // Инициализация окна и WebView2
    bool Initialize(HINSTANCE hInstance);

    // Корректное завершение и освобождение ресурсов
    void Shutdown();

    // Восстановление стандартной панели задач Windows
    void RestoreWindowsTaskbar();

    // Скрытие / показ стандартной панели задач Windows
    void SetWindowsTaskbarVisible(bool visible);
    bool IsWindowsTaskbarHidden() const { return m_isWindowsTaskbarHidden; }

    // Переключение видимости панели WDC
    void ToggleVisibility();
    void SetVisibleExplicit(bool visible);
    bool IsVisible() const { return m_isVisible; }
    void ApplyExternalConfig(const std::string& configJsonStr);

    // Управление видимостью панели и перехватом кликов
    void SetTaskbarVisible(bool visible, bool animating = false);
    bool IsTaskbarVisible() const { return m_isTaskbarVisible; }

    // Динамическое изменение высоты окна (74px обычный док / 420px для модального окна и меню)
    void SetTaskbarExpanded(bool expanded);
    bool IsTaskbarExpanded() const { return m_isExpanded; }

    // Потокобезопасная отправка WebMessage в WebView2
    void SendJsonToWeb(const std::string& jsonString);

    HWND GetHWND() const { return m_hTaskbarWnd; }
    bool IsUiReady() const { return m_isUiReady; }

    // Проверка попадания точки в интерактивную область (док, трей, модалка, меню)
    bool IsPointInInteractiveRegion(POINT ptClient) const;

    // Динамическое переключение WS_EX_TRANSPARENT для сквозного клика по рабочему столу
    void UpdateTransparentState(POINT ptScreen);
    void SetTransparent(bool transparent);

    // Аппаратное обновление региона окна (deprecated, оставлено для совместимости)
    void UpdateWindowRgn() {}

    // Системные действия
    void ToggleStartMenu();
    void ToggleSearch();
    void ToggleShowDesktop();
    void ToggleTrayOverflow();
    void SendHiddenTrayApps();
    void ActivateTrayApp(DWORD pid, const std::string& exePath);
    void TerminateTrayApp(DWORD pid);
    void OpenTaskManager();
    void BrowseAndPinApp();
    void SendBluetoothDevices();
    void OnForegroundWindowChanged();

private:
    TaskbarHost();
    ~TaskbarHost();

    bool CreateTaskbarWindow(HINSTANCE hInstance);
    void InitWebView2();

    static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

    void DispatchQueuedWebMessages();
    void SubclassWebViewChildren(HWND hParent);

    // Работа с запущенными окнами и процессами
    void UpdateRunningWindows();
    void PerformWindowScanAsync();
    void ActivateWindow(const std::string& hwndStr);
    void CloseAppWindow(const std::string& hwndStr);
    void MinimizeAppWindow(const std::string& hwndStr);

    // Системные действия
    void UpdateWorkArea(bool dockActive);
    void UpdateSystemInfo();
    bool IsForegroundCoveringTaskbar() const;
    void CheckFullscreenCoverage();

    // Получение / кэширование иконки процесса
    std::string GetProcessIconBase64(HWND hWnd, const std::wstring& exePath);

    // Обработка сообщений из JS
    void OnWebMessageReceived(ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args);

    HINSTANCE m_hInstance = NULL;
    HWND m_hTaskbarWnd = NULL;

    int m_screenWidth = 0;
    int m_screenHeight = 0;
    // Постоянная высота 540px (исключает 1-кадровый флеш «второго таскбара» сверху при открытии трея/меню;
    // вся область выше дока полностью кликается насквозь через WS_EX_TRANSPARENT)
    const int m_normalBarHeight = 540;
    const int m_expandedBarHeight = 540;
    int m_currentBarHeight = 540;
    bool m_isExpanded = false;

    bool m_isVisible = true;
    bool m_isTaskbarVisible = true;
    bool m_isUiReady = false;
    std::atomic<bool> m_isScanningWindows{ false };
    bool m_autohideEnabled = false;
    bool m_isWindowsTaskbarHidden = false;
    bool m_trayOverflowActive = false;
    ULONGLONG m_trayOverflowStartTick = 0;
    bool m_isAutohideHidden = false;
    bool m_isDesktopActive = true;
    bool m_isFullscreenCovered = false;

    // Зоны перехвата мыши (Hit Rectangles)
    RECT m_dockHitRect = { 0, 0, 0, 0 };
    RECT m_trayHitRect = { 0, 0, 0, 0 };
    bool m_isModalOpen = false;
    RECT m_modalHitRect = { 0, 0, 0, 0 };
    bool m_isMenuOpen = false;
    RECT m_menuHitRect = { 0, 0, 0, 0 };

    HWINEVENTHOOK m_hForegroundHook = NULL;

    // WebView2
    ComPtr<ICoreWebView2Environment> m_webViewEnvironment;
    ComPtr<ICoreWebView2Controller>  m_webViewController;
    ComPtr<ICoreWebView2>            m_webView;
    EventRegistrationToken           m_webMessageToken = {};

    // Потокобезопасная очередь сообщений
    std::mutex m_msgQueueMutex;
    std::queue<std::string> m_msgQueue;

    // Кэш иконок исполняемых файлов (exePath -> data:image/png;base64)
    std::mutex m_iconCacheMutex;
    std::unordered_map<std::wstring, std::string> m_iconCache;

    // Список текущих запущенных приложений
    std::vector<RunningAppItem> m_lastRunningApps;
    std::vector<HWND> m_windowOrder;
    HWND m_lastForegroundWnd = NULL;
};
