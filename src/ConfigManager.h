#pragma once
#include <string>
#include <vector>
#include "json.hpp"

/**
 * @struct ProgramItem
 * @brief Описание ярлыка или программы внутри папки.
 */
struct ProgramItem {
    std::wstring id;
    std::wstring name;
    std::wstring path;        // Путь к .lnk или .exe файлу
    std::wstring target;      // Конечный путь исполняемого файла
    std::wstring iconData;    // data:image/png;base64,... (извлечённая иконка)
    std::wstring arguments;   // Аргументы запуска
    std::wstring workingDir;  // Рабочая директория
};

/**
 * @struct FolderData
 * @brief Описание папки на рабочем столе.
 */
struct FolderData {
    std::wstring id;
    std::wstring name;
    std::wstring icon;        // Иконка папки (emoji или имя SVG)
    int x = 120;              // Координата X на рабочем столе
    int y = 120;              // Координата Y на рабочем столе
    std::vector<ProgramItem> items; // Список ярлыков в папке
};

/**
 * @struct AppConfig
 * @brief Общая конфигурация приложения WDC.
 */
struct AppConfig {
    std::wstring theme = L"auto"; // auto, dark, light
    int blurStrength = 30;
    std::vector<FolderData> folders;
};

/**
 * @class ConfigManager
 * @brief Менеджер сохранения и загрузки конфигурации из %APPDATA%\WDC\folders.json.
 */
class ConfigManager {
public:
    static ConfigManager& Instance() {
        static ConfigManager instance;
        return instance;
    }

    // Загрузка конфигурации с диска
    bool LoadConfig(AppConfig& outConfig);

    // Сохранение конфигурации на диск
    bool SaveConfig(const AppConfig& config);

    // Загрузка сырого JSON (для передачи напрямую во фронтенд)
    std::string LoadRawJson();

    // Сохранение из сырого JSON (полученного из фронтенда)
    bool SaveRawJson(const std::string& jsonString);

    // =========================================================================
    // Виджеты рабочего стола (widgets.json)
    // =========================================================================
    std::string LoadWidgetsJson();
    bool SaveWidgetsJson(const std::string& jsonString);
    bool SaveWidgetPosition(const std::string& widgetId, int x, int y);
    bool SaveWidgetSettings(const std::string& widgetId, const nlohmann::json& settings);
    static std::string GenerateDefaultWidgetsJson();
    std::wstring GetWidgetsFilePath() const { return m_widgetsFilePath; }

    // =========================================================================
    // Панель задач (taskbar.json)
    // =========================================================================
    std::string LoadTaskbarJson();
    bool SaveTaskbarJson(const std::string& jsonString);
    static std::string GenerateDefaultTaskbarJson();
    std::wstring GetTaskbarFilePath() const { return m_taskbarFilePath; }

    // Путь к файлу конфигурации папок
    std::wstring GetConfigFilePath() const { return m_configFilePath; }

    // Конвертация между wstring (UTF-16) и string (UTF-8)
    static std::string WStringToUtf8(const std::wstring& wstr);
    static std::wstring Utf8ToWString(const std::string& str);

    // Автоматическая интеграция правил совместимости с Wallpaper Engine
    static void EnsureWallpaperEngineCompatibility();

    // Генерация дефолтной структуры конфигурации
    static std::string GenerateDefaultJson();

private:
    ConfigManager();
    void InitPaths();

    std::wstring m_appDataDir;
    std::wstring m_configFilePath;
    std::wstring m_widgetsFilePath;
    std::wstring m_taskbarFilePath;
};
