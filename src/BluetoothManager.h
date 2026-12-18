#pragma once
#include <string>
#include <cstdint>

/**
 * @class BluetoothManager
 * @brief Нативный менеджер Bluetooth для Windows 10/11:
 * перечисление подключённых и ранее сопряжённых устройств (Classic + BLE),
 * а также их подключение и отключение без сторонних утилит.
 */
class BluetoothManager {
public:
    static BluetoothManager& Instance();

    // Возвращает JSON вида: { "available": bool, "radioOn": bool, "devices": [ { "address", "name", "connected", "category" }, ... ] }
    std::string GetDevicesJson();

    // Подключает или отключает устройство по MAC-адресу ("AA:BB:CC:DD:EE:FF")
    bool ConnectDevice(const std::string& addressStr);
    bool DisconnectDevice(const std::string& addressStr);

    static bool ParseBluetoothAddress(const std::string& addrStr, uint64_t& outAddr);
    static std::string FormatBluetoothAddress(uint64_t addr);

private:
    BluetoothManager() = default;
    ~BluetoothManager() = default;
};
