#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "BluetoothManager.h"
#include "ConfigManager.h"
#include "Logger.h"
#include "json.hpp"

#include <windows.h>
#include <winioctl.h>
#include <winsock2.h>
#include <ws2bth.h>
#include <bluetoothapis.h>
#include <bthioctl.h>
#include <setupapi.h>
#include <initguid.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Rfcomm.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Enumeration.h>

#pragma comment(lib, "bthprops.lib")
#pragma comment(lib, "ws2_32.lib")

using json = nlohmann::json;

// Стандартные UUID сервисов Classic Bluetooth (A2DP Audio Sink, Hands-Free, Headset, HID)
static const GUID WDC_UUID_AudioSink = { 0x0000110B, 0x0000, 0x1000, { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
static const GUID WDC_UUID_Handsfree = { 0x0000111E, 0x0000, 0x1000, { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
static const GUID WDC_UUID_Headset   = { 0x00001108, 0x0000, 0x1000, { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
static const GUID WDC_UUID_HID       = { 0x00001124, 0x0000, 0x1000, { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

BluetoothManager& BluetoothManager::Instance() {
    static BluetoothManager inst;
    return inst;
}

bool BluetoothManager::ParseBluetoothAddress(const std::string& addrStr, uint64_t& outAddr) {
    unsigned int b[6] = { 0 };
    if (sscanf_s(addrStr.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
        outAddr =
            (static_cast<uint64_t>(b[0] & 0xFF) << 40) |
            (static_cast<uint64_t>(b[1] & 0xFF) << 32) |
            (static_cast<uint64_t>(b[2] & 0xFF) << 24) |
            (static_cast<uint64_t>(b[3] & 0xFF) << 16) |
            (static_cast<uint64_t>(b[4] & 0xFF) << 8)  |
            (static_cast<uint64_t>(b[5] & 0xFF));
        return true;
    }
    return false;
}

std::string BluetoothManager::FormatBluetoothAddress(uint64_t addr) {
    char buf[32] = { 0 };
    snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
        static_cast<unsigned int>((addr >> 40) & 0xFF),
        static_cast<unsigned int>((addr >> 32) & 0xFF),
        static_cast<unsigned int>((addr >> 24) & 0xFF),
        static_cast<unsigned int>((addr >> 16) & 0xFF),
        static_cast<unsigned int>((addr >> 8) & 0xFF),
        static_cast<unsigned int>(addr & 0xFF));
    return std::string(buf);
}

static std::string CategorizeClassOfDevice(ULONG cod) {
    ULONG major = (cod >> 8) & 0x1F;
    ULONG minor = (cod >> 2) & 0x3F;
    if (major == 0x04) return "audio";     // Audio / Video (наушники, колонки, гарнитура)
    if (major == 0x02) return "phone";     // Phone
    if (major == 0x01) return "pc";        // Computer
    if (major == 0x05) {                   // Peripheral
        if ((minor & 0x30) == 0x20 || minor == 0x02) return "mouse";
        if ((minor & 0x30) == 0x10 || minor == 0x01) return "keyboard";
        if (minor == 0x01 || minor == 0x02) return "gamepad";
        if ((minor & 0x0F) == 0x01 || (minor & 0x0F) == 0x02) return "gamepad";
        return "peripheral";
    }
    return "device";
}

static std::string InferCategoryFromName(const std::string& nameUtf8, const std::string& fallback) {
    if (fallback != "device") return fallback;
    std::string lower = nameUtf8;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.find("airpods") != std::string::npos || lower.find("buds") != std::string::npos ||
        lower.find("head") != std::string::npos || lower.find("jbl") != std::string::npos ||
        lower.find("sony") != std::string::npos || lower.find("audio") != std::string::npos ||
        lower.find("pods") != std::string::npos || lower.find("speaker") != std::string::npos ||
        lower.find("науш") != std::string::npos || lower.find("колон") != std::string::npos) {
        return "audio";
    }
    if (lower.find("mouse") != std::string::npos || lower.find("мыш") != std::string::npos) return "mouse";
    if (lower.find("keyboard") != std::string::npos || lower.find("клав") != std::string::npos) return "keyboard";
    if (lower.find("xbox") != std::string::npos || lower.find("dualsense") != std::string::npos ||
        lower.find("dualshock") != std::string::npos || lower.find("controller") != std::string::npos ||
        lower.find("gamepad") != std::string::npos) return "gamepad";
    if (lower.find("iphone") != std::string::npos || lower.find("phone") != std::string::npos ||
        lower.find("galaxy") != std::string::npos || lower.find("pixel") != std::string::npos ||
        lower.find("redmi") != std::string::npos || lower.find("xiaomi") != std::string::npos) return "phone";
    return fallback;
}

struct BtDeviceEntry {
    uint64_t addr = 0;
    std::string addressStr;
    std::string name;
    bool connected = false;
    bool isBLE = false;
    std::string category = "device";
};

std::string BluetoothManager::GetDevicesJson() {
    bool radioFound = false;
    bool radioConnectable = false;

    BLUETOOTH_FIND_RADIO_PARAMS radioParams = { sizeof(BLUETOOTH_FIND_RADIO_PARAMS) };
    HANDLE hRadio = NULL;
    HBLUETOOTH_RADIO_FIND hRadioFind = BluetoothFindFirstRadio(&radioParams, &hRadio);
    if (hRadioFind) {
        radioFound = true;
        do {
            if (BluetoothIsConnectable(hRadio)) {
                radioConnectable = true;
            }
            CloseHandle(hRadio);
            hRadio = NULL;
        } while (BluetoothFindNextRadio(hRadioFind, &hRadio));
        BluetoothFindRadioClose(hRadioFind);
    }

    std::map<uint64_t, BtDeviceEntry> byAddr;

    // 1. Classic Bluetooth (быстрый системный поиск только по известным/сопряжённым устройствам, без активного сканирования эфира)
    if (radioFound) {
        BLUETOOTH_DEVICE_SEARCH_PARAMS sp = { sizeof(BLUETOOTH_DEVICE_SEARCH_PARAMS) };
        sp.fReturnAuthenticated = TRUE;
        sp.fReturnRemembered = TRUE;
        sp.fReturnConnected = TRUE;
        sp.fReturnUnknown = FALSE;
        sp.fIssueInquiry = FALSE;
        sp.cTimeoutMultiplier = 0;
        sp.hRadio = NULL;

        BLUETOOTH_DEVICE_INFO devInfo = { sizeof(BLUETOOTH_DEVICE_INFO) };
        HBLUETOOTH_DEVICE_FIND hDevFind = BluetoothFindFirstDevice(&sp, &devInfo);
        if (hDevFind) {
            do {
                uint64_t addr = devInfo.Address.ullLong;
                if (addr != 0) {
                    BtDeviceEntry entry;
                    entry.addr = addr;
                    entry.addressStr = FormatBluetoothAddress(addr);
                    entry.name = ConfigManager::WStringToUtf8(devInfo.szName);
                    if (entry.name.empty()) entry.name = entry.addressStr;
                    entry.connected = (devInfo.fConnected != FALSE);
                    entry.isBLE = false;
                    entry.category = InferCategoryFromName(entry.name, CategorizeClassOfDevice(devInfo.ulClassofDevice));
                    byAddr[addr] = std::move(entry);
                }
                ZeroMemory(&devInfo, sizeof(devInfo));
                devInfo.dwSize = sizeof(BLUETOOTH_DEVICE_INFO);
            } while (BluetoothFindNextDevice(hDevFind, &devInfo));
            BluetoothFindDeviceClose(hDevFind);
        }
    }

    // 2. WinRT DeviceInformation (добавляет BLE-устройства и уточняет актуальный статус IsConnected для Win 10/11)
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {}

    try {
        using namespace winrt::Windows::Devices::Enumeration;
        using namespace winrt::Windows::Devices::Bluetooth;

        auto reqProps = winrt::single_threaded_vector<winrt::hstring>({
            L"System.Devices.Aep.IsConnected",
            L"System.Devices.Aep.DeviceAddress"
        });

        auto mergeWinRtSelector = [&](const winrt::hstring& selector, bool isBle) {
            try {
                auto devs = DeviceInformation::FindAllAsync(selector, reqProps).get();
                for (uint32_t i = 0; i < devs.Size(); ++i) {
                    try {
                        auto d = devs.GetAt(i);
                        std::string devName = ConfigManager::WStringToUtf8(std::wstring(d.Name().c_str()));
                        bool isConn = false;
                        uint64_t addr = 0;

                        auto props = d.Properties();
                        if (props.HasKey(L"System.Devices.Aep.IsConnected")) {
                            auto v = props.Lookup(L"System.Devices.Aep.IsConnected");
                            if (v) {
                                isConn = winrt::unbox_value_or<bool>(v, false);
                            }
                        }
                        if (props.HasKey(L"System.Devices.Aep.DeviceAddress")) {
                            auto v = props.Lookup(L"System.Devices.Aep.DeviceAddress");
                            if (v) {
                                winrt::hstring hs = winrt::unbox_value_or<winrt::hstring>(v, L"");
                                std::string addrStr = ConfigManager::WStringToUtf8(std::wstring(hs.c_str()));
                                ParseBluetoothAddress(addrStr, addr);
                            }
                        }

                        if (addr == 0) {
                            if (isBle) {
                                auto ble = BluetoothLEDevice::FromIdAsync(d.Id()).get();
                                if (ble) {
                                    addr = ble.BluetoothAddress();
                                    isConn = isConn || (ble.ConnectionStatus() == BluetoothConnectionStatus::Connected);
                                    ble.Close();
                                }
                            } else {
                                auto bt = BluetoothDevice::FromIdAsync(d.Id()).get();
                                if (bt) {
                                    addr = bt.BluetoothAddress();
                                    isConn = isConn || (bt.ConnectionStatus() == BluetoothConnectionStatus::Connected);
                                    bt.Close();
                                }
                            }
                        }

                        if (addr != 0) {
                            auto it = byAddr.find(addr);
                            if (it != byAddr.end()) {
                                if (isConn) it->second.connected = true;
                                if (!devName.empty() && it->second.name == it->second.addressStr) {
                                    it->second.name = devName;
                                }
                            } else {
                                BtDeviceEntry entry;
                                entry.addr = addr;
                                entry.addressStr = FormatBluetoothAddress(addr);
                                entry.name = devName.empty() ? entry.addressStr : devName;
                                entry.connected = isConn;
                                entry.isBLE = isBle;
                                entry.category = InferCategoryFromName(entry.name, "device");
                                byAddr[addr] = std::move(entry);
                            }
                        }
                    } catch (...) {}
                }
            } catch (...) {}
        };

        mergeWinRtSelector(BluetoothDevice::GetDeviceSelectorFromPairingState(true), false);
        mergeWinRtSelector(BluetoothLEDevice::GetDeviceSelectorFromPairingState(true), true);
    } catch (...) {}

    std::vector<BtDeviceEntry> list;
    list.reserve(byAddr.size());
    for (auto& kv : byAddr) {
        list.push_back(std::move(kv.second));
    }

    std::sort(list.begin(), list.end(), [](const BtDeviceEntry& a, const BtDeviceEntry& b) {
        if (a.connected != b.connected) return a.connected > b.connected;
        return a.name < b.name;
    });

    json out;
    out["available"] = radioFound;
    out["radioOn"] = radioFound && radioConnectable;
    out["devices"] = json::array();
    for (const auto& d : list) {
        out["devices"].push_back({
            {"address", d.addressStr},
            {"name", d.name},
            {"connected", d.connected},
            {"isBle", d.isBLE},
            {"category", d.category}
        });
    }
    return out.dump();
}

static bool FindClassicDeviceByAddr(uint64_t targetAddr, BLUETOOTH_DEVICE_INFO& outInfo) {
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp = { sizeof(BLUETOOTH_DEVICE_SEARCH_PARAMS) };
    sp.fReturnAuthenticated = TRUE;
    sp.fReturnRemembered = TRUE;
    sp.fReturnConnected = TRUE;
    sp.fReturnUnknown = FALSE;
    sp.fIssueInquiry = FALSE;
    sp.cTimeoutMultiplier = 0;

    BLUETOOTH_DEVICE_INFO info = { sizeof(BLUETOOTH_DEVICE_INFO) };
    HBLUETOOTH_DEVICE_FIND hFind = BluetoothFindFirstDevice(&sp, &info);
    if (!hFind) return false;

    bool found = false;
    do {
        if (info.Address.ullLong == targetAddr) {
            outInfo = info;
            found = true;
            break;
        }
        ZeroMemory(&info, sizeof(info));
        info.dwSize = sizeof(BLUETOOTH_DEVICE_INFO);
    } while (BluetoothFindNextDevice(hFind, &info));

    BluetoothFindDeviceClose(hFind);
    return found;
}

bool BluetoothManager::DisconnectDevice(const std::string& addressStr) {
    uint64_t addr = 0;
    if (!ParseBluetoothAddress(addressStr, addr)) return false;

    BLUETOOTH_DEVICE_INFO devInfo = { sizeof(BLUETOOTH_DEVICE_INFO) };
    bool hasClassic = FindClassicDeviceByAddr(addr, devInfo);
    if (!hasClassic) {
        devInfo.Address.ullLong = addr;
    }

    bool anyAction = false;
    BLUETOOTH_FIND_RADIO_PARAMS rp = { sizeof(BLUETOOTH_FIND_RADIO_PARAMS) };
    HANDLE hRadio = NULL;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&rp, &hRadio);
    if (hFind) {
        do {
            // 1. Отключаем аудио и HID-сервисы через официальный Bluetooth API
            const GUID* services[] = { &WDC_UUID_AudioSink, &WDC_UUID_Handsfree, &WDC_UUID_Headset, &WDC_UUID_HID };
            for (const GUID* svc : services) {
                DWORD res = BluetoothSetServiceState(hRadio, &devInfo, svc, BLUETOOTH_SERVICE_DISABLE);
                if (res == ERROR_SUCCESS) {
                    anyAction = true;
                }
            }

            // 2. Разрываем ACL-канал на уровне драйвера bthport.sys (работает без прав администратора)
            BTH_ADDR bthAddr = static_cast<BTH_ADDR>(addr);
            DWORD bytesRet = 0;
            if (DeviceIoControl(hRadio, IOCTL_BTH_DISCONNECT_DEVICE, &bthAddr, sizeof(bthAddr), NULL, 0, &bytesRet, NULL)) {
                anyAction = true;
            }

            CloseHandle(hRadio);
            hRadio = NULL;
        } while (BluetoothFindNextRadio(hFind, &hRadio));
        BluetoothFindRadioClose(hFind);
    }

    LOG_INFO(L"BluetoothManager: DisconnectDevice(" + ConfigManager::Utf8ToWString(addressStr) + L") -> " + std::to_wstring(anyAction));
    return anyAction;
}

bool BluetoothManager::ConnectDevice(const std::string& addressStr) {
    uint64_t addr = 0;
    if (!ParseBluetoothAddress(addressStr, addr)) return false;

    BLUETOOTH_DEVICE_INFO devInfo = { sizeof(BLUETOOTH_DEVICE_INFO) };
    bool hasClassic = FindClassicDeviceByAddr(addr, devInfo);
    if (!hasClassic) {
        devInfo.Address.ullLong = addr;
    }

    bool anyAction = false;
    BLUETOOTH_FIND_RADIO_PARAMS rp = { sizeof(BLUETOOTH_FIND_RADIO_PARAMS) };
    HANDLE hRadio = NULL;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&rp, &hRadio);
    if (hFind) {
        do {
            // Включаем аудио- и HID-профили для сопряжённого устройства
            const GUID* services[] = { &WDC_UUID_AudioSink, &WDC_UUID_Handsfree, &WDC_UUID_Headset, &WDC_UUID_HID };
            for (const GUID* svc : services) {
                DWORD res = BluetoothSetServiceState(hRadio, &devInfo, svc, BLUETOOTH_SERVICE_ENABLE);
                if (res == 1056L /* ERROR_SERVICE_ALREADY_EXISTS */ || res == ERROR_ALREADY_EXISTS) {
                    // Если сервис был включён, но устройство отключено — переподключаем профиль
                    BluetoothSetServiceState(hRadio, &devInfo, svc, BLUETOOTH_SERVICE_DISABLE);
                    Sleep(120);
                    res = BluetoothSetServiceState(hRadio, &devInfo, svc, BLUETOOTH_SERVICE_ENABLE);
                }
                if (res == ERROR_SUCCESS) {
                    anyAction = true;
                }
            }
            CloseHandle(hRadio);
            hRadio = NULL;
        } while (BluetoothFindNextRadio(hFind, &hRadio));
        BluetoothFindRadioClose(hFind);
    }

    // Дополнительно инициируем подключение через WinRT (помогает для RFCOMM / BLE устройств)
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {}

    try {
        using namespace winrt::Windows::Devices::Bluetooth;
        if (hasClassic) {
            auto bt = BluetoothDevice::FromBluetoothAddressAsync(addr).get();
            if (bt) {
                auto rfcomm = bt.GetRfcommServicesAsync(BluetoothCacheMode::Uncached).get();
                if (rfcomm && rfcomm.Services().Size() > 0) {
                    anyAction = true;
                }
                bt.Close();
            }
        }
        if (!anyAction) {
            auto ble = BluetoothLEDevice::FromBluetoothAddressAsync(addr).get();
            if (ble) {
                auto gatt = ble.GetGattServicesAsync(BluetoothCacheMode::Uncached).get();
                if (gatt && gatt.Services().Size() > 0) {
                    anyAction = true;
                }
                ble.Close();
            }
        }
    } catch (...) {}

    LOG_INFO(L"BluetoothManager: ConnectDevice(" + ConfigManager::Utf8ToWString(addressStr) + L") -> " + std::to_wstring(anyAction));
    return anyAction;
}
