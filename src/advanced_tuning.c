#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <powrprof.h>
#include <wchar.h>
#include "advanced_tuning.h"

/* Processor power-policy GUIDs from the Windows power-management schema. */
static const GUID SUB_PROCESSOR = {0x54533251,0x82be,0x4824,{0x96,0xc1,0x47,0xb6,0x0b,0x74,0x0d,0x00}};
static const GUID SET_EPP = {0x36687f9e,0xe3a5,0x4dbf,{0xb1,0xdc,0x15,0xeb,0x38,0x1c,0x68,0x63}};
static const GUID SET_BOOST = {0xbe337238,0x0d82,0x4146,{0xa9,0x60,0x4f,0x37,0x49,0xd4,0x70,0xc7}};
static const GUID SET_PARK_MIN = {0x0cc5b647,0xc1df,0x4637,{0x89,0x1a,0xde,0xc3,0x5c,0x31,0x85,0x83}};
static const GUID SET_PARK_MAX = {0xea062031,0x0e34,0x4ff1,{0x9b,0x6d,0xeb,0x10,0x59,0x33,0x40,0x28}};

typedef struct {
    GUID scheme;
    DWORD epp, boost, park_min, park_max;
    BOOL valid;
} AdvancedBackup;

static AdvancedBackup g_backup;

static DWORD read_value(const GUID *scheme, const GUID *setting, DWORD *value) {
    return PowerReadACValueIndex(NULL, scheme, &SUB_PROCESSOR, setting, value);
}
static DWORD write_value(const GUID *scheme, const GUID *setting, DWORD value) {
    return PowerWriteACValueIndex(NULL, scheme, &SUB_PROCESSOR, setting, value);
}
static DWORD get_active(GUID *scheme) {
    GUID *p = NULL;
    DWORD e = PowerGetActiveScheme(NULL, &p);
    if (e == ERROR_SUCCESS && p) { *scheme = *p; LocalFree(p); }
    else if (p) LocalFree(p);
    return e;
}
static DWORD snapshot(AdvancedBackup *b) {
    DWORD e = get_active(&b->scheme); if (e) return e;
    if ((e=read_value(&b->scheme,&SET_EPP,&b->epp)) != ERROR_SUCCESS) return e;
    if ((e=read_value(&b->scheme,&SET_BOOST,&b->boost)) != ERROR_SUCCESS) return e;
    if ((e=read_value(&b->scheme,&SET_PARK_MIN,&b->park_min)) != ERROR_SUCCESS) return e;
    if ((e=read_value(&b->scheme,&SET_PARK_MAX,&b->park_max)) != ERROR_SUCCESS) return e;
    b->valid=TRUE; return ERROR_SUCCESS;
}
static DWORD restore_values(const AdvancedBackup *b) {
    DWORD e;
    if (!b->valid) return ERROR_NOT_FOUND;
    if ((e=write_value(&b->scheme,&SET_EPP,b->epp)) != ERROR_SUCCESS) return e;
    if ((e=write_value(&b->scheme,&SET_BOOST,b->boost)) != ERROR_SUCCESS) return e;
    if ((e=write_value(&b->scheme,&SET_PARK_MIN,b->park_min)) != ERROR_SUCCESS) return e;
    if ((e=write_value(&b->scheme,&SET_PARK_MAX,b->park_max)) != ERROR_SUCCESS) return e;
    return PowerSetActiveScheme(NULL,&b->scheme);
}
static DWORD apply_values(DWORD epp, DWORD boost, DWORD min_cores, DWORD max_cores) {
    GUID active; AdvancedBackup before={0}; DWORD e;
    if ((e=get_active(&active)) != ERROR_SUCCESS) return e;
    if ((e=snapshot(&before)) != ERROR_SUCCESS) return e;
    if ((e=write_value(&active,&SET_EPP,epp)) != ERROR_SUCCESS) return e;
    if ((e=write_value(&active,&SET_BOOST,boost)) != ERROR_SUCCESS) { restore_values(&before); return e; }
    if ((e=write_value(&active,&SET_PARK_MIN,min_cores)) != ERROR_SUCCESS) { restore_values(&before); return e; }
    if ((e=write_value(&active,&SET_PARK_MAX,max_cores)) != ERROR_SUCCESS) { restore_values(&before); return e; }
    e=PowerSetActiveScheme(NULL,&active);
    if (e != ERROR_SUCCESS) { restore_values(&before); return e; }
    if (!g_backup.valid) g_backup=before;
    return ERROR_SUCCESS;
}
DWORD apply_advanced_profile(int profile) {
    /* These values affect AC operation only. DC/battery policy is untouched. */
    switch(profile) {
    case ADV_PROFILE_RESPONSIVE: return apply_values(0,2,100,100);
    case ADV_PROFILE_BALANCED: return apply_values(50,1,50,100);
    case ADV_PROFILE_SUSTAINED: return apply_values(0,1,100,100);
    default: return ERROR_INVALID_PARAMETER;
    }
}
DWORD restore_advanced_profile(void) {
    DWORD e=restore_values(&g_backup);
    if (e==ERROR_SUCCESS) g_backup.valid=FALSE;
    return e;
}
BOOL can_restore_advanced_profile(void) { return g_backup.valid; }

void collect_advanced_info(AdvancedAddRow add_row) {
    GUID active; DWORD epp,boost,pmin,pmax;
    if (!add_row) return;
    if (get_active(&active)!=ERROR_SUCCESS) {
        add_row(L"Advanced CPU policy",L"Unable to query active power scheme"); return;
    }
    if (read_value(&active,&SET_EPP,&epp)==ERROR_SUCCESS) {
        wchar_t b[80]; swprintf_s(b,80,L"%lu / 100 (lower favours performance)",epp);
        add_row(L"Advanced CPU energy preference",b);
    } else add_row(L"Advanced CPU energy preference",L"Unsupported by this platform or plan");
    if (read_value(&active,&SET_BOOST,&boost)==ERROR_SUCCESS) {
        const wchar_t *v=boost==0?L"Disabled":boost==1?L"Enabled":boost==2?L"Aggressive":
            boost==3?L"Efficient aggressive":boost==4?L"Efficient enabled":L"Vendor / custom";
        add_row(L"Advanced CPU boost policy",v);
    } else add_row(L"Advanced CPU boost policy",L"Unsupported by this platform or plan");
    if (read_value(&active,&SET_PARK_MIN,&pmin)==ERROR_SUCCESS &&
        read_value(&active,&SET_PARK_MAX,&pmax)==ERROR_SUCCESS) {
        wchar_t b[96]; swprintf_s(b,96,L"Minimum %lu%%, maximum %lu%%",pmin,pmax);
        add_row(L"Advanced CPU core parking",b);
    } else add_row(L"Advanced CPU core parking",L"Unsupported by this platform or plan");
    add_row(L"Advanced tuning scope",L"AC power only; battery/DC settings are not changed");
    add_row(L"Advanced rollback",g_backup.valid?L"Original CPU policy saved for this app session":L"No advanced-policy backup");
}
