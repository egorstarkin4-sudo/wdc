#pragma once
#include <windows.h>
#include <string>

/**
 * @class ProgramLauncher
 * @brief Безопасный запуск исполняемых файлов, ярлыков и ссылок через ShellExecuteExW.
 */
class ProgramLauncher {
public:
    static ProgramLauncher& Instance() {
        static ProgramLauncher instance;
        return instance;
    }

    // Запуск программы
    bool Launch(const std::wstring& path, const std::wstring& arguments = L"", const std::wstring& workingDir = L"", bool runAsAdmin = false);

    // Запуск из UTF-8 путей (из JSON сообщений фронтенда)
    bool LaunchUtf8(const std::string& pathUtf8, const std::string& argsUtf8 = "", bool runAsAdmin = false);

    // Открыть файл или папку в проводнике (Show in Explorer)
    bool OpenInExplorer(const std::wstring& path);

private:
    ProgramLauncher() = default;
};
