/* Temporal upscalers for the Direct3D 12 and Vulkan renderers: NVIDIA DLSS and
 * AMD FSR 2/3/4 (docs/GRAPHICS.md, "Temporal upscalers").
 *
 * Neither is part of the engine. The declarations come from the kits at build
 * time (-DNR_DLSS=ON, -DNR_FFX=ON, both outside the repository) and the
 * libraries are loaded at run time from the program's folder, where the user
 * puts them (render/upscale.h, nr_upscaler_library). DLSS is started by the
 * NGX library of the NVIDIA driver.
 *
 * Without the declarations or the library nr_ups_open() fails with the
 * reason and the renderer draws as if the setting were off. */
#ifndef NR_UPSCALERS_H
#define NR_UPSCALERS_H

#include "../render/gfx.h"

typedef struct nr_ups nr_ups;

enum { NR_UPS_D3D12 = 1, NR_UPS_VULKAN, NR_UPS_APIS };

/* Direct3D 12: only device (ID3D12Device). Vulkan: VkInstance, VkPhysicalDevice,
 * VkDevice and its vkGetDeviceProcAddr */
typedef struct { int api; void *device, *instance, *card, *get_device_proc; } nr_ups_device;
/* ID3D12Resource, or VkImage with its VkImageView */
typedef struct { void *image, *view; } nr_ups_image;

/* one picture; the images have exactly these sizes. Direct3D 12: the inputs
 * are ready for shaders that are not pixel shaders, the output for unordered
 * access. Vulkan: SHADER_READ_ONLY_OPTIMAL and GENERAL */
typedef struct {
    int view;                          /* 0 to 3 (nr_fx_up.view): each keeps its own history */
    nr_ups_image color, depth, motion; /* RGBA16F linear, R32F (near = 1, far = 0), RGBA16F in input pixels, towards
                                        * the frame before */
    nr_ups_image mask;                 /* RGBA16F, red: where the picture before is of little use (0 to 1) */
    nr_ups_image output;               /* RGBA16F */
    int in_w, in_h, out_w, out_h;
    float jitter[2];                   /* how far the picture was moved, input pixels (right and down) */
    float near_z, fov_y;               /* metres, radians */
    float ms;                          /* time since the picture before */
    bool reset;                        /* nothing before this one is of use */
} nr_ups_frame;

/* NULL: err says why */
nr_ups *nr_ups_open(const nr_ups_device *device, nr_gfx_upscaler which, nr_gfx_dlss_model model, char *err, size_t n);
/* the card must be idle when this returns true: nr_ups_run will free what
 * was made for another size */
bool nr_ups_resizes(const nr_ups *u, const nr_ups_frame *f);
/* records the work into list (ID3D12GraphicsCommandList, VkCommandBuffer);
 * what was bound in it is lost */
bool nr_ups_run(nr_ups *u, void *list, const nr_ups_frame *f, char *err, size_t n);
/* "NVIDIA DLSS 310.9.16", "AMD FSR 3.1.6" */
const char *nr_ups_name(const nr_ups *u);
/* the card must be idle */
void nr_ups_close(nr_ups *u);
/* Extensions that DLSS wants of the Vulkan instance and device, when its
 * library is there; returns how many of the device */
unsigned nr_ups_vulkan_extensions(const char *const **instance, unsigned *ninstance, const char *const **device);

#endif
