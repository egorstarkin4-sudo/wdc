#include "ShortcutScanner.h"
#include "Logger.h"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <sstream>
#include <algorithm>
#include <filesystem>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")

using json = nlohmann::json;

// Вспомогательная таблица символов Base64
static const char s_base64Chars[] = 
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    "abcdefghijklmnopqrstuvwxyz"
    "0123456789+/";

std::string ShortcutScanner::Base64Encode(const unsigned char* data, size_t length) {
    std::string ret;
    int i = 0;
    unsigned char char_array_3[3];
    unsigned char char_array_4[4];

    while (length--) {
        char_array_3[i++] = *(data++);
        if (i == 3) {
            char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
            char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
            char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
            char_array_4[3] = char_array_3[2] & 0x3f;

            for (i = 0; i < 4; i++) ret += s_base64Chars[char_array_4[i]];
            i = 0;
        }
    }

    if (i) {
        for (int j = i; j < 3; j++) char_array_3[j] = '\0';

        char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
        char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
        char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);

        for (int j = 0; j < i + 1; j++) ret += s_base64Chars[char_array_4[j]];
        while ((i++ < 3)) ret += '=';
    }

    return ret;
}

int ShortcutScanner::GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0;
    UINT size = 0;

    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;

    std::vector<BYTE> buffer(size);
    auto pImageCodecInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());

    Gdiplus::GetImageEncoders(num, size, pImageCodecInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            return j;
        }
    }
    return -1;
}

std::wstring ShortcutScanner::HBitmapToBase64Png(HBITMAP hBmp) {
    if (!hBmp) return L"";

    BITMAP bm = { 0 };
    if (!GetObjectW(hBmp, sizeof(BITMAP), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return L"";
    }

    int w = bm.bmWidth;
    int h = bm.bmHeight;

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<BYTE> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    HDC hdc = GetDC(NULL);
    int lines = GetDIBits(hdc, hBmp, 0, h, pixels.data(), &bmi, DIB_RGB_COLORS);
    ReleaseDC(NULL, hdc);
    if (lines == 0) return L"";

    // Проверяем, есть ли реальная альфа-составляющая (иначе выставляем 255)
    bool hasAlpha = false;
    for (size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] != 0) {
            hasAlpha = true;
            break;
        }
    }
    if (!hasAlpha) {
        for (size_t i = 3; i < pixels.size(); i += 4) {
            pixels[i] = 255;
        }
    }

    Gdiplus::Bitmap bitmap(w, h, w * 4, PixelFormat32bppPARGB, pixels.data());
    if (bitmap.GetLastStatus() != Gdiplus::Ok) {
        return L"";
    }

    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &pStream))) {
        return L"";
    }

    CLSID pngClsid;
    if (GetEncoderClsid(L"image/png", &pngClsid) < 0) {
        pStream->Release();
        return L"";
    }

    if (bitmap.Save(pStream, &pngClsid, NULL) != Gdiplus::Ok) {
        pStream->Release();
        return L"";
    }

    HGLOBAL hGlobal = NULL;
    if (FAILED(GetHGlobalFromStream(pStream, &hGlobal)) || !hGlobal) {
        pStream->Release();
        return L"";
    }

    SIZE_T streamSize = GlobalSize(hGlobal);
    void* pData = GlobalLock(hGlobal);
    if (!pData) {
        pStream->Release();
        return L"";
    }

    std::string base64 = Base64Encode(static_cast<const unsigned char*>(pData), streamSize);
    GlobalUnlock(hGlobal);
    pStream->Release();

    std::string dataUrl = "data:image/png;base64," + base64;
    return ConfigManager::Utf8ToWString(dataUrl);
}

std::wstring ShortcutScanner::ExtractHighResIconBase64(const std::wstring& filePath) {
    if (filePath.empty() || !PathFileExistsW(filePath.c_str())) return L"";

    std::wstring ext;
    try {
        ext = std::filesystem::path(filePath).extension().wstring();
    } catch (...) {
        ext = PathFindExtensionW(filePath.c_str());
    }
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

    std::wstring iconSource = filePath;
    int iconIndex = 0;

    // 1. Для ярлыков .lnk извлекаем реальный источник иконки (без наложения стрелки ярлыка)
    if (ext == L".lnk") {
        IShellLinkW* pShellLink = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&pShellLink))) {
            IPersistFile* pPersistFile = nullptr;
            if (SUCCEEDED(pShellLink->QueryInterface(IID_IPersistFile, (void**)&pPersistFile))) {
                if (SUCCEEDED(pPersistFile->Load(filePath.c_str(), STGM_READ))) {
                    WCHAR iconLoc[MAX_PATH] = { 0 };
                    int idx = 0;
                    if (SUCCEEDED(pShellLink->GetIconLocation(iconLoc, MAX_PATH, &idx)) && iconLoc[0] != L'\0') {
                        WCHAR expanded[MAX_PATH] = { 0 };
                        ExpandEnvironmentStringsW(iconLoc, expanded, MAX_PATH);
                        if (PathFileExistsW(expanded)) {
                            iconSource = expanded;
                            iconIndex = idx;
                        }
                    }
                    if (iconSource == filePath) {
                        WCHAR targetBuf[MAX_PATH] = { 0 };
                        if (SUCCEEDED(pShellLink->GetPath(targetBuf, MAX_PATH, NULL, SLGP_UNCPRIORITY)) && targetBuf[0] != L'\0') {
                            if (PathFileExistsW(targetBuf)) {
                                iconSource = targetBuf;
                                iconIndex = 0;
                            }
                        }
                    }
                }
                pPersistFile->Release();
            }
            pShellLink->Release();
        }
    } else if (ext == L".url") {
        WCHAR iconFile[MAX_PATH] = { 0 };
        GetPrivateProfileStringW(L"InternetShortcut", L"IconFile", L"", iconFile, MAX_PATH, filePath.c_str());
        if (iconFile[0] != L'\0' && PathFileExistsW(iconFile)) {
            iconSource = iconFile;
            iconIndex = GetPrivateProfileIntW(L"InternetShortcut", L"IconIndex", 0, filePath.c_str());
        }
    }

    // 2. Если задан конкретный индекс иконки в файле (.exe/.dll/.ico) — извлекаем напрямую в 128x128
    if (iconIndex != 0 && PathFileExistsW(iconSource.c_str())) {
        HICON hIcon = NULL;
        UINT extracted = PrivateExtractIconsW(iconSource.c_str(), iconIndex, 128, 128, &hIcon, NULL, 1, 0);
        if (extracted > 0 && hIcon) {
            std::wstring res = IconToBase64Png(hIcon);
            DestroyIcon(hIcon);
            if (!res.empty()) return res;
        }
    }

    // 3. Для реального файла (не .lnk) используем IShellItemImageFactory 128x128 (чёткая HD-иконка без стрелки)
    if (iconSource != filePath || ext != L".lnk") {
        IShellItem* pItem = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(iconSource.c_str(), NULL, IID_PPV_ARGS(&pItem))) && pItem) {
            IShellItemImageFactory* pFactory = nullptr;
            if (SUCCEEDED(pItem->QueryInterface(IID_PPV_ARGS(&pFactory))) && pFactory) {
                HBITMAP hBmp = NULL;
                SIZE sz = { 128, 128 };
                if (SUCCEEDED(pFactory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hBmp)) && hBmp) {
                    std::wstring res = HBitmapToBase64Png(hBmp);
                    DeleteObject(hBmp);
                    pFactory->Release();
                    pItem->Release();
                    if (!res.empty()) return res;
                }
                pFactory->Release();
            }
            pItem->Release();
        }
    }

    // 4. Резервный путь через системный SHIL_JUMBO (256x256) с ILD_TRANSPARENT (гарантированно БЕЗ стрелки ярлыка!)
    SHFILEINFOW sfi = { 0 };
    if (SHGetFileInfoW(iconSource.c_str(), 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX)) {
        IImageList* pImgList = nullptr;
        if (SUCCEEDED(SHGetImageList(SHIL_JUMBO, IID_PPV_ARGS(&pImgList))) && pImgList) {
            HICON hIcon = NULL;
            if (SUCCEEDED(pImgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon)) && hIcon) {
                std::wstring res = IconToBase64Png(hIcon);
                DestroyIcon(hIcon);
                pImgList->Release();
                if (!res.empty()) return res;
            }
            pImgList->Release();
        }
    }

    // 5. Последний фолбэк
    SHFILEINFOW sfiFallback = { 0 };
    if (SHGetFileInfoW(iconSource.c_str(), 0, &sfiFallback, sizeof(sfiFallback), SHGFI_ICON | SHGFI_LARGEICON) && sfiFallback.hIcon) {
        std::wstring res = IconToBase64Png(sfiFallback.hIcon);
        DestroyIcon(sfiFallback.hIcon);
        return res;
    }

    return L"";
}

std::wstring ShortcutScanner::IconToBase64Png(HICON hIcon) {
    if (!hIcon) return L"";

    // Инициализация объекта Gdiplus::Bitmap из HICON
    Gdiplus::Bitmap bitmap(hIcon);
    if (bitmap.GetLastStatus() != Gdiplus::Ok) {
        return L"";
    }

    // Создаём поток памяти IStream
    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &pStream))) {
        return L"";
    }

    // Получаем CLSID для формата PNG
    CLSID pngClsid;
    if (GetEncoderClsid(L"image/png", &pngClsid) < 0) {
        pStream->Release();
        return L"";
    }

    // Сохраняем изображение в поток в формате PNG
    if (bitmap.Save(pStream, &pngClsid, NULL) != Gdiplus::Ok) {
        pStream->Release();
        return L"";
    }

    // Считываем HGLOBAL из потока
    HGLOBAL hGlobal = NULL;
    if (FAILED(GetHGlobalFromStream(pStream, &hGlobal)) || !hGlobal) {
        pStream->Release();
        return L"";
    }

    SIZE_T streamSize = GlobalSize(hGlobal);
    void* pData = GlobalLock(hGlobal);
    if (!pData) {
        pStream->Release();
        return L"";
    }

    std::string base64 = Base64Encode(static_cast<const unsigned char*>(pData), streamSize);
    GlobalUnlock(hGlobal);
    pStream->Release();

    std::string dataUrl = "data:image/png;base64," + base64;
    return ConfigManager::Utf8ToWString(dataUrl);
}

bool ShortcutScanner::ResolveShellLink(const std::wstring& lnkPath, std::wstring& outTarget, std::wstring& outArgs, std::wstring& outWorkingDir) {
    IShellLinkW* pShellLink = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&pShellLink);
    if (FAILED(hr)) return false;

    IPersistFile* pPersistFile = nullptr;
    hr = pShellLink->QueryInterface(IID_IPersistFile, (void**)&pPersistFile);
    if (SUCCEEDED(hr)) {
        hr = pPersistFile->Load(lnkPath.c_str(), STGM_READ);
        if (SUCCEEDED(hr)) {
            // Разрешаем путь к цели ярлыка
            WCHAR targetBuf[MAX_PATH] = { 0 };
            pShellLink->GetPath(targetBuf, MAX_PATH, NULL, SLGP_UNCPRIORITY);
            outTarget = targetBuf;

            // Аргументы
            WCHAR argsBuf[1024] = { 0 };
            pShellLink->GetArguments(argsBuf, 1024);
            outArgs = argsBuf;

            // Рабочая директория
            WCHAR dirBuf[MAX_PATH] = { 0 };
            pShellLink->GetWorkingDirectory(dirBuf, MAX_PATH);
            outWorkingDir = dirBuf;
        }
        pPersistFile->Release();
    }
    pShellLink->Release();
    return SUCCEEDED(hr);
}

ProgramItem ShortcutScanner::ExtractItemInfo(const std::wstring& filePath) {
    std::wstring actualPath = filePath;
    if (!PathFileExistsW(actualPath.c_str())) {
        // Проверяем, возможно передан только файл (например, "Soundpad.lnk" или "Soundpad")
        std::wstring searchName = PathFindFileNameW(filePath.c_str());

        // 1. Проверяем напрямую в пользовательском и общем каталоге Desktop
        PWSTR userDesktop = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, NULL, &userDesktop))) {
            std::wstring try1 = std::wstring(userDesktop) + L"\\" + searchName;
            std::wstring try2 = try1 + L".lnk";
            if (PathFileExistsW(try1.c_str())) actualPath = try1;
            else if (PathFileExistsW(try2.c_str())) actualPath = try2;
            CoTaskMemFree(userDesktop);
        }

        if (!PathFileExistsW(actualPath.c_str())) {
            PWSTR publicDesktop = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_PublicDesktop, 0, NULL, &publicDesktop))) {
                std::wstring try1 = std::wstring(publicDesktop) + L"\\" + searchName;
                std::wstring try2 = try1 + L".lnk";
                if (PathFileExistsW(try1.c_str())) actualPath = try1;
                else if (PathFileExistsW(try2.c_str())) actualPath = try2;
                CoTaskMemFree(publicDesktop);
            }
        }

        // 2. Если не найден прямо по пути, сопоставляем по списку всех ярлыков рабочего стола
        if (!PathFileExistsW(actualPath.c_str())) {
            auto allDesktop = ScanDesktopShortcuts();
            for (const auto& dItem : allDesktop) {
                std::wstring dFileName = PathFindFileNameW(dItem.path.c_str());
                if (_wcsicmp(dFileName.c_str(), searchName.c_str()) == 0 ||
                    _wcsicmp(dItem.name.c_str(), searchName.c_str()) == 0 ||
                    _wcsicmp((dItem.name + L".lnk").c_str(), searchName.c_str()) == 0) {
                    actualPath = dItem.path;
                    break;
                }
            }
        }
    }

    ProgramItem item;
    item.path = actualPath;

    // Безопасное извлечение имени файла без расширения
    try {
        std::filesystem::path p(actualPath);
        item.name = p.stem().wstring();
    } catch (...) {
        item.name = PathFindFileNameW(actualPath.c_str());
    }

    // Генерируем уникальный ID
    item.id = L"item_" + std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(rand() % 10000);

    // Если это ярлык .lnk, разрешаем его параметры
    std::wstring ext;
    try {
        std::filesystem::path p(actualPath);
        ext = p.extension().wstring();
    } catch (...) {
        ext = PathFindExtensionW(actualPath.c_str());
    }
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

    if (ext == L".lnk") {
        ResolveShellLink(actualPath, item.target, item.arguments, item.workingDir);
    } else {
        item.target = actualPath;
    }

    // Извлекаем чёткую HD-иконку (128x128) без значка стрелки ярлыка
    item.iconData = ExtractHighResIconBase64(actualPath);

    return item;
}

void ShortcutScanner::ScanDirectory(const std::wstring& dirPath, std::vector<ProgramItem>& results) {
    std::wstring searchPattern = dirPath + L"\\*.*";
    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &findData);

    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue; // Пропускаем поддиректории
        }

        std::wstring fileName = findData.cFileName;
        std::wstring ext = PathFindExtensionW(fileName.c_str());
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

        // Сканируем ярлыки (.lnk), интернет-ярлыки (.url) и исполняемые файлы (.exe)
        if (ext == L".lnk" || ext == L".url" || ext == L".exe") {
            std::wstring fullPath = dirPath + L"\\" + fileName;
            ProgramItem item = ExtractItemInfo(fullPath);
            if (!item.name.empty()) {
                results.push_back(item);
            }
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);
}

std::vector<ProgramItem> ShortcutScanner::ScanDesktopShortcuts() {
    std::vector<ProgramItem> items;

    // 1. Рабочий стол текущего пользователя
    PWSTR userDesktop = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, NULL, &userDesktop))) {
        ScanDirectory(userDesktop, items);
        CoTaskMemFree(userDesktop);
    }

    // 2. Общий рабочий стол (Public Desktop)
    PWSTR publicDesktop = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_PublicDesktop, 0, NULL, &publicDesktop))) {
        ScanDirectory(publicDesktop, items);
        CoTaskMemFree(publicDesktop);
    }

    // 3. Программы меню Пуск (ProgramData) для большего удобства
    PWSTR commonPrograms = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_CommonPrograms, 0, NULL, &commonPrograms))) {
        // Сканируем верхний уровень общих программ
        ScanDirectory(commonPrograms, items);
        CoTaskMemFree(commonPrograms);
    }

    LOG_INFO(L"Успешно просканировано ярлыков: " + std::to_wstring(items.size()));
    return items;
}

std::string ShortcutScanner::ScanDesktopShortcutsJson() {
    auto items = ScanDesktopShortcuts();
    json arr = json::array();

    for (const auto& it : items) {
        json obj;
        obj["id"] = ConfigManager::WStringToUtf8(it.id);
        obj["name"] = ConfigManager::WStringToUtf8(it.name);
        obj["path"] = ConfigManager::WStringToUtf8(it.path);
        obj["target"] = ConfigManager::WStringToUtf8(it.target);
        obj["iconData"] = ConfigManager::WStringToUtf8(it.iconData);
        obj["arguments"] = ConfigManager::WStringToUtf8(it.arguments);
        obj["workingDir"] = ConfigManager::WStringToUtf8(it.workingDir);
        arr.push_back(obj);
    }

    return arr.dump();
}
