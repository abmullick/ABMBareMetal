#ifndef ABM_STORAGE_INFO_H
#define ABM_STORAGE_INFO_H

typedef void (*StorageAddRow)(const wchar_t *key, const wchar_t *value);
void collect_storage_info(StorageAddRow add_row);

#endif
