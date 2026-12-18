#include "TaskbarHost.h"
#include "WebViewHost.h"
#include "ConfigManager.h"
#include "ShortcutScanner.h"
#include "ProgramLauncher.h"
#include "SystemVolumeManager.h"
#include "BluetoothManager.h"
#include "Logger.h"
#include "resource.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <unordered_set>
#include <functional>
#include <sstream>
#include <algorithm>
#include "WebView2EnvironmentOptions.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")

using json = nlohmann::json;

TaskbarHost& TaskbarHost::Instance() {
    static TaskbarHost instance;
    return instance;
}

TaskbarHost::TaskbarHost() {
}

TaskbarHost::~TaskbarHost() {
    Shutdown();
}

static void CALLBACK TaskbarWinEventProc(HWINEVENTHOOK, DWORD event, HWND, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (event == EVENT_SYSTEM_FOREGROUND && idObject == OBJID_WINDOW && idChild == INDEXID_CONTAINER) {
        TaskbarHost::Instance().OnForegroundWindowChanged();
    }
}

bool TaskbarHost::IsPointInInteractiveRegion(POINT ptClient) const {
    if (!m_isVisible || !m_isTaskbarVisible || !m_isUiReady || m_isAutohideHidden) {
        return false;
    }

    // 1. Модальное окно настроек (если открыто)
    if (m_isModalOpen && PtInRect(&m_modalHitRect, ptClient)) {
        return true;
    }

    // 2. Контекстное меню (если открыто)
    if (m_isMenuOpen && PtInRect(&m_menuHitRect, ptClient)) {
        return true;
    }

    // 3. Плавающий док приложений и трей (верхние 40px окна — прозрачный запас под тултипы, всегда кликаются сквозь)
    if (!m_isExpanded) {
        int dockZoneTop = m_currentBarHeight - 74;
        if (m_dockHitRect.right > m_dockHitRect.left) {
            if (ptClient.x >= m_dockHitRect.left && ptClient.x <= m_dockHitRect.right &&
                ptClient.y >= dockZoneTop && ptClient.y <= m_currentBarHeight) {
                return true;
            }
        }
        if (m_trayHitRect.right > m_trayHitRect.left) {
            if (ptClient.x >= m_trayHitRect.left && ptClient.x <= m_trayHitRect.right &&
                ptClient.y >= dockZoneTop && ptClient.y <= m_currentBarHeight) {
                return true;
            }
        }
    } else {
        if (PtInRect(&m_dockHitRect, ptClient)) {
            return true;
        }
        if (PtInRect(&m_trayHitRect, ptClient)) {
            return true;
        }
    }

    return false;
}

void TaskbarHost::UpdateTransparentState(POINT ptScreen) {
    if (!m_hTaskbarWnd || !IsWindow(m_hTaskbarWnd)) return;

    if (!m_isVisible || !m_isTaskbarVisible || !m_isUiReady || m_isAutohideHidden) {
        SetTransparent(true);
        return;
    }

    if (m_isModalOpen || m_isMenuOpen) {
        SetTransparent(false);
        return;
    }

    POINT ptClient = ptScreen;
    ScreenToClient(m_hTaskbarWnd, &ptClient);
    bool inInteractive = IsPointInInteractiveRegion(ptClient);

    static bool lastInteractive = false;
    if (inInteractive != lastInteractive) {
        lastInteractive = inInteractive;
        LOG_INFO(L"TaskbarHost: inInteractive changed to " + std::to_wstring(inInteractive) +
                 L" (ptScreen=" + std::to_wstring(ptScreen.x) + L"," + std::to_wstring(ptScreen.y) +
                 L" ptClient=" + std::to_wstring(ptClient.x) + L"," + std::to_wstring(ptClient.y) +
                 L" dock=[" + std::to_wstring(m_dockHitRect.left) + L".." + std::to_wstring(m_dockHitRect.right) + L"])");
    }

    SetTransparent(!inInteractive);
}

void TaskbarHost::SetTransparent(bool transparent) {
    if (!m_hTaskbarWnd || !IsWindow(m_hTaskbarWnd)) return;
    LONG_PTR exStyle = GetWindowLongPtrW(m_hTaskbarWnd, GWL_EXSTYLE);
    bool isCurrentlyTransparent = (exStyle & WS_EX_TRANSPARENT) != 0;

    if (transparent != isCurrentlyTransparent) {
        LOG_INFO(L"TaskbarHost: SetTransparent changed to " + std::to_wstring(transparent));
        if (transparent) {
            SetWindowLongPtrW(m_hTaskbarWnd, GWL_EXSTYLE, exStyle | WS_EX_TRANSPARENT);
        } else {
            SetWindowLongPtrW(m_hTaskbarWnd, GWL_EXSTYLE, exStyle & ~WS_EX_TRANSPARENT);
        }
    }
}

static LRESULT CALLBACK TaskbarChildSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    if (uMsg == WM_NCHITTEST) {
        TaskbarHost& host = TaskbarHost::Instance();
        if (!host.IsTaskbarVisible() || !host.IsUiReady()) {
            return HTTRANSPARENT;
        }

        POINT ptScreen = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        POINT ptClient = ptScreen;
        HWND hParent = host.GetHWND();
        if (hParent && IsWindow(hParent)) {
            ScreenToClient(hParent, &ptClient);
            if (host.IsPointInInteractiveRegion(ptClient)) {
                return HTCLIENT;
            }
        }
        return HTTRANSPARENT;
    }
    if (uMsg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (uMsg == WM_LBUTTONUP || uMsg == WM_RBUTTONUP || uMsg == WM_MBUTTONUP) {
        if (GetCapture()) {
            ReleaseCapture();
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void TaskbarHost::SubclassWebViewChildren(HWND hParent) {
    if (!hParent || !IsWindow(hParent)) return;
    EnumChildWindows(hParent, [](HWND hChild, LPARAM lParam) -> BOOL {
        SetWindowSubclass(hChild, TaskbarChildSubclassProc, 2001, static_cast<DWORD_PTR>(lParam));
        return TRUE;
    }, reinterpret_cast<LPARAM>(hParent));
}

bool TaskbarHost::Initialize(HINSTANCE hInstance) {
    m_hInstance = hInstance;
    if (!CreateTaskbarWindow(hInstance)) {
        return false;
    }

    // Загружаем флаг enabled и настройку скрытия стандартной панели задач Windows
    try {
        std::string tbJson = ConfigManager::Instance().LoadTaskbarJson();
        auto j = json::parse(tbJson);
        m_isVisible = j.value("enabled", true);
        m_isTaskbarVisible = m_isVisible;
        bool replaceWin = j.value("replaceWindowsTaskbar", true);
        if (m_isVisible && replaceWin) {
            SetWindowsTaskbarVisible(false);
        }
    } catch (...) {}

    InitWebView2();
    return true;
}

void TaskbarHost::Shutdown() {
    if (m_hForegroundHook) {
        UnhookWinEvent(m_hForegroundHook);
        m_hForegroundHook = NULL;
    }

    // ВАЖНО: При закрытии приложения ВСЕГДА восстанавливаем стандартную панель Windows!
    RestoreWindowsTaskbar();

    if (m_hTaskbarWnd && IsWindow(m_hTaskbarWnd)) {
        KillTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_POLL);
        KillTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_SYSTEM);
        KillTimer(m_hTaskbarWnd, TIMER_ID_AUTOHIDE_EDGE);
        KillTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_HOVER);
    }

    if (m_webViewController) {
        m_webViewController->Close();
        m_webViewController = nullptr;
    }
    m_webView = nullptr;
    m_webViewEnvironment = nullptr;

    if (m_hTaskbarWnd && IsWindow(m_hTaskbarWnd)) {
        DestroyWindow(m_hTaskbarWnd);
        m_hTaskbarWnd = NULL;
    }
}

bool TaskbarHost::CreateTaskbarWindow(HINSTANCE hInstance) {
    WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = TaskbarHost::WndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcex.hbrBackground = NULL;
    wcex.lpszClassName = L"WDC_TaskbarHostClass";

    RegisterClassExW(&wcex);

    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (screenW <= 0) screenW = 1920;
    if (screenH <= 0) screenH = 1080;

    m_screenWidth = screenW;
    m_screenHeight = screenH;
    m_currentBarHeight = m_normalBarHeight;
    int posY = screenH - m_currentBarHeight;

    // ВАЖНО: WS_EX_NOREDIRECTIONBITMAP отключает GDI redirection surface (исключает чёрный фон при ресайзе!)
    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP;
    // Окно создаётся без WS_VISIBLE до готовности веб-интерфейса (сигнал uiReady)
    DWORD style = WS_POPUP;

    m_hTaskbarWnd = CreateWindowExW(
        exStyle,
        wcex.lpszClassName,
        L"WDC_Taskbar",
        style,
        0, posY, screenW, m_currentBarHeight,
        NULL, NULL, hInstance, this
    );

    if (!m_hTaskbarWnd) {
        LOG_ERROR(L"Не удалось создать окно панели задач WDC! GetLastError=" + std::to_wstring(GetLastError()));
        return false;
    }

    SetLayeredWindowAttributes(m_hTaskbarWnd, 0, 255, LWA_ALPHA);
    
    // Изначально окно прозрачно для кликов по рабочему столу
    SetTransparent(true);

    // Устанавливаем хук смены активного окна (мгновенная реакция Intelli-Hide)
    m_hForegroundHook = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        NULL, TaskbarWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT
    );

    // Таймер опроса запущенных окон (каждые 800 мс)
    SetTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_POLL, 800, NULL);

    // Таймер системной информации: батарея, время (каждые 2000 мс)
    SetTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_SYSTEM, 2000, NULL);

    // Таймер отслеживания касания курсором края экрана для автопоказа (каждые 60 мс)
    SetTimer(m_hTaskbarWnd, TIMER_ID_AUTOHIDE_EDGE, 60, NULL);

    // Таймер отслеживания наведения мыши на док / трей (каждые 25 мс)
    SetTimer(m_hTaskbarWnd, TIMER_ID_TASKBAR_HOVER, 25, NULL);

    LOG_INFO(L"Окно панели задач WDC успешно создано (" + std::to_wstring(screenW) + L"x" + std::to_wstring(m_currentBarHeight) + L") [HWND_TOPMOST]");
    return true;
}

void TaskbarHost::InitWebView2() {
    PWSTR appDataPath = nullptr;
    std::wstring userDataFolder = L"";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &appDataPath))) {
        userDataFolder = std::wstring(appDataPath) + L"\\WDC\\WebView2Profile";
        CoTaskMemFree(appDataPath);
    }

    auto envOptions = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    envOptions->put_AdditionalBrowserArguments(
        L"--disable-background-networking "
        L"--disable-default-apps "
        L"--disable-extensions "
        L"--disable-sync "
        L"--disable-translate "
        L"--disable-features=msEdgeSmartScreen,Translate,AutofillServerCommunication,OptimizationHints,MediaRouter "
        L"--js-flags=--max-old-space-size=64 "
        L"--disk-cache-size=10485760 "
        L"--media-cache-size=10485760"
    );

    CreateCoreWebView2EnvironmentWithOptions(
        nullptr,
        userDataFolder.empty() ? nullptr : userDataFolder.c_str(),
        envOptions.Get(),
        Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) {
                    LOG_ERROR(L"TaskbarHost: Ошибка создания среды WebView2, res=" + std::to_wstring(result));
                    return result;
                }

                m_webViewEnvironment = env;
                env->CreateCoreWebView2Controller(
                    m_hTaskbarWnd,
                    Microsoft::WRL::Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT res, ICoreWebView2Controller* controller) -> HRESULT {
                            if (FAILED(res) || !controller) {
                                LOG_ERROR(L"TaskbarHost: Ошибка создания контроллера WebView2, res=" + std::to_wstring(res));
                                return res;
                            }

                            m_webViewController = controller;
                            controller->get_CoreWebView2(&m_webView);

                            // Оптимизация ОЗУ WebView2 (режим пониженного потребления памяти)
                            ComPtr<ICoreWebView2_19> webView19;
                            if (SUCCEEDED(m_webView.As(&webView19)) && webView19) {
                                webView19->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
                            }

                            // КРИТИЧЕСКИ ВАЖНО: СРАЗУ делаем фон WebView2 полностью прозрачным (RGBA 0,0,0,0)
                            // ДО вызова put_Bounds и ДО навигации, чтобы исключить черный фон!
                            ComPtr<ICoreWebView2Controller2> controller2;
                            if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(&controller2))) && controller2) {
                                COREWEBVIEW2_COLOR transparentColor = { 0, 0, 0, 0 };
                                controller2->put_DefaultBackgroundColor(transparentColor);
                                LOG_INFO(L"TaskbarHost: Фон WebView2 установлен в прозрачный (RGBA 0,0,0,0).");
                            }

                            // Задаём границы области отображения
                            RECT bounds = { 0, 0, m_screenWidth, m_currentBarHeight };
                            m_webViewController->put_Bounds(bounds);
                            m_webViewController->put_IsVisible(TRUE);

                            // Настройки WebView2
                            ComPtr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(m_webView->get_Settings(&settings)) && settings) {
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_IsZoomControlEnabled(FALSE);
                                settings->put_IsStatusBarEnabled(FALSE);
                                settings->put_AreDefaultScriptDialogsEnabled(FALSE);
                                settings->put_AreDevToolsEnabled(FALSE);
                            }

                            // Обработка сообщений из JS
                            m_webView->add_WebMessageReceived(
                                Microsoft::WRL::Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [this](ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        this->OnWebMessageReceived(sender, args);
                                        return S_OK;
                                    }
                                ).Get(),
                                &m_webMessageToken
                            );

                            WCHAR exePath[MAX_PATH] = { 0 };
                            GetModuleFileNameW(NULL, exePath, MAX_PATH);
                            PathRemoveFileSpecW(exePath);
                            std::wstring webRoot = std::wstring(exePath) + L"\\web";
                            if (!PathFileExistsW((webRoot + L"\\taskbar.html").c_str())) {
                                webRoot = std::wstring(exePath) + L"\\..\\web";
                            }

                            ComPtr<ICoreWebView2_3> webView3;
                            if (SUCCEEDED(m_webView->QueryInterface(IID_PPV_ARGS(&webView3))) && webView3) {
                                webView3->SetVirtualHostNameToFolderMapping(
                                    L"wdc.app",
                                    webRoot.c_str(),
                                    COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW
                                );
                                m_webView->Navigate(L"https://wdc.app/taskbar.html");
                            } else {
                                std::wstring fileUri = L"file:///" + webRoot + L"\\taskbar.html";
                                std::replace(fileUri.begin(), fileUri.end(), L'\\', L'/');
                                m_webView->Navigate(fileUri.c_str());
                            }

                            m_webView->add_NavigationCompleted(
                                Microsoft::WRL::Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                        SubclassWebViewChildren(m_hTaskbarWnd);
                                        return S_OK;
                                    }
                                ).Get(),
                                nullptr
                            );

                            SubclassWebViewChildren(m_hTaskbarWnd);
                            LOG_INFO(L"TaskbarHost: WebView2 успешно инициализирован.");
                            return S_OK;
                        }
                    ).Get()
                );
                return S_OK;
            }
        ).Get()
    );
}

void TaskbarHost::SendJsonToWeb(const std::string& jsonString) {
    if (jsonString.empty()) return;
    {
        std::lock_guard<std::mutex> lock(m_msgQueueMutex);
        m_msgQueue.push(jsonString);
    }
    if (m_hTaskbarWnd && IsWindow(m_hTaskbarWnd)) {
        PostMessageW(m_hTaskbarWnd, WM_WDC_TASKBAR_DISPATCH_WEB, 0, 0);
    }
}

void TaskbarHost::DispatchQueuedWebMessages() {
    if (!m_webView) return;

    std::queue<std::string> localQueue;
    {
        std::lock_guard<std::mutex> lock(m_msgQueueMutex);
        std::swap(localQueue, m_msgQueue);
    }

    while (!localQueue.empty()) {
        const std::string& msg = localQueue.front();
        try {
            std::wstring wmsg = ConfigManager::Utf8ToWString(msg);
            m_webView->PostWebMessageAsJson(wmsg.c_str());
        } catch (...) {}
        localQueue.pop();
    }
}

LRESULT CALLBACK TaskbarHost::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    TaskbarHost* pThis = nullptr;
    if (message == WM_NCCREATE) {
        CREATESTRUCTW* pCreate = reinterpret_cast<CREATESTRUCTW*>(lParam);
        pThis = reinterpret_cast<TaskbarHost*>(pCreate->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<TaskbarHost*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->HandleMessage(hWnd, message, wParam, lParam);
    }
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

LRESULT TaskbarHost::HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_WDC_TASKBAR_DISPATCH_WEB: {
        DispatchQueuedWebMessages();
        return 0;
    }
    case WM_PARENTNOTIFY: {
        if (LOWORD(wParam) == WM_CREATE) {
            SubclassWebViewChildren(hWnd);
        }
        return 0;
    }
    case WM_SYSCOMMAND: {
        if ((wParam & 0xFFF0) == SC_MINIMIZE) {
            return 0;
        }
        break;
    }
    case WM_WINDOWPOSCHANGING: {
        WINDOWPOS* pwp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (pwp && !(pwp->flags & SWP_NOZORDER)) {
            // Панель задач всегда остаётся поверх других окон
            pwp->hwndInsertAfter = HWND_TOPMOST;
        }
        break;
    }
    case WM_DISPLAYCHANGE: {
        int screenW = LOWORD(lParam);
        int screenH = HIWORD(lParam);
        if (screenW > 0 && screenH > 0) {
            m_screenWidth = screenW;
            m_screenHeight = screenH;
            if (m_isTaskbarVisible) {
                int posY = screenH - m_currentBarHeight;
                SetWindowPos(hWnd, HWND_TOPMOST, 0, posY, screenW, m_currentBarHeight, SWP_NOACTIVATE);
                if (m_webViewController) {
                    RECT bounds = { 0, 0, screenW, m_currentBarHeight };
                    m_webViewController->put_Bounds(bounds);
                }
            }
        }
        return 0;
    }
    case WM_ERASEBKGND: {
        // КРИТИЧЕСКИ ВАЖНО: возвращаем 1, чтобы GDI не заливал окно черным цветом при ресайзе
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT ptScreen = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        POINT ptClient = ptScreen;
        ScreenToClient(hWnd, &ptClient);

        if (IsPointInInteractiveRegion(ptClient)) {
            return HTCLIENT;
        }

        // Вне реальных интерактивных островов клик гарантированно проходит сквозь окно
        return HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE: {
        // Запрещаем окну активироваться и забирать фокус у рабочего стола или других приложений
        return MA_NOACTIVATE;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        // Гарантируем сброс захвата мыши при отпускании любой кнопки
        if (GetCapture()) {
            ReleaseCapture();
        }
        break;
    }
    case WM_TIMER: {
        if (wParam == TIMER_ID_TASKBAR_POLL) {
            if (m_isVisible) {
                SubclassWebViewChildren(m_hTaskbarWnd);
                UpdateRunningWindows();
            }
        } else if (wParam == TIMER_ID_TASKBAR_SYSTEM) {
            if (m_isVisible) {
                UpdateSystemInfo();
            }
        } else if (wParam == TIMER_ID_AUTOHIDE_EDGE) {
            if (!m_isVisible) {
                return 0;
            }
            // Если пользователь открыл окно скрытых значков трея — ждём его закрытия, затем снова прячем Shell_TrayWnd
            if (m_trayOverflowActive) {
                if (GetTickCount64() - m_trayOverflowStartTick > 450) {
                    HWND hOv11 = FindWindowW(L"TopLevelWindowForOverflowXamlIsland", NULL);
                    HWND hOv10 = FindWindowW(L"NotifyIconOverflowWindow", NULL);
                    bool ovVisible = (hOv11 && IsWindowVisible(hOv11)) || (hOv10 && IsWindowVisible(hOv10));
                    if (!ovVisible) {
                        m_trayOverflowActive = false;
                        if (m_isWindowsTaskbarHidden) {
                            HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
                            if (hTray) {
                                SetLayeredWindowAttributes(hTray, 0, 255, LWA_ALPHA);
                                ShowWindow(hTray, SW_HIDE);
                                SetWindowPos(hTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
                            }
                        }
                    }
                }
            } else if (m_isWindowsTaskbarHidden) {
                // Мгновенно удерживаем стандартную панель задач Windows скрытой (каждые 60мс),
                // чтобы Explorer не мог вернуть её при уведомлениях, нажатии Win или смене окон
                HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
                if (hTray && IsWindowVisible(hTray)) {
                    ShowWindow(hTray, SW_HIDE);
                    SetWindowPos(hTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
                }
                HWND hSecTray = NULL;
                while ((hSecTray = FindWindowExW(NULL, hSecTray, L"Shell_SecondaryTrayWnd", NULL)) != NULL) {
                    if (IsWindowVisible(hSecTray)) {
                        ShowWindow(hSecTray, SW_HIDE);
                        SetWindowPos(hSecTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
                    }
                }
            }

            // Проверяем, не развёрнуто ли активное окно на весь экран / поверх панели
            CheckFullscreenCoverage();

            // Если UI готов, панель скрыта и включено автоскрытие или поверх фуллскрин-окно —
            // показываем панель ТОЛЬКО при реальном наведении видимым курсором (исключаем вращение камеры в играх!)
            static ULONGLONG s_edgeDwellStart = 0;
            if (m_isVisible && m_isUiReady && !m_isTaskbarVisible && (m_autohideEnabled || m_isFullscreenCovered)) {
                CURSORINFO ci = { sizeof(CURSORINFO) };
                bool cursorVisible = GetCursorInfo(&ci) && ((ci.flags & CURSOR_SHOWING) != 0);
                bool anyMouseBtnDown =
                    ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
                    ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0) ||
                    ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0);

                RECT rcClip = { 0 };
                bool cursorLockedToCenter = false;
                if (GetClipCursor(&rcClip)) {
                    int clipW = rcClip.right - rcClip.left;
                    int clipH = rcClip.bottom - rcClip.top;
                    if (clipW > 0 && clipH > 0 && clipW < 240 && clipH < 240) {
                        cursorLockedToCenter = true;
                    }
                }

                POINT pt;
                int edgeThreshold = m_isFullscreenCovered ? 3 : 8;
                bool atBottomEdge = cursorVisible && !anyMouseBtnDown && !cursorLockedToCenter &&
                                    GetCursorPos(&pt) && (pt.y >= (m_screenHeight - edgeThreshold));

                if (atBottomEdge) {
                    ULONGLONG now = GetTickCount64();
                    if (s_edgeDwellStart == 0) {
                        s_edgeDwellStart = now;
                    }
                    // В полноэкранных играх требуем осознанную задержку 150мс у нижнего края, чтобы случайный рывок камеры не открывал панель
                    ULONGLONG requiredDwellMs = m_isFullscreenCovered ? 150 : 0;
                    if (now - s_edgeDwellStart >= requiredDwellMs) {
                        s_edgeDwellStart = 0;
                        SetTaskbarVisible(true, false);
                        json j;
                        j["type"] = "requestShowTaskbar";
                        SendJsonToWeb(j.dump());
                    }
                } else {
                    s_edgeDwellStart = 0;
                }
            } else {
                s_edgeDwellStart = 0;
            }
        } else if (wParam == TIMER_ID_TASKBAR_HOVER) {
            POINT pt;
            if (GetCursorPos(&pt)) {
                UpdateTransparentState(pt);
            }
        }
        return 0;
    }
    case WM_DESTROY: {
        RestoreWindowsTaskbar();
        break;
    }
    }
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

// Разрешение короткого имени программы (например notepad.exe, cmd.exe, explorer.exe) в полный путь
static std::wstring ResolveTaskbarAppPath(const std::wstring& rawPath) {
    if (rawPath.empty()) return L"";

    WCHAR expanded[MAX_PATH] = { 0 };
    DWORD expLen = ExpandEnvironmentStringsW(rawPath.c_str(), expanded, MAX_PATH);
    std::wstring candidate = (expLen > 0 && expLen < MAX_PATH) ? std::wstring(expanded) : rawPath;

    if (PathFileExistsW(candidate.c_str())) {
        return candidate;
    }

    WCHAR found[MAX_PATH] = { 0 };
    if (SearchPathW(NULL, candidate.c_str(), L".exe", MAX_PATH, found, NULL) > 0) {
        return std::wstring(found);
    }

    return candidate;
}

// Извлечение / кэширование иконки исполняемого файла
std::string TaskbarHost::GetProcessIconBase64(HWND hWnd, const std::wstring& exePath) {
    if (exePath.empty()) return "";

    std::wstring resolvedPath = ResolveTaskbarAppPath(exePath);
    std::wstring cacheKey = resolvedPath.empty() ? exePath : resolvedPath;

    {
        std::lock_guard<std::mutex> lock(m_iconCacheMutex);
        auto it = m_iconCache.find(cacheKey);
        if (it != m_iconCache.end()) {
            return it->second;
        }
    }

    std::string iconBase64 = "";

    // 1. Сначала пробуем извлечь чёткую HD-иконку (128x128) напрямую из файла
    if (!resolvedPath.empty() && PathFileExistsW(resolvedPath.c_str())) {
        std::wstring hdB64 = ShortcutScanner::Instance().ExtractHighResIconBase64(resolvedPath);
        if (!hdB64.empty()) {
            iconBase64 = ConfigManager::WStringToUtf8(hdB64);
        }
    }

    // 2. Если из файла не получилось — запрашиваем иконку у самого окна (WM_GETICON / GCLP_HICON)
    if (iconBase64.empty() && hWnd) {
        HICON hIcon = NULL;
        SendMessageTimeoutW(hWnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 100, (PDWORD_PTR)&hIcon);
        if (!hIcon) {
            SendMessageTimeoutW(hWnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 100, (PDWORD_PTR)&hIcon);
        }
        if (!hIcon) {
            hIcon = (HICON)GetClassLongPtrW(hWnd, GCLP_HICON);
        }
        if (!hIcon) {
            hIcon = (HICON)GetClassLongPtrW(hWnd, GCLP_HICONSM);
        }
        if (hIcon) {
            std::wstring b64W = ShortcutScanner::IconToBase64Png(hIcon);
            iconBase64 = ConfigManager::WStringToUtf8(b64W);
        }
    }

    // 3. Последний фолбэк через ExtractIconW
    if (iconBase64.empty() && !resolvedPath.empty()) {
        HICON hIcon = ExtractIconW(m_hInstance, resolvedPath.c_str(), 0);
        if (hIcon && (INT_PTR)hIcon > 1) {
            std::wstring b64W = ShortcutScanner::IconToBase64Png(hIcon);
            iconBase64 = ConfigManager::WStringToUtf8(b64W);
            DestroyIcon(hIcon);
        }
    }

    if (!iconBase64.empty()) {
        std::lock_guard<std::mutex> lock(m_iconCacheMutex);
        m_iconCache[cacheKey] = iconBase64;
    }

    return iconBase64;
}

// Сканирование запущенных окон верхнего уровня (неблокирующий вызов)
void TaskbarHost::UpdateRunningWindows() {
    // 0. Гарантируем, что стандартная панель задач Windows остаётся скрытой, если включен режим замены
    if (m_isWindowsTaskbarHidden && !m_trayOverflowActive) {
        HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
        if (hTray && IsWindowVisible(hTray)) {
            ShowWindow(hTray, SW_HIDE);
            SetWindowPos(hTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
        }
        HWND hSecTray = NULL;
        while ((hSecTray = FindWindowExW(NULL, hSecTray, L"Shell_SecondaryTrayWnd", NULL)) != NULL) {
            if (IsWindowVisible(hSecTray)) {
                ShowWindow(hSecTray, SW_HIDE);
                SetWindowPos(hSecTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
            }
        }
    }

    // КРИТИЧЕСКИ ВАЖНО: Запускаем сканирование окон в ФОНОВОМ потоке!
    // Это гарантирует, что главный UI-поток C++ никогда не блокируется операциями OpenProcess,
    // SendMessageTimeoutW или извлечением иконок, и клики мыши не зависают ни на миллисекунду!
    if (m_isScanningWindows.exchange(true)) {
        return;
    }

    std::thread([this]() {
        PerformWindowScanAsync();
        m_isScanningWindows = false;
    }).detach();
}

void TaskbarHost::PerformWindowScanAsync() {
    HWND hForeground = GetForegroundWindow();

    // Проверяем, активен ли рабочий стол
    bool isDesktop = false;
    if (hForeground) {
        wchar_t className[64] = { 0 };
        if (GetClassNameW(hForeground, className, 64) > 0) {
            if (_wcsicmp(className, L"Progman") == 0 ||
                _wcsicmp(className, L"WorkerW") == 0 ||
                _wcsicmp(className, L"WDC_DesktopHostClass") == 0) {
                isDesktop = true;
            }
        }
        if (hForeground == m_hTaskbarWnd) {
            isDesktop = m_isDesktopActive;
        }
    } else {
        isDesktop = true;
    }
    m_isDesktopActive = isDesktop;

    struct EnumContext {
        std::vector<RunningAppItem> apps;
        HWND hWdcDesktop;
        HWND hWdcTaskbar;
        TaskbarHost* pThis;
    };

    EnumContext ctx;
    ctx.hWdcDesktop = FindWindowW(L"WDC_DesktopHostClass", NULL);
    ctx.hWdcTaskbar = m_hTaskbarWnd;
    ctx.pThis = this;

    EnumWindows([](HWND hWnd, LPARAM lParam) -> BOOL {
        EnumContext* pCtx = reinterpret_cast<EnumContext*>(lParam);

        // 1. Окно должно быть видимым
        if (!IsWindowVisible(hWnd)) return TRUE;

        // 2. Не должно быть дочерним окном
        if (GetParent(hWnd) != NULL) return TRUE;

        // 3. Не должно быть Tool Window
        LONG_PTR exStyle = GetWindowLongPtrW(hWnd, GWL_EXSTYLE);
        if (exStyle & WS_EX_TOOLWINDOW) return TRUE;

        // 4. Окна без WS_EX_APPWINDOW проверяются на владельца
        if (!(exStyle & WS_EX_APPWINDOW)) {
            HWND hOwner = GetWindow(hWnd, GW_OWNER);
            if (hOwner != NULL) return TRUE;
        }

        // 5. Заголовок не должен быть пустым
        int len = GetWindowTextLengthW(hWnd);
        if (len <= 0) return TRUE;

        // 6. Исключаем скрытые UWP окна (DWMWA_CLOAKED)
        int cloakedVal = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(hWnd, DWMWA_CLOAKED, &cloakedVal, sizeof(cloakedVal)))) {
            if (cloakedVal != 0) return TRUE;
        }

        // 7. Исключаем системные окна и окна WDC
        wchar_t className[64] = { 0 };
        if (GetClassNameW(hWnd, className, 64) > 0) {
            if (_wcsicmp(className, L"Progman") == 0 ||
                _wcsicmp(className, L"WorkerW") == 0 ||
                _wcsicmp(className, L"Shell_TrayWnd") == 0 ||
                _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0 ||
                _wcsicmp(className, L"Windows.UI.Core.CoreWindow") == 0 ||
                _wcsicmp(className, L"WDC_DesktopHostClass") == 0 ||
                _wcsicmp(className, L"WDC_TaskbarHostClass") == 0) {
                return TRUE;
            }
        }

        if (hWnd == pCtx->hWdcDesktop || hWnd == pCtx->hWdcTaskbar) {
            return TRUE;
        }

        // Заголовок окна
        std::wstring title(len + 1, L'\0');
        GetWindowTextW(hWnd, &title[0], len + 1);
        title.resize(len);

        // Определение исполняемого файла процесса
        DWORD pid = 0;
        GetWindowThreadProcessId(hWnd, &pid);
        std::wstring exePath = L"";

        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (hProc) {
            wchar_t procPath[MAX_PATH] = { 0 };
            DWORD pathLen = MAX_PATH;
            if (QueryFullProcessImageNameW(hProc, 0, procPath, &pathLen)) {
                exePath = procPath;
            }
            CloseHandle(hProc);
        }

        RunningAppItem item;
        item.hWnd = hWnd;
        std::stringstream ss;
        ss << "0x" << std::hex << (uintptr_t)hWnd;
        item.hwndStr = ss.str();
        item.title = ConfigManager::WStringToUtf8(title);
        item.exePath = ConfigManager::WStringToUtf8(exePath);
        item.iconBase64 = pCtx->pThis->GetProcessIconBase64(hWnd, exePath);
        item.isActive = (hWnd == GetForegroundWindow());
        item.isMinimized = (IsIconic(hWnd) != 0);

        pCtx->apps.push_back(std::move(item));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    // Стабильный порядок иконок (как в Windows): EnumWindows возвращает окна в Z-порядке
    // (активное окно всегда первое), из-за чего иконки «скакали» при переключении.
    // Сохраняем порядок первого появления каждого окна и сортируем по нему.
    {
        std::unordered_set<HWND> currentSet;
        for (const auto& a : ctx.apps) {
            currentSet.insert(a.hWnd);
        }

        // Удаляем закрытые окна из истории порядка
        m_windowOrder.erase(
            std::remove_if(m_windowOrder.begin(), m_windowOrder.end(),
                [&](HWND h) { return currentSet.find(h) == currentSet.end(); }),
            m_windowOrder.end()
        );

        // Новые окна добавляем строго в конец
        for (const auto& a : ctx.apps) {
            if (std::find(m_windowOrder.begin(), m_windowOrder.end(), a.hWnd) == m_windowOrder.end()) {
                m_windowOrder.push_back(a.hWnd);
            }
        }

        // Сортируем ctx.apps согласно стабильному порядку m_windowOrder
        std::unordered_map<HWND, size_t> orderIndex;
        for (size_t i = 0; i < m_windowOrder.size(); ++i) {
            orderIndex[m_windowOrder[i]] = i;
        }
        std::sort(ctx.apps.begin(), ctx.apps.end(),
            [&](const RunningAppItem& a, const RunningAppItem& b) {
                return orderIndex[a.hWnd] < orderIndex[b.hWnd];
            });
    }

    // Проверяем, изменился ли список окон или активное окно
    bool changed = (ctx.apps.size() != m_lastRunningApps.size()) || (hForeground != m_lastForegroundWnd);
    if (!changed) {
        for (size_t i = 0; i < ctx.apps.size(); ++i) {
            if (ctx.apps[i].hWnd != m_lastRunningApps[i].hWnd ||
                ctx.apps[i].isActive != m_lastRunningApps[i].isActive ||
                ctx.apps[i].isMinimized != m_lastRunningApps[i].isMinimized) {
                changed = true;
                break;
            }
        }
    }

    if (changed) {
        m_lastRunningApps = ctx.apps;
        m_lastForegroundWnd = hForeground;

        json j;
        j["type"] = "runningAppsChanged";
        j["isDesktopActive"] = m_isDesktopActive;
        j["apps"] = json::array();
        for (const auto& app : ctx.apps) {
            j["apps"].push_back({
                {"hwnd", app.hwndStr},
                {"title", app.title},
                {"exePath", app.exePath},
                {"icon", app.iconBase64},
                {"isActive", app.isActive},
                {"isMinimized", app.isMinimized}
            });
        }
        SendJsonToWeb(j.dump());
    }
}

// Активация окна приложения (или сворачивание, если уже активно)
void TaskbarHost::ActivateWindow(const std::string& hwndStr) {
    if (hwndStr.empty()) return;
    uintptr_t ptrVal = 0;
    std::stringstream ss;
    if (hwndStr.substr(0, 2) == "0x" || hwndStr.substr(0, 2) == "0X") {
        ss << std::hex << hwndStr.substr(2);
    } else {
        ss << std::hex << hwndStr;
    }
    ss >> ptrVal;
    HWND hWnd = (HWND)ptrVal;
    if (!hWnd || !IsWindow(hWnd)) return;

    HWND hFore = GetForegroundWindow();
    if (hWnd == hFore && !IsIconic(hWnd)) {
        // Стандартное поведение панели задач: клик по активному окну сворачивает его
        ShowWindowAsync(hWnd, SW_MINIMIZE);
        return;
    }

    // Разрешаем переключение фокуса с фонового WS_EX_NOACTIVATE окна панели задач
    AllowSetForegroundWindow(ASFW_ANY);

    if (IsIconic(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
    } else if (!IsWindowVisible(hWnd)) {
        ShowWindow(hWnd, SW_SHOW);
    }

    DWORD foreThread = hFore ? GetWindowThreadProcessId(hFore, NULL) : 0;
    DWORD targetThread = GetWindowThreadProcessId(hWnd, NULL);
    DWORD appThread = GetCurrentThreadId();

    bool attachedFore = (foreThread != 0 && foreThread != appThread) ? (AttachThreadInput(appThread, foreThread, TRUE) != FALSE) : false;
    bool attachedTarget = (targetThread != 0 && targetThread != appThread && targetThread != foreThread) ? (AttachThreadInput(appThread, targetThread, TRUE) != FALSE) : false;

    BringWindowToTop(hWnd);
    SetForegroundWindow(hWnd);
    SwitchToThisWindow(hWnd, TRUE);

    if (attachedTarget) AttachThreadInput(appThread, targetThread, FALSE);
    if (attachedFore) AttachThreadInput(appThread, foreThread, FALSE);

    // Если Windows всё же заблокировала смену фокуса (Foreground Lock / разный уровень прав) —
    // разблокируем через короткий виртуальный Alt (стандартный приём Win32 для таскбаров)
    if (GetForegroundWindow() != hWnd) {
        INPUT inputs[2] = {};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wVk = VK_MENU;
        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wVk = VK_MENU;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, inputs, sizeof(INPUT));

        BringWindowToTop(hWnd);
        SetForegroundWindow(hWnd);
        SwitchToThisWindow(hWnd, TRUE);
    }
}

void TaskbarHost::CloseAppWindow(const std::string& hwndStr) {
    if (hwndStr.empty()) return;
    uintptr_t ptrVal = 0;
    std::stringstream ss;
    if (hwndStr.substr(0, 2) == "0x" || hwndStr.substr(0, 2) == "0X") {
        ss << std::hex << hwndStr.substr(2);
    } else {
        ss << std::hex << hwndStr;
    }
    ss >> ptrVal;
    HWND hWnd = (HWND)ptrVal;
    if (hWnd && IsWindow(hWnd)) {
        PostMessageW(hWnd, WM_CLOSE, 0, 0);
    }
}

void TaskbarHost::MinimizeAppWindow(const std::string& hwndStr) {
    if (hwndStr.empty()) return;
    uintptr_t ptrVal = 0;
    std::stringstream ss;
    if (hwndStr.substr(0, 2) == "0x" || hwndStr.substr(0, 2) == "0X") {
        ss << std::hex << hwndStr.substr(2);
    } else {
        ss << std::hex << hwndStr;
    }
    ss >> ptrVal;
    HWND hWnd = (HWND)ptrVal;
    if (hWnd && IsWindow(hWnd)) {
        ShowWindow(hWnd, SW_MINIMIZE);
    }
}

bool TaskbarHost::IsForegroundCoveringTaskbar() const {
    HWND hFg = GetForegroundWindow();
    if (!hFg || hFg == m_hTaskbarWnd || !IsWindowVisible(hFg) || IsIconic(hFg)) {
        return false;
    }

    // Исключаем рабочий стол и системные окна оболочки
    wchar_t className[64] = { 0 };
    if (GetClassNameW(hFg, className, 64) > 0) {
        if (_wcsicmp(className, L"Progman") == 0 ||
            _wcsicmp(className, L"WorkerW") == 0 ||
            _wcsicmp(className, L"WDC_DesktopHostClass") == 0 ||
            _wcsicmp(className, L"Shell_TrayWnd") == 0 ||
            _wcsicmp(className, L"Shell_SecondaryTrayWnd") == 0 ||
            _wcsicmp(className, L"Windows.UI.Core.CoreWindow") == 0) {
            return false;
        }
    }

    // Проверяем, находится ли окно на основном мониторе (где живёт панель задач)
    HMONITOR hMon = MonitorFromWindow(hFg, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = { sizeof(MONITORINFO) };
    if (!GetMonitorInfoW(hMon, &mi) || !(mi.dwFlags & MONITORINFOF_PRIMARY)) {
        return false;
    }

    RECT rcWin = { 0 };
    if (FAILED(DwmGetWindowAttribute(hFg, DWMWA_EXTENDED_FRAME_BOUNDS, &rcWin, sizeof(rcWin)))) {
        if (!GetWindowRect(hFg, &rcWin)) {
            return false;
        }
    }

    int monW = mi.rcMonitor.right - mi.rcMonitor.left;
    int monH = mi.rcMonitor.bottom - mi.rcMonitor.top;
    int winW = rcWin.right - rcWin.left;
    int winH = rcWin.bottom - rcWin.top;

    // 1. Полноэкранное окно (игры, видео, F11, borderless fullscreen)
    if (rcWin.left <= mi.rcMonitor.left &&
        rcWin.top <= mi.rcMonitor.top &&
        rcWin.right >= mi.rcMonitor.right &&
        rcWin.bottom >= mi.rcMonitor.bottom) {
        return true;
    }

    // 2. Развёрнутое (maximized) или крупное окно, перекрывающее зону панели задач (визуальная высота 74px)
    int taskbarTop = mi.rcMonitor.bottom - 74;
    if (IsZoomed(hFg) && rcWin.bottom > taskbarTop + 12) {
        return true;
    }
    if (winW >= monW - 40 && winH >= monH - 60 && rcWin.bottom > taskbarTop + 12) {
        return true;
    }

    return false;
}

void TaskbarHost::CheckFullscreenCoverage() {
    if (!m_isUiReady) return;
    bool covered = IsForegroundCoveringTaskbar();
    if (covered != m_isFullscreenCovered) {
        m_isFullscreenCovered = covered;
        json j;
        j["type"] = "fullscreenStateChanged";
        j["isCovered"] = m_isFullscreenCovered;
        SendJsonToWeb(j.dump());
    }
}

void TaskbarHost::OnForegroundWindowChanged() {
    if (!m_isVisible) return;
    if (m_isWindowsTaskbarHidden && !m_trayOverflowActive) {
        HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
        if (hTray && IsWindowVisible(hTray)) {
            ShowWindow(hTray, SW_HIDE);
            SetWindowPos(hTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
        }
        HWND hSecTray = NULL;
        while ((hSecTray = FindWindowExW(NULL, hSecTray, L"Shell_SecondaryTrayWnd", NULL)) != NULL) {
            if (IsWindowVisible(hSecTray)) {
                ShowWindow(hSecTray, SW_HIDE);
                SetWindowPos(hSecTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
            }
        }
    }

    HWND hForeground = GetForegroundWindow();
    if (!hForeground || hForeground == m_hTaskbarWnd) return;

    bool isDesktop = false;
    wchar_t className[64] = { 0 };
    if (GetClassNameW(hForeground, className, 64) > 0) {
        if (_wcsicmp(className, L"Progman") == 0 ||
            _wcsicmp(className, L"WorkerW") == 0 ||
            _wcsicmp(className, L"WDC_DesktopHostClass") == 0) {
            isDesktop = true;
        }
    }

    if (isDesktop != m_isDesktopActive) {
        m_isDesktopActive = isDesktop;
        json j;
        j["type"] = "desktopFocusChanged";
        j["isDesktopActive"] = m_isDesktopActive;
        SendJsonToWeb(j.dump());
    }

    CheckFullscreenCoverage();
    UpdateRunningWindows();
}

void TaskbarHost::ToggleStartMenu() {
    // Эмуляция нажатия клавиши Windows (Win)
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
}

void TaskbarHost::ToggleSearch() {
    // Эмуляция Win+S (Поиск Windows)
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event('S', 0, 0, 0);
    keybd_event('S', 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
}

void TaskbarHost::ToggleShowDesktop() {
    // Эмуляция Win+D (Свернуть все окна / Показать рабочий стол)
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event('D', 0, 0, 0);
    keybd_event('D', 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
}

// Разрешение путей с KnownFolder GUID из NotifyIconSettings (например {6D809377-...}\App\app.exe)
static std::wstring ResolveNotifyIconPath(const std::wstring& rawPath) {
    if (rawPath.empty()) return L"";
    if (rawPath[0] == L'{') {
        size_t closeBrace = rawPath.find(L'}');
        if (closeBrace != std::wstring::npos) {
            std::wstring guidStr = rawPath.substr(0, closeBrace + 1);
            std::wstring rest = rawPath.substr(closeBrace + 1);
            GUID folderGuid = {};
            if (SUCCEEDED(CLSIDFromString(guidStr.c_str(), &folderGuid))) {
                PWSTR knownPath = nullptr;
                if (SUCCEEDED(SHGetKnownFolderPath(folderGuid, 0, NULL, &knownPath)) && knownPath) {
                    std::wstring full = std::wstring(knownPath) + rest;
                    CoTaskMemFree(knownPath);
                    return full;
                }
            }
        }
    }
    WCHAR expanded[MAX_PATH] = { 0 };
    DWORD len = ExpandEnvironmentStringsW(rawPath.c_str(), expanded, MAX_PATH);
    return (len > 0 && len < MAX_PATH) ? std::wstring(expanded) : rawPath;
}

static std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}

// Чтение живых иконок трея напрямую из классического ToolbarWindow32
// (необходимо для старых версий Windows 11 21H2 / ранней 22H2 и Windows 10, где нет HKCU\Control Panel\NotifyIconSettings)
static void CollectTrayAppsFromToolbar(
    HWND hToolbar,
    std::unordered_set<std::wstring>& seenPaths,
    json& items,
    const std::function<std::string(HWND, const std::wstring&)>& getIconFn)
{
    if (!hToolbar || !IsWindow(hToolbar)) return;

    DWORD explorerPid = 0;
    GetWindowThreadProcessId(hToolbar, &explorerPid);
    if (explorerPid == 0) return;

    HANDLE hExplorer = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, explorerPid);
    if (!hExplorer) return;

    LRESULT count = SendMessageW(hToolbar, TB_BUTTONCOUNT, 0, 0);
    if (count > 0 && count < 200) {
        const SIZE_T kBufSize = 4096;
        LPVOID remoteBuf = VirtualAllocEx(hExplorer, NULL, kBufSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (remoteBuf) {
            for (int i = 0; i < (int)count; ++i) {
                if (!SendMessageW(hToolbar, TB_GETBUTTON, (WPARAM)i, (LPARAM)remoteBuf)) continue;

                TBBUTTON tbBtn = {};
                SIZE_T bytesRead = 0;
                if (!ReadProcessMemory(hExplorer, remoteBuf, &tbBtn, sizeof(tbBtn), &bytesRead) || bytesRead < sizeof(tbBtn)) {
                    continue;
                }
                if (tbBtn.fsStyle & BTNS_SEP) continue;
                if (!tbBtn.dwData) continue;

                // Первые 8 байт структуры TRAYDATA в 64-битном explorer.exe — это HWND окна владельца иконки трея
                HWND hIconWnd = NULL;
                if (!ReadProcessMemory(hExplorer, reinterpret_cast<LPCVOID>(tbBtn.dwData), &hIconWnd, sizeof(hIconWnd), &bytesRead) || !hIconWnd) {
                    continue;
                }

                DWORD appPid = 0;
                GetWindowThreadProcessId(hIconWnd, &appPid);
                if (appPid <= 4) continue;

                std::wstring finalPath;
                HANDLE hAppProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, appPid);
                if (hAppProc) {
                    WCHAR pathBuf[MAX_PATH] = { 0 };
                    DWORD pathLen = MAX_PATH;
                    if (QueryFullProcessImageNameW(hAppProc, 0, pathBuf, &pathLen) && pathLen > 0) {
                        finalPath = pathBuf;
                    }
                    CloseHandle(hAppProc);
                }
                if (finalPath.empty()) continue;

                std::wstring lowerPath = ToLowerW(finalPath);
                if (lowerPath.find(L"\\wdc.exe") != std::wstring::npos ||
                    lowerPath.find(L"\\explorer.exe") != std::wstring::npos) {
                    continue;
                }

                if (!seenPaths.insert(lowerPath).second) continue;

                // Читаем текст-подсказку кнопки трея
                std::wstring tipText;
                LRESULT textLen = SendMessageW(hToolbar, TB_GETBUTTONTEXTW, (WPARAM)tbBtn.idCommand, (LPARAM)remoteBuf);
                if (textLen > 0 && textLen < 512) {
                    std::vector<wchar_t> localText((size_t)textLen + 1, L'\0');
                    if (ReadProcessMemory(hExplorer, remoteBuf, localText.data(), (size_t)textLen * sizeof(wchar_t), &bytesRead)) {
                        tipText.assign(localText.data());
                    }
                }
                if (tipText.empty()) {
                    const wchar_t* fname = PathFindFileNameW(finalPath.c_str());
                    tipText = fname ? std::wstring(fname) : L"App";
                    size_t dot = tipText.rfind(L'.');
                    if (dot != std::wstring::npos) tipText = tipText.substr(0, dot);
                } else {
                    size_t nl = tipText.find_first_of(L"\r\n");
                    if (nl != std::wstring::npos) tipText = tipText.substr(0, nl);
                }

                std::string iconB64 = getIconFn(hIconWnd, finalPath);
                items.push_back({
                    {"pid", (uint32_t)appPid},
                    {"name", ConfigManager::WStringToUtf8(tipText)},
                    {"exePath", ConfigManager::WStringToUtf8(finalPath)},
                    {"icon", iconB64}
                });
            }
            VirtualFreeEx(hExplorer, remoteBuf, 0, MEM_RELEASE);
        }
    }

    CloseHandle(hExplorer);
}

void TaskbarHost::SendHiddenTrayApps() {
    std::thread([this]() {
        // 1. Снимок всех запущенных процессов (путь -> PID и имя -> {PID, путь})
        std::unordered_map<std::wstring, DWORD> runningByPath;
        std::unordered_map<std::wstring, std::pair<DWORD, std::wstring>> runningByName;

        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe = { sizeof(PROCESSENTRY32W) };
            if (Process32FirstW(hSnap, &pe)) {
                do {
                    if (pe.th32ProcessID <= 4) continue;
                    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                    if (hProc) {
                        WCHAR pathBuf[MAX_PATH] = { 0 };
                        DWORD pathLen = MAX_PATH;
                        if (QueryFullProcessImageNameW(hProc, 0, pathBuf, &pathLen) && pathLen > 0) {
                            std::wstring fullPath(pathBuf);
                            std::wstring lowerPath = ToLowerW(fullPath);
                            runningByPath[lowerPath] = pe.th32ProcessID;
                            std::wstring exeName = ToLowerW(pe.szExeFile);
                            if (runningByName.find(exeName) == runningByName.end()) {
                                runningByName[exeName] = { pe.th32ProcessID, fullPath };
                            }
                        }
                        CloseHandle(hProc);
                    }
                } while (Process32NextW(hSnap, &pe));
            }
            CloseHandle(hSnap);
        }

        // 2. Источник A: HKCU\Control Panel\NotifyIconSettings (Windows 11 22H2 Moment 2 / 23H2 / 24H2 / 25H2)
        json items = json::array();
        std::unordered_set<std::wstring> seenPaths;

        HKEY hRoot = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &hRoot) == ERROR_SUCCESS) {
            DWORD index = 0;
            WCHAR subKeyName[256] = { 0 };
            DWORD subKeyLen = 256;
            while (RegEnumKeyExW(hRoot, index++, subKeyName, &subKeyLen, NULL, NULL, NULL, NULL) == ERROR_SUCCESS) {
                HKEY hSub = NULL;
                if (RegOpenKeyExW(hRoot, subKeyName, 0, KEY_READ, &hSub) == ERROR_SUCCESS) {
                    WCHAR exeBuf[1024] = { 0 };
                    DWORD exeSize = sizeof(exeBuf);
                    WCHAR tipBuf[512] = { 0 };
                    DWORD tipSize = sizeof(tipBuf);

                    bool hasExe = (RegQueryValueExW(hSub, L"ExecutablePath", NULL, NULL, (LPBYTE)exeBuf, &exeSize) == ERROR_SUCCESS);
                    bool hasTip = (RegQueryValueExW(hSub, L"InitialTooltip", NULL, NULL, (LPBYTE)tipBuf, &tipSize) == ERROR_SUCCESS);
                    RegCloseKey(hSub);

                    if (hasExe && exeBuf[0] != L'\0') {
                        std::wstring resolved = ResolveNotifyIconPath(exeBuf);
                        std::wstring lowerResolved = ToLowerW(resolved);

                        // Исключаем сам WDC и explorer.exe
                        if (lowerResolved.find(L"\\wdc.exe") != std::wstring::npos ||
                            lowerResolved.find(L"\\explorer.exe") != std::wstring::npos) {
                            subKeyLen = 256;
                            continue;
                        }

                        DWORD foundPid = 0;
                        std::wstring finalPath = resolved;
                        auto itPath = runningByPath.find(lowerResolved);
                        if (itPath != runningByPath.end()) {
                            foundPid = itPath->second;
                        } else {
                            const wchar_t* fname = PathFindFileNameW(resolved.c_str());
                            if (fname && fname[0] != L'\0') {
                                auto itName = runningByName.find(ToLowerW(fname));
                                if (itName != runningByName.end()) {
                                    foundPid = itName->second.first;
                                    finalPath = itName->second.second;
                                }
                            }
                        }

                        if (foundPid != 0) {
                            std::wstring dedupKey = ToLowerW(finalPath);
                            if (seenPaths.insert(dedupKey).second) {
                                std::wstring name = (hasTip && tipBuf[0] != L'\0') ? std::wstring(tipBuf) : L"";
                                if (name.empty()) {
                                    const wchar_t* fname = PathFindFileNameW(finalPath.c_str());
                                    name = fname ? std::wstring(fname) : L"App";
                                    size_t dot = name.rfind(L'.');
                                    if (dot != std::wstring::npos) name = name.substr(0, dot);
                                } else {
                                    size_t nl = name.find_first_of(L"\r\n");
                                    if (nl != std::wstring::npos) name = name.substr(0, nl);
                                }

                                std::string iconB64 = GetProcessIconBase64(NULL, finalPath);
                                items.push_back({
                                    {"pid", (uint32_t)foundPid},
                                    {"name", ConfigManager::WStringToUtf8(name)},
                                    {"exePath", ConfigManager::WStringToUtf8(finalPath)},
                                    {"icon", iconB64}
                                });
                            }
                        }
                    }
                }
                subKeyLen = 256;
            }
            RegCloseKey(hRoot);
        }

        // 3. Источник B: классический ToolbarWindow32 (Windows 11 21H2 / ранняя 22H2 и Windows 10)
        auto iconGetter = [this](HWND hWnd, const std::wstring& path) {
            return this->GetProcessIconBase64(hWnd, path);
        };

        HWND hOverflowWnd = FindWindowW(L"NotifyIconOverflowWindow", NULL);
        if (hOverflowWnd) {
            HWND hOverflowToolbar = FindWindowExW(hOverflowWnd, NULL, L"ToolbarWindow32", NULL);
            CollectTrayAppsFromToolbar(hOverflowToolbar, seenPaths, items, iconGetter);
        }

        HWND hTrayWnd = FindWindowW(L"Shell_TrayWnd", NULL);
        if (hTrayWnd) {
            HWND hTrayNotify = FindWindowExW(hTrayWnd, NULL, L"TrayNotifyWnd", NULL);
            if (hTrayNotify) {
                HWND hSysPager = FindWindowExW(hTrayNotify, NULL, L"SysPager", NULL);
                HWND hTrayToolbar = FindWindowExW(hSysPager ? hSysPager : hTrayNotify, NULL, L"ToolbarWindow32", NULL);
                CollectTrayAppsFromToolbar(hTrayToolbar, seenPaths, items, iconGetter);
            }
        }

        json resp;
        resp["type"] = "hiddenTrayAppsData";
        resp["apps"] = items;
        SendJsonToWeb(resp.dump());
    }).detach();
}

void TaskbarHost::ActivateTrayApp(DWORD pid, const std::string& exePath) {
    struct FindCtx {
        DWORD targetPid;
        HWND bestHwnd;
    } ctx = { pid, NULL };

    if (pid != 0) {
        EnumWindows([](HWND hWnd, LPARAM lParam) -> BOOL {
            auto* c = reinterpret_cast<FindCtx*>(lParam);
            DWORD wPid = 0;
            GetWindowThreadProcessId(hWnd, &wPid);
            if (wPid != c->targetPid) return TRUE;
            if (GetParent(hWnd) != NULL) return TRUE;
            LONG_PTR ex = GetWindowLongPtrW(hWnd, GWL_EXSTYLE);
            if (ex & WS_EX_TOOLWINDOW) return TRUE;
            if (GetWindowTextLengthW(hWnd) <= 0) return TRUE;
            if (IsWindowVisible(hWnd) || IsIconic(hWnd)) {
                c->bestHwnd = hWnd;
                return FALSE;
            }
            if (!c->bestHwnd) {
                c->bestHwnd = hWnd;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
    }

    if (ctx.bestHwnd && IsWindow(ctx.bestHwnd)) {
        std::stringstream ss;
        ss << "0x" << std::hex << (uintptr_t)ctx.bestHwnd;
        if (!IsWindowVisible(ctx.bestHwnd)) {
            ShowWindow(ctx.bestHwnd, SW_SHOW);
        }
        ActivateWindow(ss.str());
    } else if (!exePath.empty()) {
        // Для одноэкземплярных приложений в трее (Steam, Telegram, Discord, Wallpaper Engine) повторный запуск открывает их окно
        ProgramLauncher::Instance().LaunchUtf8(exePath, "", false);
    }
}

void TaskbarHost::TerminateTrayApp(DWORD pid) {
    if (pid <= 4) return;
    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (hProc) {
        TerminateProcess(hProc, 0);
        CloseHandle(hProc);
    }
}

void TaskbarHost::ToggleTrayOverflow() {
    HWND hOverflow11 = FindWindowW(L"TopLevelWindowForOverflowXamlIsland", NULL);
    HWND hOverflow10 = FindWindowW(L"NotifyIconOverflowWindow", NULL);
    HWND hOverflow = (hOverflow11 && IsWindowVisible(hOverflow11)) ? hOverflow11
                   : ((hOverflow10 && IsWindowVisible(hOverflow10)) ? hOverflow10 : NULL);

    // 1. Если окно скрытых значков уже открыто — закрываем его и возвращаем скрытие Shell_TrayWnd
    if (hOverflow) {
        ShowWindow(hOverflow, SW_HIDE);
        m_trayOverflowActive = false;
        if (m_isWindowsTaskbarHidden) {
            HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
            if (hTray) {
                SetLayeredWindowAttributes(hTray, 0, 255, LWA_ALPHA);
                ShowWindow(hTray, SW_HIDE);
                SetWindowPos(hTray, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW);
            }
        }
        return;
    }

    // 2. Временно делаем Shell_TrayWnd видимым для Explorer, но полностью прозрачным (alpha=0),
    // чтобы Windows 11/10 приняла команду Win+B -> Space и открыла нативное окно скрытых значков
    m_trayOverflowActive = true;
    m_trayOverflowStartTick = GetTickCount64();

    HWND hTray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (hTray && m_isWindowsTaskbarHidden) {
        LONG_PTR ex = GetWindowLongPtrW(hTray, GWL_EXSTYLE);
        if (!(ex & WS_EX_LAYERED)) {
            SetWindowLongPtrW(hTray, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        }
        SetLayeredWindowAttributes(hTray, 0, 0, LWA_ALPHA);
        ShowWindow(hTray, SW_SHOWNOACTIVATE);
    }

    // 3. Отправляем Win+B -> Space в отдельном потоке (не блокируем UI WebView2)
    std::thread([]() {
        Sleep(30);

        INPUT winB[4] = {};
        winB[0].type = INPUT_KEYBOARD; winB[0].ki.wVk = VK_LWIN;
        winB[1].type = INPUT_KEYBOARD; winB[1].ki.wVk = 'B';
        winB[2].type = INPUT_KEYBOARD; winB[2].ki.wVk = 'B';     winB[2].ki.dwFlags = KEYEVENTF_KEYUP;
        winB[3].type = INPUT_KEYBOARD; winB[3].ki.wVk = VK_LWIN; winB[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, winB, sizeof(INPUT));

        Sleep(80);

        INPUT spaceKey[2] = {};
        spaceKey[0].type = INPUT_KEYBOARD; spaceKey[0].ki.wVk = VK_SPACE;
        spaceKey[1].type = INPUT_KEYBOARD; spaceKey[1].ki.wVk = VK_SPACE; spaceKey[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, spaceKey, sizeof(INPUT));
    }).detach();
}

void TaskbarHost::OpenTaskManager() {
    ShellExecuteW(NULL, L"open", L"taskmgr.exe", NULL, NULL, SW_SHOW);
}

void TaskbarHost::BrowseAndPinApp() {
    std::thread([this]() {
        HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        bool needUninit = SUCCEEDED(hrInit);

        ComPtr<IFileOpenDialog> pFileOpen;
        HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_PPV_ARGS(&pFileOpen));
        if (SUCCEEDED(hr) && pFileOpen) {
            DWORD dwOptions = 0;
            if (SUCCEEDED(pFileOpen->GetOptions(&dwOptions))) {
                pFileOpen->SetOptions(dwOptions | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NODEREFERENCELINKS | FOS_ALLOWMULTISELECT);
            }

            pFileOpen->SetTitle(L"Выберите приложение для закрепления на панели задач");

            COMDLG_FILTERSPEC fileTypes[] = {
                { L"Приложения и ярлыки (*.exe;*.lnk;*.bat;*.cmd;*.url)", L"*.exe;*.lnk;*.bat;*.cmd;*.url" },
                { L"Все файлы (*.*)", L"*.*" }
            };
            pFileOpen->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);
            pFileOpen->SetFileTypeIndex(1);

            if (SUCCEEDED(pFileOpen->Show(NULL))) {
                ComPtr<IShellItemArray> pItems;
                if (SUCCEEDED(pFileOpen->GetResults(&pItems)) && pItems) {
                    DWORD count = 0;
                    pItems->GetCount(&count);
                    json pickedApps = json::array();

                    for (DWORD i = 0; i < count; ++i) {
                        ComPtr<IShellItem> pItem;
                        if (SUCCEEDED(pItems->GetItemAt(i, &pItem)) && pItem) {
                            PWSTR pszFilePath = NULL;
                            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath)) && pszFilePath) {
                                std::wstring selectedPath(pszFilePath);
                                CoTaskMemFree(pszFilePath);

                                ProgramItem info = ShortcutScanner::Instance().ExtractItemInfo(selectedPath);
                                // Если это .lnk без особых аргументов — сохраняем путь к целевому .exe,
                                // чтобы иконка совпадала с запущенным окном и не дублировалась на панели
                                std::wstring launchPath = selectedPath;
                                if (!info.target.empty() && info.arguments.empty()) {
                                    launchPath = info.target;
                                }

                                std::string iconB64 = ConfigManager::WStringToUtf8(info.iconData);
                                if (iconB64.empty()) {
                                    iconB64 = GetProcessIconBase64(NULL, launchPath);
                                }
                                if (iconB64.empty() && launchPath != selectedPath) {
                                    iconB64 = GetProcessIconBase64(NULL, selectedPath);
                                }

                                std::string displayName = ConfigManager::WStringToUtf8(info.name);
                                if (displayName.empty()) {
                                    const wchar_t* fname = PathFindFileNameW(launchPath.c_str());
                                    std::wstring wName = fname ? std::wstring(fname) : L"Приложение";
                                    size_t dot = wName.rfind(L'.');
                                    if (dot != std::wstring::npos) wName = wName.substr(0, dot);
                                    displayName = ConfigManager::WStringToUtf8(wName);
                                }

                                pickedApps.push_back({
                                    {"id", "pin_" + std::to_string(GetTickCount64()) + "_" + std::to_string(i)},
                                    {"name", displayName},
                                    {"path", ConfigManager::WStringToUtf8(launchPath)},
                                    {"icon", iconB64}
                                });
                            }
                        }
                    }

                    if (!pickedApps.empty()) {
                        json resp;
                        resp["type"] = "customAppsPicked";
                        resp["apps"] = pickedApps;
                        SendJsonToWeb(resp.dump());
                        LOG_INFO(L"TaskbarHost: Добавлено пользовательских приложений на панель: " + std::to_wstring(pickedApps.size()));
                    }
                }
            }
        }

        if (needUninit) {
            CoUninitialize();
        }
    }).detach();
}

void TaskbarHost::UpdateWorkArea(bool dockActive) {
    std::thread([dockActive]() {
        RECT cur = { 0 };
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &cur, 0);
        int screenH = GetSystemMetrics(SM_CYSCREEN);
        int screenW = GetSystemMetrics(SM_CXSCREEN);
        int targetBottom = dockActive ? (screenH - 68) : (screenH - 48);

        if (cur.left == 0 && cur.top == 0 && cur.right == screenW && cur.bottom == targetBottom) {
            return;
        }

        RECT rc = { 0, 0, screenW, targetBottom };
        // Флаг 0 обновляет рабочую область мгновенно без синхронной блокировки всех окон,
        // а SendNotifyMessageW рассылает WM_SETTINGCHANGE асинхронно — без зависания экрана и мигания обоев!
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &rc, 0);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    }).detach();
}

void TaskbarHost::SetWindowsTaskbarVisible(bool visible) {
    m_isWindowsTaskbarHidden = !visible;
    m_trayOverflowActive = false;

    auto applyTray = [visible](HWND h) {
        if (!h || !IsWindow(h)) return;
        if (visible) {
            LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
            if (ex & WS_EX_LAYERED) {
                SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);
            }
            SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_ASYNCWINDOWPOS);
        } else {
            SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_HIDEWINDOW | SWP_ASYNCWINDOWPOS);
        }
    };

    applyTray(FindWindowW(L"Shell_TrayWnd", NULL));
    HWND hSecTray = NULL;
    while ((hSecTray = FindWindowExW(NULL, hSecTray, L"Shell_SecondaryTrayWnd", NULL)) != NULL) {
        applyTray(hSecTray);
    }

    UpdateWorkArea(!visible);
    LOG_INFO(visible ? L"Стандартная панель задач Windows отображена." : L"Стандартная панель задач Windows скрыта.");
}

void TaskbarHost::RestoreWindowsTaskbar() {
    if (m_isWindowsTaskbarHidden) {
        SetWindowsTaskbarVisible(true);
    }
}

void TaskbarHost::ToggleVisibility() {
    SetVisibleExplicit(!m_isVisible);
}

void TaskbarHost::SetVisibleExplicit(bool visible) {
    m_isVisible = visible;
    m_isTaskbarVisible = visible;

    // 1. Мгновенно (0 мс) скрываем или показываем наше окно, не дожидаясь диска и Explorer
    if (!visible) {
        m_isModalOpen = false;
        m_isMenuOpen = false;
        m_isExpanded = false;
        SetTransparent(true);
        if (m_hTaskbarWnd && IsWindow(m_hTaskbarWnd)) {
            ShowWindow(m_hTaskbarWnd, SW_HIDE);
        }
        if (m_webViewController) {
            m_webViewController->put_IsVisible(FALSE);
        }
    } else {
        SetTaskbarVisible(true, false);
        UpdateRunningWindows();
        UpdateSystemInfo();
    }

    json msg;
    msg["type"] = "taskbarEnabledChanged";
    msg["enabled"] = visible;
    SendJsonToWeb(msg.dump());

    // 2. Переключение стандартной панели Windows делаем сразу асинхронно (SWP_ASYNCWINDOWPOS)
    if (!visible && m_isWindowsTaskbarHidden) {
        SetWindowsTaskbarVisible(true);
    }

    // 3. Сохранение enabled в taskbar.json и повторное скрытие системной панели (при включении) — в фоновом потоке
    std::thread([this, visible]() {
        try {
            std::string tbJson = ConfigManager::Instance().LoadTaskbarJson();
            json cfg = json::parse(tbJson);
            cfg["enabled"] = visible;
            bool replaceWin = cfg.value("replaceWindowsTaskbar", true);
            ConfigManager::Instance().SaveTaskbarJson(cfg.dump(4));

            if (visible && m_isVisible && replaceWin && !m_isWindowsTaskbarHidden) {
                SetWindowsTaskbarVisible(false);
            }
        } catch (...) {}
    }).detach();
}

void TaskbarHost::ApplyExternalConfig(const std::string& configJsonStr) {
    try {
        auto cfg = json::parse(configJsonStr);
        cfg["enabled"] = m_isVisible;
        bool replaceWin = cfg.value("replaceWindowsTaskbar", true);
        if (m_isVisible && replaceWin != m_isWindowsTaskbarHidden) {
            SetWindowsTaskbarVisible(!replaceWin);
        }
        m_autohideEnabled = cfg.value("autohide", false);
        if (!m_autohideEnabled && !m_isFullscreenCovered && m_isVisible) {
            SetTaskbarVisible(true, false);
        }

        std::string dumped = cfg.dump(4);
        std::thread([dumped]() {
            ConfigManager::Instance().SaveTaskbarJson(dumped);
        }).detach();

        json resp;
        resp["type"] = "initTaskbar";
        resp["enabled"] = m_isVisible;
        resp["config"] = cfg;
        SendJsonToWeb(resp.dump());
    } catch (...) {}
}

void TaskbarHost::SetTaskbarVisible(bool visible, bool animating) {
    if (visible && !m_isVisible) {
        return;
    }
    m_isTaskbarVisible = visible;
    if (!m_hTaskbarWnd || !IsWindow(m_hTaskbarWnd)) return;

    if (!visible) {
        SetTransparent(true);
        if (!animating) {
            ShowWindow(m_hTaskbarWnd, SW_HIDE);
            if (m_webViewController) {
                m_webViewController->put_IsVisible(FALSE);
            }
        }
    } else {
        if (m_isUiReady) {
            int posY = m_screenHeight - m_currentBarHeight;
            SetWindowPos(
                m_hTaskbarWnd, HWND_TOPMOST,
                0, posY,
                m_screenWidth, m_currentBarHeight,
                SWP_NOACTIVATE | SWP_SHOWWINDOW
            );
            ShowWindow(m_hTaskbarWnd, SW_SHOWNOACTIVATE);
            if (m_webViewController) {
                RECT bounds = { 0, 0, m_screenWidth, m_currentBarHeight };
                m_webViewController->put_Bounds(bounds);
                m_webViewController->put_IsVisible(TRUE);
            }
        }
        POINT pt;
        if (GetCursorPos(&pt)) {
            UpdateTransparentState(pt);
        }
    }
}

void TaskbarHost::SetTaskbarExpanded(bool expanded) {
    int targetHeight = expanded ? m_expandedBarHeight : m_normalBarHeight;
    if (m_isExpanded == expanded && m_currentBarHeight == targetHeight) {
        return;
    }

    m_isExpanded = expanded;
    m_currentBarHeight = targetHeight;

    if (m_isUiReady && m_isTaskbarVisible && m_hTaskbarWnd && IsWindow(m_hTaskbarWnd)) {
        int posY = m_screenHeight - m_currentBarHeight;
        SetWindowPos(
            m_hTaskbarWnd, HWND_TOPMOST,
            0, posY,
            m_screenWidth, m_currentBarHeight,
            SWP_NOACTIVATE | SWP_NOREDRAW
        );
        if (m_webViewController) {
            RECT bounds = { 0, 0, m_screenWidth, m_currentBarHeight };
            m_webViewController->put_Bounds(bounds);
        }
        POINT pt;
        if (GetCursorPos(&pt)) {
            UpdateTransparentState(pt);
        }
    }
}

void TaskbarHost::UpdateSystemInfo() {
    SYSTEM_POWER_STATUS sps;
    int batteryPercent = 100;
    bool isCharging = false;
    bool hasBattery = false;

    if (GetSystemPowerStatus(&sps)) {
        if (sps.BatteryLifePercent != 255) {
            batteryPercent = (int)sps.BatteryLifePercent;
            hasBattery = !(sps.BatteryFlag & 128);
        }
        isCharging = (sps.ACLineStatus == 1);
    }

    int volume = SystemVolumeManager::Instance().GetVolume();
    bool isMuted = SystemVolumeManager::Instance().IsMuted();

    json j;
    j["type"] = "systemInfoChanged";
    j["battery"] = {
        {"percent", batteryPercent},
        {"isCharging", isCharging},
        {"hasBattery", hasBattery}
    };
    j["volume"] = {
        {"level", volume},
        {"isMuted", isMuted}
    };
    SendJsonToWeb(j.dump());
}

void TaskbarHost::SendBluetoothDevices() {
    std::thread([this]() {
        try {
            json resp = json::parse(BluetoothManager::Instance().GetDevicesJson(), nullptr, false);
            if (!resp.is_object()) resp = json::object();
            resp["type"] = "bluetoothDevicesData";
            SendJsonToWeb(resp.dump());
        } catch (...) {}
    }).detach();
}

void TaskbarHost::OnWebMessageReceived(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
    PWSTR rawJson = nullptr;
    HRESULT hr = args->get_WebMessageAsJson(&rawJson);
    if (FAILED(hr) || !rawJson) return;

    std::wstring wmsg(rawJson);
    CoTaskMemFree(rawJson);
    std::string msgStr = ConfigManager::WStringToUtf8(wmsg);

    try {
        auto j = json::parse(msgStr);
        std::string type = j.value("type", "");

        if (type == "init") {
            // Отправляем конфигурацию панели задач (закреплённые приложения и настройки)
            std::string tbJson = ConfigManager::Instance().LoadTaskbarJson();
            json tbObj = json::parse(tbJson);
            try {
                m_autohideEnabled = tbObj.value("autohide", false);

                // Автоматически извлекаем реальные HD-иконки для всех закреплённых программ без иконки (notepad.exe, cmd.exe, explorer.exe и др.)
                if (tbObj.contains("pinnedApps") && tbObj["pinnedApps"].is_array()) {
                    bool iconsUpdated = false;
                    for (auto& pin : tbObj["pinnedApps"]) {
                        if (!pin.is_object()) continue;
                        std::string existingIcon = pin.value("icon", "");
                        std::string pinPath = pin.value("path", "");
                        if (existingIcon.empty() && !pinPath.empty()) {
                            std::wstring wPath = ConfigManager::Utf8ToWString(pinPath);
                            std::string extracted = GetProcessIconBase64(NULL, wPath);
                            if (!extracted.empty()) {
                                pin["icon"] = extracted;
                                iconsUpdated = true;
                            }
                        }
                    }
                    if (iconsUpdated) {
                        std::string updatedStr = tbObj.dump(4);
                        std::thread([updatedStr]() {
                            ConfigManager::Instance().SaveTaskbarJson(updatedStr);
                        }).detach();
                    }
                }
            } catch (...) {}

            json resp;
            resp["type"] = "initTaskbar";
            resp["enabled"] = m_isVisible;
            resp["config"] = tbObj;
            SendJsonToWeb(resp.dump());

            // Отправляем текущие запущенные окна
            UpdateRunningWindows();
            // Отправляем системную информацию (батарея, громкость)
            UpdateSystemInfo();
            // Отправляем актуальный список Bluetooth-устройств для индикатора в трее
            SendBluetoothDevices();

        } else if (type == "uiReady") {
            // Сигнал от JS: страница taskbar.html полностью загрузила DOM, CSS и прозрачный фон!
            m_isUiReady = true;
            LOG_INFO(L"TaskbarHost: Получен сигнал uiReady от JS. Плавное отображение окна...");
            if (m_isVisible && m_isTaskbarVisible && !m_isAutohideHidden) {
                int posY = m_screenHeight - m_currentBarHeight;
                SetWindowPos(
                    m_hTaskbarWnd, HWND_TOPMOST,
                    0, posY,
                    m_screenWidth, m_currentBarHeight,
                    SWP_NOACTIVATE | SWP_SHOWWINDOW
                );
                ShowWindow(m_hTaskbarWnd, SW_SHOWNOACTIVATE);
                if (m_webViewController) {
                    RECT bounds = { 0, 0, m_screenWidth, m_currentBarHeight };
                    m_webViewController->put_Bounds(bounds);
                    m_webViewController->put_IsVisible(TRUE);
                }
            }
            POINT pt;
            if (GetCursorPos(&pt)) {
                UpdateTransparentState(pt);
            }

        } else if (type == "setTaskbarVisibility") {
            bool visible = j.value("visible", true);
            bool animating = j.value("animating", false);
            SetTaskbarVisible(visible, animating);

        } else if (type == "setTaskbarExpanded") {
            bool expanded = j.value("expanded", false);
            SetTaskbarExpanded(expanded);

        } else if (type == "setTaskbarHitRect") {
            // Интерактивная зона плавающего дока
            if (j.contains("rect")) {
                auto r = j["rect"];
                m_dockHitRect.left = r.value("x", 0);
                m_dockHitRect.top = r.value("y", 0);
                m_dockHitRect.right = m_dockHitRect.left + r.value("width", 0);
                m_dockHitRect.bottom = m_dockHitRect.top + r.value("height", 0);
                LOG_INFO(L"TaskbarHost: setTaskbarHitRect [" + std::to_wstring(m_dockHitRect.left) + L"," + std::to_wstring(m_dockHitRect.top) + L"," + std::to_wstring(m_dockHitRect.right) + L"," + std::to_wstring(m_dockHitRect.bottom) + L"]");
                POINT pt;
                if (GetCursorPos(&pt)) {
                    UpdateTransparentState(pt);
                }
            }

        } else if (type == "setTrayHitRect") {
            // Интерактивная зона острова системных функций (трей)
            if (j.contains("rect")) {
                auto r = j["rect"];
                m_trayHitRect.left = r.value("x", 0);
                m_trayHitRect.top = r.value("y", 0);
                m_trayHitRect.right = m_trayHitRect.left + r.value("width", 0);
                m_trayHitRect.bottom = m_trayHitRect.top + r.value("height", 0);
                LOG_INFO(L"TaskbarHost: setTrayHitRect [" + std::to_wstring(m_trayHitRect.left) + L"," + std::to_wstring(m_trayHitRect.top) + L"," + std::to_wstring(m_trayHitRect.right) + L"," + std::to_wstring(m_trayHitRect.bottom) + L"]");
                POINT pt;
                if (GetCursorPos(&pt)) {
                    UpdateTransparentState(pt);
                }
            }

        } else if (type == "setModalRect") {
            m_isModalOpen = j.value("isOpen", false);
            if (m_isModalOpen && j.contains("rect")) {
                auto r = j["rect"];
                m_modalHitRect.left = r.value("x", 0);
                m_modalHitRect.top = r.value("y", 0);
                m_modalHitRect.right = m_modalHitRect.left + r.value("width", 0);
                m_modalHitRect.bottom = m_modalHitRect.top + r.value("height", 0);
                SetTaskbarExpanded(true);
            } else {
                m_modalHitRect = { 0, 0, 0, 0 };
                if (!m_isMenuOpen) {
                    SetTaskbarExpanded(false);
                }
            }
            POINT pt;
            if (GetCursorPos(&pt)) {
                UpdateTransparentState(pt);
            }

        } else if (type == "setMenuRect") {
            m_isMenuOpen = j.value("isOpen", false);
            if (m_isMenuOpen && j.contains("rect")) {
                auto r = j["rect"];
                m_menuHitRect.left = r.value("x", 0);
                m_menuHitRect.top = r.value("y", 0);
                m_menuHitRect.right = m_menuHitRect.left + r.value("width", 0);
                m_menuHitRect.bottom = m_menuHitRect.top + r.value("height", 0);
                SetTaskbarExpanded(true);
            } else {
                m_menuHitRect = { 0, 0, 0, 0 };
                if (!m_isModalOpen) {
                    SetTaskbarExpanded(false);
                }
            }
            POINT pt;
            if (GetCursorPos(&pt)) {
                UpdateTransparentState(pt);
            }

        } else if (type == "setTaskbarState") {
            if (j.contains("isAutohideHidden")) {
                m_isAutohideHidden = j["isAutohideHidden"].get<bool>();
            }

        } else if (type == "toggleSearch") {
            ToggleSearch();

        } else if (type == "openTaskManager") {
            OpenTaskManager();

        } else if (type == "browseAndPinApp") {
            BrowseAndPinApp();

        } else if (type == "createFolder") {
            WebViewHost::Instance().TriggerCreateFolderDialog();

        } else if (type == "saveTaskbarConfig") {
            if (j.contains("config")) {
                bool replaceWin = j["config"].value("replaceWindowsTaskbar", true);
                if (replaceWin != m_isWindowsTaskbarHidden) {
                    SetWindowsTaskbarVisible(!replaceWin);
                }
                m_autohideEnabled = j["config"].value("autohide", false);
                if (!m_autohideEnabled && !m_isFullscreenCovered) {
                    SetTaskbarVisible(true, false);
                }
                std::string configStr = j["config"].dump(4);
                std::thread([configStr]() {
                    ConfigManager::Instance().SaveTaskbarJson(configStr);
                }).detach();
            }

        } else if (type == "activateWindow") {
            std::string hwndStr = j.value("hwnd", "");
            std::string fallbackPath = j.value("fallbackPath", "");
            uintptr_t ptrVal = 0;
            if (!hwndStr.empty()) {
                std::stringstream ss;
                if (hwndStr.size() > 2 && (hwndStr.substr(0, 2) == "0x" || hwndStr.substr(0, 2) == "0X")) {
                    ss << std::hex << hwndStr.substr(2);
                } else {
                    ss << std::hex << hwndStr;
                }
                ss >> ptrVal;
            }
            HWND hTarget = (HWND)ptrVal;
            if (hTarget && IsWindow(hTarget)) {
                ActivateWindow(hwndStr);
            } else if (!fallbackPath.empty()) {
                ProgramLauncher::Instance().LaunchUtf8(fallbackPath, "", false);
            }

        } else if (type == "closeWindow") {
            std::string hwndStr = j.value("hwnd", "");
            CloseAppWindow(hwndStr);

        } else if (type == "minimizeWindow") {
            std::string hwndStr = j.value("hwnd", "");
            MinimizeAppWindow(hwndStr);

        } else if (type == "launchApp") {
            std::string path = j.value("path", "");
            std::string argsStr = j.value("args", "");
            bool admin = j.value("admin", false);
            ProgramLauncher::Instance().LaunchUtf8(path, argsStr, admin);

        } else if (type == "toggleStartMenu") {
            ToggleStartMenu();

        } else if (type == "toggleShowDesktop") {
            ToggleShowDesktop();

        } else if (type == "toggleTrayOverflow") {
            ToggleTrayOverflow();

        } else if (type == "getHiddenTrayApps") {
            SendHiddenTrayApps();

        } else if (type == "activateTrayApp") {
            DWORD pid = j.value("pid", (DWORD)0);
            std::string exePath = j.value("exePath", "");
            ActivateTrayApp(pid, exePath);

        } else if (type == "terminateTrayApp") {
            DWORD pid = j.value("pid", (DWORD)0);
            TerminateTrayApp(pid);
            SendHiddenTrayApps();

        } else if (type == "savePinnedApps") {
            if (j.contains("config")) {
                std::string configStr = j["config"].dump(4);
                std::thread([configStr]() {
                    ConfigManager::Instance().SaveTaskbarJson(configStr);
                }).detach();
            }

        } else if (type == "toggleWindowsTaskbar") {
            bool hide = j.value("hide", !m_isWindowsTaskbarHidden);
            SetWindowsTaskbarVisible(!hide);

        } else if (type == "openInExplorer") {
            std::string path = j.value("path", "");
            ProgramLauncher::Instance().OpenInExplorer(ConfigManager::Utf8ToWString(path));

        } else if (type == "openSystemSettings") {
            ProgramLauncher::Instance().LaunchUtf8("ms-settings:", "", false);

        } else if (type == "openNetworkSettings") {
            ProgramLauncher::Instance().LaunchUtf8("ms-settings:network", "", false);

        } else if (type == "openNetworkAdapters") {
            ShellExecuteW(NULL, L"open", L"ncpa.cpl", NULL, NULL, SW_SHOW);

        } else if (type == "getBluetoothDevices") {
            SendBluetoothDevices();

        } else if (type == "connectBluetoothDevice") {
            std::string addr = j.value("address", "");
            if (!addr.empty()) {
                std::thread([this, addr]() {
                    bool ok = BluetoothManager::Instance().ConnectDevice(addr);
                    Sleep(650);
                    json resp = json::parse(BluetoothManager::Instance().GetDevicesJson(), nullptr, false);
                    if (!resp.is_object()) resp = json::object();
                    resp["type"] = "bluetoothDevicesData";
                    resp["actionAddress"] = addr;
                    resp["actionSuccess"] = ok;
                    SendJsonToWeb(resp.dump());
                }).detach();
            }

        } else if (type == "disconnectBluetoothDevice") {
            std::string addr = j.value("address", "");
            if (!addr.empty()) {
                std::thread([this, addr]() {
                    bool ok = BluetoothManager::Instance().DisconnectDevice(addr);
                    Sleep(450);
                    json resp = json::parse(BluetoothManager::Instance().GetDevicesJson(), nullptr, false);
                    if (!resp.is_object()) resp = json::object();
                    resp["type"] = "bluetoothDevicesData";
                    resp["actionAddress"] = addr;
                    resp["actionSuccess"] = ok;
                    SendJsonToWeb(resp.dump());
                }).detach();
            }

        } else if (type == "openBluetoothSettings") {
            ProgramLauncher::Instance().LaunchUtf8("ms-settings:bluetooth", "", false);
        }

    } catch (const std::exception& ex) {
        LOG_ERROR(L"TaskbarHost: Ошибка обработки WebMessage: " + ConfigManager::Utf8ToWString(ex.what()));
    }
}
