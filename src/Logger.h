#pragma once
#include <windows.h>
#include <string>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <mutex>
#include <shlobj.h>

/**
 * @file Logger.h
 * @brief Потокобезопасная система логирования для WDC.
 * Логи пишутся в файл %APPDATA%\WDC\wdc.log и дублируются в OutputDebugStringW.
 */
class Logger {
public:
    enum class Level {
        Info,
        Warning,
        Error
    };

    static Logger& Instance() {
        static Logger instance;
        return instance;
    }

    void Log(Level level, const std::wstring& message) {
        std::lock_guard<std::mutex> lock(m_mutex);

        std::wstring levelStr;
        switch (level) {
        case Level::Info:    levelStr = L"INFO"; break;
        case Level::Warning: levelStr = L"WARN"; break;
        case Level::Error:   levelStr = L"ERROR"; break;
        }

        // Текущее локальное время
        auto now = std::chrono::system_clock::now();
        auto in_time_t = std::chrono::system_clock::to_time_t(now);
        tm buf;
        localtime_s(&buf, &in_time_t);

        std::wstringstream ss;
        ss << L"[" << std::put_time(&buf, L"%Y-%m-%d %H:%M:%S") << L"] "
           << L"[" << levelStr << L"] "
           << message << L"\n";

        std::wstring line = ss.str();

        // Вывод в OutputDebugString (видно в отладчике VS)
        OutputDebugStringW(line.c_str());

        // Запись в файл wdc.log в кодировке UTF-8
        if (EnsureLogDirectory()) {
            int utf8Size = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), NULL, 0, NULL, NULL);
            if (utf8Size > 0) {
                std::string utf8Line(utf8Size, 0);
                WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), &utf8Line[0], utf8Size, NULL, NULL);

                std::ofstream logFile(m_logFilePath, std::ios::app | std::ios::binary);
                if (logFile.is_open()) {
                    logFile.write(utf8Line.data(), utf8Line.size());
                    logFile.flush();
                }
            }
        }
    }

    std::wstring GetLogFilePath() const {
        return m_logFilePath;
    }

private:
    Logger() {
        InitLogPath();
    }

    void InitLogPath() {
        PWSTR appDataPath = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &appDataPath))) {
            m_logDirectory = std::wstring(appDataPath) + L"\\WDC";
            m_logFilePath = m_logDirectory + L"\\wdc.log";
            CoTaskMemFree(appDataPath);
        } else {
            m_logDirectory = L".";
            m_logFilePath = L"wdc.log";
        }
    }

    bool EnsureLogDirectory() {
        if (CreateDirectoryW(m_logDirectory.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS) {
            return true;
        }
        return false;
    }

    std::wstring m_logDirectory;
    std::wstring m_logFilePath;
    std::mutex m_mutex;
};

#define LOG_INFO(msg)  Logger::Instance().Log(Logger::Level::Info, msg)
#define LOG_WARN(msg)  Logger::Instance().Log(Logger::Level::Warning, msg)
#define LOG_ERROR(msg) Logger::Instance().Log(Logger::Level::Error, msg)
