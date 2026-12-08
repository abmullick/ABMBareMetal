#ifndef ABM_WMI_INVENTORY_H
#define ABM_WMI_INVENTORY_H

typedef void (*WmiAddRow)(const wchar_t *key, const wchar_t *value);
void collect_wmi_inventory(WmiAddRow add_row);

#endif
