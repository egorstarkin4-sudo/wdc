#pragma once
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <objidl.h>
#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include <atomic>
#include <wrl.h>
#include "WebView2.h"

#pragma comment(lib, "comctl32.lib")

#define WM_WDC_CREATE_FOLDER        (WM_USER + 42)
#define WM_WDC_VOLUME_NOTIFY        (WM_USER + 101)
#define WM_WDC_MEDIA_NOTIFY         (WM_USER + 102)
#define WM_WDC_TRAY_ICON            (WM_USER + 103)
#define WM_WDC_RESTORE_ALL          (WM_USER + 104)
#define WM_WDC_DISPATCH_WEB_MESSAGE   (WM_USER + 105)
#define WM_WDC_TOGGLE_CONTROL_CENTER  (WM_USER + 106)

#define IDM_TRAY_TOGGLE_CLOCK       4001
#define IDM_TRAY_TOGGLE_ISLAND      4002
#define IDM_TRAY_CREATE_FOLDER      4003
#define IDM_TRAY_RESTORE_ALL        4004
#define IDM_TRAY_TOGGLE_TASKBAR     4005
#define IDM_TRAY_TOGGLE_WIN_TASKBAR 4006
#define IDM_TRAY_EXIT               4007

#define TIMER_ID_CAPSLOCK       201
#define TIMER_ID_MEDIA_POSITION 202
#define TIMER_ID_HOVER_CHECK    203

using namespace Microsoft::WRL;

/**
 * @class WebViewHost
 * @brief Главное хост-окно приложения, реализующее прозрачный оверлей над рабочим столом
 * и встраивающее Microsoft Edge WebView2 (объединяет Desktop Folders и Dynamic Island).
 */
class WebViewHost {
public:
    static WebViewHost& Instance();

    // Инициализация и создание окна
    bool Initialize(HINSTANCE hInstance, int nCmdShow);

    // Главный оконный дескриптор
    HWND GetHWND() const { return m_hWnd; }

    // Отправка JSON-сообщения во фронтенд
    void SendJsonToWeb(const std::string& jsonString);

    // Уведомление фронтенда об открытии окна создания папки (вызывается при --create)
    void TriggerCreateFolderDialog();

    // Завершение работы
    void Shutdown();

    // Обновление интерактивных регионов окна (hit-testing)
    void UpdateHitRegions(bool fullscreen, const std::vector<RECT>& rects);

    // Переключение видимости Dynamic Island (по хоткею Ctrl+Alt+I)
    void ToggleIslandVisibility();

    // Открытие/закрытие Центра управления WDC (настраиваемая клавиша, по умолчанию Right Shift)
    void SetControlCenterOpen(bool open);
    bool IsControlCenterOpen() const { return m_isControlCenterOpen; }
    void SetControlCenterHotkeyVk(UINT vk) { m_ccHotkeyVk.store(vk); }
    UINT GetControlCenterHotkeyVk() const { return m_ccHotkeyVk.load(); }
    void SetCapturingControlCenterHotkey(bool capturing) { m_isCapturingCcHotkey.store(capturing); }
    bool IsCapturingControlCenterHotkey() const { return m_isCapturingCcHotkey.load(); }

    // Открытие системного диалога выбора файла через IFileOpenDialog
    void BrowseFileAndNotify();

    // Проверка попадания точки в интерактивную зону (для WM_NCHITTEST без SendMessage)
    bool IsInteractivePoint(POINT ptClient) const;
    bool IsFullscreenHit() const { return m_isFullscreenHit; }
    bool IsTextInputActive() const { return m_isTextInputActive; }

    // Динамическое переключение WS_EX_TRANSPARENT для сквозного клика по рабочему столу
    void UpdateTransparentState(POINT ptScreen);
    void SetTransparent(bool transparent);

private:
    WebViewHost();
    ~WebViewHost();

    // Регистрация оконного класса и создание окна
    bool CreateHostWindow(HINSTANCE hInstance);

    // Инициализация среды и контроллера WebView2
    void InitWebView2();

    // Оконная процедура
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

    // Обработка сообщений из JavaScript
    void OnWebMessageReceived(ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args);

    // Получение пути к папке web/ с ресурсами интерфейса
    std::wstring GetWebRootPath() const;

    // Управление акцентным цветом острова
    std::string GetIslandThemeColor();
    void SaveIslandThemeColor(const std::string& color);

    // Управление виджетами рабочего стола (часы и др.)
    void SendWidgetsData();
    void CheckAndClampWidgetsOnResolutionChange();
    void ToggleClockVisibility();
    void RestoreAllWidgets();

    // Системный трей Windows (Notification Area)
    void InitTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayMenu();

    // Потокобезопасная отправка сообщений и сабклассинг дочерних окон WebView2
    void DispatchQueuedWebMessages();
    void SubclassWebViewChildren(HWND hParent);
    void SyncZOrderWithDesktop();

    // Прозрачность заднего фона стандартных окон Проводника Windows (CabinetWClass)
    void SetExplorerTransparency(int transparencyPct);
    void ApplyStyleToExplorerWindow(HWND hWnd);
    void ApplyExplorerStyleToAll();
    static void CALLBACK ExplorerWinEventProc(HWINEVENTHOOK, DWORD event, HWND hWnd, LONG idObject, LONG idChild, DWORD, DWORD);

    std::mutex m_msgQueueMutex;
    std::queue<std::string> m_msgQueue;

    HINSTANCE m_hInstance = NULL;
    HWND m_hWnd = NULL;
    int m_screenWidth = 0;
    int m_screenHeight = 0;

    // WebView2 компоненты
    ComPtr<ICoreWebView2Environment> m_webViewEnvironment;
    ComPtr<ICoreWebView2Controller>  m_webViewController;
    ComPtr<ICoreWebView2>            m_webView;

    EventRegistrationToken m_webMessageToken = {};

    // Интерактивные зоны мыши
    bool m_isFullscreenHit = false;
    bool m_isTextInputActive = false;
    bool m_isDragging = false;
    bool m_isControlCenterOpen = false;
    bool m_updatingDesktopZOrder = false;
    RECT m_islandHitRect = { 0, 0, 0, 0 };
    RECT m_clockWidgetHitRect = { 0, 0, 0, 0 };
    bool m_isClockWidgetVisible = true;
    RECT m_mediaWidgetHitRect = { 0, 0, 0, 0 };
    bool m_isMediaWidgetVisible = false;
    std::vector<RECT> m_folderRects;

    // Состояние Dynamic Island
    bool m_isIslandVisible = true;
    bool m_lastCapsLockState = false;

    // Хоткей Центра управления (по умолчанию VK_RSHIFT = 0xA1)
    std::atomic<UINT> m_ccHotkeyVk{ VK_RSHIFT };
    std::atomic<bool> m_isCapturingCcHotkey{ false };

    // Прозрачность заднего фона окон Проводника Windows (CabinetWClass, 0..60%)
    int m_explorerTransparency = 0; // 0..60
    HWINEVENTHOOK m_hExplorerShowHook = NULL;
    HWINEVENTHOOK m_hExplorerForeHook = NULL;
};
