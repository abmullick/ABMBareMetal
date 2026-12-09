#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wbemidl.h>
#include <oleauto.h>
#include <stdio.h>
#include <wchar.h>
#include "wmi_inventory.h"

#pragma comment(lib, "wbemuuid.lib")

typedef struct {
    const wchar_t *property;
    const wchar_t *label;
} WmiField;

static void emit_property(IWbemClassObject *object, const wchar_t *property,
                          const wchar_t *label, WmiAddRow add_row,
                          const wchar_t *prefix) {
    VARIANT value, text;
    VariantInit(&value);
    VariantInit(&text);
    HRESULT hr = IWbemClassObject_Get(object, (BSTR)property, 0, &value, NULL, NULL);
    if (SUCCEEDED(hr) && value.vt != VT_NULL && value.vt != VT_EMPTY) {
        if (SUCCEEDED(VariantChangeType(&text, &value, 0, VT_BSTR)) && text.bstrVal) {
            wchar_t key[128];
            swprintf_s(key, 128, L"%s%s", prefix, label);
            add_row(key, text.bstrVal);
        }
    }
    VariantClear(&text);
    VariantClear(&value);
}

static void query_class(IWbemServices *services, const wchar_t *wql,
                        const WmiField *fields, size_t field_count,
                        const wchar_t *item_prefix, unsigned int max_items,
                        WmiAddRow add_row) {
    IEnumWbemClassObject *enumerator = NULL;
    BSTR language = SysAllocString(L"WQL");
    BSTR query = SysAllocString(wql);
    if (!language || !query) {
        if (language) SysFreeString(language);
        if (query) SysFreeString(query);
        return;
    }

    HRESULT hr = IWbemServices_ExecQuery(
        services, language, query,
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
        NULL, &enumerator);
    SysFreeString(language);
    SysFreeString(query);
    if (FAILED(hr) || !enumerator) return;

    unsigned int item = 0;
    for (;;) {
        IWbemClassObject *object = NULL;
        ULONG returned = 0;
        hr = IEnumWbemClassObject_Next(enumerator, 3000, 1, &object, &returned);
        if (FAILED(hr) || returned == 0 || !object) break;
        item++;
        wchar_t prefix[96];
        swprintf_s(prefix, 96, L"%s %u - ", item_prefix, item);
        for (size_t i = 0; i < field_count; ++i)
            emit_property(object, fields[i].property, fields[i].label, add_row, prefix);
        IWbemClassObject_Release(object);
        if (item >= max_items) break;
    }
    IEnumWbemClassObject_Release(enumerator);
}

void collect_wmi_inventory(WmiAddRow add_row) {
    if (!add_row) return;

    HRESULT init_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    BOOL uninitialize = SUCCEEDED(init_hr);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) {
        add_row(L"WMI inventory", L"COM initialization failed");
        return;
    }

    HRESULT sec_hr = CoInitializeSecurity(
        NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT,
        RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL);
    (void)sec_hr; /* RPC_E_TOO_LATE is normal when another component initialized COM security. */

    IWbemLocator *locator = NULL;
    IWbemServices *services = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWbemLocator, (void**)&locator);
    if (FAILED(hr) || !locator) {
        add_row(L"WMI inventory", L"Unable to create WMI locator");
        if (uninitialize) CoUninitialize();
        return;
    }

    BSTR ns = SysAllocString(L"ROOT\\CIMV2");
    hr = ns ? IWbemLocator_ConnectServer(locator, ns, NULL, NULL, NULL, 0,
                                         NULL, NULL, &services) : E_OUTOFMEMORY;
    if (ns) SysFreeString(ns);
    IWbemLocator_Release(locator);
    if (FAILED(hr) || !services) {
        add_row(L"WMI inventory", L"Unable to connect to ROOT\\CIMV2");
        if (uninitialize) CoUninitialize();
        return;
    }

    hr = CoSetProxyBlanket((IUnknown*)services, RPC_C_AUTHN_WINNT,
                           RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                           RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
    if (FAILED(hr)) {
        add_row(L"WMI security", L"Could not configure WMI proxy security");
        IWbemServices_Release(services);
        if (uninitialize) CoUninitialize();
        return;
    }

    static const WmiField memory_fields[] = {
        {L"Manufacturer", L"Manufacturer"},
        {L"PartNumber", L"Part number"},
        {L"Capacity", L"Capacity (bytes)"},
        {L"Speed", L"Rated speed (MT/s)"},
        {L"ConfiguredClockSpeed", L"Configured speed (MT/s)"},
        {L"SMBIOSMemoryType", L"SMBIOS memory type"},
        {L"FormFactor", L"Form factor"},
        {L"SerialNumber", L"Serial number"}
    };
    static const WmiField board_fields[] = {
        {L"Manufacturer", L"Manufacturer"},
        {L"Product", L"Product"},
        {L"Version", L"Version"},
        {L"SerialNumber", L"Serial number"}
    };
    static const WmiField bios_fields[] = {
        {L"Manufacturer", L"Manufacturer"},
        {L"Name", L"Name"},
        {L"SMBIOSBIOSVersion", L"SMBIOS version"},
        {L"ReleaseDate", L"Release date"},
        {L"SMBIOSMajorVersion", L"SMBIOS major version"},
        {L"SMBIOSMinorVersion", L"SMBIOS minor version"}
    };
    static const WmiField gpu_fields[] = {
        {L"Name", L"Name"},
        {L"AdapterRAM", L"Reported adapter RAM (bytes)"},
        {L"DriverVersion", L"Driver version"},
        {L"VideoProcessor", L"Video processor"},
        {L"CurrentHorizontalResolution", L"Horizontal resolution"},
        {L"CurrentVerticalResolution", L"Vertical resolution"},
        {L"CurrentRefreshRate", L"Refresh rate (Hz)"}
    };
    static const WmiField disk_fields[] = {
        {L"Model", L"Model"},
        {L"Manufacturer", L"Manufacturer"},
        {L"InterfaceType", L"Interface"},
        {L"MediaType", L"Media type"},
        {L"Size", L"Capacity (bytes)"},
        {L"SerialNumber", L"Serial number"},
        {L"FirmwareRevision", L"Firmware"},
        {L"Status", L"Windows-reported status"},
        {L"Availability", L"Availability code"},
        {L"ConfigManagerErrorCode", L"Device Manager error code"}
    };
    static const WmiField net_fields[] = {
        {L"Name", L"Name"},
        {L"Manufacturer", L"Manufacturer"},
        {L"MACAddress", L"MAC address"},
        {L"NetConnectionID", L"Connection name"},
        {L"Speed", L"Link speed (bits/s)"},
        {L"PNPDeviceID", L"Plug-and-play ID"}
    };
    static const WmiField computer_fields[] = {
        {L"Manufacturer", L"Manufacturer"}, {L"Model", L"Model"},
        {L"SystemType", L"System architecture"}, {L"TotalPhysicalMemory", L"Installed memory (bytes)"},
        {L"Domain", L"Domain or workgroup"}, {L"NumberOfLogicalProcessors", L"Logical processors"},
        {L"NumberOfProcessors", L"Physical processor packages"}
    };
    static const WmiField cpu_fields[] = {
        {L"Name", L"Processor"}, {L"Manufacturer", L"Manufacturer"},
        {L"NumberOfCores", L"Cores"}, {L"NumberOfLogicalProcessors", L"Logical processors"},
        {L"MaxClockSpeed", L"Maximum clock (MHz)"}, {L"CurrentClockSpeed", L"Current clock (MHz)"},
        {L"Architecture", L"Architecture code"}, {L"SocketDesignation", L"Socket"},
        {L"L2CacheSize", L"L2 cache (KB)"}, {L"L3CacheSize", L"L3 cache (KB)"}
    };
    static const WmiField os_fields[] = {
        {L"Caption", L"Windows edition"}, {L"Version", L"Version"},
        {L"BuildNumber", L"Build"}, {L"OSArchitecture", L"OS architecture"},
        {L"InstallDate", L"Install date"}, {L"LastBootUpTime", L"Last boot"},
        {L"WindowsDirectory", L"Windows directory"}, {L"SystemDrive", L"System drive"},
        {L"RegisteredUser", L"Registered user"}
    };
    static const WmiField volume_fields[] = {
        {L"DeviceID", L"Drive"}, {L"VolumeName", L"Volume label"},
        {L"FileSystem", L"File system"}, {L"Size", L"Capacity (bytes)"},
        {L"FreeSpace", L"Free space (bytes)"}, {L"DriveType", L"Drive type"},
        {L"Compressed", L"Compressed"}
    };
    static const WmiField battery_fields[] = {
        {L"Name", L"Battery"}, {L"DeviceID", L"Device ID"},
        {L"Status", L"Status"}, {L"Chemistry", L"Chemistry"},
        {L"DesignCapacity", L"Design capacity (mWh)"},
        {L"FullChargeCapacity", L"Full charge capacity (mWh)"}
    };
    static const WmiField netconfig_fields[] = {
        {L"Description", L"Adapter"}, {L"DHCPEnabled", L"DHCP enabled"},
        {L"IPAddress", L"IP address"}, {L"IPSubnet", L"Subnet"},
        {L"DefaultIPGateway", L"Default gateway"}, {L"DNSServerSearchOrder", L"DNS servers"},
        {L"MACAddress", L"MAC address"}
    };
    static const WmiField pnp_fields[] = {
        {L"Name", L"Device name"},
        {L"Manufacturer", L"Manufacturer"},
        {L"PNPClass", L"Device class"},
        {L"Status", L"Status"},
        {L"PNPDeviceID", L"Device ID"}
    };

    query_class(services, L"SELECT * FROM Win32_ComputerSystem",
                computer_fields, _countof(computer_fields), L"Computer", 1, add_row);
    query_class(services, L"SELECT * FROM Win32_Processor",
                cpu_fields, _countof(cpu_fields), L"Processor", 4, add_row);
    query_class(services, L"SELECT * FROM Win32_OperatingSystem",
                os_fields, _countof(os_fields), L"Operating system", 1, add_row);
    query_class(services, L"SELECT * FROM Win32_LogicalDisk",
                volume_fields, _countof(volume_fields), L"Logical volume", 16, add_row);
    query_class(services, L"SELECT * FROM Win32_Battery",
                battery_fields, _countof(battery_fields), L"Battery", 4, add_row);
    query_class(services, L"SELECT * FROM Win32_NetworkAdapterConfiguration WHERE IPEnabled = TRUE",
                netconfig_fields, _countof(netconfig_fields), L"Network configuration", 12, add_row);
    query_class(services, L"SELECT * FROM Win32_PhysicalMemory",
                memory_fields, _countof(memory_fields), L"Memory module", 8, add_row);
    query_class(services, L"SELECT * FROM Win32_BaseBoard",
                board_fields, _countof(board_fields), L"Baseboard", 2, add_row);
    query_class(services, L"SELECT * FROM Win32_BIOS",
                bios_fields, _countof(bios_fields), L"BIOS", 2, add_row);
    query_class(services, L"SELECT * FROM Win32_VideoController",
                gpu_fields, _countof(gpu_fields), L"Video controller", 4, add_row);
    query_class(services, L"SELECT * FROM Win32_DiskDrive",
                disk_fields, _countof(disk_fields), L"Physical disk", 12, add_row);
    query_class(services, L"SELECT * FROM Win32_NetworkAdapter WHERE PhysicalAdapter = TRUE",
                net_fields, _countof(net_fields), L"Network adapter", 12, add_row);
    query_class(services, L"SELECT * FROM Win32_PnPEntity",
                pnp_fields, _countof(pnp_fields), L"PnP device", 20, add_row);

    IWbemServices_Release(services);
    if (uninitialize) CoUninitialize();
}
