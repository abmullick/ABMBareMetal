#ifndef ABM_PERFORMANCE_TUNING_H
#define ABM_PERFORMANCE_TUNING_H
#include <windows.h>
typedef void (*PerformanceAddRow)(const wchar_t *key, const wchar_t *value);
enum { POWER_PROFILE_BALANCED = 0, POWER_PROFILE_HIGH = 1, POWER_PROFILE_SAVER = 2 };
void collect_power_info(PerformanceAddRow add_row);
DWORD apply_power_profile(int profile);
DWORD restore_power_profile(void);
BOOL can_restore_power_profile(void);
const wchar_t *power_profile_label(int profile);
#endif
