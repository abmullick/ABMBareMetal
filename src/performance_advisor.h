#ifndef ABM_PERFORMANCE_ADVISOR_H
#define ABM_PERFORMANCE_ADVISOR_H
#include <windows.h>
typedef void (*AdvisorAddRow)(const wchar_t *key, const wchar_t *value);
void advisor_sample(void);
void collect_advisor_report(AdvisorAddRow add_row);
#endif
