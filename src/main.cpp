#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <crtdbg.h>
#include <string>
#include <vector>
#include <thread>
#include <fstream>
#include <winrt/Windows.Foundation.h>
#include "WebViewHost.h"
#include "TaskbarHost.h"
#include "SystemVolumeManager.h"
#include "SystemMediaManager.h"
#include "ShellContextMenu.h"
#include "ConfigManager.h"
#include "Logger.h"

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

#define WM_WDC_CREATE_FOLDER (WM_USER + 42)

// Вспомогательный запуск скрытой консольной утилиты (schtasks.exe) без мигания окна
static bool RunHiddenCommand(const std::wstring& cmdLine) {
    STARTUPINFOW si = { sizeof(STARTUPINFOW) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};

    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    if (!CreateProcessW(NULL, buf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 6000);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (exitCode == 0);
}

static std::wstring EscapeXmlAttr(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 16);
    for (wchar_t c : s) {
        switch (c) {
            case L'&':  out += L"&amp;"; break;
            case L'<':  out += L"&lt;"; break;
            case L'>':  out += L"&gt;"; break;
            case L'"':  out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default:    out += c; break;
        }
    }
    return out;
}

// Регистрация мгновенного автозапуска через Планировщик заданий Windows (ONLOGON, Priority 4, без 10-секундной задержки HKCU\Run)
static bool RegisterInstantAutostartTask() {
    wchar_t exePath[MAX_PATH] = { 0 };
    if (GetModuleFileNameW(NULL, exePath, MAX_PATH) == 0) return false;

    std::wstring exeStr(exePath);
    std::wstring workDir = exeStr;
    size_t slash = workDir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        workDir = workDir.substr(0, slash);
    }

    wchar_t userName[256] = { 0 };
    DWORD userLen = 256;
    GetUserNameW(userName, &userLen);

    wchar_t tempDir[MAX_PATH] = { 0 };
    GetTempPathW(MAX_PATH, tempDir);
    std::wstring xmlPath = std::wstring(tempDir) + L"wdc_instant_startup.xml";

    std::wstring xmlW =
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        L"  <RegistrationInfo>\r\n"
        L"    <Author>Sade</Author>\r\n"
        L"    <Description>Instant logon startup for Windows Desktop Customizer (bypasses Explorer Run delay)</Description>\r\n"
        L"  </RegistrationInfo>\r\n"
        L"  <Triggers>\r\n"
        L"    <LogonTrigger>\r\n"
        L"      <Enabled>true</Enabled>\r\n"
        L"      <UserId>" + EscapeXmlAttr(userName) + L"</UserId>\r\n"
        L"    </LogonTrigger>\r\n"
        L"  </Triggers>\r\n"
        L"  <Principals>\r\n"
        L"    <Principal id=\"Author\">\r\n"
        L"      <LogonType>InteractiveToken</LogonType>\r\n"
        L"      <RunLevel>LeastPrivilege</RunLevel>\r\n"
        L"    </Principal>\r\n"
        L"  </Principals>\r\n"
        L"  <Settings>\r\n"
        L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
        L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
        L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
        L"    <AllowHardTerminate>false</AllowHardTerminate>\r\n"
        L"    <StartWhenAvailable>true</StartWhenAvailable>\r\n"
        L"    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>\r\n"
        L"    <AllowStartOnDemand>true</AllowStartOnDemand>\r\n"
        L"    <Enabled>true</Enabled>\r\n"
        L"    <Hidden>false</Hidden>\r\n"
        L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
        L"    <Priority>4</Priority>\r\n"
        L"  </Settings>\r\n"
        L"  <Actions Context=\"Author\">\r\n"
        L"    <Exec>\r\n"
        L"      <Command>" + EscapeXmlAttr(exeStr) + L"</Command>\r\n"
        L"      <WorkingDirectory>" + EscapeXmlAttr(workDir) + L"</WorkingDirectory>\r\n"
        L"    </Exec>\r\n"
        L"  </Actions>\r\n"
        L"</Task>\r\n";

    // Записываем UTF-16LE с BOM (требование schtasks /XML)
    {
        std::ofstream f(xmlPath, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        unsigned char bom[2] = { 0xFF, 0xFE };
        f.write(reinterpret_cast<const char*>(bom), 2);
        f.write(reinterpret_cast<const char*>(xmlW.data()), xmlW.size() * sizeof(wchar_t));
    }

    bool ok = RunHiddenCommand(L"schtasks.exe /Create /TN \"WDC_InstantStartup\" /XML \"" + xmlPath + L"\" /F");
    DeleteFileW(xmlPath.c_str());

    if (ok) {
        // Удаляем медленную запись из HKCU\...\Run, чтобы Windows не запускала второй экземпляр спустя 10-15 сек
        HKEY hRun = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hRun) == ERROR_SUCCESS) {
            RegDeleteValueW(hRun, L"WDC");
            RegCloseKey(hRun);
        }
        LOG_INFO(L"Мгновенный автозапуск (Task Scheduler ONLOGON, Priority 4) успешно зарегистрирован.");
    }
    return ok;
}

static void RemoveInstantAutostartTask() {
    RunHiddenCommand(L"schtasks.exe /Delete /TN \"WDC_InstantStartup\" /F");
    HKEY hRun = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hRun) == ERROR_SUCCESS) {
        RegDeleteValueW(hRun, L"WDC");
        RegCloseKey(hRun);
    }
}

// Автоматическая миграция старых установок (из медленного HKCU\Run в мгновенный Task Scheduler ONLOGON)
static void UpgradeLegacyAutostartIfPresent() {
    HKEY hRun = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &hRun) == ERROR_SUCCESS) {
        DWORD type = 0, size = 0;
        bool hasLegacy = (RegQueryValueExW(hRun, L"WDC", NULL, &type, NULL, &size) == ERROR_SUCCESS);
        RegCloseKey(hRun);
        if (hasLegacy) {
            RegisterInstantAutostartTask();
        }
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    // 0. Защита от аварийных диалогов CRT (Debug Error abort has been called)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, 0);
    _CrtSetReportMode(_CRT_ERROR, 0);
    _CrtSetReportMode(_CRT_WARN, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

    _set_invalid_parameter_handler([](const wchar_t* expression, const wchar_t* function, const wchar_t* file, unsigned int line, uintptr_t) {
        LOG_ERROR(L"CRT Invalid Parameter detected in " + std::wstring(function ? function : L"?") + L" (" + std::wstring(file ? file : L"?") + L":" + std::to_wstring(line) + L"): " + std::wstring(expression ? expression : L""));
    });

    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* ep) -> LONG {
        if (ep && ep->ExceptionRecord) {
            std::wstringstream ss;
            ss << L"Критическое исключение: 0x" << std::hex << ep->ExceptionRecord->ExceptionCode
               << L" по адресу: 0x" << ep->ExceptionRecord->ExceptionAddress;
            if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
                ss << L" (попытка " << (ep->ExceptionRecord->ExceptionInformation[0] == 0 ? L"чтения" : L"записи")
                   << L" адреса 0x" << (void*)ep->ExceptionRecord->ExceptionInformation[1] << L")";
            }
            HMODULE hMod = NULL;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCWSTR)ep->ExceptionRecord->ExceptionAddress, &hMod) && hMod) {
                wchar_t modPath[MAX_PATH] = { 0 };
                GetModuleFileNameW(hMod, modPath, MAX_PATH);
                ss << L" Модуль: " << modPath << L" База: 0x" << (void*)hMod
                   << L" Смещение: 0x" << ((uintptr_t)ep->ExceptionRecord->ExceptionAddress - (uintptr_t)hMod);
            }
            LOG_ERROR(ss.str());
        }
        TaskbarHost::Instance().RestoreWindowsTaskbar();
        return EXCEPTION_EXECUTE_HANDLER;
    });

    // 1. Включаем Per-Monitor V2 DPI awareness для сверхчёткой отрисовки на 4K/HiDPI экранах
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // 2. Инициализация WinRT Single-Threaded Apartment (STA) для главного GUI потока
    // КРИТИЧЕСКИ ВАЖНО: WebView2 (CreateCoreWebView2EnvironmentWithOptions) строго требует STA на UI потоке (иначе RPC_E_CHANGED_MODE)!
    // WinRT SMTC работает в отдельном фоновом MTA потоке в SystemMediaManager.
    try {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
    } catch (...) {
        LOG_WARN(L"Предупреждение: сбой инициализации WinRT STA апартамента.");
    }

    // 3. Инициализация GDI+ для кодирования иконок в PNG Base64
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    LOG_INFO(L"=== Запуск WDC (Windows Desktop Customizer) v1.0.0 от автора Sade ===");

    // Разбор аргументов командной строки
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool shouldOpenCreateOnStart = false;

    if (argv && argc > 1) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--register-menu") {
                ShellContextMenu::Instance().Register();
                LocalFree(argv);
                Gdiplus::GdiplusShutdown(gdiplusToken);
                try { winrt::uninit_apartment(); } catch (...) {}
                return 0;
            } else if (arg == L"--unregister-menu") {
                ShellContextMenu::Instance().Unregister();
                LocalFree(argv);
                Gdiplus::GdiplusShutdown(gdiplusToken);
                try { winrt::uninit_apartment(); } catch (...) {}
                return 0;
            } else if (arg == L"--install-autostart") {
                RegisterInstantAutostartTask();
                LocalFree(argv);
                Gdiplus::GdiplusShutdown(gdiplusToken);
                try { winrt::uninit_apartment(); } catch (...) {}
                return 0;
            } else if (arg == L"--remove-autostart") {
                RemoveInstantAutostartTask();
                LocalFree(argv);
                Gdiplus::GdiplusShutdown(gdiplusToken);
                try { winrt::uninit_apartment(); } catch (...) {}
                return 0;
            } else if (arg == L"--create") {
                shouldOpenCreateOnStart = true;
            }
        }
        LocalFree(argv);
    }

    // 4. Проверка единичного экземпляра через именованный мьютекс
    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Global\\WDC_App_Mutex_Sade");
    DWORD lastError = GetLastError();

    if (hMutex && lastError == ERROR_ALREADY_EXISTS) {
        // Экземпляр уже запущен!
        LOG_INFO(L"Обнаружен уже запущенный экземпляр WDC. Восстановление окна...");

        HWND hExistingWnd = FindWindowW(L"WDC_DesktopHostClass", NULL);
        if (hExistingWnd) {
            // Активируем существующий экземпляр и поднимаем все виджеты наверх
            PostMessageW(hExistingWnd, WM_WDC_RESTORE_ALL, 0, 0);
            if (shouldOpenCreateOnStart) {
                // Отправляем сигнал существующему экземпляру открыть диалог создания папки
                LOG_INFO(L"Отправка WM_WDC_CREATE_FOLDER в существующий экземпляр...");
                PostMessageW(hExistingWnd, WM_WDC_CREATE_FOLDER, 0, 0);
            }
            SetForegroundWindow(hExistingWnd);
        }

        CloseHandle(hMutex);
        Gdiplus::GdiplusShutdown(gdiplusToken);
        try { winrt::uninit_apartment(); } catch (...) {}
        return 0;
    }

    // 4.1. Временно повышаем приоритет процесса на время холодного старта (6 сек),
    // чтобы WDC и WebView2 получали CPU первыми при загрузке Windows, затем возвращаем Normal
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    std::thread([]() {
        Sleep(6000);
        SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
        // Сбрасываем неиспользуемые страницы памяти после холодного старта для экономии ОЗУ
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    }).detach();

    // 5. Фоновая регистрация контекстного меню, совместимости с Wallpaper Engine и миграция автозапуска
    // (НЕ блокируем главный поток — окна WebViewHost и TaskbarHost стартуют на 0-й миллисекунде!)
    std::thread([]() {
        if (!ShellContextMenu::Instance().IsRegistered()) {
            LOG_INFO(L"Первый запуск: автоматическая регистрация пункта контекстного меню...");
            ShellContextMenu::Instance().Register();
        }
        ConfigManager::EnsureWallpaperEngineCompatibility();
        UpgradeLegacyAutostartIfPresent();
    }).detach();

    // 6. Инициализация главного хоста WebView2 (единое прозрачное окно для папок и Dynamic Island)
    if (!WebViewHost::Instance().Initialize(hInstance, nCmdShow)) {
        LOG_ERROR(L"Не удалось инициализировать WebViewHost. Завершение работы.");
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
        }
        Gdiplus::GdiplusShutdown(gdiplusToken);
        try { winrt::uninit_apartment(); } catch (...) {}
        return 1;
    }

    HWND hHostWnd = WebViewHost::Instance().GetHWND();

    // 6.1. Инициализация кастомной панели задач (TaskbarHost, HWND_TOPMOST)
    TaskbarHost::Instance().Initialize(hInstance);

    // 7. Инициализация аудио и медиа менеджеров с маршалингом в окно хоста
    try {
        SystemVolumeManager::Instance().Initialize([hHostWnd](int vol, bool isMuted) {
            if (hHostWnd) {
                PostMessageW(hHostWnd, WM_WDC_VOLUME_NOTIFY, MAKEWPARAM(vol, isMuted ? 1 : 0), 0);
            }
        });
    } catch (...) {
        LOG_WARN(L"Сбой инициализации SystemVolumeManager.");
    }

    try {
        SystemMediaManager::Instance().Initialize([hHostWnd](const MediaTrackInfo&) {
            if (hHostWnd) {
                PostMessageW(hHostWnd, WM_WDC_MEDIA_NOTIFY, 0, 0);
            }
        });
    } catch (...) {
        LOG_WARN(L"Сбой инициализации SystemMediaManager.");
    }

    // Если был передан флаг --create при первом запуске, отложим открытие модалки до загрузки веб-интерфейса
    if (shouldOpenCreateOnStart) {
        SetTimer(hHostWnd, 1001, 800, [](HWND hWnd, UINT, UINT_PTR id, DWORD) {
            KillTimer(hWnd, id);
            WebViewHost::Instance().TriggerCreateFolderDialog();
        });
    }

    // 7.1. Глобальный хук перемещения и кликов мыши для мгновенного сквозного клика по рабочему столу
    static HHOOK g_hMouseHook = NULL;
    g_hMouseHook = SetWindowsHookExW(WH_MOUSE_LL, [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (nCode == HC_ACTION) {
            MSLLHOOKSTRUCT* pMouse = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
            if (pMouse) {
                POINT pt = pMouse->pt;
                TaskbarHost::Instance().UpdateTransparentState(pt);
                WebViewHost::Instance().UpdateTransparentState(pt);
            }
        }
        return CallNextHookEx(g_hMouseHook, nCode, wParam, lParam);
    }, GetModuleHandleW(NULL), 0);

    if (g_hMouseHook) {
        LOG_INFO(L"Глобальный хук мыши WH_MOUSE_LL успешно установлен.");
    } else {
        LOG_WARN(L"Хук мыши WH_MOUSE_LL не установлен (err=" + std::to_wstring(GetLastError()) + L"). Будет использоваться аппаратный опрос 25 мс.");
    }

    // 7.2. Глобальный хук клавиатуры WH_KEYBOARD_LL для открытия Центра управления по настраиваемой клавише (по умолчанию Right Shift)
    static HHOOK g_hKeyboardHook = NULL;
    static HWND g_hMainHostWnd = NULL;
    static bool g_ccKeyDown = false;
    static bool g_otherKeyDuringCcKey = false;
    static UINT g_ccPressedVk = 0;
    g_hMainHostWnd = hHostWnd;

    g_hKeyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (nCode == HC_ACTION) {
            KBDLLHOOKSTRUCT* kb = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
            if (kb) {
                // Во время записи нового бинда в GUI не перехватываем открытие/закрытие
                if (WebViewHost::Instance().IsCapturingControlCenterHotkey()) {
                    g_ccKeyDown = false;
                    g_otherKeyDuringCcKey = false;
                    g_ccPressedVk = 0;
                    return CallNextHookEx(g_hKeyboardHook, nCode, wParam, lParam);
                }

                const UINT targetVk = WebViewHost::Instance().GetControlCenterHotkeyVk();
                if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                    if (kb->vkCode == targetVk) {
                        if (!g_ccKeyDown) {
                            g_ccKeyDown = true;
                            g_otherKeyDuringCcKey = false;
                            g_ccPressedVk = targetVk;
                        }
                    } else if (g_ccKeyDown) {
                        g_otherKeyDuringCcKey = true;
                    }
                } else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                    if (g_ccKeyDown && kb->vkCode == g_ccPressedVk) {
                        if (!g_otherKeyDuringCcKey && g_hMainHostWnd && IsWindow(g_hMainHostWnd)) {
                            PostMessageW(g_hMainHostWnd, WM_WDC_TOGGLE_CONTROL_CENTER, 0, 0);
                        }
                        g_ccKeyDown = false;
                        g_otherKeyDuringCcKey = false;
                        g_ccPressedVk = 0;
                    }
                }
            }
        }
        return CallNextHookEx(g_hKeyboardHook, nCode, wParam, lParam);
    }, GetModuleHandleW(NULL), 0);

    // 8. Главный цикл сообщений Windows
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_hMouseHook) {
        UnhookWindowsHookEx(g_hMouseHook);
        g_hMouseHook = NULL;
    }
    if (g_hKeyboardHook) {
        UnhookWindowsHookEx(g_hKeyboardHook);
        g_hKeyboardHook = NULL;
    }

    LOG_INFO(L"Завершение работы WDC...");

    // 9. Очистка ресурсов
    TaskbarHost::Instance().Shutdown();
    SystemVolumeManager::Instance().Shutdown();
    SystemMediaManager::Instance().Shutdown();
    WebViewHost::Instance().Shutdown();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    try { winrt::uninit_apartment(); } catch (...) {}

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }

    return 0;
}
