#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <powrprof.h>
#include <stdio.h>
#include <wchar.h>
#include "performance_tuning.h"

static const GUID GUID_BALANCED = {0x381b4222,0xf694,0x41f0,{0x96,0x85,0xff,0x5b,0xb2,0x60,0xdf,0x2e}};
static const GUID GUID_HIGH_PERFORMANCE = {0x8c5e7fda,0xe8bf,0x4a96,{0x9a,0x85,0xa6,0xe2,0x3a,0x8c,0x63,0x5c}};
static const GUID GUID_POWER_SAVER = {0xa1841308,0x3541,0x4fab,{0xbc,0x81,0xf7,0x15,0x56,0xf2,0x0b,0x4a}};
static GUID g_previous_scheme;
static BOOL g_has_previous_scheme = FALSE;

const wchar_t *power_profile_label(int profile) {
    switch(profile) {
    case POWER_PROFILE_HIGH: return L"High performance";
    case POWER_PROFILE_SAVER: return L"Power saver";
    default: return L"Balanced";
    }
}

static BOOL get_active_scheme(GUID *scheme) {
    GUID *active = NULL;
    if (PowerGetActiveScheme(NULL, &active) != ERROR_SUCCESS || !active) return FALSE;
    *scheme = *active;
    LocalFree(active);
    return TRUE;
}

static void scheme_name(const GUID *scheme, wchar_t *name, DWORD chars) {
    DWORD bytes = chars * sizeof(wchar_t);
    name[0] = L'\0';
    if (PowerReadFriendlyName(NULL, scheme, NULL, NULL, (PUCHAR)name, &bytes) != ERROR_SUCCESS || !name[0])
        wcscpy_s(name, chars, L"Custom / vendor power plan");
}

void collect_power_info(PerformanceAddRow add_row) {
    if (!add_row) return;
    GUID active;
    wchar_t name[128];
    if (get_active_scheme(&active)) {
        scheme_name(&active, name, 128);
        add_row(L"Active Windows power plan", name);
    } else {
        add_row(L"Active Windows power plan", L"Unable to query current plan");
    }
    add_row(L"Performance tuning safety", L"Power-plan changes only; no registry, voltage, clock or firmware changes");
    add_row(L"Restore capability", g_has_previous_scheme ? L"Previous plan saved for this app session" : L"No session backup yet");
}

DWORD apply_power_profile(int profile) {
    const GUID *target = &GUID_BALANCED;
    if (profile == POWER_PROFILE_HIGH) target = &GUID_HIGH_PERFORMANCE;
    else if (profile == POWER_PROFILE_SAVER) target = &GUID_POWER_SAVER;
    else if (profile != POWER_PROFILE_BALANCED) return ERROR_INVALID_PARAMETER;

    GUID current;
    if (!get_active_scheme(&current)) return ERROR_GEN_FAILURE;
    if (!g_has_previous_scheme) {
        g_previous_scheme = current;
        g_has_previous_scheme = TRUE;
    }
    DWORD result = PowerSetActiveScheme(NULL, target);
    if (result != ERROR_SUCCESS) return result;
    return ERROR_SUCCESS;
}

DWORD restore_power_profile(void) {
    if (!g_has_previous_scheme) return ERROR_NOT_FOUND;
    DWORD result = PowerSetActiveScheme(NULL, &g_previous_scheme);
    if (result == ERROR_SUCCESS) g_has_previous_scheme = FALSE;
    return result;
}

BOOL can_restore_power_profile(void) {
    return g_has_previous_scheme;
}
