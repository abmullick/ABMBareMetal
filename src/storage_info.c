#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <stdio.h>
#include <wchar.h>
#include "storage_info.h"

static const wchar_t *bus_name(STORAGE_BUS_TYPE bus) {
    switch (bus) {
    case BusTypeScsi: return L"SCSI";
    case BusTypeAtapi: return L"ATAPI";
    case BusTypeAta: return L"ATA";
    case BusType1394: return L"IEEE 1394";
    case BusTypeSsa: return L"SSA";
    case BusTypeFibre: return L"Fibre Channel";
    case BusTypeUsb: return L"USB";
    case BusTypeRAID: return L"RAID";
    case BusTypeiScsi: return L"iSCSI";
    case BusTypeSas: return L"SAS";
    case BusTypeSata: return L"SATA";
    case BusTypeSd: return L"SD";
    case BusTypeMmc: return L"MMC";
    case BusTypeVirtual: return L"Virtual";
    case BusTypeFileBackedVirtual: return L"File-backed virtual";
    case BusTypeSpaces: return L"Storage Spaces";
    case BusTypeNvme: return L"NVMe";
    case BusTypeSCM: return L"Storage Class Memory";
    default: return L"Unknown / provider-specific";
    }
}

static void collect_physical_disks(StorageAddRow add_row) {
    unsigned int found = 0;
    for (DWORD index = 0; index < 32; ++index) {
        wchar_t path[64];
        swprintf_s(path, 64, L"\\\\.\\PhysicalDrive%lu", index);
        HANDLE disk = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  NULL, OPEN_EXISTING, 0, NULL);
        if (disk == INVALID_HANDLE_VALUE) continue;

        wchar_t prefix[64], value[256];
        swprintf_s(prefix, 64, L"Physical drive %lu - ", index);
        STORAGE_PROPERTY_QUERY query;
        ZeroMemory(&query, sizeof(query));
        query.PropertyId = StorageDeviceProperty;
        query.QueryType = PropertyStandardQuery;
        BYTE descriptor_buffer[2048];
        ZeroMemory(descriptor_buffer, sizeof(descriptor_buffer));
        DWORD returned = 0;
        if (DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                            descriptor_buffer, sizeof(descriptor_buffer), &returned, NULL) &&
            returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
            STORAGE_DEVICE_DESCRIPTOR *desc = (STORAGE_DEVICE_DESCRIPTOR*)descriptor_buffer;
            { wchar_t title[128]; swprintf_s(title, 128, L"Physical drive %lu", index); add_row(title, L"Accessible"); }
            swprintf_s(value, 256, L"%s", bus_name(desc->BusType));
            { wchar_t key[128]; swprintf_s(key, 128, L"%sBus type", prefix); add_row(key, value); }
            if (desc->RemovableMedia) {
                wchar_t key[128]; swprintf_s(key, 128, L"%sRemovable media", prefix);
                add_row(key, L"Yes");
            }
            if (desc->ProductIdOffset && desc->ProductIdOffset < returned) {
                wchar_t key[128], wide[128];
                swprintf_s(key, 128, L"%sProduct ID", prefix);
                char *product = (char*)(descriptor_buffer + desc->ProductIdOffset);
                if (MultiByteToWideChar(CP_ACP, 0, product, -1, wide, 128) > 0) add_row(key, wide);
            }
            if (desc->VendorIdOffset && desc->VendorIdOffset < returned) {
                wchar_t key[128], wide[128];
                swprintf_s(key, 128, L"%sVendor ID", prefix);
                char *vendor = (char*)(descriptor_buffer + desc->VendorIdOffset);
                if (MultiByteToWideChar(CP_ACP, 0, vendor, -1, wide, 128) > 0) add_row(key, wide);
            }
            if (desc->ProductRevisionOffset && desc->ProductRevisionOffset < returned) {
                wchar_t key[128], wide[128];
                swprintf_s(key, 128, L"%sFirmware revision", prefix);
                char *revision = (char*)(descriptor_buffer + desc->ProductRevisionOffset);
                if (MultiByteToWideChar(CP_ACP, 0, revision, -1, wide, 128) > 0) add_row(key, wide);
            }
        } else {
            { wchar_t title[128]; swprintf_s(title, 128, L"Physical drive %lu", index); add_row(title, L"Detected; descriptor unavailable"); }
        }

        DISK_GEOMETRY_EX geometry;
        if (DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0,
                            &geometry, sizeof(geometry), &returned, NULL)) {
            swprintf_s(value, 256, L"%.1f GB", (double)geometry.DiskSize.QuadPart / 1073741824.0);
            wchar_t key[128]; swprintf_s(key, 128, L"%sReported capacity", prefix);
            add_row(key, value);
        }
        CloseHandle(disk);
        ++found;
    }
    if (!found) add_row(L"Physical storage", L"No physical drives could be queried (permissions or provider limitations).");
}

static void collect_volumes(StorageAddRow add_row) {
    DWORD mask = GetLogicalDrives();
    unsigned int count = 0;
    for (unsigned int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        wchar_t root[] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
        UINT type = GetDriveTypeW(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_REMOTE) continue;

        wchar_t volume_name[MAX_PATH] = L"", label[MAX_PATH] = L"";
        wchar_t filesystem[MAX_PATH] = L"";
        DWORD serial = 0, max_component = 0, flags = 0;
        GetVolumeNameForVolumeMountPointW(root, volume_name, MAX_PATH);
        GetVolumeInformationW(root, label, MAX_PATH, &serial, &max_component, &flags,
                              filesystem, MAX_PATH);

        wchar_t key[128], value[512];
        swprintf_s(key, 128, L"Volume %c: type", L'A' + i);
        add_row(key, type == DRIVE_FIXED ? L"Fixed" : type == DRIVE_REMOVABLE ? L"Removable" : L"Network");

        swprintf_s(key, 128, L"Volume %c: label", L'A' + i);
        add_row(key, label[0] ? label : L"(no label)");
        swprintf_s(key, 128, L"Volume %c: filesystem", L'A' + i);
        add_row(key, filesystem[0] ? filesystem : L"Not reported");
        swprintf_s(key, 128, L"Volume %c: volume ID", L'A' + i);
        add_row(key, volume_name[0] ? volume_name : L"Not available");

        swprintf_s(key, 128, L"Volume %c: serial", L'A' + i);
        swprintf_s(value, 512, L"%08lX", serial);
        add_row(key, value);

        ULARGE_INTEGER available, total, free_total;
        if (GetDiskFreeSpaceExW(root, &available, &total, &free_total)) {
            swprintf_s(key, 128, L"Volume %c: capacity", L'A' + i);
            swprintf_s(value, 512, L"%.1f GB total, %.1f GB free (%.1f GB available)",
                       (double)total.QuadPart / 1073741824.0,
                       (double)free_total.QuadPart / 1073741824.0,
                       (double)available.QuadPart / 1073741824.0);
            add_row(key, value);
        }

        wchar_t device_path[] = { L'\\', L'\\', L'.', L'\\', (wchar_t)(L'A' + i), L':', 0 };
        HANDLE volume = CreateFileW(device_path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    NULL, OPEN_EXISTING, 0, NULL);
        if (volume != INVALID_HANDLE_VALUE) {
            BYTE extents_buffer[sizeof(VOLUME_DISK_EXTENTS) + sizeof(DISK_EXTENT) * 15];
            DWORD bytes = 0;
            if (DeviceIoControl(volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0,
                                extents_buffer, sizeof(extents_buffer), &bytes, NULL)) {
                VOLUME_DISK_EXTENTS *extents = (VOLUME_DISK_EXTENTS*)extents_buffer;
                wchar_t disks[256] = L"";
                for (DWORD e = 0; e < extents->NumberOfDiskExtents && e < 16; ++e) {
                    wchar_t one[32];
                    swprintf_s(one, 32, L"%sDisk %lu", e ? L", " : L"", extents->Extents[e].DiskNumber);
                    wcscat_s(disks, 256, one);
                }
                if (disks[0]) {
                    swprintf_s(key, 128, L"Volume %c: physical mapping", L'A' + i);
                    add_row(key, disks);
                }
            }
            CloseHandle(volume);
        }
        ++count;
    }
    if (!count) add_row(L"Storage volumes", L"No mounted volumes were found.");
}

void collect_storage_info(StorageAddRow add_row) {
    if (!add_row) return;
    add_row(L"Storage inventory", L"Windows storage and volume query");
    collect_physical_disks(add_row);
    collect_volumes(add_row);
}
