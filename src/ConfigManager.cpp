#include "ConfigManager.h"
#include "Logger.h"
#include <windows.h>
#include <shlobj.h>
#include <fstream>

using json = nlohmann::json;

ConfigManager::ConfigManager() {
    InitPaths();
}

void ConfigManager::InitPaths() {
    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &appDataPath))) {
        m_appDataDir = std::wstring(appDataPath) + L"\\WDC";
        m_configFilePath = m_appDataDir + L"\\folders.json";
        m_widgetsFilePath = m_appDataDir + L"\\widgets.json";
        m_taskbarFilePath = m_appDataDir + L"\\taskbar.json";
        CoTaskMemFree(appDataPath);
    } else {
        m_appDataDir = L".";
        m_configFilePath = L"folders.json";
        m_widgetsFilePath = L"widgets.json";
        m_taskbarFilePath = L"taskbar.json";
    }

    CreateDirectoryW(m_appDataDir.c_str(), NULL);
}

std::string ConfigManager::WStringToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return std::string();
    int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string str(sizeNeeded, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &str[0], sizeNeeded, NULL, NULL);
    return str;
}

std::wstring ConfigManager::Utf8ToWString(const std::string& str) {
    if (str.empty()) return std::wstring();
    int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
    std::wstring wstr(sizeNeeded, 0);
    MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstr[0], sizeNeeded);
    return wstr;
}

std::string ConfigManager::GenerateDefaultJson() {
    json root;
    root["version"] = "1.0.0";
    root["author"] = "Sade";
    root["settings"] = {
        {"theme", "auto"},
        {"blurStrength", 30},
        {"gridSize", "3x3"},
        {"islandThemeColor", "#007AFF"}
    };

    // Начальные примеры умных папок для демонстрации
    root["folders"] = json::array({
        {
            {"id", "folder_games"},
            {"name", "Игры & Развлечения"},
            {"icon", "gamepad"},
            {"x", 80},
            {"y", 80},
            {"items", json::array()}
        },
        {
            {"id", "folder_tools"},
            {"name", "Утилиты & Система"},
            {"icon", "tool"},
            {"x", 220},
            {"y", 80},
            {"items", json::array()}
        }
    });

    return root.dump(4);
}

std::string ConfigManager::LoadRawJson() {
    std::ifstream file(m_configFilePath, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        LOG_INFO(L"Конфигурация не найдена. Создаётся конфигурация по умолчанию.");
        std::string defaultJson = GenerateDefaultJson();
        SaveRawJson(defaultJson);
        return defaultJson;
    }

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    return content;
}

bool ConfigManager::SaveRawJson(const std::string& jsonString) {
    std::ofstream file(m_configFilePath, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!file.is_open()) {
        LOG_ERROR(L"Не удалось открыть файл конфигурации для записи: " + m_configFilePath);
        return false;
    }

    file.write(jsonString.data(), jsonString.size());
    file.close();
    LOG_INFO(L"Конфигурация успешно сохранена в " + m_configFilePath);
    return true;
}

bool ConfigManager::LoadConfig(AppConfig& outConfig) {
    try {
        std::string rawJson = LoadRawJson();
        json j = json::parse(rawJson);

        outConfig.folders.clear();
        if (j.contains("settings")) {
            auto& s = j["settings"];
            if (s.contains("theme") && s["theme"].is_string()) {
                outConfig.theme = Utf8ToWString(s["theme"].get<std::string>());
            }
            if (s.contains("blurStrength") && s["blurStrength"].is_number()) {
                outConfig.blurStrength = s["blurStrength"].get<int>();
            }
        }

        if (j.contains("folders") && j["folders"].is_array()) {
            for (const auto& item : j["folders"]) {
                FolderData folder;
                folder.id = Utf8ToWString(item.value("id", "folder_" + std::to_string(rand())));
                folder.name = Utf8ToWString(item.value("name", "Новая папка"));
                folder.icon = Utf8ToWString(item.value("icon", "folder"));
                folder.x = item.value("x", 100);
                folder.y = item.value("y", 100);

                if (item.contains("items") && item["items"].is_array()) {
                    for (const auto& app : item["items"]) {
                        ProgramItem pi;
                        pi.id = Utf8ToWString(app.value("id", ""));
                        pi.name = Utf8ToWString(app.value("name", ""));
                        pi.path = Utf8ToWString(app.value("path", ""));
                        pi.target = Utf8ToWString(app.value("target", ""));
                        pi.iconData = Utf8ToWString(app.value("iconData", ""));
                        pi.arguments = Utf8ToWString(app.value("arguments", ""));
                        pi.workingDir = Utf8ToWString(app.value("workingDir", ""));
                        folder.items.push_back(pi);
                    }
                }

                outConfig.folders.push_back(folder);
            }
        }

        return true;
    } catch (const std::exception& ex) {
        LOG_ERROR(L"Ошибка разбора JSON конфигурации: " + Utf8ToWString(ex.what()));
        return false;
    }
}

bool ConfigManager::SaveConfig(const AppConfig& config) {
    try {
        json j;
        j["version"] = "1.0.0";
        j["author"] = "Sade";
        j["settings"] = {
            {"theme", WStringToUtf8(config.theme)},
            {"blurStrength", config.blurStrength},
            {"gridSize", "3x3"}
        };

        json foldersArr = json::array();
        for (const auto& f : config.folders) {
            json folderObj;
            folderObj["id"] = WStringToUtf8(f.id);
            folderObj["name"] = WStringToUtf8(f.name);
            folderObj["icon"] = WStringToUtf8(f.icon);
            folderObj["x"] = f.x;
            folderObj["y"] = f.y;

            json itemsArr = json::array();
            for (const auto& it : f.items) {
                json itObj;
                itObj["id"] = WStringToUtf8(it.id);
                itObj["name"] = WStringToUtf8(it.name);
                itObj["path"] = WStringToUtf8(it.path);
                itObj["target"] = WStringToUtf8(it.target);
                itObj["iconData"] = WStringToUtf8(it.iconData);
                itObj["arguments"] = WStringToUtf8(it.arguments);
                itObj["workingDir"] = WStringToUtf8(it.workingDir);
                itemsArr.push_back(itObj);
            }
            folderObj["items"] = itemsArr;
            foldersArr.push_back(folderObj);
        }
        j["folders"] = foldersArr;

        return SaveRawJson(j.dump(4));
    } catch (const std::exception& ex) {
        LOG_ERROR(L"Ошибка сериализации JSON конфигурации: " + Utf8ToWString(ex.what()));
        return false;
    }
}

std::string ConfigManager::GenerateDefaultWidgetsJson() {
    json root;
    root["version"] = "1.0.0";
    root["author"] = "Sade";
    root["widgets"] = json::object();
    root["widgets"]["clock"] = {
        {"id", "clock"},
        {"x", 100},
        {"y", 120},
        {"visible", true},
        {"format24", true},
        {"showSeconds", true},
        {"showDate", true},
        {"lang", "ru"},
        {"theme", "glass-dark"},
        {"fontSize", "standard"}
    };
    return root.dump(4);
}

std::string ConfigManager::LoadWidgetsJson() {
    std::ifstream file(m_widgetsFilePath, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        LOG_INFO(L"Файл widgets.json не найден. Создаётся конфигурация по умолчанию.");
        std::string defaultJson = GenerateDefaultWidgetsJson();
        SaveWidgetsJson(defaultJson);
        return defaultJson;
    }

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    if (content.empty()) {
        std::string defaultJson = GenerateDefaultWidgetsJson();
        SaveWidgetsJson(defaultJson);
        return defaultJson;
    }

    return content;
}

bool ConfigManager::SaveWidgetsJson(const std::string& jsonString) {
    std::ofstream file(m_widgetsFilePath, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!file.is_open()) {
        LOG_ERROR(L"Не удалось открыть widgets.json для записи: " + m_widgetsFilePath);
        return false;
    }

    file.write(jsonString.data(), jsonString.size());
    file.close();
    LOG_INFO(L"Конфигурация виджетов успешно сохранена в " + m_widgetsFilePath);
    return true;
}

bool ConfigManager::SaveWidgetPosition(const std::string& widgetId, int x, int y) {
    try {
        std::string content = LoadWidgetsJson();
        json root = json::parse(content);
        if (!root.contains("widgets")) {
            root["widgets"] = json::object();
        }
        if (!root["widgets"].contains(widgetId)) {
            root["widgets"][widgetId] = json::object();
        }
        root["widgets"][widgetId]["x"] = x;
        root["widgets"][widgetId]["y"] = y;

        return SaveWidgetsJson(root.dump(4));
    } catch (const std::exception& ex) {
        LOG_ERROR(L"Ошибка обновления позиции виджета " + Utf8ToWString(widgetId) + L": " + Utf8ToWString(ex.what()));
        return false;
    }
}

bool ConfigManager::SaveWidgetSettings(const std::string& widgetId, const nlohmann::json& settings) {
    try {
        std::string content = LoadWidgetsJson();
        json root = json::parse(content);
        if (!root.contains("widgets")) {
            root["widgets"] = json::object();
        }
        if (!root["widgets"].contains(widgetId)) {
            root["widgets"][widgetId] = json::object();
        }

        for (auto it = settings.begin(); it != settings.end(); ++it) {
            root["widgets"][widgetId][it.key()] = it.value();
        }

        return SaveWidgetsJson(root.dump(4));
    } catch (const std::exception& ex) {
        LOG_ERROR(L"Ошибка обновления настроек виджета " + Utf8ToWString(widgetId) + L": " + Utf8ToWString(ex.what()));
        return false;
    }
}

void ConfigManager::EnsureWallpaperEngineCompatibility() {
    std::vector<std::wstring> possiblePaths = {
        L"F:\\SteamLibrary\\steamapps\\common\\wallpaper_engine\\config.json",
        L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\wallpaper_engine\\config.json",
        L"D:\\SteamLibrary\\steamapps\\common\\wallpaper_engine\\config.json",
        L"E:\\SteamLibrary\\steamapps\\common\\wallpaper_engine\\config.json"
    };

    // Проверяем также через реестр Steam путь к библиотекам
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t steamPath[MAX_PATH] = { 0 };
        DWORD size = sizeof(steamPath);
        if (RegQueryValueExW(hKey, L"SteamPath", NULL, NULL, (LPBYTE)steamPath, &size) == ERROR_SUCCESS) {
            std::wstring sPath = steamPath;
            possiblePaths.push_back(sPath + L"\\steamapps\\common\\wallpaper_engine\\config.json");
        }
        RegCloseKey(hKey);
    }

    for (const auto& path : possiblePaths) {
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            try {
                std::ifstream f(path, std::ios::in | std::ios::binary);
                if (!f.is_open()) continue;
                std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                f.close();

                if (content.empty()) continue;
                json root = json::parse(content);

                bool modified = false;
                for (auto& [username, userVal] : root.items()) {
                    if (userVal.is_object() && userVal.contains("general") && userVal["general"].is_object()) {
                        auto& gen = userVal["general"];
                        if (gen.contains("user") && gen["user"].is_object()) {
                            auto& user = gen["user"];
                            if (!user.contains("apprules") || user["apprules"].is_null()) {
                                user["apprules"] = json::array();
                            }
                            if (user["apprules"].is_array()) {
                                auto& rules = user["apprules"];
                                auto hasRule = [&](const std::string& cond) {
                                    for (const auto& r : rules) {
                                        if (r.is_object() && r.value("executable", "") == "WDC.exe" && r.value("condition", "") == cond) return true;
                                    }
                                    return false;
                                };
                                std::vector<std::string> conds = { "fullscreen", "maximized", "focused" };
                                for (const auto& c : conds) {
                                    if (!hasRule(c)) {
                                        json r;
                                        r["executable"] = "WDC.exe";
                                        r["condition"] = c;
                                        r["action"] = "run";
                                        rules.push_back(r);
                                        modified = true;
                                    }
                                }
                            }
                        }
                    }
                }

                if (modified) {
                    std::ofstream out(path, std::ios::out | std::ios::trunc | std::ios::binary);
                    if (out.is_open()) {
                        out << root.dump(4);
                        out.close();
                        LOG_INFO(L"Успешно добавлены правила совместимости с Wallpaper Engine: " + path);
                    }
                }
            } catch (...) {}
        }
    }
}

std::string ConfigManager::GenerateDefaultTaskbarJson() {
    json root;
    root["version"] = "1.0.0";
    root["author"] = "Sade";
    root["replaceWindowsTaskbar"] = true;
    root["autohide"] = false;
    root["alignment"] = "left"; // "left" | "center"
    root["trayPosition"] = "right"; // "right" | "dock"
    root["bottomMargin"] = 8;
    root["accentColor"] = "#007aff";
    root["showStart"] = true;
    root["showSearch"] = true;
    root["showWeather"] = true;
    root["showBattery"] = true;
    root["showVolume"] = true;
    root["showClock"] = true;
    root["showDesktopButton"] = true;
    root["pinnedApps"] = json::array({
        {
            {"id", "pin_explorer"},
            {"name", "Проводник"},
            {"path", "explorer.exe"},
            {"icon", ""}
        },
        {
            {"id", "pin_notepad"},
            {"name", "Блокнот"},
            {"path", "notepad.exe"},
            {"icon", ""}
        },
        {
            {"id", "pin_cmd"},
            {"name", "Терминал"},
            {"path", "cmd.exe"},
            {"icon", ""}
        }
    });
    return root.dump(4);
}

std::string ConfigManager::LoadTaskbarJson() {
    std::ifstream file(m_taskbarFilePath, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        std::string defaultJson = GenerateDefaultTaskbarJson();
        SaveTaskbarJson(defaultJson);
        return defaultJson;
    }

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();

    if (content.empty()) {
        std::string defaultJson = GenerateDefaultTaskbarJson();
        SaveTaskbarJson(defaultJson);
        return defaultJson;
    }

    try {
        auto parsed = json::parse(content);
        return content;
    } catch (...) {
        return GenerateDefaultTaskbarJson();
    }
}

bool ConfigManager::SaveTaskbarJson(const std::string& jsonString) {
    try {
        std::ofstream file(m_taskbarFilePath, std::ios::out | std::ios::trunc | std::ios::binary);
        if (!file.is_open()) return false;
        file << jsonString;
        file.close();
        LOG_INFO(L"Конфигурация панели задач успешно сохранена в " + m_taskbarFilePath);
        return true;
    } catch (...) {
        return false;
    }
}
