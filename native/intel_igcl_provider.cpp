#include <windows.h>
#include <vector>
#include <cwchar>
#include "igcl_api.h"
#include "native_telemetry_bridge.h"

static void emit(ABM_TELEMETRY_ROW* rows, int capacity, int* count,
                 const wchar_t* prefix, const wchar_t* metric, double value,
                 const wchar_t* unit) {
    if (*count >= capacity) return;
    auto& row = rows[(*count)++];
    swprintf_s(row.key, 128, L"Intel %s · %s", prefix, metric);
    swprintf_s(row.value, 512, L"%.1f %s", value, unit);
}

extern "C" __declspec(dllexport)
int __cdecl ABM_CollectIntelIgclTelemetry(ABM_TELEMETRY_ROW* rows, int capacity) {
    if (!rows || capacity <= 0) return 0;
    int count = 0;
    ctl_init_args_t init{};
    init.Size = sizeof(init);
    init.Version = 0;
    init.AppVersion = CTL_MAKE_VERSION(1, 0);
    init.flags = CTL_INIT_FLAG_USE_LEVEL_ZERO;
    ctl_api_handle_t api = nullptr;
    ctl_result_t result = ctlInit(&init, &api);
    if (result != CTL_RESULT_SUCCESS || !api) {
        swprintf_s(rows[count].key, 128, L"Intel IGCL provider");
        swprintf_s(rows[count++].value, 512, L"Not available · IGCL driver runtime or Level Zero runtime not detected");
        return count;
    }

    uint32_t deviceCount = 0;
    result = ctlEnumerateDevices(api, &deviceCount, nullptr);
    if (result == CTL_RESULT_SUCCESS && deviceCount > 0) {
        std::vector<ctl_device_adapter_handle_t> devices(deviceCount);
        result = ctlEnumerateDevices(api, &deviceCount, devices.data());
        if (result == CTL_RESULT_SUCCESS) {
            for (uint32_t device = 0; device < deviceCount && count < capacity; ++device) {
                wchar_t prefix[64];
                swprintf_s(prefix, 64, L"Adapter %u", device);

                uint32_t tempCount = 0;
                if (ctlEnumTemperatureSensors(devices[device], &tempCount, nullptr) == CTL_RESULT_SUCCESS && tempCount) {
                    std::vector<ctl_temp_handle_t> sensors(tempCount);
                    if (ctlEnumTemperatureSensors(devices[device], &tempCount, sensors.data()) == CTL_RESULT_SUCCESS) {
                        for (uint32_t i = 0; i < tempCount && count < capacity; ++i) {
                            ctl_temp_properties_t properties{};
                            properties.Size = sizeof(properties);
                            if (ctlTemperatureGetProperties(sensors[i], &properties) != CTL_RESULT_SUCCESS) continue;
                            double temperature = 0;
                            if (ctlTemperatureGetState(sensors[i], &temperature) != CTL_RESULT_SUCCESS) continue;
                            const wchar_t* label = properties.type == CTL_TEMP_SENSORS_MEMORY ? L"Memory temperature" :
                                properties.type == CTL_TEMP_SENSORS_GPU ? L"GPU temperature" : L"Global temperature";
                            emit(rows, capacity, &count, prefix, label, temperature, L"°C");
                        }
                    }
                }

                uint32_t freqCount = 0;
                if (ctlEnumFrequencyDomains(devices[device], &freqCount, nullptr) == CTL_RESULT_SUCCESS && freqCount) {
                    std::vector<ctl_freq_handle_t> domains(freqCount);
                    if (ctlEnumFrequencyDomains(devices[device], &freqCount, domains.data()) == CTL_RESULT_SUCCESS) {
                        for (uint32_t i = 0; i < freqCount && count < capacity; ++i) {
                            ctl_freq_properties_t properties{};
                            properties.Size = sizeof(properties);
                            if (ctlFrequencyGetProperties(domains[i], &properties) != CTL_RESULT_SUCCESS) continue;
                            ctl_freq_state_t state{};
                            state.Size = sizeof(state);
                            if (ctlFrequencyGetState(domains[i], &state) != CTL_RESULT_SUCCESS) continue;
                            const wchar_t* label = properties.type == CTL_FREQ_DOMAIN_MEMORY ? L"Memory frequency" :
                                properties.type == CTL_FREQ_DOMAIN_MEDIA ? L"Media frequency" : L"GPU frequency";
                            emit(rows, capacity, &count, prefix, label, state.actual, L"MHz");
                            if (state.throttleReasons && count < capacity) {
                                auto& row = rows[count++];
                                swprintf_s(row.key, 128, L"Intel %s · Throttle flags", prefix);
                                swprintf_s(row.value, 512, L"0x%08X (driver-defined flags)", state.throttleReasons);
                            }
                        }
                    }
                }
            }
        }
    }
    ctlClose(api);
    if (count == 0 && capacity > 0) {
        swprintf_s(rows[count].key, 128, L"Intel IGCL provider");
        swprintf_s(rows[count++].value, 512, L"IGCL initialized, but no supported temperature or frequency sensors were returned");
    }
    return count;
}
