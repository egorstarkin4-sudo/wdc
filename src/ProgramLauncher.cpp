#include "ProgramLauncher.h"
#include "ConfigManager.h"
#include "Logger.h"
#include <shlwapi.h>
#include <shellapi.h>
#include <filesystem>

bool ProgramLauncher::Launch(const std::wstring& path, const std::wstring& arguments, const std::wstring& workingDir, bool runAsAdmin) {
    if (path.empty()) {
        LOG_WARN(L"Попытка запуска программы с пустым путём.");
        return false;
    }

    std::wstring effectiveWorkingDir = workingDir;
    if (effectiveWorkingDir.empty()) {
        try {
            std::filesystem::path p(path);
            if (p.has_parent_path()) {
                effectiveWorkingDir = p.parent_path().wstring();
            }
        } catch (...) {}
    }

    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_DOENVSUBST;
    sei.lpVerb = runAsAdmin ? L"runas" : L"open";
    sei.lpFile = path.c_str();
    sei.lpParameters = arguments.empty() ? NULL : arguments.c_str();
    sei.lpDirectory = effectiveWorkingDir.empty() ? NULL : effectiveWorkingDir.c_str();
    sei.nShow = SW_SHOWNORMAL;

    LOG_INFO(L"Запуск программы: " + path + (arguments.empty() ? L"" : L" [args: " + arguments + L"]"));

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        LOG_ERROR(L"Ошибка ShellExecuteExW для '" + path + L"', код ошибки: " + std::to_wstring(err));
        return false;
    }

    LOG_INFO(L"Программа успешно запущена: " + path);
    return true;
}

bool ProgramLauncher::LaunchUtf8(const std::string& pathUtf8, const std::string& argsUtf8, bool runAsAdmin) {
    std::wstring path = ConfigManager::Utf8ToWString(pathUtf8);
    std::wstring args = ConfigManager::Utf8ToWString(argsUtf8);
    return Launch(path, args, L"", runAsAdmin);
}

bool ProgramLauncher::OpenInExplorer(const std::wstring& path) {
    if (path.empty()) return false;
    std::wstring params = L"/select,\"" + path + L"\"";
    HINSTANCE hInst = ShellExecuteW(NULL, L"open", L"explorer.exe", params.c_str(), NULL, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(hInst) > 32;
}
