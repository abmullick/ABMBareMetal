#ifndef ABM_CPU_INFO_H
#define ABM_CPU_INFO_H

typedef void (*CpuAddRow)(const wchar_t *key, const wchar_t *value);
void collect_cpu_info(CpuAddRow add_row);
BOOL get_cpu_utilization(double *percent);

#endif
