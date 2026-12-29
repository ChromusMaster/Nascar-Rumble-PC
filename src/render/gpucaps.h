/* Which GPU the engine runs on, as far as the optional upscalers care.
 *
 * Identification uses the PCI vendor and the adapter name (DXGI on Windows,
 * sysfs on Linux); no driver or SDK call. When an upscaler SDK is integrated
 * its own capability query (NVIDIA NGX, AMD FidelityFX) becomes the
 * authority, because it also checks the driver.
 *
 *   NVIDIA RTX 20 (Turing), 30 (Ampere), 40 (Ada Lovelace), 50 (Blackwell):
 *     GeForce RTX numbers, TITAN RTX and Quadro RTX (Turing), RTX A-series
 *     (Ampere), "Ada Generation" and "Blackwell" professional cards.
 *   AMD RDNA 4: Radeon RX 9000 series and Radeon AI PRO R9000 cards.
 * Everything else (GTX, MX, Quadro P/T, other AMD, Intel, integrated GPUs)
 * has no vendor-specific upscaler; vendor-neutral ones (FSR 1/2/3) remain. */
#ifndef NR_GPUCAPS_H
#define NR_GPUCAPS_H

#include "../common/common.h"

#define NR_PCI_VENDOR_NVIDIA 0x10DEu
#define NR_PCI_VENDOR_AMD    0x1002u
#define NR_PCI_VENDOR_INTEL  0x8086u

typedef struct {
    u32 vendor_id;            /* PCI vendor (0 = unknown) */
    int rtx_series;           /* NVIDIA: 0 = not RTX; 20, 30, 40, 50 (50 also for newer) */
    const char *rtx_arch;     /* "Turing", "Ampere", "Ada Lovelace", "Blackwell", "" */
    int rdna;                 /* AMD: 2, 3 or 4 (Radeon RX 6000, 7000, 9000), 0 otherwise/unknown */
} nr_gpu_caps;

void nr_gpu_detect(u32 vendor_id, const char *gpu_name, nr_gpu_caps *out);

#endif
