#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <wchar.h>
#include <stdio.h>
#include "performance_advisor.h"

#define SAMPLE_COUNT 30
static double cpu_samples[SAMPLE_COUNT];
static unsigned int sample_pos, sample_count;
static FILETIME prev_idle, prev_kernel, prev_user;
static BOOL have_cpu_baseline;
static DWORD high_cpu_streak, high_memory_streak;
static MEMORYSTATUSEX last_memory;
static BOOL have_memory;
static double last_cpu;

static ULONGLONG ft_value(FILETIME f) {
    ULARGE_INTEGER v; v.LowPart=f.dwLowDateTime; v.HighPart=f.dwHighDateTime; return v.QuadPart;
}
void advisor_sample(void) {
    FILETIME idle,kernel,user;
    if(GetSystemTimes(&idle,&kernel,&user)) {
        if(have_cpu_baseline) {
            ULONGLONG i=ft_value(idle)-ft_value(prev_idle);
            ULONGLONG k=ft_value(kernel)-ft_value(prev_kernel);
            ULONGLONG u=ft_value(user)-ft_value(prev_user);
            ULONGLONG total=k+u;
            if(total>0 && total>=i) {
                last_cpu=100.0*(double)(total-i)/(double)total;
                cpu_samples[sample_pos]=last_cpu;
                sample_pos=(sample_pos+1)%SAMPLE_COUNT;
                if(sample_count<SAMPLE_COUNT) sample_count++;
                if(last_cpu>=75.0) high_cpu_streak++; else high_cpu_streak=0;
            }
        }
        prev_idle=idle; prev_kernel=kernel; prev_user=user; have_cpu_baseline=TRUE;
    }
    ZeroMemory(&last_memory,sizeof(last_memory)); last_memory.dwLength=sizeof(last_memory);
    have_memory=GlobalMemoryStatusEx(&last_memory);
    if(have_memory && last_memory.dwMemoryLoad>=85) high_memory_streak++;
    else high_memory_streak=0;
}
static double cpu_average(void) {
    double total=0; unsigned int n=0;
    for(unsigned int i=0;i<sample_count;i++){total+=cpu_samples[i];n++;}
    return n?total/n:0;
}
static double cpu_peak(void) {
    double peak=0; for(unsigned int i=0;i<sample_count;i++) if(cpu_samples[i]>peak) peak=cpu_samples[i];
    return peak;
}
static void emit(AdvisorAddRow add,const wchar_t *k,const wchar_t *v){ if(add)add(k,v); }

void collect_advisor_report(AdvisorAddRow add) {
    if(!add) return;
    wchar_t b[256];
    swprintf_s(b,256,L"%u / %u one-second samples",sample_count,SAMPLE_COUNT);
    emit(add,L"Advisor measurement window",b);
    if(sample_count) {
        swprintf_s(b,256,L"%.1f%% average, %.1f%% peak",cpu_average(),cpu_peak());
        emit(add,L"Measured CPU load",b);
    } else emit(add,L"Measured CPU load",L"Collecting baseline; no valid samples yet");
    if(have_memory) {
        swprintf_s(b,256,L"%lu%% used; %.1f GB available of %.1f GB",
            last_memory.dwMemoryLoad,
            (double)last_memory.ullAvailPhys/1073741824.0,
            (double)last_memory.ullTotalPhys/1073741824.0);
        emit(add,L"Measured physical memory pressure",b);
        swprintf_s(b,256,L"%.1f GB committed of %.1f GB commit limit",
            (double)(last_memory.ullTotalPageFile-last_memory.ullAvailPageFile)/1073741824.0,
            (double)last_memory.ullTotalPageFile/1073741824.0);
        emit(add,L"System commit charge",b);
    } else emit(add,L"Measured physical memory pressure",L"Unavailable");

    if(sample_count<15) {
        emit(add,L"Optimization assessment",L"Baseline collection in progress; keep the PC in its normal workload for at least 15 seconds");
    } else {
        double avg=cpu_average();
        if(avg>=75.0 && high_cpu_streak>=8) {
            emit(add,L"Recommendation 1 - CPU",L"Sustained CPU saturation detected. Identify the CPU-heavy workload first; consider CPU Responsive only when plugged in and thermals are healthy.");
            emit(add,L"CPU recommendation confidence",L"Moderate: system-wide load is measured; the responsible process is not yet attributed");
        } else if(avg>=55.0) {
            emit(add,L"Recommendation 1 - CPU",L"CPU load is elevated but not consistently saturated. Profile the active application before changing processor policy.");
        } else {
            emit(add,L"Recommendation 1 - CPU",L"No sustained CPU bottleneck detected in the current sample window. Keep the existing CPU policy.");
        }

        if(have_memory && (last_memory.dwMemoryLoad>=85 || high_memory_streak>=10 ||
            last_memory.ullAvailPhys<1024ULL*1024*1024)) {
            emit(add,L"Recommendation 2 - Memory",L"Memory pressure is high. Inspect the largest application working sets, reduce workload concurrency, or consider a RAM upgrade if this recurs.");
            emit(add,L"Memory recommendation confidence",L"Moderate: current system memory pressure is measured; paging latency is not yet measured");
        } else {
            emit(add,L"Recommendation 2 - Memory",L"No critical physical-memory pressure detected in the latest sample.");
        }
        if(have_memory && last_memory.ullTotalPageFile>0) {
            double commit=100.0*(double)(last_memory.ullTotalPageFile-last_memory.ullAvailPageFile)/(double)last_memory.ullTotalPageFile;
            swprintf_s(b,256,L"%.1f%%",commit); emit(add,L"Commit limit utilisation",b);
            if(commit>=90.0) emit(add,L"Recommendation 3 - Commit",L"Commit charge is near its limit. Find high-commit applications and verify page-file system management; do not disable the page file.");
        }
    }

    DWORD mask=GetLogicalDrives(); BOOL low_space=FALSE;
    for(unsigned int i=0;i<26;i++) if(mask&(1u<<i)) {
        wchar_t root[4]={(wchar_t)(L'A'+i),L':',L'\\',0};
        if(GetDriveTypeW(root)==DRIVE_FIXED) {
            ULARGE_INTEGER avail,total,free_total;
            if(GetDiskFreeSpaceExW(root,&avail,&total,&free_total) && total.QuadPart>0) {
                double pct=100.0*(double)free_total.QuadPart/(double)total.QuadPart;
                if(pct<15.0) {
                    swprintf_s(b,256,L"Drive %c: only %.1f%% free",L'A'+i,pct);
                    emit(add,L"Storage capacity warning",b); low_space=TRUE;
                }
            }
        }
    }
    if(low_space) emit(add,L"Recommendation 4 - Storage",L"Free space on the flagged volume or expand capacity. Low free space is a capacity warning, not proof of an I/O bottleneck.");
    else emit(add,L"Recommendation 4 - Storage",L"No fixed volume is below the 15%% free-space warning threshold.");

    emit(add,L"GPU bottleneck assessment",L"Not assessed: per-engine GPU utilisation and dedicated-memory pressure telemetry are required before recommending GPU changes.");
    emit(add,L"Storage I/O bottleneck assessment",L"Not assessed: disk active time, queue depth and latency counters are not yet collected.");
    emit(add,L"Windows services policy",L"No services are disabled or recommended for blanket disabling. Recommendations are workload- and measurement-driven.");
    emit(add,L"Thermal / throttling assessment",L"Not assessed: reliable CPU package temperature and throttling telemetry is hardware/driver dependent.");
    emit(add,L"Advisor safety",L"Recommendations only; no automatic changes. Apply tuning only after reviewing evidence and impact.");
}
