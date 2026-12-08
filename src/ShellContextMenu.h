#pragma once
#include <windows.h>
#include <string>

/**
 * @class ShellContextMenu
 * @brief Управление регистрацией пункта "Создать красивую папку (WDC)" в контекстном меню рабочего стола Windows.
 */
class ShellContextMenu {
public:
    static ShellContextMenu& Instance() {
        static ShellContextMenu instance;
        return instance;
    }

    // Регистрация пункта в реестре HKCU (не требует прав администратора!)
    bool Register();

    // Удаление пункта из реестра
    bool Unregister();

    // Проверка, зарегистрирован ли уже пункт
    bool IsRegistered();

    // Получить полный путь к текущему исполняемому файлу
    static std::wstring GetCurrentExecutablePath();

private:
    ShellContextMenu() = default;

    bool SetRegistryValue(HKEY hRoot, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& data);
    bool DeleteRegistryKey(HKEY hRoot, const std::wstring& subKey);
};
