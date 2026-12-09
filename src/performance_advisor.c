#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <pdh.h>
#include <wchar.h>
#include <stdio.h>
#include "performance_advisor.h"
#include "gpu_telemetry.h"
#include "gpu_vendor_telemetry.h"
#include "cpu_telemetry.h"

#define SAMPLE_COUNT 30
static double cpu_samples[SAMPLE_COUNT];
static unsigned int sample_pos, sample_count;
static FILETIME prev_idle, prev_kernel, prev_user;
static BOOL have_cpu_baseline;
static DWORD high_cpu_streak, high_memory_streak;
static MEMORYSTATUSEX last_memory;
static BOOL have_memory;
static double last_cpu;
static ULONGLONG last_io_sample_ms;
static PDH_HQUERY disk_query;
static PDH_HCOUNTER disk_active_counter, disk_latency_counter, disk_queue_counter;
static PDH_HCOUNTER disk_read_counter, disk_write_counter;
static BOOL disk_counters_ready;
static double disk_active_pct, disk_latency_ms, disk_queue, disk_read_bps, disk_write_bps;
static BOOL have_disk_sample;
static void sample_processes(ULONGLONG system_delta);
static void sample_disk_counters(void);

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
                sample_processes(total);
                cpu_samples[sample_pos]=last_cpu;
                sample_pos=(sample_pos+1)%SAMPLE_COUNT;
                if(sample_count<SAMPLE_COUNT) sample_count++;
                if(last_cpu>=75.0) high_cpu_streak++; else high_cpu_streak=0;
            }
        }
        prev_idle=idle; prev_kernel=kernel; prev_user=user; have_cpu_baseline=TRUE;
    }
    sample_disk_counters();
    gpu_telemetry_sample();
    gpu_vendor_telemetry_sample();
    cpu_telemetry_sample();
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


#define PROCESS_LIMIT 512
typedef struct {
    DWORD pid;
    FILETIME created, kernel, user;
    double cpu_percent;
    SIZE_T working_set;
    ULONGLONG read_bytes, write_bytes;
    double io_read_bps, io_write_bps;
    wchar_t name[MAX_PATH];
    BOOL seen;
} ProcessSample;
static ProcessSample process_state[PROCESS_LIMIT];
static ProcessSample process_current[PROCESS_LIMIT];
static unsigned int process_current_count;
static double top_process_cpu;
static DWORD top_process_pid;
static DWORD top_process_streak;
static DWORD previous_top_process_pid;
static double init_disk_counters(void) {
    if(disk_counters_ready) return 1.0;
    if(PdhOpenQueryW(NULL,0,&disk_query)!=ERROR_SUCCESS) return 0.0;
    if(PdhAddEnglishCounterW(disk_query,L"\\PhysicalDisk(_Total)\\% Disk Time",0,&disk_active_counter)!=ERROR_SUCCESS ||
       PdhAddEnglishCounterW(disk_query,L"\\PhysicalDisk(_Total)\\Avg. Disk sec/Transfer",0,&disk_latency_counter)!=ERROR_SUCCESS ||
       PdhAddEnglishCounterW(disk_query,L"\\PhysicalDisk(_Total)\\Current Disk Queue Length",0,&disk_queue_counter)!=ERROR_SUCCESS ||
       PdhAddEnglishCounterW(disk_query,L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec",0,&disk_read_counter)!=ERROR_SUCCESS ||
       PdhAddEnglishCounterW(disk_query,L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec",0,&disk_write_counter)!=ERROR_SUCCESS) {
        PdhCloseQuery(disk_query); disk_query=NULL; return 0.0;
    }
    disk_counters_ready=TRUE; PdhCollectQueryData(disk_query); return 1.0;
}
static void sample_disk_counters(void) {
    if(!init_disk_counters()) { have_disk_sample=FALSE; return; }
    if(PdhCollectQueryData(disk_query)!=ERROR_SUCCESS) { have_disk_sample=FALSE; return; }
    PDH_FMT_COUNTERVALUE v;
    if(PdhGetFormattedCounterValue(disk_active_counter,PDH_FMT_DOUBLE,NULL,&v)==ERROR_SUCCESS) disk_active_pct=v.doubleValue;
    if(PdhGetFormattedCounterValue(disk_latency_counter,PDH_FMT_DOUBLE,NULL,&v)==ERROR_SUCCESS) disk_latency_ms=v.doubleValue*1000.0;
    if(PdhGetFormattedCounterValue(disk_queue_counter,PDH_FMT_DOUBLE,NULL,&v)==ERROR_SUCCESS) disk_queue=v.doubleValue;
    if(PdhGetFormattedCounterValue(disk_read_counter,PDH_FMT_DOUBLE,NULL,&v)==ERROR_SUCCESS) disk_read_bps=v.doubleValue;
    if(PdhGetFormattedCounterValue(disk_write_counter,PDH_FMT_DOUBLE,NULL,&v)==ERROR_SUCCESS) disk_write_bps=v.doubleValue;
    have_disk_sample=TRUE;
}

static ULONGLONG process_time(FILETIME k, FILETIME u) {
    return ft_value(k) + ft_value(u);
}
static void process_basename(wchar_t *path) {
    wchar_t *p=wcsrchr(path,L'\\');
    if(p && p[1]) memmove(path,p+1,(wcslen(p+1)+1)*sizeof(wchar_t));
}
static void sample_processes(ULONGLONG system_delta) {
    DWORD pids[PROCESS_LIMIT]; DWORD bytes=0;
    process_current_count=0;
    ULONGLONG now_ms=GetTickCount64();
    double elapsed=last_io_sample_ms && now_ms>last_io_sample_ms ? (double)(now_ms-last_io_sample_ms)/1000.0 : 0.0;
    last_io_sample_ms=now_ms;
    for(unsigned int i=0;i<PROCESS_LIMIT;i++) process_state[i].seen=FALSE;
    if(!EnumProcesses(pids,sizeof(pids),&bytes) || system_delta==0) return;
    DWORD count=bytes/sizeof(DWORD);
    if(count>PROCESS_LIMIT) count=PROCESS_LIMIT;
    for(DWORD i=0;i<count;i++) {
        DWORD pid=pids[i]; if(!pid) continue;
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!h) continue;
        FILETIME created,exited,kernel,user;
        PROCESS_MEMORY_COUNTERS_EX pmc; ZeroMemory(&pmc,sizeof(pmc)); pmc.cb=sizeof(pmc);
        IO_COUNTERS io; ZeroMemory(&io,sizeof(io));
        if(!GetProcessTimes(h,&created,&exited,&kernel,&user) ||
           !GetProcessMemoryInfo(h,(PROCESS_MEMORY_COUNTERS*)&pmc,sizeof(pmc)) ||
           !GetProcessIoCounters(h,&io)) { CloseHandle(h); continue; }
        ProcessSample *state=NULL;
        for(unsigned int j=0;j<PROCESS_LIMIT;j++) {
            if(process_state[j].pid==pid) { state=&process_state[j]; break; }
        }
        if(!state) {
            for(unsigned int j=0;j<PROCESS_LIMIT;j++) if(process_state[j].pid==0) { state=&process_state[j]; break; }
        }
        if(!state) { CloseHandle(h); continue; }
        ULONGLONG delta=0;
        BOOL same_process=(state->pid==pid && CompareFileTime(&state->created,&created)==0);
        if(same_process) {
            ULONGLONG old=process_time(state->kernel,state->user);
            ULONGLONG now=process_time(kernel,user);
            if(now>=old) delta=now-old;
        } else {
            ZeroMemory(state,sizeof(*state));
            state->pid=pid;
            state->created=created;
        }
        state->kernel=kernel; state->user=user; state->seen=TRUE;
        state->working_set=pmc.WorkingSetSize;
        if(elapsed>0.0 && same_process) {
            if(io.ReadTransferCount>=state->read_bytes) state->io_read_bps=(double)(io.ReadTransferCount-state->read_bytes)/elapsed;
            if(io.WriteTransferCount>=state->write_bytes) state->io_write_bps=(double)(io.WriteTransferCount-state->write_bytes)/elapsed;
        } else { state->io_read_bps=0; state->io_write_bps=0; }
        state->read_bytes=io.ReadTransferCount; state->write_bytes=io.WriteTransferCount;
        state->cpu_percent=100.0*(double)delta/(double)system_delta;
        wchar_t path[MAX_PATH]=L"";
        DWORD path_len=MAX_PATH;
        if(QueryFullProcessImageNameW(h,0,path,&path_len)) process_basename(path);
        else swprintf_s(path,MAX_PATH,L"PID %lu",pid);
        wcsncpy_s(state->name,MAX_PATH,path,_TRUNCATE);
        if(process_current_count<PROCESS_LIMIT) process_current[process_current_count++]=*state;
        CloseHandle(h);
    }
    /* Release stale PID slots so short-lived processes do not exhaust the table. */
    for(unsigned int i=0;i<PROCESS_LIMIT;i++) if(process_state[i].pid && !process_state[i].seen)
        ZeroMemory(&process_state[i],sizeof(process_state[i]));
    top_process_cpu=0; top_process_pid=0;
    for(unsigned int i=0;i<process_current_count;i++) if(process_current[i].cpu_percent>top_process_cpu) {
        top_process_cpu=process_current[i].cpu_percent; top_process_pid=process_current[i].pid;
    }
    if(top_process_cpu>=25.0 && top_process_pid) {
        if(top_process_pid==previous_top_process_pid) top_process_streak++;
        else top_process_streak=1;
    } else top_process_streak=0;
    previous_top_process_pid=top_process_pid;
}
static void emit_process_rankings(AdvisorAddRow add) {
    BOOL used[PROCESS_LIMIT]={0};
    wchar_t key[96],value[256];
    emit(add,L"Process attribution",L"Per-process CPU share and working-set measurements; protected/inaccessible processes may be omitted");
    for(int rank=0;rank<5;rank++) {
        int best=-1;
        for(unsigned int i=0;i<process_current_count;i++)
            if(!used[i] && (best<0 || process_current[i].cpu_percent>process_current[best].cpu_percent)) best=(int)i;
        if(best<0) break;
        used[best]=TRUE;
        swprintf_s(key,96,L"Top CPU process %d",rank+1);
        swprintf_s(value,256,L"%s (PID %lu) - %.1f%% of total CPU capacity",
            process_current[best].name,process_current[best].pid,process_current[best].cpu_percent);
        emit(add,key,value);
    }
    ZeroMemory(used,sizeof(used));
    for(int rank=0;rank<5;rank++) {
        int best=-1;
        for(unsigned int i=0;i<process_current_count;i++)
            if(!used[i] && (best<0 || process_current[i].io_read_bps+process_current[i].io_write_bps > process_current[best].io_read_bps+process_current[best].io_write_bps)) best=(int)i;
        if(best<0) break;
        used[best]=TRUE;
        swprintf_s(key,96,L"Top process I/O %d",rank+1);
        swprintf_s(value,256,L"%s (PID %lu) - read %.1f / write %.1f MB/s",process_current[best].name,process_current[best].pid,
            process_current[best].io_read_bps/1048576.0,process_current[best].io_write_bps/1048576.0);
        emit(add,key,value);
    }
    ZeroMemory(used,sizeof(used));
    for(int rank=0;rank<5;rank++) {
        int best=-1;
        for(unsigned int i=0;i<process_current_count;i++)
            if(!used[i] && (best<0 || process_current[i].working_set>process_current[best].working_set)) best=(int)i;
        if(best<0) break;
        used[best]=TRUE;
        swprintf_s(key,96,L"Top memory process %d",rank+1);
        swprintf_s(value,256,L"%s (PID %lu) - %.0f MB working set",
            process_current[best].name,process_current[best].pid,
            (double)process_current[best].working_set/1048576.0);
        emit(add,key,value);
    }
}

void collect_advisor_report(AdvisorAddRow add) {
    if(!add) return;
    wchar_t b[256];
    swprintf_s(b,256,L"%u / %u one-second samples",sample_count,SAMPLE_COUNT);
    emit(add,L"Advisor measurement window",b);
    if(sample_count) {
        swprintf_s(b,256,L"%.1f%% average, %.1f%% peak",cpu_average(),cpu_peak());
        emit(add,L"Measured CPU load",b);
    } else emit(add,L"Measured CPU load",L"Collecting baseline; no valid samples yet");
    emit_process_rankings(add);
    if(have_disk_sample) {
        swprintf_s(b,256,L"%.1f%% active; %.2f ms average transfer; %.2f queue; read %.1f / write %.1f MB/s",disk_active_pct,disk_latency_ms,disk_queue,disk_read_bps/1048576.0,disk_write_bps/1048576.0);
        emit(add,L"Measured physical disk activity",b);
    } else emit(add,L"Measured physical disk activity",L"PDH physical-disk counters unavailable on this Windows configuration");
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
            if(top_process_streak>=8 && top_process_cpu>=25.0) {
                wchar_t detail[256]; swprintf_s(detail,256,L"Process PID %lu currently consumes %.1f%% of total CPU capacity. Check whether its workload is expected before changing system-wide policy.",top_process_pid,top_process_cpu);
                emit(add,L"Recommendation 1 - CPU",detail);
                emit(add,L"CPU recommendation confidence",L"High for current top-process attribution; investigate workload context before taking action");
            } else {
                emit(add,L"Recommendation 1 - CPU",L"Sustained CPU saturation detected, but no single process is consistently dominant. Check parallel workloads, drivers and system activity.");
                emit(add,L"CPU recommendation confidence",L"Moderate: total CPU pressure measured; process attribution is distributed or transient");
            }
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

    cpu_telemetry_report(add);
    gpu_telemetry_report(add);
    gpu_vendor_telemetry_report(add);
    if(gpu_telemetry_memory_pressure()) {
        emit(add,L"GPU bottleneck assessment",L"Video-memory budget pressure detected on at least one adapter. This is memory pressure, not proof of GPU compute saturation.");
        emit(add,L"Recommendation 6 - GPU",L"Check the workload's texture, model and display-memory requirements; close unused GPU-heavy applications or lower application quality settings only if the workload is affected.");
        emit(add,L"GPU recommendation confidence",L"Moderate: DXGI reports usage near the current adapter memory budget; budget is dynamic and not the same as physical VRAM capacity.");
    } else {
        emit(add,L"GPU bottleneck assessment",L"GPU engine activity and DXGI memory budgets are sampled separately. No strong video-memory budget pressure is currently detected.");
        emit(add,L"Recommendation 6 - GPU",L"No GPU memory change recommended from current measurements.");
    }
    if(have_disk_sample && sample_count>=15) {
        if(disk_active_pct>=85.0 && disk_latency_ms>=20.0 && disk_queue>=1.0) {
            emit(add,L"Storage I/O bottleneck assessment",L"Possible sustained storage contention: high active time, transfer latency and queue are occurring together. Confirm during the workload that feels slow.");
            emit(add,L"Recommendation 5 - Storage I/O",L"Inspect the top process I/O list and correlate its activity with the slow application. Check drive health, background updates and workload pattern before changing storage settings.");
            emit(add,L"Storage I/O confidence",L"Moderate: multiple physical-disk counters indicate contention; thresholds are heuristics and depend on drive type and workload.");
        } else {
            emit(add,L"Storage I/O bottleneck assessment",L"No strong combined evidence of physical-disk contention in the latest sample. High throughput alone is not a bottleneck.");
            emit(add,L"Recommendation 5 - Storage I/O",L"No storage I/O change recommended from current measurements.");
        }
    } else emit(add,L"Storage I/O bottleneck assessment",L"Collecting physical-disk telemetry; PDH counters may be unavailable on some Windows configurations.");
    emit(add,L"Windows services policy",L"No services are disabled or recommended for blanket disabling. Recommendations are workload- and measurement-driven.");
    emit(add,L"Thermal / throttling assessment",L"Not assessed: reliable CPU package temperature and throttling telemetry is hardware/driver dependent.");
    emit(add,L"Advisor safety",L"Recommendations only; no automatic changes. Apply tuning only after reviewing evidence and impact.");
}
