#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif
#include "native_path.h"
#include "json_util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
#elif defined(__APPLE__)
  #include <sys/sysctl.h>
  #include <mach/mach.h>
  #include <time.h>
  #include <unistd.h>
#else
  #include <sys/sysinfo.h>
  #include <unistd.h>
#endif

void handle_path_get_special(const char *args, ipc_reply_t *reply)
{
    char name[64] = {0};
    if (!json_get_string(args, "name", name, sizeof(name))) 
    {
        ipc_reply_error(reply, "Missing 'name' argument");
        return;
    }

    char *path = platform_path_get_special(name);
    if (!path) 
    {
        ipc_reply_error(reply, "Unknown or unsupported special path");
        return;
    }

    // Escape backslashes for valid JSON: C:\Users -> C:\\Users
    size_t len = strlen(path);
    char json[1024];

    int p = snprintf(json, sizeof(json) ,"{\"success\":true,\"path\":\"");
    for (size_t i = 0; i < len; i++) 
    {
        unsigned char c = path[i];
        if (c == '\\')
        {
            json[p++] = '/'; 
        }
        else if (c == '"')
        {
            json[p++] = '\\';
            json[p++] = '"';
        }
        else
        {
            json[p++] = c; 
        }
    }
    json[p++] = '"';
    json[p++] = '}';
    json[p] = '\0';

    ipc_reply_send(reply, json);
    free(path);
}

void handle_path_get_all(const char *args, ipc_reply_t *reply)
{
    (void)args;
    static const char *keys[] = {
        "home", "appData", "localAppData", "desktop", "documents", "downloads", "temp"
    };
    size_t count = sizeof(keys) / sizeof(keys[0]);

    char json[2048];
    int p = snprintf(json, sizeof(json), "{");

    for (size_t k = 0; k < count; k++) 
    {
        char *path = platform_path_get_special(keys[k]);
        if (k > 0) json[p++] = ',';
        p += snprintf(json + p, sizeof(json) - (size_t)p ,"\"%s\":\"", keys[k]);
        if (path) 
        {
            for (size_t i = 0; path[i] != '\0'; i++) 
            {
                unsigned char c = path[i];
                if (c == '\\')     { json[p++] = '/'; }
                else if (c == '"') { json[p++] = '\\'; json[p++] = '"'; }
                else               { json[p++] = c; }
            }
            free(path);
        }
        json[p++] = '"';
    }

    json[p++] = '}';
    json[p] = '\0';

    ipc_reply_send(reply, json);
}

static void os_collect_telemetry(
    uint64_t *total_mem, uint64_t *free_mem, uint64_t *rss_bytes,
    uint64_t *uptime_sec, uint32_t *cpus, char *host, size_t host_cap)
{
    *total_mem = 0; *free_mem = 0; *rss_bytes = 0; *uptime_sec = 0; *cpus = 1;
    if (host && host_cap > 0) snprintf(host, host_cap, "unknown");

#ifdef _WIN32
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms))
    {
        *total_mem = (uint64_t)ms.ullTotalPhys;
        *free_mem = (uint64_t)ms.ullAvailPhys;
    }
    *uptime_sec = (uint64_t)(GetTickCount64() / 1000ULL);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.dwNumberOfProcessors > 0) *cpus = (uint32_t)si.dwNumberOfProcessors;
    DWORD hlen = (DWORD)host_cap;
    if (host && !GetComputerNameExA(ComputerNameDnsHostname, host, &hlen))
        snprintf(host, host_cap, "windows");
#elif defined(__APPLE__)
    uint64_t memsize = 0;
    size_t len = sizeof(memsize);
    if (sysctlbyname("hw.memsize", &memsize, &len, NULL, 0) == 0) *total_mem = memsize;

    vm_size_t page_size = 0;
    mach_port_t mach_port = mach_host_self();
    vm_statistics64_data_t vm_stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_page_size(mach_port, &page_size) == KERN_SUCCESS &&
        host_statistics64(mach_port, HOST_VM_INFO64, (host_info64_t)&vm_stats, &count) == KERN_SUCCESS)
    {
        *free_mem = (uint64_t)(vm_stats.free_count + vm_stats.inactive_count) * (uint64_t)page_size;
    }

    struct mach_task_basic_info info;
    mach_msg_type_number_t info_count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &info_count) == KERN_SUCCESS)
        *rss_bytes = (uint64_t)info.resident_size;

    struct timeval boottime;
    size_t bt_len = sizeof(boottime);
    int mib[2] = { CTL_KERN, KERN_BOOTTIME };
    if (sysctl(mib, 2, &boottime, &bt_len, NULL, 0) == 0)
    {
        time_t now = time(NULL);
        if (now > boottime.tv_sec) *uptime_sec = (uint64_t)(now - boottime.tv_sec);
    }

    int ncpu = 1;
    size_t ncpu_len = sizeof(ncpu);
    if (sysctlbyname("hw.ncpu", &ncpu, &ncpu_len, NULL, 0) == 0 && ncpu > 0) *cpus = (uint32_t)ncpu;
    if (host && gethostname(host, host_cap) != 0) snprintf(host, host_cap, "macos");
#else
    struct sysinfo si;
    if (sysinfo(&si) == 0)
    {
        uint64_t unit = si.mem_unit ? (uint64_t)si.mem_unit : 1ULL;
        *total_mem = (uint64_t)si.totalram * unit;
        *free_mem  = (uint64_t)si.freeram * unit;
        *uptime_sec = si.uptime > 0 ? (uint64_t)si.uptime : 0;
    }
    FILE *fp = fopen("/proc/self/statm", "r");
    if (fp)
    {
        unsigned long size_p = 0, res_p = 0;
        if (fscanf(fp, "%lu %lu", &size_p, &res_p) == 2)
        {
            long pg = sysconf(_SC_PAGESIZE);
            if (pg > 0) *rss_bytes = (uint64_t)res_p * (uint64_t)pg;
        }
        fclose(fp);
    }
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    if (ncpu > 0) *cpus = (uint32_t)ncpu;
    if (host && gethostname(host, host_cap) != 0) snprintf(host, host_cap, "linux");
#endif
    if (host) host[host_cap - 1] = '\0';
}

static const char* os_platform_name(void)
{
#ifdef __ANDROID__
    return "android";
#elif defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}

static const char* os_arch_name(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return "x64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__arm__) || defined(_M_ARM)
    return "arm";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return "unknown";
#endif
}

void handle_os_info(const char *args, ipc_reply_t *reply)
{
    (void)args;
    uint64_t total_mem = 0, free_mem = 0, rss_bytes = 0, uptime_sec = 0;
    uint32_t cpus = 1;
    char host[128] = {0};
    os_collect_telemetry(&total_mem, &free_mem, &rss_bytes, &uptime_sec, &cpus, host, sizeof(host));

    char clean_host[128] = {0};
    int hi = 0;
    for (int i = 0; host[i] && hi < (int)sizeof(clean_host) - 2; i++)
    {
        if (host[i] == '"' || host[i] == '\\') clean_host[hi++] = '_';
        else if ((unsigned char)host[i] >= 0x20) clean_host[hi++] = host[i];
    }

    char json[512];
    snprintf(
        json, sizeof(json),
        "{\"platform\":\"%s\",\"arch\":\"%s\",\"hostname\":\"%s\",\"cpus\":%u,"
        "\"totalMem\":%llu,\"freeMem\":%llu,\"rssBytes\":%llu,\"uptimeSeconds\":%llu}",
        os_platform_name(), os_arch_name(), clean_host, (unsigned)cpus,
        (unsigned long long)total_mem, (unsigned long long)free_mem,
        (unsigned long long)rss_bytes, (unsigned long long)uptime_sec
    );
    ipc_reply_send(reply, json);
}

void handle_os_get_memory(const char *args, ipc_reply_t *reply)
{
    (void)args;
    uint64_t total_mem = 0, free_mem = 0, rss_bytes = 0, uptime_sec = 0;
    uint32_t cpus = 1;
    os_collect_telemetry(&total_mem, &free_mem, &rss_bytes, &uptime_sec, &cpus, NULL, 0);

    char json[256];
    snprintf(
        json, sizeof(json),
        "{\"totalMem\":%llu,\"freeMem\":%llu,\"rssBytes\":%llu}",
        (unsigned long long)total_mem, (unsigned long long)free_mem, (unsigned long long)rss_bytes
    );
    ipc_reply_send(reply, json);
}

void handle_os_uptime(const char *args, ipc_reply_t *reply)
{
    (void)args;
    uint64_t total_mem = 0, free_mem = 0, rss_bytes = 0, uptime_sec = 0;
    uint32_t cpus = 1;
    os_collect_telemetry(&total_mem, &free_mem, &rss_bytes, &uptime_sec, &cpus, NULL, 0);

    char json[64];
    snprintf(json, sizeof(json), "{\"uptimeSeconds\":%llu}", (unsigned long long)uptime_sec);
    ipc_reply_send(reply, json);
}