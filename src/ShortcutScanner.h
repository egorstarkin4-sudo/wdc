#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "ConfigManager.h"

/**
 * @class ShortcutScanner
 * @brief Сканирует ярлыки рабочего стола и преобразует иконки Windows в base64 PNG data-url.
 */
class ShortcutScanner {
public:
    static ShortcutScanner& Instance() {
        static ShortcutScanner instance;
        return instance;
    }

    // Сканирует ярлыки с рабочего стола пользователя и общего рабочего стола
    std::vector<ProgramItem> ScanDesktopShortcuts();

    // Сканирует и возвращает JSON-строку для передачи во фронтенд через WebMessage
    std::string ScanDesktopShortcutsJson();

    // Извлекает информацию и иконку из произвольного файла (.lnk, .exe, .url и др.)
    ProgramItem ExtractItemInfo(const std::wstring& filePath);

    // Извлекает качественную HD-иконку (128x128) без стрелки ярлыка в формате Base64 PNG
    std::wstring ExtractHighResIconBase64(const std::wstring& filePath);

    // Вспомогательный метод конвертации HICON / HBITMAP в Base64 PNG строку (data:image/png;base64,...)
    static std::wstring IconToBase64Png(HICON hIcon);
    static std::wstring HBitmapToBase64Png(HBITMAP hBmp);

    // Кодирование бинарных данных в строку Base64
    static std::string Base64Encode(const unsigned char* data, size_t length);

private:
    ShortcutScanner() = default;

    void ScanDirectory(const std::wstring& dirPath, std::vector<ProgramItem>& results);
    bool ResolveShellLink(const std::wstring& lnkPath, std::wstring& outTarget, std::wstring& outArgs, std::wstring& outWorkingDir);
    static int GetEncoderClsid(const WCHAR* format, CLSID* pClsid);
};
