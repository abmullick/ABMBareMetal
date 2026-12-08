#ifndef ABM_ADVANCED_TUNING_H
#define ABM_ADVANCED_TUNING_H
#include <windows.h>
typedef void (*AdvancedAddRow)(const wchar_t *key, const wchar_t *value);
enum { ADV_PROFILE_RESPONSIVE=1, ADV_PROFILE_BALANCED=2, ADV_PROFILE_SUSTAINED=3 };
DWORD apply_advanced_profile(int profile);
DWORD restore_advanced_profile(void);
BOOL can_restore_advanced_profile(void);
void collect_advanced_info(AdvancedAddRow add_row);
#endif
