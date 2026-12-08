#include "WebViewHost.h"
#include "TaskbarHost.h"
#include "SystemVolumeManager.h"
#include "SystemMediaManager.h"
#include "ConfigManager.h"
#include "ShortcutScanner.h"
#include "ProgramLauncher.h"
#include "ShellContextMenu.h"
#include "ExplorerWinterOverlay.h"
#include "Logger.h"
#include "resource.h"
#include "json.hpp"
#include <windows.h>
#include <objidl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include "WebView2EnvironmentOptions.h"

#pragma comment(lib, "dwmapi.lib")

using json = nlohmann::json;

#define WM_WDC_CREATE_FOLDER (WM_USER + 42)

// Поиск системного окна рабочего стола (WorkerW или Progman, содержащего SHELLDLL_DefView).
// Привязка владельца (GWLP_HWNDPARENT) к этому окну гарантирует, что WDC НЕ скрывается при Win+D!
static HWND FindDesktopShellHost() {
    HWND hProgman = FindWindowW(L"Progman", NULL);
    if (hProgman && FindWindowExW(hProgman, NULL, L"SHELLDLL_DefView", NULL) != NULL) {
        return hProgman;
    }
    HWND hWorker = NULL;
    while ((hWorker = FindWindowExW(NULL, hWorker, L"WorkerW", NULL)) != NULL) {
        if (FindWindowExW(hWorker, NULL, L"SHELLDLL_DefView", NULL) != NULL) {
            return hWorker;
        }
    }
    return hProgman;
}

WebViewHost& WebViewHost::Instance() {
    static WebViewHost instance;
    return instance;
}

WebViewHost::WebViewHost() {
}

WebViewHost::~WebViewHost() {
    Shutdown();
}

std::wstring WebViewHost::GetWebRootPath() const {
    WCHAR exePath[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);

    // Сначала проверяем web/ рядом с exe (готовая сборка)
    std::wstring webDir = std::wstring(exePath) + L"\\web";
    if (PathFileExistsW((webDir + L"\\index.html").c_str())) {
        return webDir;
    }

    // Если запущено из build/bin, проверяем родительский каталог проекта
    std::wstring parentWebDir = std::wstring(exePath) + L"\\..\\web";
    if (PathFileExistsW((parentWebDir + L"\\index.html").c_str())) {
        return parentWebDir;
    }

    // Проверяем текущую рабочую директорию
    if (PathFileExistsW(L"web\\index.html")) {
        WCHAR fullPath[MAX_PATH] = { 0 };
        GetFullPathNameW(L"web", MAX_PATH, fullPath, NULL);
        return fullPath;
    }

    return webDir;
}

bool WebViewHost::CreateHostWindow(HINSTANCE hInstance) {
    m_hInstance = hInstance;

    WNDCLASSEXW wcex = { sizeof(WNDCLASSEXW) };
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WebViewHost::WndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wcex.hIconSm = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    wcex.hCursor = LoadCursor(NULL, IDC_ARROW);
    wcex.hbrBackground = NULL;
    wcex.lpszClassName = L"WDC_DesktopHostClass";

    RegisterClassExW(&wcex);

    // Определяем размеры рабочей области через SystemParametersInfo(SPI_GETWORKAREA, ...)
    // Это КРИТИЧЕСКИ ВАЖНО: окно WDC позиционируется строго в рабочей области и не перекрывает Taskbar Windows!
    RECT workArea = { 0 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);

    int posX = workArea.left;
    int posY = workArea.top;
    int screenW = workArea.right - workArea.left;
    int screenH = workArea.bottom - workArea.top;

    if (screenW <= 0 || screenH <= 0) {
        posX = 0;
        posY = 0;
        screenW = GetSystemMetrics(SM_CXSCREEN);
        screenH = GetSystemMetrics(SM_CYSCREEN) - 48; // безопасный резерв под панель задач
    }

    m_screenWidth = screenW;
    m_screenHeight = screenH;

    // Стили: WS_POPUP, без заголовка и рамок, WS_EX_TOOLWINDOW + WS_EX_LAYERED + WS_EX_NOACTIVATE + WS_EX_NOREDIRECTIONBITMAP.
    // КРИТИЧЕСКИ ВАЖНО: WS_EX_NOREDIRECTIONBITMAP отключает GDI redirection surface — без него DWM при перекомпозиции
    // или смене флагов может заливать полноэкранный оверлей чёрным цветом, перекрывая статичные обои рабочего стола!
    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP;
    DWORD style = WS_POPUP | WS_VISIBLE;

    m_hWnd = CreateWindowExW(
        exStyle,
        wcex.lpszClassName,
        L"Windows Desktop Customizer (WDC)",
        style,
        posX, posY, screenW, screenH,
        NULL, NULL, hInstance, this
    );

    if (!m_hWnd) {
        LOG_ERROR(L"Не удалось создать главное окно WDC! GetLastError=" + std::to_wstring(GetLastError()));
        return false;
    }

    // Прозрачность для WS_EX_LAYERED окна
    SetLayeredWindowAttributes(m_hWnd, 0, 255, LWA_ALPHA);

    // НЕ привязываем GWLP_HWNDPARENT к WorkerW/Progman (кросс-процессный owner ломает системный Win+D для всех программ!).
    // Вместо этого SyncZOrderWithDesktop() держит окно строго на один шаг выше WorkerW/Progman —
    // при Win+D другие программы сворачиваются как обычно, а WDC мгновенно остаётся поверх рабочего стола.
    SyncZOrderWithDesktop();

    // Добавляем иконку приложения в системный трей Windows (Notification Area)
    InitTrayIcon();

    // Регистрируем глобальный хоткей Ctrl+Alt+I для скрытия/показа Dynamic Island
    RegisterHotKey(m_hWnd, 2001, MOD_CONTROL | MOD_ALT, 'I');
    // Регистрируем глобальный хоткей Ctrl+Alt+C для скрытия/показа виджета часов
    RegisterHotKey(m_hWnd, 2002, MOD_CONTROL | MOD_ALT, 'C');

    // Таймер мониторинга состояния клавиши Caps Lock (каждые 150мс)
    m_lastCapsLockState = ((GetKeyState(VK_CAPITAL) & 0x0001) != 0);
    SetTimer(m_hWnd, TIMER_ID_CAPSLOCK, 150, NULL);

    // Таймер отслеживания позиции воспроизведения для прогресс-бара (каждую 1 секунду)
    SetTimer(m_hWnd, TIMER_ID_MEDIA_POSITION, 1000, NULL);

    // Изначально окно рабочего стола прозрачно для кликов
    SetTransparent(true);

    // Таймер отслеживания наведения мыши на виджеты рабочего стола (каждые 25 мс)
    SetTimer(m_hWnd, TIMER_ID_HOVER_CHECK, 25, NULL);

    LOG_INFO(L"Главное окно WDC создано (" + std::to_wstring(screenW) + L"x" + std::to_wstring(screenH) + L") [HWND_BOTTOM, WS_EX_NOACTIVATE]");

    LOG_INFO(L"Главное окно WDC создано (" + std::to_wstring(screenW) + L"x" + std::to_wstring(screenH) + L")");
    return true;
}

bool WebViewHost::Initialize(HINSTANCE hInstance, int nCmdShow) {
    if (!CreateHostWindow(hInstance)) {
        return false;
    }

    InitWebView2();
    return true;
}

void WebViewHost::InitWebView2() {
    LOG_INFO(L"Инициализация среды WebView2...");

    // Каталог данных пользователя WebView2 в %APPDATA%\WDC\WebView2Profile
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
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(result) || !env) {
                    LOG_ERROR(L"Ошибка создания среды WebView2, HRESULT: " + std::to_wstring(result));
                    return result;
                }

                m_webViewEnvironment = env;
                LOG_INFO(L"Среда WebView2 создана. Создание контроллера...");

                env->CreateCoreWebView2Controller(
                    m_hWnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [this](HRESULT res, ICoreWebView2Controller* controller) -> HRESULT {
                            LOG_INFO(L"Callback CreateCoreWebView2Controller вызван. res=" + std::to_wstring(res));
                            if (FAILED(res) || !controller) {
                                LOG_ERROR(L"Ошибка создания ICoreWebView2Controller, HRESULT: " + std::to_wstring(res));
                                return res;
                            }

                            m_webViewController = controller;
                            controller->get_CoreWebView2(&m_webView);

                            // Оптимизация ОЗУ WebView2 (режим пониженного потребления памяти без потери качества)
                            ComPtr<ICoreWebView2_19> webView19;
                            if (SUCCEEDED(m_webView.As(&webView19)) && webView19) {
                                webView19->put_MemoryUsageTargetLevel(COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW);
                            }

                            // Растягиваем WebView2 на всё окно
                            RECT bounds;
                            GetClientRect(m_hWnd, &bounds);
                            m_webViewController->put_Bounds(bounds);

                            // КРИТИЧЕСКИ ВАЖНО: Делаем фон WebView2 полностью прозрачным (RGBA: 0, 0, 0, 0)
                            ComPtr<ICoreWebView2Controller2> controller2;
                            if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(&controller2))) && controller2) {
                                COREWEBVIEW2_COLOR transparentColor = { 0, 0, 0, 0 };
                                controller2->put_DefaultBackgroundColor(transparentColor);
                                LOG_INFO(L"Фон WebView2 успешно переведён в прозрачный режим (RGBA 0,0,0,0).");
                            }

                            // Настройки WebView2: отключаем лишнее, включаем горячие клавиши ввода (Backspace, Delete, Ctrl+A)
                            ComPtr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(m_webView->get_Settings(&settings)) && settings) {
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_IsZoomControlEnabled(FALSE);
                                settings->put_IsStatusBarEnabled(FALSE);
                                settings->put_AreDefaultScriptDialogsEnabled(FALSE); // Отключаем стандартные системные alert/confirm браузера
                                settings->put_AreDevToolsEnabled(FALSE); // Отключено для экономии ОЗУ WebView2

                                ComPtr<ICoreWebView2Settings3> settings3;
                                if (SUCCEEDED(settings.As(&settings3)) && settings3) {
                                    settings3->put_AreBrowserAcceleratorKeysEnabled(TRUE);
                                }
                            }

                            // Регистрация обработчика сообщений от JS (WebMessageReceived)
                            m_webView->add_WebMessageReceived(
                                Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                    [this](ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                        this->OnWebMessageReceived(sender, args);
                                        return S_OK;
                                    }
                                ).Get(),
                                &m_webMessageToken
                            );

                            // Сопоставляем виртуальный хост https://wdc.app/ с локальной папкой web/
                            std::wstring webRoot = GetWebRootPath();
                            LOG_INFO(L"Путь к ресурсам веб-интерфейса: " + webRoot);

                            ComPtr<ICoreWebView2_3> webView3;
                            if (SUCCEEDED(m_webView->QueryInterface(IID_PPV_ARGS(&webView3))) && webView3) {
                                webView3->SetVirtualHostNameToFolderMapping(
                                    L"wdc.app",
                                    webRoot.c_str(),
                                    COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW
                                );
                                m_webView->Navigate(L"https://wdc.app/index.html");
                                LOG_INFO(L"Навигация на https://wdc.app/index.html");
                            } else {
                                // Фолбэк на file:/// URI
                                std::wstring fileUri = L"file:///" + webRoot + L"\\index.html";
                                std::replace(fileUri.begin(), fileUri.end(), L'\\', L'/');
                                m_webView->Navigate(fileUri.c_str());
                                LOG_INFO(L"Навигация по прямому file URI: " + fileUri);
                            }

                            m_webView->add_NavigationCompleted(
                                Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                    [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                        SubclassWebViewChildren(m_hWnd);
                                        return S_OK;
                                    }
                                ).Get(),
                                nullptr
                            );
                            SubclassWebViewChildren(m_hWnd);

                            return S_OK;
                        }
                    ).Get()
                );

                return S_OK;
            }
        ).Get()
    );
}

void WebViewHost::SendJsonToWeb(const std::string& jsonString) {
    if (jsonString.empty()) return;

    {
        std::lock_guard<std::mutex> lock(m_msgQueueMutex);
        m_msgQueue.push(jsonString);
    }

    if (m_hWnd && IsWindow(m_hWnd)) {
        PostMessageW(m_hWnd, WM_WDC_DISPATCH_WEB_MESSAGE, 0, 0);
    }
}

void WebViewHost::DispatchQueuedWebMessages() {
    if (!m_webView) return;

    std::queue<std::string> localQueue;
    {
        std::lock_guard<std::mutex> lock(m_msgQueueMutex);
        std::swap(localQueue, m_msgQueue);
    }

    while (!localQueue.empty()) {
        const std::string& msg = localQueue.front();
        try {
            std::wstring wJson = ConfigManager::Utf8ToWString(msg);
            m_webView->PostWebMessageAsJson(wJson.c_str());
        } catch (const std::exception& ex) {
            LOG_ERROR(L"Ошибка отправки WebMessage: " + ConfigManager::Utf8ToWString(ex.what()));
        } catch (...) {
            LOG_ERROR(L"Неизвестный сбой при вызове PostWebMessageAsJson.");
        }
        localQueue.pop();
    }
}

void WebViewHost::TriggerCreateFolderDialog() {
    m_isTextInputActive = true;
    UpdateHitRegions(true, {});

    SetForegroundWindow(m_hWnd);

    json msg;
    msg["type"] = "openCreateModal";
    SendJsonToWeb(msg.dump());
}

void WebViewHost::UpdateHitRegions(bool fullscreen, const std::vector<RECT>& rects) {
    m_isFullscreenHit = fullscreen;
    m_folderRects = rects;
}

void WebViewHost::ToggleIslandVisibility() {
    m_isIslandVisible = !m_isIslandVisible;
    json j;
    j["type"] = "visibilityChanged";
    j["visible"] = m_isIslandVisible;
    SendJsonToWeb(j.dump());
}

void WebViewHost::SetControlCenterOpen(bool open) {
    m_isControlCenterOpen = open;
    m_isFullscreenHit = open;
    m_isTextInputActive = open;
    if (!m_hWnd || !IsWindow(m_hWnd)) return;

    if (open) {
        SetTransparent(false);
        AllowSetForegroundWindow(ASFW_ANY);
        SetWindowPos(m_hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(m_hWnd);
    } else {
        m_updatingDesktopZOrder = true;
        SetWindowPos(m_hWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        m_updatingDesktopZOrder = false;
        SyncZOrderWithDesktop();
        POINT pt;
        if (GetCursorPos(&pt)) {
            UpdateTransparentState(pt);
        }
    }
}

void WebViewHost::SyncZOrderWithDesktop() {
    if (!m_hWnd || !IsWindow(m_hWnd) || m_isControlCenterOpen) return;

    if (IsIconic(m_hWnd)) {
        ShowWindow(m_hWnd, SW_SHOWNOACTIVATE);
    }

    HWND hDesktopHost = FindDesktopShellHost();
    if (!hDesktopHost || !IsWindow(hDesktopHost)) return;

    // Если окно WDC уже находится строго над WorkerW/Progman — ничего не делаем
    HWND hPrevOfDesktop = GetWindow(hDesktopHost, GW_HWNDPREV);
    if (hPrevOfDesktop == m_hWnd) return;

    // Если выше WorkerW только TOPMOST-окна (активен Win+D) или NULL — ставим на верх non-topmost слоя (над WorkerW).
    // Если выше WorkerW обычное окно — ставим строго за ним (под всеми приложениями, но прямо над WorkerW).
    HWND hInsertAfter = hPrevOfDesktop;
    if (!hInsertAfter || (GetWindowLongPtrW(hInsertAfter, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
        hInsertAfter = HWND_TOP;
    }

    m_updatingDesktopZOrder = true;
    SetWindowPos(m_hWnd, hInsertAfter, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    m_updatingDesktopZOrder = false;
}

// Структуры для нативного Acrylic / Liquid Glass эффекта в окнах Проводника Windows
struct WdcAccentPolicy {
    int AccentState;
    int AccentFlags;
    DWORD GradientColor;
    int AnimationId;
};

struct WdcWindowCompositionAttribData {
    int Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using FnSetWindowCompositionAttribute = BOOL(WINAPI*)(HWND, WdcWindowCompositionAttribData*);

void CALLBACK WebViewHost::ExplorerWinEventProc(HWINEVENTHOOK, DWORD, HWND hWnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (idObject != OBJID_WINDOW || idChild != INDEXID_CONTAINER || !hWnd) return;
    WebViewHost::Instance().ApplyStyleToExplorerWindow(hWnd);
}

void WebViewHost::ApplyStyleToExplorerWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;
    wchar_t cls[64] = { 0 };
    if (GetClassNameW(hWnd, cls, 64) <= 0 || _wcsicmp(cls, L"CabinetWClass") != 0) {
        return;
    }

    // Простая и равномерная прозрачность всего окна Проводника: строго от 0% до 20%
    const int clampedPct = (std::max)(0, (std::min)(20, m_explorerTransparency));
    LONG_PTR ex = GetWindowLongPtrW(hWnd, GWL_EXSTYLE);

    if (clampedPct > 0) {
        if (!(ex & WS_EX_LAYERED)) {
            SetWindowLongPtrW(hWnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        }
        BYTE alpha = static_cast<BYTE>(std::round(255.0 * (100 - clampedPct) / 100.0));
        SetLayeredWindowAttributes(hWnd, 0, alpha, LWA_ALPHA);
    } else {
        if (ex & WS_EX_LAYERED) {
            SetLayeredWindowAttributes(hWnd, 0, 255, LWA_ALPHA);
            SetWindowLongPtrW(hWnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
        }
    }
}

void WebViewHost::ApplyExplorerStyleToAll() {
    EnumWindows([](HWND hWnd, LPARAM lParam) -> BOOL {
        if (!IsWindowVisible(hWnd)) return TRUE;
        auto* self = reinterpret_cast<WebViewHost*>(lParam);
        self->ApplyStyleToExplorerWindow(hWnd);
        return TRUE;
    }, reinterpret_cast<LPARAM>(this));
}

void WebViewHost::SetExplorerTransparency(int transparencyPct) {
    m_explorerTransparency = (std::max)(0, (std::min)(20, transparencyPct));

    bool needHook = (m_explorerTransparency > 0);
    if (needHook) {
        if (!m_hExplorerShowHook) {
            m_hExplorerShowHook = SetWinEventHook(
                EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
                NULL, ExplorerWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT
            );
        }
        if (!m_hExplorerForeHook) {
            m_hExplorerForeHook = SetWinEventHook(
                EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                NULL, ExplorerWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT
            );
        }
    } else {
        if (m_hExplorerShowHook) {
            UnhookWinEvent(m_hExplorerShowHook);
            m_hExplorerShowHook = NULL;
        }
        if (m_hExplorerForeHook) {
            UnhookWinEvent(m_hExplorerForeHook);
            m_hExplorerForeHook = NULL;
        }
    }

    ApplyExplorerStyleToAll();
}

void WebViewHost::BrowseFileAndNotify() {
    IFileOpenDialog* pFileOpen = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));
    if (FAILED(hr)) return;

    // Настройка фильтров файлов
    COMDLG_FILTERSPEC fileTypes[] = {
        { L"Исполняемые файлы и ярлыки (*.exe;*.lnk;*.bat)", L"*.exe;*.lnk;*.bat;*.cmd;*.url" },
        { L"Все файлы (*.*)", L"*.*" }
    };
    pFileOpen->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);
    pFileOpen->SetTitle(L"Выберите программу или ярлык для папки WDC");

    hr = pFileOpen->Show(m_hWnd);
    if (SUCCEEDED(hr)) {
        IShellItem* pItem = nullptr;
        hr = pFileOpen->GetResult(&pItem);
        if (SUCCEEDED(hr)) {
            PWSTR pszFilePath = nullptr;
            hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
            if (SUCCEEDED(hr)) {
                std::wstring selectedPath = pszFilePath;
                CoTaskMemFree(pszFilePath);

                // Извлекаем информацию и иконку
                ProgramItem item = ShortcutScanner::Instance().ExtractItemInfo(selectedPath);

                json msg;
                msg["type"] = "fileSelected";
                msg["item"] = {
                    {"id", ConfigManager::WStringToUtf8(item.id)},
                    {"name", ConfigManager::WStringToUtf8(item.name)},
                    {"path", ConfigManager::WStringToUtf8(item.path)},
                    {"target", ConfigManager::WStringToUtf8(item.target)},
                    {"iconData", ConfigManager::WStringToUtf8(item.iconData)},
                    {"arguments", ConfigManager::WStringToUtf8(item.arguments)},
                    {"workingDir", ConfigManager::WStringToUtf8(item.workingDir)}
                };

                SendJsonToWeb(msg.dump());
            }
            pItem->Release();
        }
    }
    pFileOpen->Release();
}

void WebViewHost::OnWebMessageReceived(ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) {
    LPWSTR messageRaw = nullptr;
    args->get_WebMessageAsJson(&messageRaw);
    if (!messageRaw) return;

    std::string msgUtf8 = ConfigManager::WStringToUtf8(messageRaw);
    CoTaskMemFree(messageRaw);

    try {
        json j = json::parse(msgUtf8, nullptr, false);
        if (j.is_discarded()) {
            LOG_WARN(L"WebViewHost: Получен невалидный JSON WebMessage.");
            return;
        }
        std::string type = j.value("type", "");

        if (type == "ready") {
            LOG_INFO(L"Фронтенд готов. Отправка конфигурации и ярлыков...");

            // 1. Отправляем конфигурацию папок (и автоматически обновляем старые мыльные иконки на HD без стрелок)
            std::string configJson = ConfigManager::Instance().LoadRawJson();
            json configData = json::parse(configJson, nullptr, false);
            if (configData.is_discarded()) {
                configData = json::parse(ConfigManager::GenerateDefaultJson(), nullptr, false);
            }
            bool iconsUpgraded = false;
            if (configData.contains("folders") && configData["folders"].is_array()) {
                for (auto& folder : configData["folders"]) {
                    if (folder.contains("items") && folder["items"].is_array()) {
                        for (auto& item : folder["items"]) {
                            if (item.value("iconVersion", 0) < 2) {
                                std::string pStr = item.value("path", "");
                                std::string tStr = item.value("target", "");
                                std::wstring wPath = ConfigManager::Utf8ToWString(pStr);
                                std::wstring hdIcon = ShortcutScanner::Instance().ExtractHighResIconBase64(wPath);
                                if (hdIcon.empty() && !tStr.empty()) {
                                    hdIcon = ShortcutScanner::Instance().ExtractHighResIconBase64(ConfigManager::Utf8ToWString(tStr));
                                }
                                if (!hdIcon.empty()) {
                                    item["iconData"] = ConfigManager::WStringToUtf8(hdIcon);
                                }
                                item["iconVersion"] = 2;
                                iconsUpgraded = true;
                            }
                        }
                    }
                }
            }
            if (iconsUpgraded) {
                std::string upgradedDump = configData.dump(4);
                std::thread([upgradedDump]() {
                    ConfigManager::Instance().SaveRawJson(upgradedDump);
                }).detach();
                LOG_INFO(L"Иконки существующих папок обновлены до HD (128x128) без значка ярлыка.");
            }
            json foldersMsg;
            foldersMsg["type"] = "folders";
            foldersMsg["data"] = configData;
            SendJsonToWeb(foldersMsg.dump());

            // 2. Отправляем список ярлыков с рабочего стола
            std::string shortcutsJson = ShortcutScanner::Instance().ScanDesktopShortcutsJson();
            json shortcutsData = json::parse(shortcutsJson, nullptr, false);
            json shortcutsMsg;
            shortcutsMsg["type"] = "shortcuts";
            shortcutsMsg["data"] = shortcutsData.is_discarded() ? json::array() : shortcutsData;
            SendJsonToWeb(shortcutsMsg.dump());

            // 3. Отправляем начальное состояние Dynamic Island (громкость, медиа, Caps Lock)
            int vol = SystemVolumeManager::Instance().GetVolume();
            bool muted = SystemVolumeManager::Instance().IsMuted();
            auto track = SystemMediaManager::Instance().GetCurrentTrackInfo();

            json initMsg;
            initMsg["type"] = "initData";
            initMsg["volume"] = vol;
            initMsg["muted"] = muted;
            initMsg["media"] = {
                { "title", ConfigManager::WStringToUtf8(track.title) },
                { "artist", ConfigManager::WStringToUtf8(track.artist) },
                { "album", ConfigManager::WStringToUtf8(track.album) },
                { "thumbnail", track.thumbnailBase64 },
                { "isPlaying", track.isPlaying },
                { "hasMedia", track.hasMedia },
                { "position", track.positionSeconds },
                { "duration", track.durationSeconds }
            };
            initMsg["capsLock"] = m_lastCapsLockState;
            SendJsonToWeb(initMsg.dump());

            // 4. Отправляем акцентную тему острова
            json themeMsg;
            themeMsg["type"] = "setTheme";
            themeMsg["color"] = GetIslandThemeColor();
            SendJsonToWeb(themeMsg.dump());

            // 5. Отправляем конфигурацию и координаты всех виджетов (widgets.json)
            SendWidgetsData();

        } else if (type == "getWidgets" || type == "getWidgetData") {
            SendWidgetsData();

        } else if (type == "saveWidgetPosition") {
            std::string widgetId = j.value("widgetId", "clock");
            int x = j.value("x", 80);
            int y = j.value("y", 80);
            std::thread([widgetId, x, y]() {
                try {
                    ConfigManager::Instance().SaveWidgetPosition(widgetId, x, y);
                } catch (...) {}
            }).detach();

        } else if (type == "saveWidgetSettings") {
            std::string widgetId = j.value("widgetId", "clock");
            if (j.contains("settings") && j["settings"].is_object()) {
                json s = j["settings"];
                std::thread([widgetId, s]() {
                    try {
                        ConfigManager::Instance().SaveWidgetSettings(widgetId, s);
                    } catch (...) {}
                }).detach();
            }

        } else if (type == "setWidgetHitRect") {
            std::string widgetId = j.value("widgetId", "clock");
            bool visible = j.value("visible", true);
            if (widgetId == "clock") {
                m_isClockWidgetVisible = visible;
                int x = j.value("x", 0);
                int y = j.value("y", 0);
                int w = j.value("w", 0);
                int h = j.value("h", 0);
                m_clockWidgetHitRect.left = x;
                m_clockWidgetHitRect.top = y;
                m_clockWidgetHitRect.right = x + w;
                m_clockWidgetHitRect.bottom = y + h;
            } else if (widgetId == "media") {
                m_isMediaWidgetVisible = visible;
                int x = j.value("x", 0);
                int y = j.value("y", 0);
                int w = j.value("w", 0);
                int h = j.value("h", 0);
                m_mediaWidgetHitRect.left = x;
                m_mediaWidgetHitRect.top = y;
                m_mediaWidgetHitRect.right = x + w;
                m_mediaWidgetHitRect.bottom = y + h;
            }

        } else if (type == "toggleClockVisibility") {
            ToggleClockVisibility();

        } else if (type == "setIslandHitRect") {
            int x = j.value("x", 0);
            int y = j.value("y", 0);
            int w = j.value("w", 0);
            int h = j.value("h", 0);
            m_islandHitRect.left = x;
            m_islandHitRect.top = y;
            m_islandHitRect.right = x + w;
            m_islandHitRect.bottom = y + h;

        } else if (type == "setVolume") {
            int vol = j.value("volume", 50);
            SystemVolumeManager::Instance().SetVolume(vol);

        } else if (type == "adjustVolume") {
            int delta = j.value("delta", 0);
            SystemVolumeManager::Instance().AdjustVolume(delta);

        } else if (type == "toggleMute") {
            SystemVolumeManager::Instance().ToggleMute();

        } else if (type == "mediaPlayPause") {
            SystemMediaManager::Instance().PlayPause();

        } else if (type == "mediaNext") {
            SystemMediaManager::Instance().NextTrack();

        } else if (type == "mediaPrev") {
            SystemMediaManager::Instance().PreviousTrack();

        } else if (type == "refreshMedia") {
            SystemMediaManager::Instance().RefreshMediaInfo();

        } else if (type == "seekMedia") {
            int pos = j.value("position", 0);
            SystemMediaManager::Instance().Seek(pos);

        } else if (type == "setTheme" || type == "setIslandThemeColor") {
            std::string color = j.value("color", "#007AFF");
            std::thread([this, color]() {
                try {
                    SaveIslandThemeColor(color);
                    json resp;
                    resp["type"] = "setTheme";
                    resp["color"] = color;
                    SendJsonToWeb(resp.dump());
                } catch (...) {}
            }).detach();

        } else if (type == "addShortcutToFolder") {
            std::string folderId = j.value("folderId", "");
            std::string pathUtf8 = j.value("path", "");

            if (!folderId.empty() && !pathUtf8.empty()) {
                std::thread([this, folderId, pathUtf8]() {
                    try {
                        std::wstring wPath = ConfigManager::Utf8ToWString(pathUtf8);
                        ProgramItem item = ShortcutScanner::Instance().ExtractItemInfo(wPath);

                        std::string configRaw = ConfigManager::Instance().LoadRawJson();
                        json cfg = json::parse(configRaw);

                        if (cfg.contains("folders") && cfg["folders"].is_array()) {
                            for (auto& f : cfg["folders"]) {
                                if (f.value("id", "") == folderId) {
                                    if (!f.contains("items") || !f["items"].is_array()) {
                                        f["items"] = json::array();
                                    }

                                    // Проверяем на дубликаты
                                    bool alreadyExists = false;
                                    for (const auto& existing : f["items"]) {
                                        if (existing.value("path", "") == pathUtf8) {
                                            alreadyExists = true;
                                            break;
                                        }
                                    }

                                    if (!alreadyExists) {
                                        json itemJson;
                                        itemJson["id"] = ConfigManager::WStringToUtf8(item.id);
                                        itemJson["name"] = ConfigManager::WStringToUtf8(item.name);
                                        itemJson["path"] = ConfigManager::WStringToUtf8(item.path);
                                        itemJson["target"] = ConfigManager::WStringToUtf8(item.target);
                                        itemJson["iconData"] = ConfigManager::WStringToUtf8(item.iconData);
                                        itemJson["arguments"] = ConfigManager::WStringToUtf8(item.arguments);
                                        itemJson["workingDir"] = ConfigManager::WStringToUtf8(item.workingDir);

                                        f["items"].push_back(itemJson);

                                        ConfigManager::Instance().SaveRawJson(cfg.dump(4));

                                        json resp;
                                        resp["type"] = "shortcutAdded";
                                        resp["folderId"] = folderId;
                                        resp["item"] = itemJson;
                                        resp["config"] = cfg;
                                        SendJsonToWeb(resp.dump());
                                        LOG_INFO(L"Ярлык добавлен в папку " + ConfigManager::Utf8ToWString(folderId) + L": " + wPath);
                                    }
                                    break;
                                }
                            }
                        }
                    } catch (...) {}
                }).detach();
            }

        } else if (type == "getShortcuts") {
            std::thread([this]() {
                try {
                    std::string shortcutsJson = ShortcutScanner::Instance().ScanDesktopShortcutsJson();
                    json shortcutsMsg;
                    shortcutsMsg["type"] = "shortcuts";
                    shortcutsMsg["data"] = json::parse(shortcutsJson, nullptr, false);
                    SendJsonToWeb(shortcutsMsg.dump());
                } catch (...) {}
            }).detach();

        } else if (type == "getFolders") {
            std::thread([this]() {
                try {
                    std::string configJson = ConfigManager::Instance().LoadRawJson();
                    json foldersMsg;
                    foldersMsg["type"] = "folders";
                    foldersMsg["data"] = json::parse(configJson, nullptr, false);
                    SendJsonToWeb(foldersMsg.dump());
                } catch (...) {}
            }).detach();

        } else if (type == "saveConfig") {
            if (j.contains("config")) {
                std::string configStr = j["config"].dump(4);
                std::thread([this, configStr]() {
                    try {
                        ConfigManager::Instance().SaveRawJson(configStr);
                        json resp;
                        resp["type"] = "configSaved";
                        resp["status"] = "ok";
                        SendJsonToWeb(resp.dump());
                    } catch (...) {}
                }).detach();
            }

        } else if (type == "launchProgram") {
            std::string path = j.value("path", "");
            std::string argsStr = j.value("args", "");
            bool runAsAdmin = j.value("admin", false);

            bool ok = ProgramLauncher::Instance().LaunchUtf8(path, argsStr, runAsAdmin);
            json resp;
            resp["type"] = "launchResult";
            resp["success"] = ok;
            resp["path"] = path;
            SendJsonToWeb(resp.dump());

        } else if (type == "openInExplorer") {
            std::string path = j.value("path", "");
            ProgramLauncher::Instance().OpenInExplorer(ConfigManager::Utf8ToWString(path));

        } else if (type == "browseFile") {
            BrowseFileAndNotify();

        } else if (type == "dragStart") {
            m_isDragging = true;
            m_isFullscreenHit = true;

        } else if (type == "dragEnd") {
            m_isDragging = false;
            m_isFullscreenHit = false;

        } else if (type == "setTextInputMode") {
            bool active = j.value("active", false);
            m_isTextInputActive = active;
            if (active) {
                // Гарантированная передача фокуса ввода с обходом ограничений LockSetForegroundWindow
                HWND hFore = GetForegroundWindow();
                if (hFore && hFore != m_hWnd) {
                    DWORD foreThread = GetWindowThreadProcessId(hFore, NULL);
                    DWORD appThread = GetCurrentThreadId();
                    if (foreThread != appThread) {
                        AttachThreadInput(foreThread, appThread, TRUE);
                        BringWindowToTop(m_hWnd);
                        SetForegroundWindow(m_hWnd);
                        AttachThreadInput(foreThread, appThread, FALSE);
                    } else {
                        SetForegroundWindow(m_hWnd);
                    }
                } else {
                    SetForegroundWindow(m_hWnd);
                }
                // КРИТИЧЕСКИ ВАЖНО: НЕ вызываем SetFocus(m_hWnd) и MoveFocus,
                // чтобы не красть фокус ввода из поля <input> внутри WebView2!
            } else {
                m_isTextInputActive = false;
            }

        } else if (type == "setHitRegions") {
            bool fullscreen = j.value("fullscreen", false);
            std::vector<RECT> rects;

            if (j.contains("regions") && j["regions"].is_array()) {
                for (const auto& r : j["regions"]) {
                    RECT rc;
                    rc.left = r.value("x", 0);
                    rc.top = r.value("y", 0);
                    rc.right = rc.left + r.value("w", 0);
                    rc.bottom = rc.top + r.value("h", 0);
                    rects.push_back(rc);
                }
            }

            UpdateHitRegions(fullscreen, rects);

        } else if (type == "focusWebView") {
            if (m_isTextInputActive) {
                SetForegroundWindow(m_hWnd);
                SetFocus(m_hWnd);
            }

        } else if (type == "registerContextMenu") {
            bool res = ShellContextMenu::Instance().Register();
            json resp;
            resp["type"] = "contextMenuStatus";
            resp["registered"] = res;
            SendJsonToWeb(resp.dump());

        } else if (type == "unregisterContextMenu") {
            bool res = ShellContextMenu::Instance().Unregister();
            json resp;
            resp["type"] = "contextMenuStatus";
            resp["registered"] = !res;
            SendJsonToWeb(resp.dump());

        } else if (type == "setControlCenterState") {
            bool open = j.value("open", false);
            SetControlCenterOpen(open);

        } else if (type == "setControlCenterHotkey") {
            int vk = j.value("vk", (int)VK_RSHIFT);
            if (vk >= 1 && vk <= 254 && vk != VK_ESCAPE) {
                SetControlCenterHotkeyVk(static_cast<UINT>(vk));
            }

        } else if (type == "setControlCenterHotkeyCapture") {
            bool capturing = j.value("capturing", false);
            SetCapturingControlCenterHotkey(capturing);

        } else if (type == "getTaskbarConfig") {
            std::string tbJson = ConfigManager::Instance().LoadTaskbarJson();
            json resp;
            resp["type"] = "taskbarConfigData";
            resp["visible"] = TaskbarHost::Instance().IsVisible();
            try {
                resp["config"] = json::parse(tbJson);
            } catch (...) {
                resp["config"] = json::object();
            }
            SendJsonToWeb(resp.dump());

        } else if (type == "updateTaskbarFromGui") {
            if (j.contains("config")) {
                TaskbarHost::Instance().ApplyExternalConfig(j["config"].dump());
            }

        } else if (type == "setTaskbarVisibleFromGui") {
            bool vis = j.value("visible", true);
            TaskbarHost::Instance().SetVisibleExplicit(vis);

        } else if (type == "browseAndPinTaskbarApp") {
            TaskbarHost::Instance().BrowseAndPinApp();

        } else if (type == "setExplorerStyle") {
            int transp = j.value("transparency", 0);
            SetExplorerTransparency(transp);

        } else if (type == "setWinterTheme") {
            bool enabled = j.value("enabled", false);
            ExplorerWinterOverlay::Instance().SetEnabled(enabled);

        } else if (type == "reinstallAutostart") {
            WCHAR exePath[MAX_PATH] = { 0 };
            if (GetModuleFileNameW(NULL, exePath, MAX_PATH) > 0) {
                ShellExecuteW(NULL, L"open", exePath, L"--install-autostart", NULL, SW_HIDE);
            }

        } else if (type == "closeApp") {
            PostQuitMessage(0);
        }

    } catch (const std::exception& e) {
        LOG_ERROR(L"Ошибка обработки WebMessage: " + ConfigManager::Utf8ToWString(e.what()));
    }
}

LRESULT CALLBACK WebViewHost::WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    WebViewHost* pThis = nullptr;
    if (message == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        pThis = reinterpret_cast<WebViewHost*>(cs->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    } else {
        pThis = reinterpret_cast<WebViewHost*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
    }

    if (pThis) {
        return pThis->HandleMessage(hWnd, message, wParam, lParam);
    }
    return DefWindowProcW(hWnd, message, wParam, lParam);
}

bool WebViewHost::IsInteractivePoint(POINT ptClient) const {
    if (m_isFullscreenHit) {
        return true;
    }

    // 1. Попадание в Dynamic Island (вверху по центру)
    if (m_isIslandVisible && PtInRect(&m_islandHitRect, ptClient)) {
        return true;
    }

    // 2. Попадание в виджет часов (на рабочем столе)
    if (m_isClockWidgetVisible && PtInRect(&m_clockWidgetHitRect, ptClient)) {
        return true;
    }

    // 2.1. Попадание в отдельный медиа-виджет (на рабочем столе)
    if (m_isMediaWidgetVisible && PtInRect(&m_mediaWidgetHitRect, ptClient)) {
        return true;
    }

    // 3. Попадание в любую плитку папки на рабочем столе
    for (const auto& r : m_folderRects) {
        if (PtInRect(&r, ptClient)) {
            return true;
        }
    }

    return false;
}

void WebViewHost::UpdateTransparentState(POINT ptScreen) {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;

    if (m_isFullscreenHit || m_isTextInputActive || m_isDragging) {
        SetTransparent(false);
        return;
    }

    POINT ptClient = ptScreen;
    ScreenToClient(m_hWnd, &ptClient);
    bool inInteractive = IsInteractivePoint(ptClient);
    SetTransparent(!inInteractive);
}

void WebViewHost::SetTransparent(bool transparent) {
    if (!m_hWnd || !IsWindow(m_hWnd)) return;
    LONG_PTR exStyle = GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE);
    bool isCurrentlyTransparent = (exStyle & WS_EX_TRANSPARENT) != 0;

    if (transparent != isCurrentlyTransparent) {
        if (transparent) {
            SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE, exStyle | WS_EX_TRANSPARENT);
        } else {
            SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE, exStyle & ~WS_EX_TRANSPARENT);
        }
    }
}

static LRESULT CALLBACK WebViewChildSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (uMsg == WM_NCHITTEST) {
        WebViewHost& host = WebViewHost::Instance();
        if (host.IsFullscreenHit()) {
            return HTCLIENT;
        }
        HWND hParent = host.GetHWND();
        if (hParent && IsWindow(hParent)) {
            POINT ptScreen = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            POINT ptClient = ptScreen;
            ScreenToClient(hParent, &ptClient);
            if (host.IsInteractivePoint(ptClient)) {
                return HTCLIENT;
            }
        }
        return HTTRANSPARENT;
    }
    if (uMsg == WM_MOUSEACTIVATE) {
        return WebViewHost::Instance().IsTextInputActive() ? MA_ACTIVATE : MA_NOACTIVATE;
    }
    if (uMsg == WM_LBUTTONUP || uMsg == WM_RBUTTONUP || uMsg == WM_MBUTTONUP) {
        if (GetCapture()) {
            ReleaseCapture();
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void WebViewHost::SubclassWebViewChildren(HWND hParent) {
    if (!hParent || !IsWindow(hParent)) return;
    EnumChildWindows(hParent, [](HWND hChild, LPARAM lParam) -> BOOL {
        SetWindowSubclass(hChild, WebViewChildSubclassProc, 1001, static_cast<DWORD_PTR>(lParam));
        return TRUE;
    }, reinterpret_cast<LPARAM>(hParent));
}

LRESULT WebViewHost::HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_WDC_DISPATCH_WEB_MESSAGE: {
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
        // Запрещаем сворачивание главного окна WDC при Win+D / Win+M
        if ((wParam & 0xFFF0) == SC_MINIMIZE) {
            return 0;
        }
        break;
    }
    case WM_WINDOWPOSCHANGING: {
        WINDOWPOS* pwp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (pwp && !(pwp->flags & SWP_NOZORDER)) {
            if (m_isControlCenterOpen) {
                pwp->hwndInsertAfter = HWND_TOPMOST;
            } else if (!m_isTextInputActive && !m_updatingDesktopZOrder) {
                // Не позволяем кликам по WDC поднимать окно выше сторонних приложений;
                // позицию строго над рабочим столом (в т.ч. при Win+D) поддерживает SyncZOrderWithDesktop()
                pwp->flags |= SWP_NOZORDER;
            }
        }
        break;
    }
    case WM_ERASEBKGND: {
        // КРИТИЧЕСКИ ВАЖНО: возвращаем 1, чтобы GDI не стирал фон черным цветом!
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

        if (IsInteractivePoint(ptClient)) {
            return HTCLIENT;
        }

        // Пустые области полностью прозрачны для мыши (клики проходят на рабочий стол)
        return HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE: {
        // Активируем окно исключительно при прямом вводе текста в поля ввода
        if (m_isTextInputActive) {
            return MA_ACTIVATE;
        }
        // Для всех остальных действий (открытие папок, настройки, виджет часов, остров)
        // строго возвращаем MA_NOACTIVATE, чтобы окно оставалось на уровне рабочего стола
        // и Wallpaper Engine никогда не останавливал живые обои!
        return MA_NOACTIVATE;
    }
    case WM_ACTIVATE: {
        if (!m_isTextInputActive && LOWORD(wParam) != WA_INACTIVE && m_webViewController) {
            m_webViewController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        return 0;
    }
    case WM_SETFOCUS: {
        if (!m_isTextInputActive && m_webViewController) {
            m_webViewController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        }
        return 0;
    }
    case WM_WDC_VOLUME_NOTIFY: {
        int vol = LOWORD(wParam);
        bool isMuted = (HIWORD(wParam) != 0);
        json volJson;
        volJson["type"] = "volumeChanged";
        volJson["volume"] = vol;
        volJson["muted"] = isMuted;
        SendJsonToWeb(volJson.dump());
        return 0;
    }
    case WM_WDC_MEDIA_NOTIFY: {
        auto track = SystemMediaManager::Instance().GetCurrentTrackInfo();
        json mediaJson;
        mediaJson["type"] = "mediaChanged";
        mediaJson["title"] = ConfigManager::WStringToUtf8(track.title);
        mediaJson["artist"] = ConfigManager::WStringToUtf8(track.artist);
        mediaJson["album"] = ConfigManager::WStringToUtf8(track.album);
        mediaJson["thumbnail"] = track.thumbnailBase64;
        mediaJson["isPlaying"] = track.isPlaying;
        mediaJson["hasMedia"] = track.hasMedia;
        mediaJson["position"] = track.positionSeconds;
        mediaJson["duration"] = track.durationSeconds;
        SendJsonToWeb(mediaJson.dump());
        return 0;
    }
    case WM_TIMER: {
        if (wParam == TIMER_ID_HOVER_CHECK) {
            SyncZOrderWithDesktop();
            POINT pt;
            if (GetCursorPos(&pt)) {
                UpdateTransparentState(pt);
            }
            return 0;
        } else if (wParam == TIMER_ID_CAPSLOCK) {
            SyncZOrderWithDesktop();
            bool currentCapsLock = ((GetKeyState(VK_CAPITAL) & 0x0001) != 0);
            if (currentCapsLock != m_lastCapsLockState) {
                m_lastCapsLockState = currentCapsLock;
                json capsJson;
                capsJson["type"] = "capsLockChanged";
                capsJson["capsOn"] = currentCapsLock;
                SendJsonToWeb(capsJson.dump());
            }
        } else if (wParam == TIMER_ID_MEDIA_POSITION) {
            int pos = 0, dur = 0;
            bool isPlaying = false;
            if (SystemMediaManager::Instance().GetPlaybackPosition(pos, dur, isPlaying)) {
                json posJson;
                posJson["type"] = "mediaPosition";
                posJson["position"] = pos;
                posJson["duration"] = dur;
                posJson["isPlaying"] = isPlaying;
                SendJsonToWeb(posJson.dump());
            }
        }
        return 0;
    }
    case WM_HOTKEY: {
        if (wParam == 2001) {
            ToggleIslandVisibility();
        } else if (wParam == 2002) {
            ToggleClockVisibility();
        }
        return 0;
    }
    case WM_DISPLAYCHANGE: {
        CheckAndClampWidgetsOnResolutionChange();
        HWND hDesktopHost = FindDesktopShellHost();
        if (hDesktopHost && IsWindow(hDesktopHost)) {
            RedrawWindow(hDesktopHost, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        return 0;
    }
    case WM_SIZE: {
        if (wParam == SIZE_MINIMIZED) {
            ShowWindow(hWnd, SW_RESTORE);
            return 0;
        }
        if (m_webViewController) {
            RECT bounds;
            GetClientRect(hWnd, &bounds);
            m_webViewController->put_Bounds(bounds);
            SubclassWebViewChildren(hWnd);
        }
        return 0;
    }
    case WM_WDC_CREATE_FOLDER: {
        LOG_INFO(L"Получено оконное сообщение WM_WDC_CREATE_FOLDER от другого процесса.");
        TriggerCreateFolderDialog();
        return 0;
    }
    case WM_WDC_TRAY_ICON: {
        if (lParam == WM_RBUTTONUP) {
            ShowTrayMenu();
        } else if (lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
            RestoreAllWidgets();
        }
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDM_TRAY_TOGGLE_CLOCK) {
            ToggleClockVisibility();
        } else if (id == IDM_TRAY_TOGGLE_ISLAND) {
            ToggleIslandVisibility();
        } else if (id == IDM_TRAY_CREATE_FOLDER) {
            TriggerCreateFolderDialog();
        } else if (id == IDM_TRAY_RESTORE_ALL) {
            RestoreAllWidgets();
        } else if (id == IDM_TRAY_TOGGLE_TASKBAR) {
            TaskbarHost::Instance().ToggleVisibility();
        } else if (id == IDM_TRAY_TOGGLE_WIN_TASKBAR) {
            TaskbarHost::Instance().SetWindowsTaskbarVisible(TaskbarHost::Instance().IsWindowsTaskbarHidden());
        } else if (id == IDM_TRAY_EXIT) {
            PostQuitMessage(0);
        }
        return 0;
    }
    case WM_WDC_RESTORE_ALL: {
        LOG_INFO(L"Получено сообщение WM_WDC_RESTORE_ALL. Восстановление всех виджетов.");
        RestoreAllWidgets();
        return 0;
    }
    case WM_WDC_TOGGLE_CONTROL_CENTER: {
        // Если панель закрыта — открываем ТОЛЬКО когда активен рабочий стол (не внутри других программ/игр)
        if (!m_isControlCenterOpen) {
            HWND hFore = GetForegroundWindow();
            bool desktopActive = (hFore == NULL);
            if (hFore) {
                DWORD forePid = 0;
                GetWindowThreadProcessId(hFore, &forePid);
                if (forePid == GetCurrentProcessId()) {
                    desktopActive = true;
                } else {
                    auto isDesktopClass = [](HWND h) -> bool {
                        if (!h) return false;
                        wchar_t cls[128] = { 0 };
                        if (GetClassNameW(h, cls, 128) <= 0) return false;
                        return (wcscmp(cls, L"Progman") == 0 ||
                                wcscmp(cls, L"WorkerW") == 0 ||
                                wcscmp(cls, L"SHELLDLL_DefView") == 0 ||
                                wcscmp(cls, L"Shell_TrayWnd") == 0 ||
                                wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0);
                    };
                    if (isDesktopClass(hFore) ||
                        isDesktopClass(GetAncestor(hFore, GA_ROOT)) ||
                        isDesktopClass(GetParent(hFore))) {
                        desktopActive = true;
                    }
                }
            }
            if (!desktopActive) {
                return 0;
            }
        }
        json j;
        j["type"] = "toggleControlCenter";
        SendJsonToWeb(j.dump());
        return 0;
    }
    case WM_DESTROY: {
        RemoveTrayIcon();
        KillTimer(hWnd, TIMER_ID_CAPSLOCK);
        KillTimer(hWnd, TIMER_ID_MEDIA_POSITION);
        UnregisterHotKey(hWnd, 2001);
        UnregisterHotKey(hWnd, 2002);
        PostQuitMessage(0);
        return 0;
    }
    }

    return DefWindowProcW(hWnd, message, wParam, lParam);
}

void WebViewHost::Shutdown() {
    if (m_hExplorerShowHook) {
        UnhookWinEvent(m_hExplorerShowHook);
        m_hExplorerShowHook = NULL;
    }
    if (m_hExplorerForeHook) {
        UnhookWinEvent(m_hExplorerForeHook);
        m_hExplorerForeHook = NULL;
    }
    if (m_explorerTransparency > 0) {
        m_explorerTransparency = 0;
        ApplyExplorerStyleToAll();
    }
    ExplorerWinterOverlay::Instance().Shutdown();

    if (m_hWnd) {
        RemoveTrayIcon();
        KillTimer(m_hWnd, TIMER_ID_CAPSLOCK);
        KillTimer(m_hWnd, TIMER_ID_MEDIA_POSITION);
        UnregisterHotKey(m_hWnd, 2001);
        UnregisterHotKey(m_hWnd, 2002);
    }

    if (m_webViewController) {
        m_webViewController->Close();
        m_webViewController = nullptr;
    }
    m_webView = nullptr;
    m_webViewEnvironment = nullptr;

    if (m_hWnd) {
        DestroyWindow(m_hWnd);
        m_hWnd = NULL;
    }
}

std::string WebViewHost::GetIslandThemeColor() {
    std::string configRaw = ConfigManager::Instance().LoadRawJson();
    try {
        json cfg = json::parse(configRaw);
        if (cfg.contains("settings") && cfg["settings"].contains("islandThemeColor")) {
            return cfg["settings"]["islandThemeColor"].get<std::string>();
        }
    } catch (...) {}
    return "#007AFF";
}

void WebViewHost::SaveIslandThemeColor(const std::string& color) {
    std::string configRaw = ConfigManager::Instance().LoadRawJson();
    try {
        json cfg = json::parse(configRaw);
        if (!cfg.contains("settings")) {
            cfg["settings"] = json::object();
        }
        cfg["settings"]["islandThemeColor"] = color;
        ConfigManager::Instance().SaveRawJson(cfg.dump(4));
        LOG_INFO(L"Акцентный цвет острова сохранён: " + ConfigManager::Utf8ToWString(color));
    } catch (...) {}
}

void WebViewHost::SendWidgetsData() {
    std::string widgetsJson = ConfigManager::Instance().LoadWidgetsJson();
    try {
        json root = json::parse(widgetsJson);
        json msg;
        msg["type"] = "widgetData";
        msg["widgets"] = root.value("widgets", json::object());
        SendJsonToWeb(msg.dump());
        LOG_INFO(L"Данные конфигурации виджетов отправлены в WebView2.");
    } catch (const std::exception& ex) {
        LOG_ERROR(L"Ошибка парсинга widgets.json: " + ConfigManager::Utf8ToWString(ex.what()));
    }
}

void WebViewHost::ToggleClockVisibility() {
    m_isClockWidgetVisible = !m_isClockWidgetVisible;
    json j;
    j["type"] = "clockVisibilityChanged";
    j["visible"] = m_isClockWidgetVisible;
    SendJsonToWeb(j.dump());
    LOG_INFO(L"Видимость виджета часов переключена: " + std::to_wstring(m_isClockWidgetVisible));
}

void WebViewHost::CheckAndClampWidgetsOnResolutionChange() {
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    m_screenWidth = screenW;
    m_screenHeight = screenH;

    try {
        std::string content = ConfigManager::Instance().LoadWidgetsJson();
        json root = json::parse(content);
        if (root.contains("widgets") && root["widgets"].contains("clock")) {
            int x = root["widgets"]["clock"].value("x", 80);
            int y = root["widgets"]["clock"].value("y", 80);
            int widgetW = 320;
            int widgetH = 140;
            bool changed = false;

            if (x + widgetW > screenW - 20) {
                x = (std::max)(20, screenW - widgetW - 20);
                changed = true;
            }
            if (x < 20) {
                x = 20;
                changed = true;
            }
            if (y + widgetH > screenH - 60) {
                y = (std::max)(40, screenH - widgetH - 60);
                changed = true;
            }
            if (y < 40) {
                y = 40;
                changed = true;
            }

            if (changed) {
                root["widgets"]["clock"]["x"] = x;
                root["widgets"]["clock"]["y"] = y;
                ConfigManager::Instance().SaveWidgetsJson(root.dump(4));

                json clampMsg;
                clampMsg["type"] = "clampWidgetPosition";
                clampMsg["widgetId"] = "clock";
                clampMsg["x"] = x;
                clampMsg["y"] = y;
                SendJsonToWeb(clampMsg.dump());
                LOG_INFO(L"Позиция виджета часов скорректирована под новое разрешение: x=" + std::to_wstring(x) + L", y=" + std::to_wstring(y));
            }
        }
    } catch (...) {}
}

void WebViewHost::InitTrayIcon() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = m_hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_WDC_TRAY_ICON;
    nid.hIcon = LoadIconW(m_hInstance, MAKEINTRESOURCEW(101));
    if (!nid.hIcon) {
        nid.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    }
    wcscpy_s(nid.szTip, L"Windows Desktop Customizer (WDC)");
    Shell_NotifyIconW(NIM_ADD, &nid);
    LOG_INFO(L"Иконка WDC добавлена в системный трей Windows.");
}

void WebViewHost::RemoveTrayIcon() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = m_hWnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    LOG_INFO(L"Иконка WDC удалена из системного трея.");
}

void WebViewHost::ShowTrayMenu() {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_TOGGLE_CLOCK, 
        m_isClockWidgetVisible ? L"Скрыть часы (Ctrl+Alt+C)" : L"Показать часы (Ctrl+Alt+C)");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_TOGGLE_ISLAND, 
        m_isIslandVisible ? L"Скрыть Dynamic Island (Ctrl+Alt+I)" : L"Показать Dynamic Island (Ctrl+Alt+I)");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_CREATE_FOLDER, L"Создать папку");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_TOGGLE_TASKBAR, 
        TaskbarHost::Instance().IsVisible() ? L"Скрыть панель задач WDC" : L"Показать панель задач WDC");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_TOGGLE_WIN_TASKBAR, 
        TaskbarHost::Instance().IsWindowsTaskbarHidden() ? L"Вернуть панель задач Windows" : L"Скрыть панель задач Windows");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_RESTORE_ALL, L"Показать все виджеты");
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
    InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, IDM_TRAY_EXIT, L"Выход");

    SetForegroundWindow(m_hWnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, m_hWnd, NULL);
    DestroyMenu(hMenu);
}

void WebViewHost::RestoreAllWidgets() {
    ShowWindow(m_hWnd, SW_SHOW);
    SetWindowPos(m_hWnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

    if (!m_isIslandVisible) {
        ToggleIslandVisibility();
    }
    if (!m_isClockWidgetVisible) {
        ToggleClockVisibility();
    }

    json j;
    j["type"] = "restoreAll";
    SendJsonToWeb(j.dump());
    LOG_INFO(L"Все виджеты восстановлены на экране (HWND_BOTTOM).");
}
