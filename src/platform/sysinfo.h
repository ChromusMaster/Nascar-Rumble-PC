#ifndef NR_SYSINFO_H
#define NR_SYSINFO_H

#include "../common/common.h"

typedef struct {
    u64 ram_total;
    int cpu_threads;
    char gpu_name[128];
    u64 gpu_vram;
    u32 gpu_vendor_id;   /* PCI vendor: 0x10DE NVIDIA, 0x1002 AMD, 0x8086 Intel; 0 = unknown */
    u32 gpu_device_id;   /* PCI device; 0 = unknown */
} nr_sysinfo;

bool nr_sysinfo_query(nr_sysinfo *si);
int nr_sysinfo_scale_limit(const nr_sysinfo *si, bool software_renderer);
void nr_sysinfo_describe(const nr_sysinfo *si, char *out, size_t n);

#endif
