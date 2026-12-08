#include "ShellContextMenu.h"
#include "Logger.h"
#include <shlobj.h>

std::wstring ShellContextMenu::GetCurrentExecutablePath() {
    WCHAR path[MAX_PATH] = { 0 };
    GetModuleFileNameW(NULL, path, MAX_PATH);
    return path;
}

bool ShellContextMenu::SetRegistryValue(HKEY hRoot, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& data) {
    HKEY hKey = NULL;
    LSTATUS status = RegCreateKeyExW(
        hRoot,
        subKey.c_str(),
        0,
        NULL,
        REG_OPTION_NON_VOLATILE,
        KEY_WRITE,
        NULL,
        &hKey,
        NULL
    );

    if (status != ERROR_SUCCESS) {
        LOG_ERROR(L"Не удалось создать/открыть ключ реестра: " + subKey + L", ошибка: " + std::to_wstring(status));
        return false;
    }

    status = RegSetValueExW(
        hKey,
        valueName.empty() ? NULL : valueName.c_str(),
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(data.c_str()),
        static_cast<DWORD>((data.size() + 1) * sizeof(WCHAR))
    );

    RegCloseKey(hKey);

    if (status != ERROR_SUCCESS) {
        LOG_ERROR(L"Не удалось записать значение '" + valueName + L"' в ключ реестра: " + subKey);
        return false;
    }

    return true;
}

bool ShellContextMenu::DeleteRegistryKey(HKEY hRoot, const std::wstring& subKey) {
    LSTATUS status = RegDeleteTreeW(hRoot, subKey.c_str());
    return (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND);
}

bool ShellContextMenu::Register() {
    std::wstring exePath = GetCurrentExecutablePath();
    std::wstring menuTitle = L"Создать красивую папку (WDC)";
    std::wstring commandStr = L"\"" + exePath + L"\" --create";
    std::wstring iconStr = L"\"" + exePath + L"\",0";

    LOG_INFO(L"Регистрация контекстного меню для WDC...");

    // 1. DesktopBackground\Shell\WDC (клик по чистому рабочему столу)
    const std::wstring baseKey1 = L"Software\\Classes\\DesktopBackground\\Shell\\WDC";
    const std::wstring cmdKey1 = baseKey1 + L"\\command";

    bool ok1 = SetRegistryValue(HKEY_CURRENT_USER, baseKey1, L"", menuTitle) &&
               SetRegistryValue(HKEY_CURRENT_USER, baseKey1, L"MUIVerb", menuTitle) &&
               SetRegistryValue(HKEY_CURRENT_USER, baseKey1, L"Icon", iconStr) &&
               SetRegistryValue(HKEY_CURRENT_USER, cmdKey1, L"", commandStr);

    // 2. Directory\Background\shell\WDC (клик по фону проводника)
    const std::wstring baseKey2 = L"Software\\Classes\\Directory\\Background\\shell\\WDC";
    const std::wstring cmdKey2 = baseKey2 + L"\\command";

    bool ok2 = SetRegistryValue(HKEY_CURRENT_USER, baseKey2, L"", menuTitle) &&
               SetRegistryValue(HKEY_CURRENT_USER, baseKey2, L"MUIVerb", menuTitle) &&
               SetRegistryValue(HKEY_CURRENT_USER, baseKey2, L"Icon", iconStr) &&
               SetRegistryValue(HKEY_CURRENT_USER, cmdKey2, L"", commandStr);

    // 3. Современное меню Windows 11: ПКМ -> Создать -> Красивую папку (WDC)
    const std::wstring extKey = L"Software\\Classes\\.wdcfolder";
    const std::wstring shellNewKey = extKey + L"\\ShellNew";
    const std::wstring progIdKey = L"Software\\Classes\\WDC.Folder";
    const std::wstring progIdIconKey = progIdKey + L"\\DefaultIcon";
    const std::wstring progIdCmdKey = progIdKey + L"\\shell\\open\\command";

    bool ok3 = SetRegistryValue(HKEY_CURRENT_USER, extKey, L"", L"WDC.Folder") &&
               SetRegistryValue(HKEY_CURRENT_USER, shellNewKey, L"Command", commandStr) &&
               SetRegistryValue(HKEY_CURRENT_USER, shellNewKey, L"IconPath", iconStr) &&
               SetRegistryValue(HKEY_CURRENT_USER, progIdKey, L"", L"Красивую папку (WDC)") &&
               SetRegistryValue(HKEY_CURRENT_USER, progIdIconKey, L"", iconStr) &&
               SetRegistryValue(HKEY_CURRENT_USER, progIdCmdKey, L"", commandStr);

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);

    if (ok1 && ok2 && ok3) {
        LOG_INFO(L"Контекстное меню (включая подменю 'Создать' Windows 11) успешно зарегистрировано в реестре HKCU.");
        return true;
    } else {
        LOG_ERROR(L"Ошибка при регистрации контекстного меню.");
        return false;
    }
}

bool ShellContextMenu::Unregister() {
    LOG_INFO(L"Удаление контекстного меню WDC из реестра...");
    bool ok1 = DeleteRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\DesktopBackground\\Shell\\WDC");
    bool ok2 = DeleteRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\Directory\\Background\\shell\\WDC");
    bool ok3 = DeleteRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\.wdcfolder");
    bool ok4 = DeleteRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\WDC.Folder");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return ok1 && ok2 && ok3 && ok4;
}

bool ShellContextMenu::IsRegistered() {
    HKEY hKey1 = NULL;
    HKEY hKey2 = NULL;
    LSTATUS status1 = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Classes\\DesktopBackground\\Shell\\WDC\\command",
        0,
        KEY_READ,
        &hKey1
    );
    LSTATUS status2 = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Classes\\.wdcfolder\\ShellNew",
        0,
        KEY_READ,
        &hKey2
    );

    if (hKey1) RegCloseKey(hKey1);
    if (hKey2) RegCloseKey(hKey2);

    return (status1 == ERROR_SUCCESS && status2 == ERROR_SUCCESS);
}
