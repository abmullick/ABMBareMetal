#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdint.h>
#include <wchar.h>
#include "wmi_inventory.h"
#include "cpu_info.h"
#include "gpu_info.h"
#include "storage_info.h"
#include "performance_tuning.h"
#include "advanced_tuning.h"
#include "performance_advisor.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

#define APP_NAME L"ABM System Explorer"
#define ID_REFRESH 1001
#define ID_EXPORT  1002
#define ID_OVERVIEW 1101
#define ID_CPU 1102
#define ID_MEMORY 1103
#define ID_DISPLAY 1104
#define ID_STORAGE 1105
#define ID_OS 1106
#define ID_BOARD 1107
#define ID_NETWORK 1108
#define ID_DEVICES 1109
#define ID_PERFORMANCE 1110
#define ID_POWER_HIGH 1201
#define ID_POWER_BALANCED 1202
#define ID_POWER_SAVER 1203
#define ID_POWER_RESTORE 1204
#define ID_ADV_RESPONSIVE 1205
#define ID_ADV_BALANCED 1206
#define ID_ADV_SUSTAINED 1207
#define ID_ADV_RESTORE 1208
#define ID_ADVISOR 1111

static HINSTANCE g_instance;
static HWND g_window, g_content, g_status;
static HWND g_power_high, g_power_balanced, g_power_saver, g_power_restore;
static HWND g_adv_responsive, g_adv_balanced, g_adv_sustained, g_adv_restore;
static HFONT g_font, g_title_font, g_small_font;
static HBRUSH g_bg, g_panel, g_sidebar;
static COLORREF C_BG = RGB(14, 18, 27);
static COLORREF C_PANEL = RGB(23, 30, 43);
static COLORREF C_SIDEBAR = RGB(17, 23, 34);
static COLORREF C_TEXT = RGB(232, 238, 247);
static COLORREF C_MUTED = RGB(145, 159, 180);
static COLORREF C_ACCENT = RGB(74, 153, 255);

typedef struct { wchar_t key[128]; wchar_t value[512]; } InfoRow;
static InfoRow g_rows[1024];
static int g_row_count;
static int g_page = ID_OVERVIEW;
static int g_scroll_offset = 0;

static void add_row(const wchar_t *key, const wchar_t *value) {
    if (g_row_count >= 1024) return;
    wcsncpy_s(g_rows[g_row_count].key, 128, key, _TRUNCATE);
    wcsncpy_s(g_rows[g_row_count].value, 512, value && *value ? value : L"Not available", _TRUNCATE);
    g_row_count++;
}
static void set_row(const wchar_t *key, const wchar_t *value) {
    for (int i = 0; i < g_row_count; ++i) {
        if (_wcsicmp(g_rows[i].key, key) == 0) {
            wcsncpy_s(g_rows[i].value, 512, value && *value ? value : L"Not available", _TRUNCATE);
            return;
        }
    }
    add_row(key, value);
}
static void add_num(const wchar_t *key, unsigned long long n, const wchar_t *suffix) {
    wchar_t b[256]; swprintf_s(b, 256, L"%llu%s", n, suffix); add_row(key, b);
}
static void read_registry_string(HKEY root, const wchar_t *sub, const wchar_t *name, const wchar_t *label) {
    HKEY h; wchar_t b[256] = L"Not available"; DWORD type = 0, cb = sizeof(b);
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &h) == ERROR_SUCCESS) {
        RegQueryValueExW(h, name, NULL, &type, (BYTE*)b, &cb); RegCloseKey(h);
    }
    add_row(label, b);
}
static void collect_system(void) {
    g_row_count = 0;
    wchar_t b[256]; DWORD n = 256;
    if (GetComputerNameW(b, &n)) add_row(L"Computer name", b);
    else add_row(L"Computer name", L"Not available");

    SYSTEM_INFO si; GetNativeSystemInfo(&si);
    const wchar_t *arch = si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ? L"x64 (AMD64)" :
        si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ? L"ARM64" :
        si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ? L"x86" : L"Unknown";
    add_row(L"System architecture", arch);
    add_num(L"Logical processors", si.dwNumberOfProcessors, L"");
    collect_cpu_info(add_row);
    collect_gpu_info(add_row);
    collect_storage_info(add_row);
    collect_power_info(add_row);
    collect_advanced_info(add_row);
    advisor_sample();
    collect_advisor_report(add_row);
    add_row(L"CPU utilization", L"Sampling live usage...");
    { double initial_sample; get_cpu_utilization(&initial_sample); }

    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", L"Processor");
    read_registry_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName", L"Windows edition");
    read_registry_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion", L"Windows release");
    read_registry_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuild", L"OS build");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer", L"System manufacturer");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName", L"System model");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BaseBoardManufacturer", L"Motherboard manufacturer");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BaseBoardProduct", L"Motherboard model");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVendor", L"BIOS vendor");
    read_registry_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVersion", L"BIOS version");

    MEMORYSTATUSEX ms; ZeroMemory(&ms, sizeof(ms)); ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        add_num(L"Installed physical memory", ms.ullTotalPhys / (1024ULL*1024*1024), L" GB");
        add_num(L"Available physical memory", ms.ullAvailPhys / (1024ULL*1024*1024), L" GB");
        add_num(L"Memory in use", ms.dwMemoryLoad, L"%");
        add_num(L"Virtual memory total", ms.ullTotalVirtual / (1024ULL*1024*1024), L" GB");
    }

    ULONGLONG up = GetTickCount64() / 1000;
    wchar_t uptime[128]; swprintf_s(uptime, 128, L"%llu days, %llu hours, %llu minutes",
        up/86400, (up%86400)/3600, (up%3600)/60);
    add_row(L"System uptime", uptime);

    DISPLAY_DEVICEW dd; ZeroMemory(&dd, sizeof(dd)); dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(NULL, 0, &dd, 0)) {
        add_row(L"Graphics adapter", dd.DeviceString);
        add_row(L"Graphics device ID", dd.DeviceID);
    }
    DEVMODEW dm; ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm)) {
        wchar_t res[128]; swprintf_s(res, 128, L"%lu x %lu @ %lu Hz",
            dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
        add_row(L"Active display mode", res);
    }

    collect_wmi_inventory(add_row);

    DWORD drives = GetLogicalDrives();
    for (int i=0; i<26; ++i) if (drives & (1u<<i)) {
        wchar_t root[4] = { (wchar_t)(L'A'+i), L':', L'\\', 0 };
        if (GetDriveTypeW(root) == DRIVE_FIXED) {
            ULARGE_INTEGER freeb, totalb, totalfree;
            if (GetDiskFreeSpaceExW(root, &freeb, &totalb, &totalfree)) {
                wchar_t label[64], val[256];
                swprintf_s(label, 64, L"Drive %c: capacity", L'A'+i);
                swprintf_s(val, 256, L"%.1f GB total, %.1f GB free",
                    (double)totalb.QuadPart/1073741824.0, (double)freeb.QuadPart/1073741824.0);
                add_row(label, val);
            }
        }
    }
}

static void draw_text(HDC dc, int x, int y, const wchar_t *s, COLORREF color, HFONT font) {
    SetTextColor(dc, color); SetBkMode(dc, TRANSPARENT);
    HFONT old = (HFONT)SelectObject(dc, font); TextOutW(dc, x, y, s, (int)wcslen(s)); SelectObject(dc, old);
}
static void paint_content(HWND hwnd) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps);
    RECT rc; GetClientRect(hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(C_BG); FillRect(dc, &rc, bg); DeleteObject(bg);
    draw_text(dc, 30, 24, g_page == ID_OVERVIEW ? L"System overview" :
        g_page == ID_CPU ? L"Processor" : g_page == ID_MEMORY ? L"Memory" :
        g_page == ID_DISPLAY ? L"Display & graphics" : g_page == ID_STORAGE ? L"Storage" : L"Operating system",
        C_TEXT, g_title_font);
    draw_text(dc, 30, 58, L"Detected configuration  |  Read-only hardware inventory", C_MUTED, g_small_font);

    int y = 104, shown = 0;
    for (int i=0; i<g_row_count; ++i) {
        int include = g_page == ID_OVERVIEW ||
            (g_page == ID_CPU && (wcsstr(g_rows[i].key,L"Processor") || wcsstr(g_rows[i].key,L"architecture") || wcsstr(g_rows[i].key,L"processors"))) ||
            (g_page == ID_MEMORY && (wcsstr(g_rows[i].key,L"memory") || wcsstr(g_rows[i].key,L"Memory"))) ||
            (g_page == ID_DISPLAY && (wcsstr(g_rows[i].key,L"Graphics") || wcsstr(g_rows[i].key,L"display") || wcsstr(g_rows[i].key,L"Display") || wcsstr(g_rows[i].key,L"Video controller"))) ||
            (g_page == ID_STORAGE && (wcsstr(g_rows[i].key,L"Drive") || wcsstr(g_rows[i].key,L"Physical disk") || wcsstr(g_rows[i].key,L"Physical drive") || wcsstr(g_rows[i].key,L"Volume") || wcsstr(g_rows[i].key,L"Storage"))) ||
            (g_page == ID_OS && (wcsstr(g_rows[i].key,L"Windows") || wcsstr(g_rows[i].key,L"OS") || wcsstr(g_rows[i].key,L"System uptime")));
        if (!include) continue;
        RECT card = {24,y,rc.right-24,y+48}; HBRUSH p = CreateSolidBrush(C_PANEL);
        FillRect(dc,&card,p); DeleteObject(p);
        draw_text(dc,42,y+15,g_rows[i].key,C_MUTED,g_small_font);
        draw_text(dc,260,y+14,g_rows[i].value,C_TEXT,g_font);
        y += 56; shown++;
        if (y > rc.bottom-30) break;
    }
    if (!shown) draw_text(dc, 32, 120, L"No information is available in this category yet.", C_MUTED, g_font);
    EndPaint(hwnd, &ps);
}
static void add_button(HWND parent, const wchar_t *label, int id, int y) {
    HWND h = CreateWindowW(L"BUTTON", label, WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
        14,y,190,38,parent,(HMENU)(INT_PTR)id,g_instance,NULL);
    (void)h;
}
static void create_ui(HWND hwnd) {
    RECT r; GetClientRect(hwnd,&r);
    HWND side = CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,220,r.bottom,hwnd,NULL,g_instance,NULL);
    (void)side;
    add_button(hwnd,L"Overview",ID_OVERVIEW,100);
    add_button(hwnd,L"Processor",ID_CPU,146);
    add_button(hwnd,L"Memory",ID_MEMORY,192);
    add_button(hwnd,L"Display & graphics",ID_DISPLAY,238);
    add_button(hwnd,L"Storage",ID_STORAGE,284);
    add_button(hwnd,L"Operating system",ID_OS,330);
    add_button(hwnd,L"Motherboard & BIOS",ID_BOARD,376);
    add_button(hwnd,L"Network adapters",ID_NETWORK,422);
    add_button(hwnd,L"Connected devices",ID_DEVICES,468);
    add_button(hwnd,L"Performance tuning",ID_PERFORMANCE,514);
    add_button(hwnd,L"Optimization advisor",ID_ADVISOR,560);
    add_button(hwnd,L"Refresh",ID_REFRESH,606);
    add_button(hwnd,L"Export system report",ID_EXPORT,652);
    g_content = CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|SS_OWNERDRAW,220,0,r.right-220,r.bottom,hwnd,NULL,g_instance,NULL);
    g_status = CreateWindowW(L"STATIC",L"Ready  |  Hardware inventory is read-only; tuning actions require your confirmation.",WS_CHILD|WS_VISIBLE,16,r.bottom-28,850,20,hwnd,NULL,g_instance,NULL);
    g_power_high = CreateWindowW(L"BUTTON",L"High performance",WS_CHILD|BS_PUSHBUTTON,250,112,160,34,hwnd,(HMENU)(INT_PTR)ID_POWER_HIGH,g_instance,NULL);
    g_power_balanced = CreateWindowW(L"BUTTON",L"Balanced",WS_CHILD|BS_PUSHBUTTON,420,112,130,34,hwnd,(HMENU)(INT_PTR)ID_POWER_BALANCED,g_instance,NULL);
    g_power_saver = CreateWindowW(L"BUTTON",L"Power saver",WS_CHILD|BS_PUSHBUTTON,560,112,140,34,hwnd,(HMENU)(INT_PTR)ID_POWER_SAVER,g_instance,NULL);
    g_power_restore = CreateWindowW(L"BUTTON",L"Restore previous",WS_CHILD|BS_PUSHBUTTON,710,112,150,34,hwnd,(HMENU)(INT_PTR)ID_POWER_RESTORE,g_instance,NULL);
    ShowWindow(g_power_high,SW_HIDE); ShowWindow(g_power_balanced,SW_HIDE); ShowWindow(g_power_saver,SW_HIDE); ShowWindow(g_power_restore,SW_HIDE);
    g_adv_responsive = CreateWindowW(L"BUTTON",L"CPU responsive",WS_CHILD|BS_PUSHBUTTON,250,154,145,34,hwnd,(HMENU)(INT_PTR)ID_ADV_RESPONSIVE,g_instance,NULL);
    g_adv_balanced = CreateWindowW(L"BUTTON",L"CPU balanced",WS_CHILD|BS_PUSHBUTTON,405,154,145,34,hwnd,(HMENU)(INT_PTR)ID_ADV_BALANCED,g_instance,NULL);
    g_adv_sustained = CreateWindowW(L"BUTTON",L"Max sustained CPU",WS_CHILD|BS_PUSHBUTTON,560,154,165,34,hwnd,(HMENU)(INT_PTR)ID_ADV_SUSTAINED,g_instance,NULL);
    g_adv_restore = CreateWindowW(L"BUTTON",L"Restore CPU policy",WS_CHILD|BS_PUSHBUTTON,735,154,155,34,hwnd,(HMENU)(INT_PTR)ID_ADV_RESTORE,g_instance,NULL);
    ShowWindow(g_adv_responsive,SW_HIDE); ShowWindow(g_adv_balanced,SW_HIDE); ShowWindow(g_adv_sustained,SW_HIDE); ShowWindow(g_adv_restore,SW_HIDE);
}
static void export_report(void) {
    wchar_t path[MAX_PATH] = L"ABM-System-Report.txt";
    OPENFILENAMEW ofn; ZeroMemory(&ofn,sizeof(ofn)); ofn.lStructSize=sizeof(ofn);
    ofn.hwndOwner=g_window; ofn.lpstrFilter=L"Text report (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    ofn.lpstrFile=path; ofn.nMaxFile=MAX_PATH; ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST;
    ofn.lpstrDefExt=L"txt";
    if (!GetSaveFileNameW(&ofn)) return;
    FILE *f=NULL; _wfopen_s(&f,path,L"w, ccs=UTF-8"); if (!f) return;
    fwprintf(f,L"ABM System Explorer - System report\r\n\r\n");
    for(int i=0;i<g_row_count;i++) fwprintf(f,L"%-32s %s\r\n",g_rows[i].key,g_rows[i].value);
    fclose(f);
    MessageBoxW(g_window,L"Report saved successfully.",APP_NAME,MB_OK|MB_ICONINFORMATION);
}
static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch(msg) {
    case WM_CREATE: collect_system(); create_ui(hwnd); SetTimer(hwnd,1,1000,NULL); return 0;
    case WM_SIZE:
        if(g_content) MoveWindow(g_content,220,0,LOWORD(lp)-220,HIWORD(lp)-30,TRUE);
        if(g_status) MoveWindow(g_status,16,HIWORD(lp)-25,LOWORD(lp)-32,20,TRUE);
        InvalidateRect(hwnd,NULL,TRUE); return 0;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d=(DRAWITEMSTRUCT*)lp;
        if (d->hwndItem == g_content) {
            HBRUSH bg=CreateSolidBrush(C_BG); FillRect(d->hDC,&d->rcItem,bg); DeleteObject(bg);
            const wchar_t *heading = g_page == ID_OVERVIEW ? L"System overview" :
                g_page == ID_CPU ? L"Processor" : g_page == ID_MEMORY ? L"Memory" :
                g_page == ID_DISPLAY ? L"Display & graphics" : g_page == ID_STORAGE ? L"Storage" :
                g_page == ID_BOARD ? L"Motherboard & BIOS" : g_page == ID_NETWORK ? L"Network adapters" :
                g_page == ID_DEVICES ? L"Connected devices" : g_page == ID_PERFORMANCE ? L"Performance tuning" : g_page == ID_ADVISOR ? L"Optimization advisor" : L"Operating system";
            draw_text(d->hDC,30,24,heading,C_TEXT,g_title_font);
            draw_text(d->hDC,30,58,L"Detected configuration  |  Read-only hardware inventory",C_MUTED,g_small_font);

            int total=0, visible=0;
            for(int i=0;i<g_row_count;i++) {
                const wchar_t *key=g_rows[i].key;
                int include = g_page == ID_OVERVIEW ||
                    (g_page == ID_CPU && (wcsstr(key,L"Processor") || wcsstr(key,L"processor") ||
                        wcsstr(key,L"architecture") || wcsstr(key,L"processors") || wcsstr(key,L"CPU") ||
                        wcsstr(key,L"cache") || wcsstr(key,L"Cache") || wcsstr(key,L"SSE") ||
                        wcsstr(key,L"AVX") || wcsstr(key,L"AES") || wcsstr(key,L"BMI") ||
                        wcsstr(key,L"SHA") || wcsstr(key,L"Hardware virtualization") || wcsstr(key,L"NUMA"))) ||
                    (g_page == ID_MEMORY && (wcsstr(key,L"memory") || wcsstr(key,L"Memory"))) ||
                    (g_page == ID_DISPLAY && (wcsstr(key,L"Graphics") || wcsstr(key,L"display") ||
                        wcsstr(key,L"Display") || wcsstr(key,L"Video controller") || wcsstr(key,L"DXGI adapter"))) ||
                    (g_page == ID_STORAGE && (wcsstr(key,L"Drive") || wcsstr(key,L"Physical disk") || wcsstr(key,L"Physical drive") || wcsstr(key,L"Volume") || wcsstr(key,L"Storage"))) ||
                    (g_page == ID_BOARD && (wcsstr(key,L"Baseboard") || wcsstr(key,L"BIOS") || wcsstr(key,L"Motherboard"))) ||
                    (g_page == ID_NETWORK && wcsstr(key,L"Network adapter")) ||
                    (g_page == ID_DEVICES && wcsstr(key,L"PnP device")) ||
                    (g_page == ID_PERFORMANCE && (wcsstr(key,L"power") || wcsstr(key,L"Power") || wcsstr(key,L"Performance") || wcsstr(key,L"Restore") || wcsstr(key,L"Advanced"))) ||
                    (g_page == ID_OS && (wcsstr(key,L"Windows") || wcsstr(key,L"OS") || wcsstr(key,L"System uptime")));
                if(include) ++total;
            }

            int content_top = g_page == ID_PERFORMANCE ? 270 : 104;
            int available_height=d->rcItem.bottom-content_top;
            visible=available_height>0 ? available_height/56 : 1;
            SCROLLINFO si={0}; si.cbSize=sizeof(si); si.fMask=SIF_RANGE|SIF_PAGE|SIF_POS;
            si.nMin=0; si.nMax=total>0?total-1:0; si.nPage=(UINT)visible;
            int max_offset=total-visible; if(max_offset<0) max_offset=0;
            if(g_scroll_offset>max_offset) g_scroll_offset=max_offset;
            si.nPos=g_scroll_offset; SetScrollInfo(g_content,SB_VERT,&si,TRUE);

            int item_index=0, y=content_top;
            for(int i=0;i<g_row_count;i++) {
                const wchar_t *key=g_rows[i].key;
                int include = g_page == ID_OVERVIEW ||
                    (g_page == ID_CPU && (wcsstr(key,L"Processor") || wcsstr(key,L"processor") ||
                        wcsstr(key,L"architecture") || wcsstr(key,L"processors") || wcsstr(key,L"CPU") ||
                        wcsstr(key,L"cache") || wcsstr(key,L"Cache") || wcsstr(key,L"SSE") ||
                        wcsstr(key,L"AVX") || wcsstr(key,L"AES") || wcsstr(key,L"BMI") ||
                        wcsstr(key,L"SHA") || wcsstr(key,L"Hardware virtualization") || wcsstr(key,L"NUMA"))) ||
                    (g_page == ID_MEMORY && (wcsstr(key,L"memory") || wcsstr(key,L"Memory"))) ||
                    (g_page == ID_DISPLAY && (wcsstr(key,L"Graphics") || wcsstr(key,L"display") ||
                        wcsstr(key,L"Display") || wcsstr(key,L"Video controller") || wcsstr(key,L"DXGI adapter"))) ||
                    (g_page == ID_STORAGE && (wcsstr(key,L"Drive") || wcsstr(key,L"Physical disk") || wcsstr(key,L"Physical drive") || wcsstr(key,L"Volume") || wcsstr(key,L"Storage"))) ||
                    (g_page == ID_BOARD && (wcsstr(key,L"Baseboard") || wcsstr(key,L"BIOS") || wcsstr(key,L"Motherboard"))) ||
                    (g_page == ID_NETWORK && wcsstr(key,L"Network adapter")) ||
                    (g_page == ID_DEVICES && wcsstr(key,L"PnP device")) ||
                    (g_page == ID_PERFORMANCE && (wcsstr(key,L"power") || wcsstr(key,L"Power") || wcsstr(key,L"Performance") || wcsstr(key,L"Restore"))) || (g_page == ID_ADVISOR && (wcsstr(key,L"Advisor") || wcsstr(key,L"Measured") || wcsstr(key,L"Recommendation") || wcsstr(key,L"Memory pressure") || wcsstr(key,L"System commit") || wcsstr(key,L"Commit limit") || wcsstr(key,L"Storage capacity") || wcsstr(key,L"GPU") || wcsstr(key,L"gpu") || wcsstr(key,L"video memory") || wcsstr(key,L"frequency") || wcsstr(key,L"temperature") || wcsstr(key,L"throttling") || wcsstr(key,L"ACPI") || wcsstr(key,L"Storage I/O") || wcsstr(key,L"Windows services") || wcsstr(key,L"Thermal") || wcsstr(key,L"Process") || wcsstr(key,L"Top CPU") || wcsstr(key,L"Top memory") || wcsstr(key,L"Top process I/O") || wcsstr(key,L"CPU recommendation") || wcsstr(key,L"physical disk") || wcsstr(key,L"Physical disk") || wcsstr(key,L"Storage I/O") || wcsstr(key,L"Recommendation 5"))) ||
                    (g_page == ID_OS && (wcsstr(key,L"Windows") || wcsstr(key,L"OS") || wcsstr(key,L"System uptime")));
                if(!include) continue;
                if(item_index++ < g_scroll_offset) continue;
                if(y+48>d->rcItem.bottom-8) break;
                RECT card={24,y,d->rcItem.right-24,y+48}; HBRUSH p=CreateSolidBrush(C_PANEL);
                FillRect(d->hDC,&card,p); DeleteObject(p);
                draw_text(d->hDC,42,y+15,g_rows[i].key,C_MUTED,g_small_font);
                draw_text(d->hDC,260,y+14,g_rows[i].value,C_TEXT,g_font);
                y+=56;
            }
            if(!total) draw_text(d->hDC,32,180,L"No information is available in this category yet.",C_MUTED,g_font);
            if(g_page == ID_PERFORMANCE) {
                draw_text(d->hDC,250,205,L"Advanced CPU policy (AC power only): EPP, boost mode and core parking.",C_MUTED,g_small_font);
                draw_text(d->hDC,250,229,L"Hardware/firmware dependent. Changes require confirmation; original values can be restored in-session.",C_MUTED,g_small_font);
            }
            return TRUE;
        }
        int id=(int)d->CtlID;
        HBRUSH br=CreateSolidBrush(id==g_page?RGB(35,75,125):C_SIDEBAR);
        FillRect(d->hDC,&d->rcItem,br); DeleteObject(br);
        SetBkMode(d->hDC,TRANSPARENT); SetTextColor(d->hDC,id==g_page?RGB(255,255,255):C_MUTED);
        SelectObject(d->hDC,g_font); RECT t=d->rcItem; t.left+=18;
        wchar_t label[128]; GetWindowTextW(d->hwndItem,label,128);
        DrawTextW(d->hDC,label,-1,&t,DT_VCENTER|DT_SINGLELINE);
        return TRUE;
    }
    case WM_VSCROLL: {
        SCROLLINFO si={0}; si.cbSize=sizeof(si); si.fMask=SIF_ALL; GetScrollInfo(g_content,SB_VERT,&si);
        int max_offset=(int)si.nMax-(int)si.nPage+1; if(max_offset<0) max_offset=0;
        switch(LOWORD(wp)) {
        case SB_LINEUP: --g_scroll_offset; break;
        case SB_LINEDOWN: ++g_scroll_offset; break;
        case SB_PAGEUP: g_scroll_offset-=(int)si.nPage; break;
        case SB_PAGEDOWN: g_scroll_offset+=(int)si.nPage; break;
        case SB_THUMBPOSITION: case SB_THUMBTRACK: g_scroll_offset=si.nTrackPos; break;
        case SB_TOP: g_scroll_offset=0; break;
        case SB_BOTTOM: g_scroll_offset=max_offset; break;
        }
        if(g_scroll_offset<0) g_scroll_offset=0; if(g_scroll_offset>max_offset) g_scroll_offset=max_offset;
        si.fMask=SIF_POS; si.nPos=g_scroll_offset; SetScrollInfo(g_content,SB_VERT,&si,TRUE);
        InvalidateRect(g_content,NULL,TRUE); return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta=GET_WHEEL_DELTA_WPARAM(wp); g_scroll_offset -= delta/WHEEL_DELTA*3;
        if(g_scroll_offset<0) g_scroll_offset=0;
        InvalidateRect(g_content,NULL,TRUE); return 0;
    }
    case WM_TIMER: {
        if(wp==1) { advisor_sample(); collect_advisor_report(set_row); double usage; if(get_cpu_utilization(&usage)) {
            wchar_t value[64]; swprintf_s(value,64,L"%.1f%%",usage); set_row(L"CPU utilization",value);
            InvalidateRect(g_content,NULL,FALSE);
        }} return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wp)==ID_REFRESH) { g_scroll_offset=0; collect_system(); InvalidateRect(g_content,NULL,TRUE); }
        else if(LOWORD(wp)==ID_EXPORT) export_report();
        else if(LOWORD(wp)>=ID_ADV_RESPONSIVE && LOWORD(wp)<=ID_ADV_RESTORE) {
            int action=(int)LOWORD(wp);
            const wchar_t *name=action==ID_ADV_RESPONSIVE?L"CPU responsive":action==ID_ADV_BALANCED?L"CPU balanced":action==ID_ADV_SUSTAINED?L"maximum sustained CPU":L"restore original CPU policy";
            wchar_t prompt[640];
            swprintf_s(prompt,640,L"Apply %s?\n\nThis changes advanced AC processor power-policy values: energy-performance preference, CPU boost mode and core parking. It does not change voltage, clock limits, BIOS settings or battery/DC policy. Increased boost and unparked cores can increase heat, fan noise and power consumption.",name);
            if(MessageBoxW(hwnd,prompt,APP_NAME,MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES) {
                DWORD result=action==ID_ADV_RESTORE?restore_advanced_profile():apply_advanced_profile(action==ID_ADV_RESPONSIVE?ADV_PROFILE_RESPONSIVE:action==ID_ADV_BALANCED?ADV_PROFILE_BALANCED:ADV_PROFILE_SUSTAINED);
                if(result==ERROR_SUCCESS) {
                    collect_advanced_info(set_row);
                    SetWindowTextW(g_status,L"Advanced CPU policy updated. Check temperatures and stability under sustained load.");
                    ShowWindow(g_adv_restore,can_restore_advanced_profile()?SW_SHOW:SW_HIDE);
                    InvalidateRect(g_content,NULL,TRUE);
                } else {
                    wchar_t error_text[320]; swprintf_s(error_text,320,L"Could not apply advanced CPU policy (Windows error %lu). The platform or active power plan may not expose this setting.",result);
                    SetWindowTextW(g_status,error_text);
                    MessageBoxW(hwnd,error_text,APP_NAME,MB_OK|MB_ICONERROR);
                }
            }
        }
        else if(LOWORD(wp)>=ID_POWER_HIGH && LOWORD(wp)<=ID_POWER_RESTORE) {
            int action=(int)LOWORD(wp);
            const wchar_t *action_name = action==ID_POWER_HIGH ? L"High performance" : action==ID_POWER_BALANCED ? L"Balanced" : action==ID_POWER_SAVER ? L"Power saver" : L"Restore previous";
            wchar_t prompt[512];
            swprintf_s(prompt,512,L"Apply the %s Windows power plan?\n\nThis changes Windows power policy and may affect battery life, heat and fan noise. It does not overclock the CPU or GPU.",action_name);
            if(MessageBoxW(hwnd,prompt,APP_NAME,MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES) {
                DWORD result = action==ID_POWER_RESTORE ? restore_power_profile() : apply_power_profile(action==ID_POWER_HIGH?POWER_PROFILE_HIGH:action==ID_POWER_SAVER?POWER_PROFILE_SAVER:POWER_PROFILE_BALANCED);
                if(result==ERROR_SUCCESS) {
                    collect_power_info(set_row);
                    SetWindowTextW(g_status,L"Power plan updated. Monitor temperatures and system stability.");
                    ShowWindow(g_power_restore,can_restore_power_profile()?SW_SHOW:SW_HIDE);
                    InvalidateRect(g_content,NULL,TRUE);
                } else {
                    wchar_t error_text[256]; swprintf_s(error_text,256,L"Could not change power plan (Windows error %lu).",result);
                    SetWindowTextW(g_status,error_text);
                    MessageBoxW(hwnd,error_text,APP_NAME,MB_OK|MB_ICONERROR);
                }
            }
        }
        else if((LOWORD(wp)>=ID_OVERVIEW && LOWORD(wp)<=ID_OS) || (LOWORD(wp)>=ID_BOARD && LOWORD(wp)<=ID_PERFORMANCE) || LOWORD(wp)==ID_ADVISOR) {
            g_page=(int)LOWORD(wp); g_scroll_offset=0;
            int show_power = (g_page == ID_PERFORMANCE);
            ShowWindow(g_power_high,show_power?SW_SHOW:SW_HIDE); ShowWindow(g_power_balanced,show_power?SW_SHOW:SW_HIDE);
            ShowWindow(g_power_saver,show_power?SW_SHOW:SW_HIDE); ShowWindow(g_power_restore,(show_power && can_restore_power_profile())?SW_SHOW:SW_HIDE);
            ShowWindow(g_adv_responsive,show_power?SW_SHOW:SW_HIDE); ShowWindow(g_adv_balanced,show_power?SW_SHOW:SW_HIDE);
            ShowWindow(g_adv_sustained,show_power?SW_SHOW:SW_HIDE); ShowWindow(g_adv_restore,(show_power && can_restore_advanced_profile())?SW_SHOW:SW_HIDE);
            InvalidateRect(hwnd,NULL,TRUE);
        }
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc=(HDC)wp; SetTextColor(dc,C_MUTED); SetBkColor(dc,C_BG); return (LRESULT)g_bg;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(hwnd,&ps); RECT r; GetClientRect(hwnd,&r);
        RECT s={0,0,220,r.bottom}; FillRect(dc,&s,g_sidebar);
        draw_text(dc,22,28,L"ABM",RGB(255,255,255),g_title_font);
        draw_text(dc,22,58,L"SYSTEM EXPLORER",C_ACCENT,g_small_font);
        EndPaint(hwnd,&ps); return 0;
    }
    case WM_CLOSE: DestroyWindow(hwnd); return 0;
    case WM_DESTROY: KillTimer(hwnd,1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE prev,PWSTR cmd,int show) {
    (void)prev;(void)cmd; g_instance=instance;
    INITCOMMONCONTROLSEX ic={sizeof(ic),ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    g_bg=CreateSolidBrush(C_BG); g_panel=CreateSolidBrush(C_PANEL); g_sidebar=CreateSolidBrush(C_SIDEBAR);
    g_font=CreateFontW(17,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    g_title_font=CreateFontW(27,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    g_small_font=CreateFontW(13,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    WNDCLASSW wc={0}; wc.lpfnWndProc=wndproc; wc.hInstance=instance; wc.lpszClassName=L"ABMSystemExplorerWindow";
    wc.hCursor=LoadCursor(NULL,IDC_ARROW); wc.hbrBackground=g_bg; RegisterClassW(&wc);
    g_window=CreateWindowExW(0,wc.lpszClassName,APP_NAME,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1120,760,NULL,NULL,instance,NULL);
    if(!g_window) return 1;
    ShowWindow(g_window,show); UpdateWindow(g_window);
    MSG msg; while(GetMessageW(&msg,NULL,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    DeleteObject(g_font);DeleteObject(g_title_font);DeleteObject(g_small_font);
    DeleteObject(g_bg);DeleteObject(g_panel);DeleteObject(g_sidebar);
    return (int)msg.wParam;
}
