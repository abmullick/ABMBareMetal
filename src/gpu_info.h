#ifndef ABM_GPU_INFO_H
#define ABM_GPU_INFO_H

typedef void (*GpuAddRow)(const wchar_t *key, const wchar_t *value);
void collect_gpu_info(GpuAddRow add_row);

#endif
