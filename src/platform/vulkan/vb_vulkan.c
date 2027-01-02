/* Vulkan video backend - Windows and Linux.
 *
 * The pipeline of vb_d3d12.c (high-resolution VRAM render target, read copy,
 * supersampling resolve, present shader, scene effects, HUD in a layer) with
 * Vulkan's objects, so that Linux has what only Direct3D 12 had: rays traced
 * by the card (VK_KHR_ray_query) and the temporal upscalers. The shaders are
 * those of the OpenGL renderer, compiled to SPIR-V beforehand (vk_glsl.h).
 *
 * Vulkan 1.0 is enough; the rays need 1.2 and their extensions. The library
 * is loaded at run time (vk_api.h). Everything is drawn into a picture of the
 * window's size, which is copied to the swap chain at the end: the formats of
 * swap chains differ, and a check of the renderers needs no window at all. */
#include "vk_api.h"

#include "../nr_sdl.h"
#ifdef NR_SDL3
#include <SDL3/SDL_vulkan.h>
#else
#include <SDL_vulkan.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../upscalers.h"
#include "../video.h"
#include "../../common/inflate.h"
#include "../../render/cas.h"
#include "../../render/ffx.h"
#include "../../render/fsr1.h"
#include "../../render/scenefx.h"
#include "../../render/texrep.h"
#include "../../render/upscale.h"
#include "spirv.h"
#include "vk_glsl.h"
#ifdef NR_VK_FFX
#include "nr_vk_ffx.h"
#endif

/* PSO_CAS.. are the AMD passes, built only when their setting is on */
enum { PSO_PRIM_OPAQUE = 0, PSO_PRIM_SEMI0, PSO_PRIM_SEMI1, PSO_PRIM_SEMI2, PSO_PRIM_SEMI3, PSO_UPLOAD, PSO_COPY, PSO_FILL,
       PSO_RESOLVE, PSO_PRESENT, PSO_OVERLAY, PSO_FXAA, PSO_CAS, PSO_EASU, PSO_RCAS,
       /* scene effects: into float targets, and console primitives over the finished picture */
       PSO_FX_SCENE16, PSO_FX_SCENE32, PSO_FX_SHADOW, PSO_FX_PRIM0, PSO_FX_PRIM_SEMI0, PSO_FX = PSO_FX_PRIM_SEMI0 + 4,
       PSO_FXZ = PSO_FX + NR_FXP_COUNT,                  /* the seven above with a depth buffer: written, then only tested */
       PSO_FX_LAYER = PSO_FXZ + 14,                      /* console primitives into the layer of the HUD: opaque, then the four blends */
       PSO_COUNT = PSO_FX_LAYER + 5 };

#define SLOTS 3                 /* command buffers in flight */
#define RING_SIZE (64u << 20)   /* vertices, constants and pictures on their way to the card, per slot */
#define SETS 1024               /* sets of textures per command buffer */
#define MARKS 64                /* measured stretches per command buffer */
#define FBS (NR_FXT_COUNT + 40)  /* framebuffers kept: every target alone, some with a depth buffer. Too few and a pass would not be drawn */
#define IMAGES 8                /* of the swap chain */
#define K_SIZE (NR_FX_CONSTS * 16)

typedef struct {
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view;
    int w, h, samples, fmt;     /* fmt: NR_FXF_* */
    bool target;
    VkImageLayout layout;
} vtex;

typedef struct { VkBuffer buf; VkDeviceMemory mem; u8 *map; VkDeviceAddress at; VkDeviceSize size; } vbuf;

typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkFence fence;
    bool sent;
    vbuf ring;
    VkDescriptorPool sets_pool;
    VkDescriptorSet consts;     /* set 0: the constants in this slot's ring */
    VkSemaphore acquired;
    int sets;
    int nmark;
    u8 mark[MARKS];
} vslot;

typedef struct {
    nr_vk_api f;
#ifdef NR_SDL3
    SDL_SharedObject *lib;
#else
    void *lib;
#endif
    SDL_Window *win;
    nr_vbackend *vb;
    VkInstance inst;
    VkDebugUtilsMessengerEXT messenger;
    VkPhysicalDevice phys;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties memory;
    VkDevice dev;
    u32 family;
    VkQueue queue;
    vslot slot[SLOTS];
    int slot_now;
    bool recording;
    VkDeviceSize ring_pos;
    VkDescriptorPool consts_pool;
    VkDescriptorSetLayout sl_consts, sl_tex, sl_rays;
    VkPipelineLayout pl, pl_rays;       /* the second one with the tree of the rays */
    VkSampler linear;
    VkRenderPass rp[4][4][2];           /* format, log2 of the samples, depth */
    struct { VkImageView c, z; VkFramebuffer fb; } fbs[FBS];
    int nfb;
    VkFramebuffer open;                 /* render pass being recorded */
    VkPipeline pso[PSO_COUNT], cur_pso;
    bool fx_rays[NR_FXP_COUNT];         /* the program is the one with the card's rays */
    u8 *spirv;
    int pso_ms, ms;                     /* MSAA samples: of the pipelines, of the VRAM target */
    /* what was bound last in this command buffer */
    VkImageView last_view[NR_FX_INPUTS];
    VkDescriptorSet last_set;
    nr_gcb last_cbd;
    VkDeviceSize last_cbd_at;
    bool last_cbd_ok;
    /* swap chain */
    VkSurfaceKHR surface;
    VkSwapchainKHR sc;
    VkImage sc_img[IMAGES];
    VkSemaphore sc_done[IMAGES];
    int sc_n, sc_w, sc_h;
    VkFormat sc_fmt;
    bool sc_vsync, sc_stale;
    VkSemaphore wait_sem, signal_sem;   /* of the next kick */
    vtex vram, vread, internal, upload, picture, overlay, final;
    vtex ffx_a, ffx_b;                  /* output-size targets of the AMD passes */
    vtex aa;                            /* the picture after FXAA (internal size) */
    vtex atlas;                         /* texture replacements (render/texrep.h) */
    vtex dummy;
    int atlas_n;
    vbuf readback;
    bool ffx_tried;
    int sx, sy, S, ax, ay;
    nr_gfx_settings s;
    nr_gcb cbd;
    nr_gpu_replay_state rp_state;
    nr_gpu_ops ops;
    /* scene effects (render/scenefx.h) */
    nr_fx *fx;
    vtex fxt[NR_FXT_COUNT];
    vtex fxz[NR_FXZ_COUNT];
    int fxz_now;
    vtex *scaled;                       /* the picture that nr_fx_mix reads */
    /* rays by the card: one tree per mesh, one over the instances */
    bool can_trace;
    const char *const *ups_inst, *const *ups_ext;       /* what the upscalers want of Vulkan */
    unsigned ups_ninst, ups_n;
    u32 scratch_align;
    struct { VkAccelerationStructureKHR as; vbuf buf; u32 serial; } blas[NR_RTG_MESHES];
    VkAccelerationStructureKHR tlas;
    vbuf tlas_buf, tlas_tmp;
    VkDescriptorPool rays_pool;
    VkDescriptorSet rays_set;
    /* temporal upscalers (upscalers.h) */
    nr_ups *up;
    int up_which, up_model;             /* what `up` was opened for */
    /* NR_GPU_TIME and nr_vbackend.measure: how long the card worked, by kind (mark) */
    VkQueryPool tq;
    bool tell;
    double gpu_ms[5];
    u64 gpu_frames;
} vk;

static const VkFormat k_formats[4] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32_SFLOAT };
static const size_t k_texel[4] = { 4, 8, 16, 4 };
#define DEPTH_FORMAT VK_FORMAT_D32_SFLOAT

/* ------------------------------------------------------------ helpers */

static VkResult check(vk *d, VkResult r)
{
    if (r == VK_ERROR_DEVICE_LOST) d->vb->device_lost = true;
    return r;
}

static int log2_of(int samples) { return samples >= 8 ? 3 : samples >= 4 ? 2 : samples >= 2 ? 1 : 0; }

static u32 memory_type(const vk *d, u32 bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags also)
{
    u32 i;
    for (i = 0; i < d->memory.memoryTypeCount; i++)
        if (bits >> i & 1u && (d->memory.memoryTypes[i].propertyFlags & (want | also)) == (want | also)) return i;
    for (i = 0; i < d->memory.memoryTypeCount; i++)
        if (bits >> i & 1u && (d->memory.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

static bool allocate(vk *d, const VkMemoryRequirements *r, VkMemoryPropertyFlags want, VkMemoryPropertyFlags also, bool address, VkDeviceMemory *out)
{
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryAllocateFlagsInfo af = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO };
    ai.allocationSize = r->size;
    ai.memoryTypeIndex = memory_type(d, r->memoryTypeBits, want, also);
    if (ai.memoryTypeIndex == UINT32_MAX) return false;
    if (address) { af.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT; ai.pNext = &af; }
    return d->f.AllocateMemory(d->dev, &ai, NULL, out) == VK_SUCCESS;
}

static void b_free(vk *d, vbuf *b)
{
    if (b->buf) d->f.DestroyBuffer(d->dev, b->buf, NULL);
    if (b->mem) d->f.FreeMemory(d->dev, b->mem, NULL);
    memset(b, 0, sizeof(*b));
}

/* host: the processor writes (or reads) it; else it lives on the card */
static bool b_make(vk *d, vbuf *b, VkDeviceSize size, VkBufferUsageFlags usage, bool host)
{
    VkBufferCreateInfo ci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements r;
    const bool address = (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) != 0;
    memset(b, 0, sizeof(*b));
    ci.size = size;
    ci.usage = usage;
    if (d->f.CreateBuffer(d->dev, &ci, NULL, &b->buf) != VK_SUCCESS) { b->buf = VK_NULL_HANDLE; return false; }
    d->f.GetBufferMemoryRequirements(d->dev, b->buf, &r);
    if (!allocate(d, &r, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                  host && (usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT) ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0, address, &b->mem) ||
        d->f.BindBufferMemory(d->dev, b->buf, b->mem, 0) != VK_SUCCESS ||
        (host && d->f.MapMemory(d->dev, b->mem, 0, VK_WHOLE_SIZE, 0, (void **)&b->map) != VK_SUCCESS)) {
        b_free(d, b);
        return false;
    }
    if (address) {
        VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO };
        ai.buffer = b->buf;
        b->at = d->f.GetBufferDeviceAddress(d->dev, &ai);
    }
    b->size = size;
    return true;
}

static VkCommandBuffer cb(const vk *d) { return d->slot[d->slot_now].cb; }

static void end_pass(vk *d)
{
    if (d->open) d->f.CmdEndRenderPass(cb(d));
    d->open = VK_NULL_HANDLE;
}

static void stage_of(VkImageLayout l, VkPipelineStageFlags *st, VkAccessFlags *ac)
{
    switch (l) {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: *st = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; *ac = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        *st = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        *ac = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: *st = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT; *ac = VK_ACCESS_SHADER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: *st = VK_PIPELINE_STAGE_TRANSFER_BIT; *ac = VK_ACCESS_TRANSFER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: *st = VK_PIPELINE_STAGE_TRANSFER_BIT; *ac = VK_ACCESS_TRANSFER_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_GENERAL: *st = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT; *ac = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT; break;
    default: *st = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT; *ac = 0; break;
    }
}

/* the picture will be used like this next; a render pass is closed for it */
static void to(vk *d, vtex *t, VkImageLayout l)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    VkPipelineStageFlags a, c;
    if (!t->img || t->layout == l) return;
    end_pass(d);
    stage_of(t->layout, &a, &b.srcAccessMask);
    stage_of(l, &c, &b.dstAccessMask);
    b.oldLayout = t->layout; b.newLayout = l;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t->img;
    b.subresourceRange.aspectMask = t->fmt < 0 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = b.subresourceRange.layerCount = 1;
    d->f.CmdPipelineBarrier(cb(d), a, c, 0, 0, NULL, 0, NULL, 1, &b);
    t->layout = l;
}

#define READ_ VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
#define DRAW_ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL

static void forget_bound(vk *d)
{
    d->cur_pso = VK_NULL_HANDLE;
    d->last_set = VK_NULL_HANDLE;
    memset(d->last_view, 0, sizeof(d->last_view));
    d->last_cbd_ok = false;
}

/* kinds: 0 a frame of the 3D, 1 a pass with rays, 2 the trees for them, 3 the upscaler, 4 a whole command buffer */
static int mark_begin(vk *d, int kind)
{
    vslot *s = &d->slot[d->slot_now];
    int i = s->nmark;
    if (!d->tq || i == MARKS || !d->recording) return -1;
    s->mark[i] = (u8)kind;
    d->f.CmdWriteTimestamp(s->cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, d->tq, (u32)((d->slot_now * MARKS + i) * 2));
    s->nmark++;
    return d->slot_now * MARKS + i;
}

static void mark_end(vk *d, int m)
{
    if (m < 0) return;
    if (d->recording && m / MARKS == d->slot_now) d->f.CmdWriteTimestamp(cb(d), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, d->tq, (u32)(m * 2 + 1));
}

/* the slot was drawn: adds up what was measured in it. A mark that was not
 * ended (the buffer was sent before) has no second time and is left out */
static void marks_read(vk *d, vslot *s)
{
    const int first = (int)(s - d->slot) * MARKS;
    int i;
    for (i = 0; i < s->nmark; i++) {
        u64 q[4] = { 0, 0, 0, 0 };
        double ms;
        if (d->f.GetQueryPoolResults(d->dev, d->tq, (u32)((first + i) * 2), 2, sizeof(q), q, 16, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT) != VK_SUCCESS) continue;
        if (!q[1] || !q[3] || q[2] <= q[0]) continue;
        ms = (double)(q[2] - q[0]) * (double)d->props.limits.timestampPeriod * 1e-6;
        d->gpu_ms[s->mark[i]] += ms;
        if (s->mark[i] == 0) d->gpu_frames++;
        if (s->mark[i] == 4) d->vb->gpu_worked += ms * 1e-3;
    }
    s->nmark = 0;
}

static void begin(vk *d)
{
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    vslot *s = &d->slot[d->slot_now];
    if (d->recording) return;
    d->f.ResetCommandPool(d->dev, s->pool, 0);
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    d->f.BeginCommandBuffer(s->cb, &bi);
    d->recording = true;
    d->open = VK_NULL_HANDLE;
    forget_bound(d);
    if (d->tq) {
        d->f.CmdResetQueryPool(s->cb, d->tq, (u32)(d->slot_now * MARKS * 2), MARKS * 2);
        mark_begin(d, 4);       /* always number 0 of the slot */
    }
}

static void wait_slot(vk *d, vslot *s)
{
    if (!s->sent) return;
    check(d, d->f.WaitForFences(d->dev, 1, &s->fence, VK_TRUE, UINT64_MAX));
    d->f.ResetFences(d->dev, 1, &s->fence);
    s->sent = false;
    if (d->tq) marks_read(d, s);
}

/* sends what was recorded and goes on with the next slot, once the card is
 * done with what that one holds */
static void kick(vk *d)
{
    static const VkPipelineStageFlags at = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    vslot *s = &d->slot[d->slot_now];
    if (!d->recording) return;
    end_pass(d);
    if (d->tq) mark_end(d, d->slot_now * MARKS);
    d->f.EndCommandBuffer(s->cb);
    si.commandBufferCount = 1; si.pCommandBuffers = &s->cb;
    if (d->wait_sem) { si.waitSemaphoreCount = 1; si.pWaitSemaphores = &d->wait_sem; si.pWaitDstStageMask = &at; }
    if (d->signal_sem) { si.signalSemaphoreCount = 1; si.pSignalSemaphores = &d->signal_sem; }
    s->sent = check(d, d->f.QueueSubmit(d->queue, 1, &si, s->fence)) == VK_SUCCESS;
    d->wait_sem = d->signal_sem = VK_NULL_HANDLE;
    d->recording = false;
    d->slot_now = (d->slot_now + 1) % SLOTS;
    s = &d->slot[d->slot_now];
    wait_slot(d, s);
    d->f.ResetDescriptorPool(d->dev, s->sets_pool, 0);
    s->sets = 0;
    d->ring_pos = 0;
}

/* the same, and waits until the card has nothing left to do: before
 * something it uses goes away or its content is read */
static void submit(vk *d)
{
    int i;
    kick(d);
    check(d, d->f.QueueWaitIdle(d->queue));
    for (i = 0; i < SLOTS; i++) wait_slot(d, &d->slot[i]);
}

/* room in the ring of this slot; sends and waits when it is full */
static VkDeviceSize ring_alloc(vk *d, VkDeviceSize size, VkDeviceSize align)
{
    VkDeviceSize at = (d->ring_pos + align - 1) / align * align;
    if (at + size > RING_SIZE) {
        bool had = d->recording;
        if (size > RING_SIZE) {
            static bool warned;
            if (!warned) { warned = true; NR_WARN("vulkan", "upload of %llu bytes larger than the %u MB ring; skipped", (unsigned long long)size, RING_SIZE >> 20); }
            return VK_WHOLE_SIZE;
        }
        kick(d);
        if (had) begin(d);
        at = 0;
    }
    d->ring_pos = at + size;
    return at;
}

/* ------------------------------------------------------------ pictures */

static void fb_drop(vk *d, VkImageView view)
{
    int i, n = 0;
    for (i = 0; i < d->nfb; i++) {
        if (!view || d->fbs[i].c == view || d->fbs[i].z == view) d->f.DestroyFramebuffer(d->dev, d->fbs[i].fb, NULL);
        else d->fbs[n++] = d->fbs[i];
    }
    d->nfb = n;
}

/* the card must be idle */
static void t_free(vk *d, vtex *t)
{
    if (t->view) { fb_drop(d, t->view); d->f.DestroyImageView(d->dev, t->view, NULL); }
    if (t->img) d->f.DestroyImage(d->dev, t->img, NULL);
    if (t->mem) d->f.FreeMemory(d->dev, t->mem, NULL);
    memset(t, 0, sizeof(*t));
    forget_bound(d);
}

/* fmt < 0: a depth buffer. A new picture is black (or far away); replacing
 * one sends what was recorded */
static bool t_make_as(vk *d, vtex *t, int w, int h, bool target, int samples, int fmt, bool storage)
{
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryRequirements r;
    VkImageSubresourceRange all;
    if (t->img && t->w == w && t->h == h && t->samples == samples && t->fmt == fmt) return true;
    if (t->img) { submit(d); t_free(d, t); }
    if (w <= 0 || h <= 0 || (u32)w > d->props.limits.maxImageDimension2D || (u32)h > d->props.limits.maxImageDimension2D) return false;
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt < 0 ? DEPTH_FORMAT : k_formats[fmt];
    ci.extent.width = (u32)w; ci.extent.height = (u32)h; ci.extent.depth = 1;
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = (VkSampleCountFlagBits)samples;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (samples == 1 && fmt >= 0) ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (target) ci.usage |= fmt < 0 ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (storage) ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (d->f.CreateImage(d->dev, &ci, NULL, &t->img) != VK_SUCCESS) { memset(t, 0, sizeof(*t)); return false; }
    d->f.GetImageMemoryRequirements(d->dev, t->img, &r);
    memset(&all, 0, sizeof(all));
    all.aspectMask = fmt < 0 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    all.levelCount = all.layerCount = 1;
    vi.image = t->img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = ci.format;
    vi.subresourceRange = all;
    if (!allocate(d, &r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, false, &t->mem) || d->f.BindImageMemory(d->dev, t->img, t->mem, 0) != VK_SUCCESS ||
        d->f.CreateImageView(d->dev, &vi, NULL, &t->view) != VK_SUCCESS) {
        t_free(d, t);
        return false;
    }
    t->w = w; t->h = h; t->samples = samples; t->fmt = fmt; t->target = target;
    t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    begin(d);
    to(d, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (fmt < 0) {
        VkClearDepthStencilValue z = { 0.0f, 0 };
        d->f.CmdClearDepthStencilImage(cb(d), t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &z, 1, &all);
        to(d, t, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    } else {
        VkClearColorValue c;
        memset(&c, 0, sizeof(c));
        d->f.CmdClearColorImage(cb(d), t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c, 1, &all);
        to(d, t, target ? DRAW_ : READ_);
    }
    return true;
}

static bool t_make(vk *d, vtex *t, int w, int h, bool target) { return t_make_as(d, t, w, h, target, 1, NR_FXF_RGBA8, false); }

static void t_clear(vk *d, vtex *t, const float rgba[4])
{
    VkImageSubresourceRange all;
    VkClearColorValue c;
    memset(&all, 0, sizeof(all));
    all.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    all.levelCount = all.layerCount = 1;
    memcpy(c.float32, rgba, sizeof(c.float32));
    to(d, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    d->f.CmdClearColorImage(cb(d), t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c, 1, &all);
    to(d, t, DRAW_);
}

/* copies rows of pixels into a region of a picture through the ring */
static void upload_region(vk *d, vtex *t, int x, int y, int w, int h, const void *px, int pitch_px)
{
    const size_t bpp = k_texel[t->fmt], row = (size_t)w * bpp;
    VkBufferImageCopy c;
    VkImageLayout before;
    VkDeviceSize at;
    int j;
    at = ring_alloc(d, (VkDeviceSize)row * (VkDeviceSize)h, 16);
    if (at == VK_WHOLE_SIZE) return;
    begin(d);
    for (j = 0; j < h; j++) memcpy(d->slot[d->slot_now].ring.map + at + (size_t)j * row, (const u8 *)px + (size_t)j * (size_t)pitch_px * bpp, row);
    before = t->layout;
    memset(&c, 0, sizeof(c));
    c.bufferOffset = at;
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageOffset.x = x; c.imageOffset.y = y;
    c.imageExtent.width = (u32)w; c.imageExtent.height = (u32)h; c.imageExtent.depth = 1;
    to(d, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    d->f.CmdCopyBufferToImage(cb(d), d->slot[d->slot_now].ring.buf, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    to(d, t, before == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ? READ_ : before);
}

/* ------------------------------------------------------------ drawing */

static VkRenderPass pass_for(vk *d, int fmt, int samples, bool depth)
{
    VkRenderPass *p = &d->rp[fmt][log2_of(samples)][depth];
    VkAttachmentDescription at[2];
    VkAttachmentReference c = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }, z = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp;
    VkSubpassDependency dep;
    VkRenderPassCreateInfo ci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    if (*p) return *p;
    memset(at, 0, sizeof(at));
    at[0].format = k_formats[fmt];
    at[0].samples = (VkSampleCountFlagBits)samples;
    at[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[0].initialLayout = at[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at[1] = at[0];
    at[1].format = DEPTH_FORMAT;
    at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    memset(&sp, 0, sizeof(sp));
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &c;
    if (depth) sp.pDepthStencilAttachment = &z;
    /* what was drawn into the same pictures before this pass is finished */
    memset(&dep, 0, sizeof(dep));
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    ci.attachmentCount = depth ? 2 : 1;
    ci.pAttachments = at;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    ci.dependencyCount = 1;
    ci.pDependencies = &dep;
    if (d->f.CreateRenderPass(d->dev, &ci, NULL, p) != VK_SUCCESS) *p = VK_NULL_HANDLE;
    return *p;
}

/* draws go into this picture (and depth buffer) from here on */
static bool enter(vk *d, vtex *t, vtex *z)
{
    VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkFramebuffer fb = VK_NULL_HANDLE;
    VkRenderPass rp = pass_for(d, t->fmt, t->samples, z != NULL);
    int i;
    if (!rp || !t->view) return false;
    to(d, t, DRAW_);
    if (z) to(d, z, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (i = 0; i < d->nfb && !fb; i++) if (d->fbs[i].c == t->view && d->fbs[i].z == (z ? z->view : VK_NULL_HANDLE)) fb = d->fbs[i].fb;
    if (!fb) {
        VkFramebufferCreateInfo ci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        VkImageView v[2];
        if (d->nfb == FBS) return false;
        v[0] = t->view; v[1] = z ? z->view : VK_NULL_HANDLE;
        ci.renderPass = rp;
        ci.attachmentCount = z ? 2 : 1;
        ci.pAttachments = v;
        ci.width = (u32)t->w; ci.height = (u32)t->h; ci.layers = 1;
        if (d->f.CreateFramebuffer(d->dev, &ci, NULL, &fb) != VK_SUCCESS) return false;
        d->fbs[d->nfb].c = v[0]; d->fbs[d->nfb].z = v[1]; d->fbs[d->nfb].fb = fb;
        d->nfb++;
    }
    if (d->open == fb) return true;
    end_pass(d);
    bi.renderPass = rp;
    bi.framebuffer = fb;
    bi.renderArea.extent.width = (u32)t->w; bi.renderArea.extent.height = (u32)t->h;
    d->f.CmdBeginRenderPass(cb(d), &bi, VK_SUBPASS_CONTENTS_INLINE);
    d->open = fb;
    return true;
}

/* the set of these textures; what a shader does not read is the dummy */
static VkDescriptorSet textures(vk *d, vtex *const *in, int n)
{
    vslot *s = &d->slot[d->slot_now];
    VkImageView v[NR_FX_INPUTS];
    VkDescriptorImageInfo ii[NR_FX_INPUTS];
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSet set;
    int i;
    for (i = 0; i < NR_FX_INPUTS; i++) v[i] = i < n && in[i] && in[i]->view && in[i]->layout == READ_ ? in[i]->view : d->dummy.view;
    if (d->last_set && memcmp(v, d->last_view, sizeof(v)) == 0) return d->last_set;
    ai.descriptorPool = s->sets_pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &d->sl_tex;
    if (d->f.AllocateDescriptorSets(d->dev, &ai, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
    s->sets++;
    for (i = 0; i < NR_FX_INPUTS; i++) {
        ii[i].sampler = VK_NULL_HANDLE;     /* part of the layout */
        ii[i].imageView = v[i];
        ii[i].imageLayout = READ_;
    }
    w.dstSet = set;
    w.descriptorCount = NR_FX_INPUTS;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = ii;
    d->f.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    memcpy(d->last_view, v, sizeof(v));
    d->last_set = set;
    return set;
}

/* n vertices with pipeline pso into target t (depth buffer z, may be NULL),
 * reading in[0..nin). k: constants of a scene effect, or NULL */
static void draw(vk *d, int pso, vtex *const *in, int nin, const nr_gvtx *v, int n, const int *sc, float factor, vtex *t, vtex *z, const float (*k)[4])
{
    const VkDeviceSize bytes = (VkDeviceSize)n * sizeof(nr_gvtx);
    const float bf[4] = { factor, factor, factor, factor };
    const bool rays = pso >= PSO_FX && pso < PSO_FX + NR_FXP_COUNT && d->fx_rays[pso - PSO_FX];
    VkDeviceSize at, base;
    VkDescriptorSet sets[3];
    VkViewport vp;
    VkRect2D r;
    vslot *s;
    u32 off[2];
    int i, x0, y0, x1, y1;
    if (!d->pso[pso]) return;
    begin(d);
    if (d->slot[d->slot_now].sets >= SETS - 1) { kick(d); begin(d); }
    /* all of it at once: after this nothing is sent in the middle */
    base = ring_alloc(d, 512 + K_SIZE + 256 + bytes, 256);
    if (base == VK_WHOLE_SIZE) return;
    s = &d->slot[d->slot_now];
    d->cbd.target[0] = (float)t->w; d->cbd.target[1] = (float)t->h; d->cbd.target[2] = d->cbd.target[3] = 0;
    at = base;
    if (!d->last_cbd_ok || memcmp(&d->cbd, &d->last_cbd, sizeof(d->cbd)) != 0) {
        memcpy(s->ring.map + at, &d->cbd, sizeof(d->cbd));
        d->last_cbd = d->cbd;
        d->last_cbd_at = at;
        d->last_cbd_ok = true;
        at += 256;
    }
    off[0] = (u32)d->last_cbd_at;
    off[1] = 0;
    if (k) {
        memcpy(s->ring.map + at, k, K_SIZE);
        off[1] = (u32)at;
        at += K_SIZE;
    }
    memcpy(s->ring.map + at, v, (size_t)bytes);
    d->ring_pos = at + bytes;
    for (i = 0; i < nin; i++) if (in[i]) to(d, in[i], READ_);
    if (!enter(d, t, z)) return;
    sets[0] = s->consts;
    sets[1] = textures(d, in, nin);
    sets[2] = d->rays_set;
    if (!sets[1] || (rays && !sets[2])) return;
    vp.x = vp.y = 0; vp.width = (float)t->w; vp.height = (float)t->h; vp.minDepth = 0; vp.maxDepth = 1;
    d->f.CmdSetViewport(s->cb, 0, 1, &vp);
    x0 = sc[0] < 0 ? 0 : sc[0]; y0 = sc[1] < 0 ? 0 : sc[1];
    x1 = sc[2] > t->w ? t->w : sc[2]; y1 = sc[3] > t->h ? t->h : sc[3];
    if (x1 <= x0 || y1 <= y0) return;
    r.offset.x = x0; r.offset.y = y0; r.extent.width = (u32)(x1 - x0); r.extent.height = (u32)(y1 - y0);
    d->f.CmdSetScissor(s->cb, 0, 1, &r);
    d->f.CmdSetBlendConstants(s->cb, bf);
    if (d->cur_pso != d->pso[pso]) { d->f.CmdBindPipeline(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d->pso[pso]); d->cur_pso = d->pso[pso]; }
    d->f.CmdBindDescriptorSets(s->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, rays ? d->pl_rays : d->pl, 0, rays ? 3 : 2, sets, 2, off);
    d->f.CmdBindVertexBuffers(s->cb, 0, 1, &s->ring.buf, &at);
    d->f.CmdDraw(s->cb, (u32)n, 1, 0, 0);
}

static void quad(vk *d, int pso, vtex *src, int x0, int y0, int x1, int y1, float u1, float v1, vtex *t)
{
    nr_gvtx q[6];
    int sc[4];
    sc[0] = x0; sc[1] = y0; sc[2] = x1; sc[3] = y1;
    nr_gpu_quad(q, (float)x0, (float)y0, (float)x1, (float)y1, 0, 0, u1, v1);
    draw(d, pso, &src, 1, q, 6, sc, 0, t, NULL, NULL);
}

/* ------------------------------------------------------------ replay ops */

static void op_draw(void *ctx, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    vk *d = (vk *)ctx;
    vtex *in[2];
    in[0] = &d->vread; in[1] = &d->atlas;
    d->cbd.pass[0] = (float)pass;
    draw(d, pass ? PSO_PRIM_SEMI0 + (mode & 3) : PSO_PRIM_OPAQUE, in, 2, v, n, sc, (mode & 3) == 3 ? 0.25f : 0.5f, &d->vram, NULL, NULL);
}

static void op_upload(void *ctx, int x, int y, int w, int h, const u32 *rgba)
{
    vk *d = (vk *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    upload_region(d, &d->upload, x, y, cw, ch, rgba, w);
    quad(d, PSO_UPLOAD, &d->upload, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy, 0, 0, &d->vram);
}

static void op_fill(void *ctx, int x, int y, int w, int h, const float col[4])
{
    vk *d = (vk *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    memcpy(d->cbd.color, col, sizeof(d->cbd.color));
    quad(d, PSO_FILL, NULL, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy, 0, 0, &d->vram);
}

static void op_copy(void *ctx, int sx, int sy, int dx, int dy, int w, int h, int mask)
{
    vk *d = (vk *)ctx;
    int cw = w, ch = h;
    if (dx + cw > 1024) cw = 1024 - dx;
    if (dy + ch > 512) ch = 512 - dy;
    if (sx + cw > 1024) cw = 1024 - sx;
    if (sy + ch > 512) ch = 512 - sy;
    if (cw <= 0 || ch <= 0) return;
    d->cbd.quad[0] = (float)(dx * d->sx); d->cbd.quad[1] = (float)(dy * d->sy);
    d->cbd.quad[2] = (float)(sx * d->sx); d->cbd.quad[3] = (float)(sy * d->sy);
    d->cbd.color[0] = (mask & GC_CHECKMASK) ? 1.0f : 0.0f;
    d->cbd.color[1] = (mask & GC_SETMASK) ? 1.0f : 0.0f;
    d->cbd.color[2] = d->cbd.color[3] = 0.0f;
    quad(d, PSO_COPY, &d->vread, dx * d->sx, dy * d->sy, (dx + cw) * d->sx, (dy + ch) * d->sy, 0, 0, &d->vram);
}

static void op_refresh(void *ctx, int x0, int y0, int x1, int y1)
{
    vk *d = (vk *)ctx;
    const VkImageSubresourceLayers one = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    const VkOffset3D at = { x0 * d->sx, y0 * d->sy, 0 };
    const VkExtent3D ex = { (u32)((x1 - x0) * d->sx), (u32)((y1 - y0) * d->sy), 1 };
    if (x1 <= x0 || y1 <= y0) return;
    begin(d);
    to(d, &d->vram, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    to(d, &d->vread, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (d->ms > 1) {
        /* MSAA: the samples of the region averaged into the read copy */
        VkImageResolve r;
        r.srcSubresource = r.dstSubresource = one;
        r.srcOffset = r.dstOffset = at;
        r.extent = ex;
        d->f.CmdResolveImage(cb(d), d->vram.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->vread.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    } else {
        VkImageCopy c;
        c.srcSubresource = c.dstSubresource = one;
        c.srcOffset = c.dstOffset = at;
        c.extent = ex;
        d->f.CmdCopyImage(cb(d), d->vram.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->vread.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    }
    to(d, &d->vread, READ_);
    to(d, &d->vram, DRAW_);
}

/* the native rectangle x, y of the VRAM, ow x oh pixels at the internal
 * resolution, into the target t: supersampling averaged; MSAA resolved first */
static void resolve_area(vk *d, vtex *t, int x, int y, int ow, int oh)
{
    if (d->ms > 1) {
        int x1 = x + ow / d->S, y1 = y + oh / d->S;
        op_refresh(d, x, y, x1 > 1024 ? 1024 : x1, y1 > 512 ? 512 : y1);
    }
    d->cbd.resolve[0] = (float)(x * d->sx);
    d->cbd.resolve[1] = (float)(y * d->sy);
    d->cbd.resolve[2] = (float)d->ax; d->cbd.resolve[3] = (float)d->ay;
    quad(d, PSO_RESOLVE, d->ms > 1 ? &d->vread : &d->vram, 0, 0, ow, oh, 0, 0, t);
    to(d, t, READ_);
    to(d, &d->vram, DRAW_);
}

/* ------------------------------------------------------------ pipelines */

typedef struct { const void *code; size_t size; } code;

static code program(const vk *d, int which)
{
    code c;
    c.code = d->spirv + k_spirv[which].at;
    c.size = k_spirv[which].size;
    return c;
}

static VkShaderModule module(vk *d, code c)
{
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    VkShaderModule m;
    ci.codeSize = c.size;
    ci.pCode = (const u32 *)c.code;
    return d->f.CreateShaderModule(d->dev, &ci, NULL, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
}

/* what a pipeline is made of besides its program; blend kinds as in vb_d3d12.c.
 * depth: 0 none, 1 tested and written, 2 only tested */
typedef struct { int blend, fmt, samples, depth; bool rays; const VkSpecializationInfo *options; } recipe;

static void blend_of(int kind, VkPipelineColorBlendAttachmentState *b)
{
    const VkBlendFactor one = VK_BLEND_FACTOR_ONE, zero = VK_BLEND_FACTOR_ZERO, k = VK_BLEND_FACTOR_CONSTANT_COLOR;
    memset(b, 0, sizeof(*b));
    b->colorWriteMask = 15;
    b->srcColorBlendFactor = one; b->dstColorBlendFactor = zero; b->colorBlendOp = VK_BLEND_OP_ADD;
    b->srcAlphaBlendFactor = one; b->dstAlphaBlendFactor = zero; b->alphaBlendOp = VK_BLEND_OP_ADD;
    b->blendEnable = kind != 0;
    switch (kind % 10) {
    case 1: if (kind < 10) { b->srcColorBlendFactor = k; b->dstColorBlendFactor = k; } else { b->srcColorBlendFactor = k; b->dstColorBlendFactor = k; b->dstAlphaBlendFactor = VK_BLEND_FACTOR_CONSTANT_ALPHA; } break;
    case 2: b->dstColorBlendFactor = one; break;
    case 3: b->dstColorBlendFactor = one; b->colorBlendOp = VK_BLEND_OP_REVERSE_SUBTRACT; break;
    case 4: b->srcColorBlendFactor = k; b->dstColorBlendFactor = one; break;
    case 5: b->srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; b->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; break;
    case 6: b->dstColorBlendFactor = one; b->colorBlendOp = VK_BLEND_OP_MAX; break;
    default: break;
    }
    if (kind >= 10) {
        /* the layer of the HUD (NR_FXD_LAYER): alpha is what is left of the picture under it */
        b->srcAlphaBlendFactor = zero;
        if (kind >= 12) b->dstAlphaBlendFactor = one;
    }
}

static bool make_pso(vk *d, int idx, code ps, const recipe *r, char *err, size_t n)
{
    static const VkVertexInputAttributeDescription at[] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 8 }, { 2, 0, VK_FORMAT_R32G32_SFLOAT, 24 },
        { 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32 }, { 4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 48 }, { 5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 64 },
        { 6, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 80 }
    };
    static const VkVertexInputBindingDescription bd = { 0, sizeof(nr_gvtx), VK_VERTEX_INPUT_RATE_VERTEX };
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS };
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState ba;
    VkPipelineColorBlendStateCreateInfo bs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipeline p = VK_NULL_HANDLE;
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
    memset(st, 0, sizeof(st));
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT; st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[0].module = module(d, program(d, NR_VKS_VS)); st[1].module = module(d, ps);
    st[0].pName = st[1].pName = "main";
    st[1].pSpecializationInfo = r->options;
    vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bd;
    vi.vertexAttributeDescriptionCount = NR_ARRAY_COUNT(at); vi.pVertexAttributeDescriptions = at;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vs.viewportCount = vs.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
    ms.rasterizationSamples = (VkSampleCountFlagBits)r->samples;
    ds.depthTestEnable = r->depth != 0; ds.depthWriteEnable = r->depth == 1; ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    blend_of(r->blend, &ba);
    bs.attachmentCount = 1; bs.pAttachments = &ba;
    dy.dynamicStateCount = NR_ARRAY_COUNT(dyn); dy.pDynamicStates = dyn;
    ci.stageCount = 2; ci.pStages = st;
    ci.pVertexInputState = &vi; ci.pInputAssemblyState = &ia; ci.pViewportState = &vs; ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms; ci.pDepthStencilState = r->depth ? &ds : NULL; ci.pColorBlendState = &bs; ci.pDynamicState = &dy;
    ci.layout = r->rays ? d->pl_rays : d->pl;
    ci.renderPass = pass_for(d, r->fmt, r->samples, r->depth != 0);
    if (st[0].module && st[1].module && ci.renderPass) res = d->f.CreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    if (st[0].module) d->f.DestroyShaderModule(d->dev, st[0].module, NULL);
    if (st[1].module) d->f.DestroyShaderModule(d->dev, st[1].module, NULL);
    if (d->pso[idx]) { d->f.DestroyPipeline(d->dev, d->pso[idx], NULL); d->pso[idx] = VK_NULL_HANDLE; d->cur_pso = VK_NULL_HANDLE; }
    if (res != VK_SUCCESS) { snprintf(err, n, "vkCreateGraphicsPipelines failed (%d) for pipeline %d", (int)res, idx); return false; }
    d->pso[idx] = p;
    return true;
}

static bool make_plain(vk *d, int idx, int which, int blend, int fmt, int samples, int depth, char *err, size_t n)
{
    recipe r;
    memset(&r, 0, sizeof(r));
    r.blend = blend; r.fmt = fmt; r.samples = samples; r.depth = depth;
    return make_pso(d, idx, program(d, which), &r, err, n);
}

/* those that draw into the VRAM target follow its sample count */
static bool vram_pipelines(vk *d, int samples, char *err, size_t n)
{
    static const struct { int idx, which, blend; } list[] = {
        { PSO_PRIM_OPAQUE, NR_VKS_PRIM, 0 }, { PSO_PRIM_SEMI0, NR_VKS_PRIM, 1 }, { PSO_PRIM_SEMI1, NR_VKS_PRIM, 2 }, { PSO_PRIM_SEMI2, NR_VKS_PRIM, 3 },
        { PSO_PRIM_SEMI3, NR_VKS_PRIM, 4 }, { PSO_UPLOAD, NR_VKS_UPLOAD, 0 }, { PSO_COPY, NR_VKS_COPY, 0 }, { PSO_FILL, NR_VKS_FILL, 0 },
    };
    size_t i;
    for (i = 0; i < NR_ARRAY_COUNT(list); i++) if (!make_plain(d, list[i].idx, list[i].which, list[i].blend, NR_FXF_RGBA8, samples, 0, err, n)) return false;
    d->pso_ms = samples;
    return true;
}

/* builds the AMD passes the settings need (once; without them the frame
 * falls back to the scaling filter / no sharpening) */
static void ffx_prepare(vk *d, const nr_gfx_settings *s)
{
#ifdef NR_VK_FFX
    char err[300];
    recipe r;
    code c;
    memset(&r, 0, sizeof(r));
    r.fmt = NR_FXF_RGBA8; r.samples = 1;
#ifdef NR_CAS_SDK
    if (s->cas && nr_cas_backend_available() && !d->pso[PSO_CAS]) {
        c.code = k_spv_cas; c.size = sizeof(k_spv_cas);
        if (make_pso(d, PSO_CAS, c, &r, err, sizeof(err))) NR_INFO("video", "AMD FidelityFX CAS ready (vulkan)");
        else NR_WARN("video", "CAS not used: %s", err);
    }
#endif
#ifdef NR_FSR_SDK
    if (s->fsr1 && nr_fsr1_backend_available() && !(d->pso[PSO_EASU] && d->pso[PSO_RCAS])) {
        bool ok;
        c.code = k_spv_easu; c.size = sizeof(k_spv_easu);
        ok = make_pso(d, PSO_EASU, c, &r, err, sizeof(err));
        c.code = k_spv_rcas; c.size = sizeof(k_spv_rcas);
        ok = ok && make_pso(d, PSO_RCAS, c, &r, err, sizeof(err));
        if (ok) NR_INFO("video", "AMD FSR 1.0 ready (vulkan)");
        else NR_WARN("video", "FSR 1.0 not used (the scaling filter is used instead): %s", err);
    }
#endif
    (void)c;
#else
    if ((s->cas && nr_cas_backend_available()) || (s->fsr1 && nr_fsr1_backend_available())) {
        if (!d->ffx_tried) NR_WARN("video", "FSR 1.0 and CAS are not in the Vulkan renderer of this build (it was made without glslangValidator)");
        d->ffx_tried = true;
    }
#endif
}

/* ------------------------------------------------------------ scene effects */

/* format of the target each program writes */
static int fx_format(int id)
{
    switch (id) {
    case NR_FXP_RESOLVE: case NR_FXP_PROBESKY: case NR_FXP_PROBEBLUR: case NR_FXP_FINAL: case NR_FXP_LUT: case NR_FXP_SMAA1: case NR_FXP_SMAA2: case NR_FXP_SMAA3: case NR_FXP_COPY: case NR_FXP_DEBUG: case NR_FXP_HUD: case NR_FXP_SHOW: return NR_FXF_RGBA8;
    case NR_FXP_UPZ: return NR_FXF_R32F;
    default: return NR_FXF_RGBA16F;
    }
}

static bool fx_program(void *ctx, int id, bool rays, u32 flags, int steps, char *err, size_t n)
{
    vk *d = (vk *)ctx;
    VkSpecializationMapEntry e[NR_FX_FLAGS + 1];
    VkBool32 v[NR_FX_FLAGS + 1];
    VkSpecializationInfo si;
    recipe r;
    int i;
    if (!d->pso[PSO_FX_SHADOW]) {
        bool ok = true;
        int k;
        for (i = 0; i < 3 && ok; i++) {        /* without, with and only testing depth */
            int at = i ? PSO_FXZ + (i - 1) * 7 : PSO_FX_SCENE16, prim = i ? at + 2 : PSO_FX_PRIM0;
            ok = make_plain(d, at, NR_VKS_SCENE, 0, NR_FXF_RGBA16F, 1, i, err, n) && make_plain(d, at + 1, NR_VKS_SCENE, 0, NR_FXF_RGBA32F, 1, i, err, n);
            for (k = 0; k < 5 && ok; k++) ok = make_plain(d, prim + k, NR_VKS_PRIM, k, NR_FXF_RGBA8, 1, i, err, n);
        }
        for (i = 0; i < 5 && ok; i++) ok = make_plain(d, PSO_FX_LAYER + i, NR_VKS_PRIM, 10 + i, NR_FXF_RGBA16F, 1, 0, err, n);
        ok = ok && make_plain(d, PSO_FX_SHADOW, NR_VKS_SCENE, 6, NR_FXF_RGBA16F, 1, 0, err, n);
        if (!ok) return false;
    }
    for (i = 0; i <= NR_FX_FLAGS; i++) {
        e[i].constantID = i == NR_FX_FLAGS ? NR_FX_RT_STEPS_ID : (u32)i;
        e[i].offset = (u32)i * 4;
        e[i].size = 4;
        v[i] = i == NR_FX_FLAGS ? (VkBool32)steps : flags >> i & 1u;
    }
    si.mapEntryCount = NR_FX_FLAGS + 1; si.pMapEntries = e;
    si.dataSize = sizeof(v); si.pData = v;
    memset(&r, 0, sizeof(r));
    r.fmt = fx_format(id); r.samples = 1; r.rays = rays; r.options = &si;
    d->fx_rays[id] = rays;
    return make_pso(d, PSO_FX + id, program(d, rays ? nr_vks_rays(id) : NR_VKS_FX + id), &r, err, n);
}

static bool fx_texture(void *ctx, int id, int w, int h, int fmt, bool target)
{
    vk *d = (vk *)ctx;
    bool ok = t_make_as(d, &d->fxt[id], w, h, target, 1, fmt, id >= NR_FXT_UPO0 && id <= NR_FXT_UPO3);
    begin(d);     /* replacing a texture sends the commands */
    return ok;
}

static void fx_upload(void *ctx, int id, int w, int h, int fmt, const void *px)
{
    vk *d = (vk *)ctx;
    (void)fmt;
    upload_region(d, &d->fxt[id], 0, 0, w, h, px, w);
}

static void fx_clear(void *ctx, int id, const float rgba[4])
{
    vk *d = (vk *)ctx;
    begin(d);
    t_clear(d, &d->fxt[id], rgba);
}

static void fx_pass(void *ctx, int prog, int out, const int *in, int nin, const float (*k)[4], const int r[4])
{
    vk *d = (vk *)ctx;
    vtex *t[NR_FX_INPUTS] = { NULL };
    nr_gvtx q[6];
    int i, m;
    for (i = 0; i < nin && i < NR_FX_INPUTS; i++) t[i] = in[i] == NR_FXT_VRAM ? &d->vread : in[i] == NR_FXT_SCALED ? d->scaled : &d->fxt[in[i]];
    begin(d);
    nr_gpu_quad(q, (float)r[0], (float)r[1], (float)r[2], (float)r[3], 0, 0, 0, 0);
    m = nin > 3 && in[3] == NR_FXT_RTTRI ? mark_begin(d, 1) : -1;
    draw(d, PSO_FX + prog, t, NR_FX_INPUTS, q, 6, r, 0, &d->fxt[out], NULL, k);
    mark_end(d, m);
    to(d, &d->fxt[out], READ_);
}

static void fx_grab(void *ctx, int id, int x, int y, int w, int h)
{
    vk *d = (vk *)ctx;
    begin(d);
    resolve_area(d, &d->fxt[id], x, y, w * d->S, h * d->S);
}

static void fx_resume(void *ctx) { (void)ctx; }     /* every draw says where it goes */

static void fx_prims(void *ctx, int what, int out, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    vk *d = (vk *)ctx;
    const int z = what & (NR_FXD_DEPTH | NR_FXD_TEST);
    vtex *t = &d->fxt[out], *in[2];
    int pso;
    what &= NR_FXD_KIND;
    if (z) pso = PSO_FXZ + (z & NR_FXD_DEPTH ? 0 : 7) + (what == NR_FXD_PRIM ? 2 + (pass ? 1 + (mode & 3) : 0) : t->fmt == NR_FXF_RGBA32F ? 1 : 0);
    else if (what == NR_FXD_LAYER) pso = PSO_FX_LAYER + (pass ? 1 + (mode & 3) : 0);
    else if (what == NR_FXD_PRIM) pso = pass ? PSO_FX_PRIM_SEMI0 + (mode & 3) : PSO_FX_PRIM0;
    else pso = what == NR_FXD_SHADOW ? PSO_FX_SHADOW : t->fmt == NR_FXF_RGBA32F ? PSO_FX_SCENE32 : PSO_FX_SCENE16;
    in[0] = &d->vread; in[1] = &d->atlas;
    d->cbd.pass[0] = (float)pass;
    draw(d, pso, in, 2, v, n, sc, (mode & 3) == 3 ? 0.25f : 0.5f, t, z ? &d->fxz[d->fxz_now] : NULL, NULL);
}

static bool fx_depth(void *ctx, int id, int w, int h)
{
    vk *d = (vk *)ctx;
    vtex *t = &d->fxz[id];
    const bool fresh = !t->img || t->w != w || t->h != h;
    if (w <= 0) { d->fxz_now = id; return true; }      /* the one of before, with what it holds */
    if (!t_make_as(d, t, w, h, true, 1, -1, false)) return false;
    begin(d);
    if (!fresh) {
        const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
        const VkClearDepthStencilValue far_away = { 0.0f, 0 };
        to(d, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        d->f.CmdClearDepthStencilImage(cb(d), t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far_away, 1, &all);
        to(d, t, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }
    d->fxz_now = id;
    return true;
}

/* ------------------------------------------------------------ rays by the card */

#define TREE_BUILD VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR

static void tree_barrier(vk *d, VkPipelineStageFlags after)
{
    VkMemoryBarrier b = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    b.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    b.dstAccessMask = after == TREE_BUILD ? b.srcAccessMask : VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    end_pass(d);
    d->f.CmdPipelineBarrier(cb(d), TREE_BUILD | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, after, 0, 1, &b, 0, NULL, 0, NULL);
}

static void tree_free(vk *d, VkAccelerationStructureKHR *as, vbuf *b)
{
    if (*as) d->f.DestroyAccelerationStructureKHR(d->dev, *as, NULL);
    *as = VK_NULL_HANDLE;
    b_free(d, b);
}

/* room for a tree of these inputs, and for what the card needs to build it */
static bool tree_make(vk *d, VkAccelerationStructureBuildGeometryInfoKHR *g, const u32 *most, VkAccelerationStructureKHR *as, vbuf *b, vbuf *tmp)
{
    VkAccelerationStructureBuildSizesInfoKHR sz = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    VkAccelerationStructureCreateInfoKHR ci = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
    d->f.GetAccelerationStructureBuildSizesKHR(d->dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, g, most, &sz);
    if (!sz.accelerationStructureSize || !b_make(d, b, sz.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false)) return false;
    if (!b_make(d, tmp, sz.buildScratchSize + d->scratch_align, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false)) return false;
    ci.buffer = b->buf;
    ci.size = sz.accelerationStructureSize;
    ci.type = g->type;
    return d->f.CreateAccelerationStructureKHR(d->dev, &ci, NULL, as) == VK_SUCCESS;
}

static VkDeviceAddress scratch(const vk *d, const vbuf *b) { return (b->at + d->scratch_align - 1) / d->scratch_align * d->scratch_align; }

/* The tree of one mesh, as in vb_d3d12.c: its triangles go in twice with the
 * same numbers, first the solid ones, which the card accepts by itself, then
 * those with holes in their picture, which the shader looks at. The others
 * are not a number in each (the card skips them). Mesa's driver without a card
 * loses the whole tree to such numbers (lavapipe of 25.0.7 and 26.2.4,
 * 2027-01-01): there the others are triangles of no size. */
static bool build_mesh(vk *d, const nr_rtgeo *g, int m, vbuf *tmp)
{
    VkAccelerationStructureBuildGeometryInfoKHR bi = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    VkAccelerationStructureGeometryKHR gd[2];
    VkAccelerationStructureBuildRangeInfoKHR range[2];
    const VkAccelerationStructureBuildRangeInfoKHR *ranges = range;
    const u32 n = g->mesh[m].count, none = 0x7FC00000u;
    const bool by_cpu = d->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    const VkDeviceSize bytes = (VkDeviceSize)n * 36;
    const float (*t)[4] = (const float (*)[4])g->tri + (size_t)g->mesh[m].first * NR_RTG_TRI;
    VkDeviceSize at = ring_alloc(d, bytes * 2, 16);
    u32 most[2];
    float *v;
    u32 i;
    int j, k;
    if (at == VK_WHOLE_SIZE) return false;
    begin(d);
    v = (float *)(void *)(d->slot[d->slot_now].ring.map + at);
    for (i = 0; i < n; i++, t += NR_RTG_TRI) {
        const bool cut = ((int)t[5][3] & 4) != 0;
        float p[9];
        for (k = 0; k < 3; k++) { p[k] = t[0][k]; p[3 + k] = t[0][k] + t[1][k]; p[6 + k] = t[0][k] + t[2][k]; }
        memcpy(v + (size_t)(cut ? n + i : i) * 9, p, sizeof(p));
        for (j = 0; j < 9; j++) {
            float *out = v + (size_t)(cut ? i : n + i) * 9 + j;
            if (by_cpu) *out = p[j % 3]; else memcpy(out, &none, 4);
        }
    }
    memset(gd, 0, sizeof(gd));
    memset(range, 0, sizeof(range));
    for (j = 0; j < 2; j++) {
        VkAccelerationStructureGeometryTrianglesDataKHR *tr = &gd[j].geometry.triangles;
        gd[j].sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        gd[j].geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        gd[j].flags = j ? 0 : VK_GEOMETRY_OPAQUE_BIT_KHR;
        tr->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        tr->vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        tr->vertexData.deviceAddress = d->slot[d->slot_now].ring.at + at + (VkDeviceSize)j * bytes;
        tr->vertexStride = 12;
        tr->maxVertex = n * 3 - 1;
        tr->indexType = VK_INDEX_TYPE_NONE_KHR;
        range[j].primitiveCount = most[j] = n;
    }
    bi.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    bi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    bi.geometryCount = 2;
    bi.pGeometries = gd;
    if (!tree_make(d, &bi, most, &d->blas[m].as, &d->blas[m].buf, tmp)) return false;
    bi.dstAccelerationStructure = d->blas[m].as;
    bi.scratchData.deviceAddress = scratch(d, tmp);
    end_pass(d);
    d->f.CmdBuildAccelerationStructuresKHR(cb(d), 1, &bi, &ranges);
    tree_barrier(d, TREE_BUILD);
    d->blas[m].serial = g->mesh[m].serial;
    return true;
}

static bool fx_trees(void *ctx, const nr_rtgeo *g, const float (*k)[4], int n)
{
    vk *d = (vk *)ctx;
    VkAccelerationStructureInstanceKHR in[NR_FX_INSTANCES + 1];
    VkAccelerationStructureBuildGeometryInfoKHR bi = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    VkAccelerationStructureGeometryKHR gd;
    VkAccelerationStructureBuildRangeInfoKHR range;
    const VkAccelerationStructureBuildRangeInfoKHR *ranges = &range;
    const u32 most = NR_FX_INSTANCES + 1;
    VkDeviceSize at;
    int i, m, mk;
    bool fresh = false, ok = true;
    if (!d->can_trace || n > NR_FX_INSTANCES) return false;
    begin(d);
    for (i = 0; i < g->meshes; i++) {
        if (d->blas[i].as && d->blas[i].serial == g->mesh[i].serial) continue;
        if (d->blas[i].as) { submit(d); begin(d); }     /* another track: nothing may use the old ones */
        fresh = true;
        break;
    }
    if (fresh) {
        vbuf tmp[NR_RTG_MESHES];
        memset(tmp, 0, sizeof(tmp));
        for (i = 0; i < g->meshes && ok; i++) {
            if (d->blas[i].as && d->blas[i].serial == g->mesh[i].serial) continue;
            tree_free(d, &d->blas[i].as, &d->blas[i].buf);
            ok = build_mesh(d, g, i, &tmp[i]);
        }
        submit(d);
        if (!ok) tree_free(d, &d->blas[i - 1].as, &d->blas[i - 1].buf);
        for (i = 0; i < NR_RTG_MESHES; i++) b_free(d, &tmp[i]);
        begin(d);
        if (!ok) return false;
    }
    memset(in, 0, sizeof(in));
    for (i = 0; i <= n; i++) {
        const float (*r)[4] = k + 40 + (i - 1) * 4;
        VkAccelerationStructureDeviceAddressInfoKHR ai = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
        m = 0;
        if (i) while (m < g->meshes && (float)g->mesh[m].root != r[3][0]) m++;
        if (m == g->meshes) return false;
        if (i) { if (!nr_rtgeo_inverse(r, in[i].transform.matrix)) return false; }      /* model -> world: k holds the way back */
        else in[i].transform.matrix[0][0] = in[i].transform.matrix[1][1] = in[i].transform.matrix[2][2] = 1.0f;
        in[i].instanceCustomIndex = g->mesh[m].first & 0xFFFFFFu;
        in[i].mask = i ? 2 : 1;
        ai.accelerationStructure = d->blas[m].as;
        in[i].accelerationStructureReference = d->f.GetAccelerationStructureDeviceAddressKHR(d->dev, &ai);
    }
    at = ring_alloc(d, sizeof(in), 16);
    if (at == VK_WHOLE_SIZE) return false;
    begin(d);
    memcpy(d->slot[d->slot_now].ring.map + at, in, sizeof(in));
    memset(&gd, 0, sizeof(gd));
    gd.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    gd.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    gd.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    gd.geometry.instances.data.deviceAddress = d->slot[d->slot_now].ring.at + at;
    bi.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    bi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    bi.geometryCount = 1;
    bi.pGeometries = &gd;
    if (!d->tlas) {
        VkWriteDescriptorSetAccelerationStructureKHR wa = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR };
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        if (!tree_make(d, &bi, &most, &d->tlas, &d->tlas_buf, &d->tlas_tmp)) { tree_free(d, &d->tlas, &d->tlas_buf); b_free(d, &d->tlas_tmp); return false; }
        wa.accelerationStructureCount = 1;
        wa.pAccelerationStructures = &d->tlas;
        w.pNext = &wa;
        w.dstSet = d->rays_set;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        d->f.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    }
    memset(&range, 0, sizeof(range));
    range.primitiveCount = (u32)n + 1;
    bi.dstAccelerationStructure = d->tlas;
    bi.scratchData.deviceAddress = scratch(d, &d->tlas_tmp);
    /* after the rays of the frame before, before those of this one */
    tree_barrier(d, TREE_BUILD);
    mk = mark_begin(d, 2);
    d->f.CmdBuildAccelerationStructuresKHR(cb(d), 1, &bi, &ranges);
    mark_end(d, mk);
    tree_barrier(d, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    return true;
}

/* ------------------------------------------------------------ temporal upscalers */

static nr_ups_image image_of(const vtex *t)
{
    nr_ups_image i;
    memcpy(&i.image, &t->img, sizeof(i.image));
    memcpy(&i.view, &t->view, sizeof(i.view));
    return i;
}

static bool fx_upscale(void *ctx, const nr_fx_up *u)
{
    vk *d = (vk *)ctx;
    nr_ups_frame f;
    char err[300];
    bool ok;
    int m;
    if (!d->up) return false;
    memset(&f, 0, sizeof(f));
    f.view = u->view;
    f.color = image_of(&d->fxt[u->color]); f.depth = image_of(&d->fxt[u->depth]); f.motion = image_of(&d->fxt[u->motion]); f.mask = image_of(&d->fxt[u->mask]); f.output = image_of(&d->fxt[u->out]);
    f.in_w = u->in_w; f.in_h = u->in_h; f.out_w = u->out_w; f.out_h = u->out_h;
    f.jitter[0] = u->jitter[0]; f.jitter[1] = u->jitter[1];
    f.near_z = u->near_z; f.fov_y = u->fov_y; f.ms = u->ms;
    f.reset = u->reset;
    if (nr_ups_resizes(d->up, &f)) submit(d);
    begin(d);
    to(d, &d->fxt[u->color], READ_);
    to(d, &d->fxt[u->depth], READ_);
    to(d, &d->fxt[u->motion], READ_);
    to(d, &d->fxt[u->mask], READ_);
    to(d, &d->fxt[u->out], VK_IMAGE_LAYOUT_GENERAL);
    end_pass(d);
    m = mark_begin(d, 3);
    ok = nr_ups_run(d->up, cb(d), &f, err, sizeof(err));
    mark_end(d, m);
    forget_bound(d);     /* it left its own pipeline and sets behind */
    if (!ok) {
        NR_WARN("video", "%s stopped: %s", nr_ups_name(d->up), err);
        submit(d);
        begin(d);
        nr_ups_close(d->up);
        d->up = NULL;
        nr_strlcpy(d->vb->upscaler, err, sizeof(d->vb->upscaler));
        d->vb->upscaler_failed = true;
    }
    return ok;
}

/* opens or closes the upscaler the settings ask for; the card is idle */
static void up_configure(vk *d, const nr_gfx_settings *s)
{
    const int want = s->upscale_out > 0.0f ? (int)s->upscaler : GFX_UPSCALER_OFF;
    char err[300];
    if (d->up && (want != d->up_which || (int)s->dlss_model != d->up_model)) { nr_ups_close(d->up); d->up = NULL; d->up_which = GFX_UPSCALER_OFF; }
    if (want == GFX_UPSCALER_OFF) { d->up_which = GFX_UPSCALER_OFF; d->vb->upscaler[0] = 0; d->vb->upscaler_failed = false; return; }
    if (want != d->up_which || (int)s->dlss_model != d->up_model) {
        nr_ups_device dev = { NR_UPS_VULKAN, NULL, NULL, NULL, NULL };
        memcpy(&dev.device, &d->dev, sizeof(void *)); memcpy(&dev.instance, &d->inst, sizeof(void *)); memcpy(&dev.card, &d->phys, sizeof(void *));
        memcpy(&dev.get_device_proc, &d->f.GetDeviceProcAddr, sizeof(void *));
        d->up_which = want; d->up_model = (int)s->dlss_model;
        d->up = nr_ups_open(&dev, s->upscaler, s->dlss_model, err, sizeof(err));
        if (d->up) NR_INFO("video", "upscaler: %s", nr_ups_name(d->up));
        else NR_WARN("video", "upscaler not used: %s", err);
        nr_strlcpy(d->vb->upscaler, d->up ? nr_ups_name(d->up) : err, sizeof(d->vb->upscaler));
    }
    d->vb->upscaler_failed = !d->up;
}

static void fx_start(vk *d)
{
    nr_fx_ops o;
    memset(&o, 0, sizeof(o));
    o.ctx = d; o.language = NR_FXL_VK;
    o.program_vk = fx_program; o.texture = fx_texture; o.upload = fx_upload; o.clear = fx_clear; o.pass = fx_pass; o.grab = fx_grab;
    o.resume = fx_resume; o.prims = fx_prims; o.depth = fx_depth;
    if (d->can_trace) o.rays = fx_trees;
    o.upscale = fx_upscale;
    d->fx = nr_fx_new(&o);
}

/* ------------------------------------------------------------ setup */

static VkBool32 VKAPI_PTR complain(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT *data, void *user)
{
    (void)type; (void)user;
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) NR_ERR("vulkan", "%s", data->pMessage);
    else NR_WARN("vulkan", "%s", data->pMessage);
    return VK_FALSE;
}

static bool open_library(vk *d, char *err, size_t n)
{
#ifdef _WIN32
    static const char *const names[] = { "vulkan-1.dll" };
#else
    static const char *const names[] = { "libvulkan.so.1", "libvulkan.so" };
#endif
    size_t i;
    for (i = 0; i < NR_ARRAY_COUNT(names) && !d->lib; i++) d->lib = SDL_LoadObject(names[i]);
    if (d->lib) {
#ifdef NR_SDL3
        SDL_FunctionPointer p = SDL_LoadFunction(d->lib, "vkGetInstanceProcAddr");
#else
        void *p = SDL_LoadFunction(d->lib, "vkGetInstanceProcAddr");
#endif
        memcpy(&d->f.GetInstanceProcAddr, &p, sizeof(p));
    }
    if (d->f.GetInstanceProcAddr) return true;
    snprintf(err, n, "%s not found: the driver of the graphics card has no Vulkan", names[0]);
    return false;
}

typedef struct { VkExtensionProperties *p; u32 n; } extensions;

static bool has(const extensions *e, const char *name)
{
    u32 i;
    for (i = 0; i < e->n; i++) if (strcmp(e->p[i].extensionName, name) == 0) return true;
    return false;
}

/* name goes to the list when it is offered and not there yet */
static void want(const extensions *e, const char **list, unsigned *n, unsigned most, const char *name)
{
    unsigned i;
    if (*n >= most || !has(e, name)) return;
    for (i = 0; i < *n; i++) if (strcmp(list[i], name) == 0) return;
    list[(*n)++] = name;
}

static bool open_instance(vk *d, u32 *api, char *err, size_t n)
{
    PFN_vkEnumerateInstanceVersion version = (PFN_vkEnumerateInstanceVersion)(void (*)(void))d->f.GetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)(void (*)(void))d->f.GetInstanceProcAddr(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceLayerProperties layers = (PFN_vkEnumerateInstanceLayerProperties)(void (*)(void))d->f.GetInstanceProcAddr(NULL, "vkEnumerateInstanceLayerProperties");
    static const char *const k_layer = "VK_LAYER_KHRONOS_validation";
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo ci = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    PFN_vkEnumerateInstanceExtensionProperties offers = (PFN_vkEnumerateInstanceExtensionProperties)(void (*)(void))d->f.GetInstanceProcAddr(NULL, "vkEnumerateInstanceExtensionProperties");
    const char *ext[32];
    unsigned ne = 0, i;
    bool debug = false;
    VkResult r;
    *api = VK_API_VERSION_1_0;
    if (version && version(api) != VK_SUCCESS) *api = VK_API_VERSION_1_0;
    if (*api > VK_API_VERSION_1_2) *api = VK_API_VERSION_1_2;
    if (d->win) {
#ifdef NR_SDL3
        Uint32 k, c = 0;
        const char *const *e = SDL_Vulkan_GetInstanceExtensions(&c);
        for (k = 0; e && k < c && ne < 20; k++) ext[ne++] = e[k];
#else
        ne = 20;
        if (!SDL_Vulkan_GetInstanceExtensions(d->win, &ne, ext)) ne = 0;
#endif
        if (!ne) { snprintf(err, n, "the window cannot be used with Vulkan: %s", SDL_GetError()); return false; }
    }
    /* what DLSS wants, as far as it is there (without it DLSS says no) */
    d->ups_n = nr_ups_vulkan_extensions(&d->ups_inst, &d->ups_ninst, &d->ups_ext);
    if (d->ups_ninst && offers) {
        extensions e = { NULL, 0 };
        if (offers(NULL, &e.n, NULL) == VK_SUCCESS && e.n && (e.p = (VkExtensionProperties *)calloc(e.n, sizeof(*e.p))) != NULL && offers(NULL, &e.n, e.p) >= 0)
            for (i = 0; i < d->ups_ninst; i++) want(&e, ext, &ne, 28, d->ups_inst[i]);
        free(e.p);
    }
    if (getenv("NR_VK_DEBUG") && layers) {
        /* Khronos' validation layer, when it is installed: its complaints go to the log */
        VkLayerProperties lp[64];
        u32 c = 64;
        r = layers(&c, lp);
        for (i = 0; (r == VK_SUCCESS || r == VK_INCOMPLETE) && i < c; i++) if (strcmp(lp[i].layerName, k_layer) == 0) debug = true;
        if (debug) { ci.enabledLayerCount = 1; ci.ppEnabledLayerNames = &k_layer; ext[ne++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME; }
        else NR_WARN("vulkan", "NR_VK_DEBUG: %s is not installed", k_layer);
    }
    ai.pApplicationName = "NR Engine";
    ai.pEngineName = "NR Engine";
    ai.apiVersion = *api;
    ci.pApplicationInfo = &ai;
    ci.enabledExtensionCount = ne;
    ci.ppEnabledExtensionNames = ext;
    r = create ? create(&ci, NULL, &d->inst) : VK_ERROR_INITIALIZATION_FAILED;
    if (r != VK_SUCCESS) { d->inst = VK_NULL_HANDLE; snprintf(err, n, "vkCreateInstance failed (%d)", (int)r); return false; }
#define GET(x) d->f.x = (PFN_vk##x)(void (*)(void))d->f.GetInstanceProcAddr(d->inst, "vk" #x);
    NR_VK_INSTANCE(GET)
    NR_VK_INSTANCE_OPT(GET)
#undef GET
#define GET(x) if (!d->f.x) { snprintf(err, n, "vk" #x " is missing"); return false; }
    NR_VK_INSTANCE(GET)
#undef GET
    if (debug && d->f.CreateDebugUtilsMessengerEXT) {
        VkDebugUtilsMessengerCreateInfoEXT mi = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        mi.pfnUserCallback = complain;
        d->f.CreateDebugUtilsMessengerEXT(d->inst, &mi, NULL, &d->messenger);
    }
    return true;
}

/* the graphics card: one of its own before one in the processor, before a
 * driver without a card. NR_VK_DEVICE=n takes number n (tests) */
static bool choose_card(vk *d, char *err, size_t n)
{
    static const int k_rank[] = { 1, 3, 4, 2, 0 };     /* other, integrated, discrete, virtual, cpu */
    const char *wish = getenv("NR_VK_DEVICE");
    VkPhysicalDevice all[16];
    u32 i, q, c = 16;
    int best = -1;
    VkResult r = d->f.EnumeratePhysicalDevices(d->inst, &c, all);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) c = 0;
    for (i = 0; i < c; i++) {
        VkPhysicalDeviceProperties p;
        VkQueueFamilyProperties qf[32];
        u32 nq = 32;
        int rank;
        d->f.GetPhysicalDeviceProperties(all[i], &p);
        rank = (u32)p.deviceType < NR_ARRAY_COUNT(k_rank) ? k_rank[p.deviceType] : 0;
        if (wish && *wish) rank = atoi(wish) == (int)i ? 9 : -1;
        if (rank <= best) continue;
        d->f.GetPhysicalDeviceQueueFamilyProperties(all[i], &nq, qf);
        for (q = 0; q < nq; q++) {
            VkBool32 shows = VK_TRUE;
            if (!(qf[q].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            if (d->surface && d->f.GetPhysicalDeviceSurfaceSupportKHR(all[i], q, d->surface, &shows) != VK_SUCCESS) shows = VK_FALSE;
            if (!shows) continue;
            best = rank;
            d->phys = all[i];
            d->family = q;
            d->props = p;
            if (!qf[q].timestampValidBits) d->tell = d->vb->measure = false;
            break;
        }
    }
    if (best < 0) { snprintf(err, n, "no graphics card with Vulkan%s", d->surface ? " for this window" : ""); return false; }
    d->f.GetPhysicalDeviceMemoryProperties(d->phys, &d->memory);
    return true;
}

static bool open_device(vk *d, u32 api, char *err, size_t n)
{
    static const float one = 1.0f;
    static const char *const k_rays[] = { VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME };
    extensions e = { NULL, 0 };
    const char *ext[40];
    unsigned ne = 0, i;
    VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo ci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    /* f2: what the card can do; use: what is asked for */
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 }, use = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    VkPhysicalDeviceVulkan11Features f11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceSubgroupSizeControlFeaturesEXT fg = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES_EXT };
    VkPhysicalDeviceSynchronization2FeaturesKHR fy = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES_KHR };
    VkPhysicalDeviceComputeShaderDerivativesFeaturesNV fd = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV };      /* also of the KHR extension */
    VkPhysicalDeviceAccelerationStructureFeaturesKHR fs = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
    VkPhysicalDeviceRayQueryFeaturesKHR fr = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
    const bool v12 = api >= VK_API_VERSION_1_2 && d->props.apiVersion >= VK_API_VERSION_1_2 && d->f.GetPhysicalDeviceFeatures2 && d->f.GetPhysicalDeviceProperties2;
    /* the upscalers use what the card has without asking whether it was turned on */
    const bool ups = v12 && (d->ups_n || (nr_upscaler_backend_available(GFX_UPSCALER_FSR3) && nr_upscaler_library_present(GFX_UPSCALER_FSR3, "vulkan")));
    VkResult r;
    if (d->f.EnumerateDeviceExtensionProperties(d->phys, NULL, &e.n, NULL) == VK_SUCCESS && e.n) {
        e.p = (VkExtensionProperties *)calloc(e.n, sizeof(*e.p));
        if (!e.p || d->f.EnumerateDeviceExtensionProperties(d->phys, NULL, &e.n, e.p) < 0) e.n = 0;
    }
    if (d->surface) {
        if (!has(&e, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) { free(e.p); snprintf(err, n, "the driver cannot show a picture in a window"); return false; }
        want(&e, ext, &ne, 40, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    /* rays traced by the card, from fragment shaders */
    d->can_trace = v12 && !getenv("NR_VK_NO_RAYS");
    for (i = 0; i < NR_ARRAY_COUNT(k_rays); i++) d->can_trace = d->can_trace && has(&e, k_rays[i]);
    if (v12) {
        void **next = &f12.pNext;
#define CHAIN(x) do { *next = &x; next = &x.pNext; } while (0)
        const bool trace = d->can_trace, sub = ups && has(&e, VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME), sync = ups && has(&e, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME);
        const char *const derive = !ups ? NULL : has(&e, "VK_KHR_compute_shader_derivatives") ? "VK_KHR_compute_shader_derivatives" : has(&e, "VK_NV_compute_shader_derivatives") ? "VK_NV_compute_shader_derivatives" : NULL;
        if (ups) CHAIN(f11);
        if (derive) CHAIN(fd);
        if (sub) CHAIN(fg);
        if (sync) CHAIN(fy);
        if (trace) { CHAIN(fs); CHAIN(fr); }
        f2.pNext = &f12;
        d->f.GetPhysicalDeviceFeatures2(d->phys, &f2);
        d->can_trace = trace && f12.bufferDeviceAddress && fs.accelerationStructure && fr.rayQuery;
        if (trace && !d->can_trace) { fs.accelerationStructure = VK_FALSE; fr.rayQuery = VK_FALSE; }
        /* only what is used */
        fs.accelerationStructureCaptureReplay = fs.accelerationStructureIndirectBuild = fs.accelerationStructureHostCommands = fs.descriptorBindingAccelerationStructureUpdateAfterBind = VK_FALSE;
        f12.bufferDeviceAddressCaptureReplay = f12.bufferDeviceAddressMultiDevice = VK_FALSE;
        if (!ups) {
            const VkBool32 address = f12.bufferDeviceAddress && d->can_trace;
            void *p = f12.pNext;
            memset(&f12, 0, sizeof(f12));
            f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            f12.pNext = p;
            f12.bufferDeviceAddress = address;
        } else {
            use.features.shaderStorageImageReadWithoutFormat = f2.features.shaderStorageImageReadWithoutFormat;
            use.features.shaderStorageImageWriteWithoutFormat = f2.features.shaderStorageImageWriteWithoutFormat;
            use.features.shaderImageGatherExtended = f2.features.shaderImageGatherExtended;
            use.features.shaderInt16 = f2.features.shaderInt16;
            use.features.shaderInt64 = f2.features.shaderInt64;
            if (sub) want(&e, ext, &ne, 40, VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME);
            if (sync) want(&e, ext, &ne, 40, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME);
            if (derive) want(&e, ext, &ne, 40, derive);
            for (i = 0; i < d->ups_n; i++) want(&e, ext, &ne, 36, d->ups_ext[i]);
        }
        if (trace && !d->can_trace) {      /* the two of the rays are the last ones */
            if (sync) fy.pNext = NULL;
            else if (sub) fg.pNext = NULL;
            else if (derive) fd.pNext = NULL;
            else if (ups) f11.pNext = NULL;
            else f12.pNext = NULL;
        }
        use.pNext = &f12;
        ci.pNext = &use;
#undef CHAIN
    }
    if (d->can_trace) {
        VkPhysicalDeviceAccelerationStructurePropertiesKHR ps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
        VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        p2.pNext = &ps;
        d->f.GetPhysicalDeviceProperties2(d->phys, &p2);
        d->scratch_align = ps.minAccelerationStructureScratchOffsetAlignment ? ps.minAccelerationStructureScratchOffsetAlignment : 256;
        for (i = 0; i < NR_ARRAY_COUNT(k_rays); i++) want(&e, ext, &ne, 40, k_rays[i]);
    }
    free(e.p);
    qi.queueFamilyIndex = d->family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &one;
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &qi;
    ci.enabledExtensionCount = ne;
    ci.ppEnabledExtensionNames = ext;
    r = d->f.CreateDevice(d->phys, &ci, NULL, &d->dev);
    if (r != VK_SUCCESS) { d->dev = VK_NULL_HANDLE; snprintf(err, n, "vkCreateDevice failed (%d)", (int)r); return false; }
#define GET(x) d->f.x = (PFN_vk##x)(void (*)(void))d->f.GetDeviceProcAddr(d->dev, "vk" #x);
    NR_VK_DEVICE(GET)
    NR_VK_DEVICE_OPT(GET)
#undef GET
#define GET(x) if (!d->f.x) { snprintf(err, n, "vk" #x " is missing"); return false; }
    NR_VK_DEVICE(GET)
#undef GET
    if (!d->f.GetBufferDeviceAddress || !d->f.CmdBuildAccelerationStructuresKHR) d->can_trace = false;
    d->f.GetDeviceQueue(d->dev, d->family, 0, &d->queue);
    return true;
}

/* layouts, sampler, what each slot needs */
static bool make_common(vk *d, char *err, size_t n)
{
    VkDescriptorSetLayoutBinding b[NR_FX_INPUTS];
    const VkDescriptorSetLayoutBinding rays = { 0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo li = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo pi = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorPoolSize ps[2];
    VkDescriptorPoolCreateInfo dp = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetLayout ls[3];
    VkBufferUsageFlags ring = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bool ok;
    int i;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ok = d->f.CreateSampler(d->dev, &si, NULL, &d->linear) == VK_SUCCESS;
    for (i = 0; i < 2; i++) {
        b[i].binding = (u32)i;
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        b[i].pImmutableSamplers = NULL;
    }
    li.bindingCount = 2; li.pBindings = b;
    ok = ok && d->f.CreateDescriptorSetLayout(d->dev, &li, NULL, &d->sl_consts) == VK_SUCCESS;
    for (i = 0; i < NR_FX_INPUTS; i++) {
        b[i].binding = (u32)i;
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        b[i].pImmutableSamplers = &d->linear;
    }
    li.bindingCount = NR_FX_INPUTS;
    ok = ok && d->f.CreateDescriptorSetLayout(d->dev, &li, NULL, &d->sl_tex) == VK_SUCCESS;
    ls[0] = d->sl_consts; ls[1] = d->sl_tex;
    pi.setLayoutCount = 2; pi.pSetLayouts = ls;
    ok = ok && d->f.CreatePipelineLayout(d->dev, &pi, NULL, &d->pl) == VK_SUCCESS;
    ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; ps[0].descriptorCount = SLOTS * 2;
    dp.maxSets = SLOTS; dp.poolSizeCount = 1; dp.pPoolSizes = ps;
    ok = ok && d->f.CreateDescriptorPool(d->dev, &dp, NULL, &d->consts_pool) == VK_SUCCESS;
    if (d->can_trace && ok) {
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        li.bindingCount = 1; li.pBindings = &rays;
        ps[1].type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR; ps[1].descriptorCount = 1;
        dp.maxSets = 1; dp.pPoolSizes = &ps[1];
        pi.setLayoutCount = 3;
        d->can_trace = d->f.CreateDescriptorSetLayout(d->dev, &li, NULL, &d->sl_rays) == VK_SUCCESS && d->f.CreateDescriptorPool(d->dev, &dp, NULL, &d->rays_pool) == VK_SUCCESS;
        ls[2] = d->sl_rays;
        ai.descriptorPool = d->rays_pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &d->sl_rays;
        d->can_trace = d->can_trace && d->f.CreatePipelineLayout(d->dev, &pi, NULL, &d->pl_rays) == VK_SUCCESS && d->f.AllocateDescriptorSets(d->dev, &ai, &d->rays_set) == VK_SUCCESS;
    }
    if (d->can_trace) ring |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    for (i = 0; i < SLOTS && ok; i++) {
        vslot *s = &d->slot[i];
        VkCommandPoolCreateInfo cp = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        VkSemaphoreCreateInfo sm = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        VkDescriptorBufferInfo bi[2];
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        cp.queueFamilyIndex = d->family;
        ps[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; ps[0].descriptorCount = SETS * NR_FX_INPUTS;
        dp.maxSets = SETS; dp.poolSizeCount = 1; dp.pPoolSizes = ps;
        ai.descriptorPool = d->consts_pool; ai.descriptorSetCount = 1; ai.pSetLayouts = &d->sl_consts;
        ok = d->f.CreateCommandPool(d->dev, &cp, NULL, &s->pool) == VK_SUCCESS && d->f.CreateFence(d->dev, &fi, NULL, &s->fence) == VK_SUCCESS &&
             d->f.CreateSemaphore(d->dev, &sm, NULL, &s->acquired) == VK_SUCCESS && d->f.CreateDescriptorPool(d->dev, &dp, NULL, &s->sets_pool) == VK_SUCCESS &&
             d->f.AllocateDescriptorSets(d->dev, &ai, &s->consts) == VK_SUCCESS && b_make(d, &s->ring, RING_SIZE, ring, true);
        if (!ok) break;
        ca.commandPool = s->pool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = 1;
        ok = d->f.AllocateCommandBuffers(d->dev, &ca, &s->cb) == VK_SUCCESS;
        bi[0].buffer = bi[1].buffer = s->ring.buf;
        bi[0].offset = bi[1].offset = 0;
        bi[0].range = sizeof(nr_gcb); bi[1].range = K_SIZE;
        w.dstSet = s->consts;
        w.descriptorCount = 2;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        w.pBufferInfo = bi;
        d->f.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    }
    if (ok && (d->tell || d->vb->measure)) {
        VkQueryPoolCreateInfo qp = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
        qp.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qp.queryCount = SLOTS * MARKS * 2;
        if (d->f.CreateQueryPool(d->dev, &qp, NULL, &d->tq) != VK_SUCCESS) d->tq = VK_NULL_HANDLE;
    }
    if (!ok) snprintf(err, n, "not enough memory for the renderer");
    return ok;
}

static bool vk_configure(nr_vbackend *b, const nr_gfx_settings *s);

static bool vk_init(nr_vbackend *b, void *window, const nr_gfx_settings *s, char *err, size_t n)
{
    static const struct { int idx, which, blend; } list[] = { { PSO_RESOLVE, NR_VKS_RESOLVE, 0 }, { PSO_PRESENT, NR_VKS_PRESENT, 0 }, { PSO_OVERLAY, NR_VKS_OVERLAY, 5 }, { PSO_FXAA, NR_VKS_FXAA, 0 } };
    nr_gfx_settings fit;
    size_t got = 0, i;
    u32 api, most;
    vk *d = (vk *)calloc(1, sizeof(vk));
    if (!d) return false;
    b->impl = d;
    d->vb = b;
    d->win = b->offscreen ? NULL : (SDL_Window *)window;
    d->tell = getenv("NR_GPU_TIME") != NULL;
    d->spirv = (u8 *)malloc(NR_SPIRV_SIZE);
    if (!d->spirv || !nr_inflate_raw((const u8 *)k_spirv_packed, NR_SPIRV_PACKED, d->spirv, NR_SPIRV_SIZE, &got, NULL) || got != NR_SPIRV_SIZE || NR_SPIRV_COUNT != NR_VKS_COUNT) { snprintf(err, n, "shaders"); return false; }
    if (!open_library(d, err, n) || !open_instance(d, &api, err, n)) return false;
    if (d->win) {
#ifdef NR_SDL3
        if (!SDL_Vulkan_CreateSurface(d->win, d->inst, NULL, &d->surface)) d->surface = VK_NULL_HANDLE;
#else
        if (!SDL_Vulkan_CreateSurface(d->win, d->inst, &d->surface)) d->surface = VK_NULL_HANDLE;
#endif
        if (!d->surface) { snprintf(err, n, "the window cannot be used with Vulkan: %s", SDL_GetError()); return false; }
    }
    if (!choose_card(d, err, n) || !open_device(d, api, err, n) || !make_common(d, err, n)) return false;
    for (i = 0; i < NR_ARRAY_COUNT(list); i++) if (!make_plain(d, list[i].idx, list[i].which, list[i].blend, NR_FXF_RGBA8, 1, 0, err, n)) return false;
    if (!vram_pipelines(d, 1, err, n)) return false;
    if (!t_make(d, &d->dummy, 1, 1, false) || !t_make(d, &d->upload, 1024, 512, false) || !t_make(d, &d->atlas, 1, 1, false)) { snprintf(err, n, "not enough memory on the graphics card"); return false; }
    d->ms = 1;
    nr_gpu_replay_init(&d->rp_state);
    fx_start(d);
    d->ops.ctx = d;
    d->ops.draw = op_draw; d->ops.upload = op_upload; d->ops.fill = op_fill; d->ops.copy = op_copy; d->ops.refresh = op_refresh;
    most = d->props.limits.maxImageDimension2D / 1024;
    b->max_vram_scale = most > 16 ? 16 : most < 1 ? 1 : (int)most;
    snprintf(b->description, sizeof(b->description), "Vulkan %u.%u, %.100s%s", VK_API_VERSION_MAJOR(d->props.apiVersion), VK_API_VERSION_MINOR(d->props.apiVersion), d->props.deviceName,
             d->can_trace ? ", with ray tracing" : "");
    if (!vk_configure(b, nr_gfx_fit(s, b->max_vram_scale, &fit))) { snprintf(err, n, "initial configuration not supported"); return false; }
    return true;
}

static bool vk_configure(nr_vbackend *b, const nr_gfx_settings *s)
{
    vk *d = (vk *)b->impl;
    int S = s->internal_scale < 1 ? 1 : s->internal_scale, ax, ay, ms = s->msaa == 2 || s->msaa == 4 || s->msaa == 8 ? s->msaa : 1;
    char err[300];
    nr_gfx_aa_grid(s->antialias, &ax, &ay);
    if (S * ax > b->max_vram_scale || S * ay > b->max_vram_scale) return false;
    submit(d);
    /* MSAA: the largest count up to the setting that the card offers; the
     * pipelines that draw into the VRAM are built again for it */
    while (ms > 1 && !(d->props.limits.framebufferColorSampleCounts & (VkSampleCountFlags)ms)) ms /= 2;
    if (ms > 1 && (!t_make_as(d, &d->vram, 1024 * S * ax, 512 * S * ay, true, ms, NR_FXF_RGBA8, false) || !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, false))) {
        NR_WARN("video", "MSAA %dx not used: no memory for the multisampled VRAM", ms);
        submit(d);
        t_free(d, &d->vram); t_free(d, &d->vread);
        ms = 1;
    }
    if (ms == 1 && (!t_make(d, &d->vram, 1024 * S * ax, 512 * S * ay, true) || !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, false))) {
        submit(d);
        t_free(d, &d->vram); t_free(d, &d->vread);
        return false;
    }
    submit(d);
    if (ms != d->pso_ms && !vram_pipelines(d, ms, err, sizeof(err))) { NR_ERR("video", "Vulkan pipelines for MSAA %dx: %s", ms, err); return false; }
    if (ms != d->ms && ms > 1) NR_INFO("video", "MSAA %dx (vulkan)", ms);
    d->ms = ms;
    d->S = S; d->ax = ax; d->ay = ay; d->sx = S * ax; d->sy = S * ay;
    d->s = *s;
    d->cbd.vram[0] = (float)d->vram.w; d->cbd.vram[1] = (float)d->vram.h;
    d->cbd.vram[2] = (float)d->sx; d->cbd.vram[3] = (float)d->sy;
    d->cbd.pass[1] = s->true_color ? 1.0f : 0.0f;
    d->cbd.pass[2] = s->dithering ? 1.0f : 0.0f;
    d->cbd.pass[3] = s->texture_filter > 0 ? (float)s->anisotropy : 1.0f;
    ffx_prepare(d, s);
    up_configure(d, s);
    begin(d);
    if (d->up || s->upscaler == GFX_UPSCALER_OFF) nr_fx_configure(d->fx, s);
    else {
        nr_gfx_settings t = *s;
        t.upscaler = GFX_UPSCALER_OFF;
        nr_fx_configure(d->fx, &t);
    }
    submit(d);
    return !b->device_lost;
}

static void vk_sync(nr_vbackend *b, const u16 *vram)
{
    vk *d = (vk *)b->impl;
    begin(d);
    nr_gpu_sync(&d->rp_state, vram, &d->ops);
    nr_fx_reset(d->fx);
    submit(d);
}

/* new texture replacements go to the atlas */
static void atlas_update(vk *d)
{
    int n = nr_texrep_placed();
    if (n <= d->atlas_n) return;
    if (d->atlas.w != NR_TEXREP_ATLAS && !t_make(d, &d->atlas, NR_TEXREP_ATLAS, NR_TEXREP_ATLAS, false)) { d->atlas_n = n; return; }
    for (; d->atlas_n < n; d->atlas_n++) {
        nr_texrep_image im;
        if (nr_texrep_image_get(d->atlas_n + 1, &im)) upload_region(d, &d->atlas, im.ax, im.ay, im.w, im.h, im.rgba, im.w);
    }
}

static void vk_execute(nr_vbackend *b, const nr_rlist *l)
{
    vk *d = (vk *)b->impl;
    int m;
    atlas_update(d);
    begin(d);
    m = l->nview ? mark_begin(d, 0) : -1;
    if (nr_fx_active(d->fx)) nr_fx_execute(d->fx, l, &d->rp_state, d->sx, d->sy, &d->ops);
    else nr_gpu_replay(&d->rp_state, l, &d->s, d->sx, d->sy, &d->ops);
    mark_end(d, m);
    kick(d);
}

/* ------------------------------------------------------------ window */

static void sc_free(vk *d)
{
    int i;
    for (i = 0; i < IMAGES; i++) { if (d->sc_done[i]) d->f.DestroySemaphore(d->dev, d->sc_done[i], NULL); d->sc_done[i] = VK_NULL_HANDLE; }
    if (d->sc) d->f.DestroySwapchainKHR(d->dev, d->sc, NULL);
    d->sc = VK_NULL_HANDLE;
    d->sc_n = 0;
}

/* a swap chain of the window's size; false while there is nothing to show it
 * on (a minimised window) */
static bool sc_make(vk *d, int w, int h)
{
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkSurfaceCapabilitiesKHR cap;
    VkSurfaceFormatKHR f[64];
    VkPresentModeKHR m[16];
    u32 i, nf = 64, nm = 16;
    VkResult r;
    submit(d);
    sc_free(d);
    if (check(d, d->f.GetPhysicalDeviceSurfaceCapabilitiesKHR(d->phys, d->surface, &cap)) != VK_SUCCESS) return false;
    if (cap.currentExtent.width != UINT32_MAX) { w = (int)cap.currentExtent.width; h = (int)cap.currentExtent.height; }
    else {
        if ((u32)w > cap.maxImageExtent.width) w = (int)cap.maxImageExtent.width;
        if ((u32)h > cap.maxImageExtent.height) h = (int)cap.maxImageExtent.height;
        if ((u32)w < cap.minImageExtent.width) w = (int)cap.minImageExtent.width;
        if ((u32)h < cap.minImageExtent.height) h = (int)cap.minImageExtent.height;
    }
    if (w <= 0 || h <= 0 || !(cap.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return false;
    r = d->f.GetPhysicalDeviceSurfaceFormatsKHR(d->phys, d->surface, &nf, f);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !nf) return false;
    /* the colours are the console's, already as a screen wants them: no format
     * that would convert them once more */
    ci.imageFormat = f[0].format == VK_FORMAT_UNDEFINED ? VK_FORMAT_B8G8R8A8_UNORM : f[0].format;
    ci.imageColorSpace = f[0].colorSpace;
    for (i = nf; i-- > 0;) if ((f[i].format == VK_FORMAT_B8G8R8A8_UNORM || f[i].format == VK_FORMAT_R8G8B8A8_UNORM) && f[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) { ci.imageFormat = f[i].format; ci.imageColorSpace = f[i].colorSpace; }
    r = d->f.GetPhysicalDeviceSurfacePresentModesKHR(d->phys, d->surface, &nm, m);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) nm = 0;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (!d->s.vsync) {
        for (i = 0; i < nm; i++) if (m[i] == VK_PRESENT_MODE_MAILBOX_KHR) ci.presentMode = m[i];
        for (i = 0; i < nm; i++) if (m[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) ci.presentMode = m[i];
    }
    ci.surface = d->surface;
    ci.minImageCount = cap.minImageCount + 1;
    if (cap.maxImageCount && ci.minImageCount > cap.maxImageCount) ci.minImageCount = cap.maxImageCount;
    ci.imageExtent.width = (u32)w; ci.imageExtent.height = (u32)h;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.preTransform = cap.currentTransform;
    ci.compositeAlpha = cap.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.clipped = VK_TRUE;
    if (check(d, d->f.CreateSwapchainKHR(d->dev, &ci, NULL, &d->sc)) != VK_SUCCESS) { d->sc = VK_NULL_HANDLE; return false; }
    i = IMAGES;
    r = d->f.GetSwapchainImagesKHR(d->dev, d->sc, &i, d->sc_img);
    if (r != VK_SUCCESS) { sc_free(d); return false; }
    d->sc_n = (int)i;
    for (i = 0; i < (u32)d->sc_n; i++) {
        VkSemaphoreCreateInfo sm = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        if (d->f.CreateSemaphore(d->dev, &sm, NULL, &d->sc_done[i]) != VK_SUCCESS) { d->sc_done[i] = VK_NULL_HANDLE; sc_free(d); return false; }
    }
    d->sc_w = w; d->sc_h = h; d->sc_fmt = ci.imageFormat; d->sc_vsync = d->s.vsync; d->sc_stale = false;
    return true;
}

static void sc_barrier(vk *d, VkImage img, VkImageLayout from, VkImageLayout l)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    const bool last = l == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    b.oldLayout = from; b.newLayout = l;
    b.srcAccessMask = last ? VK_ACCESS_TRANSFER_WRITE_BIT : 0;
    b.dstAccessMask = last ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = b.subresourceRange.layerCount = 1;
    /* from the stage that waits for the image to be free */
    d->f.CmdPipelineBarrier(cb(d), VK_PIPELINE_STAGE_TRANSFER_BIT, last ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

/* d->final into the window */
static void show(vk *d, int win_w, int win_h)
{
    VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    VkImageBlit bl;
    VkSemaphore got;
    VkResult r = VK_ERROR_OUT_OF_DATE_KHR;
    u32 img = 0;
    int tries;
    if (!d->surface) { kick(d); return; }
    for (tries = 0; tries < 2; tries++) {
        if (!d->sc || d->sc_stale || d->sc_vsync != d->s.vsync) if (!sc_make(d, win_w, win_h)) { begin(d); kick(d); return; }
        begin(d);
        got = d->slot[d->slot_now].acquired;
        r = check(d, d->f.AcquireNextImageKHR(d->dev, d->sc, UINT64_MAX, got, VK_NULL_HANDLE, &img));
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) break;
        d->sc_stale = true;
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { kick(d); return; }
    if (r == VK_SUBOPTIMAL_KHR) d->sc_stale = true;
    to(d, &d->final, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    end_pass(d);
    sc_barrier(d, d->sc_img[img], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    memset(&bl, 0, sizeof(bl));
    bl.srcSubresource.aspectMask = bl.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    bl.srcSubresource.layerCount = bl.dstSubresource.layerCount = 1;
    bl.srcOffsets[1].x = d->final.w; bl.srcOffsets[1].y = d->final.h; bl.srcOffsets[1].z = 1;
    bl.dstOffsets[1].x = d->sc_w; bl.dstOffsets[1].y = d->sc_h; bl.dstOffsets[1].z = 1;
    d->f.CmdBlitImage(cb(d), d->final.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->sc_img[img], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl,
                      d->final.w == d->sc_w && d->final.h == d->sc_h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    sc_barrier(d, d->sc_img[img], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    d->wait_sem = got;
    d->signal_sem = d->sc_done[img];
    kick(d);
    if (d->vb->device_lost) return;
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &d->sc_done[img];
    pi.swapchainCount = 1; pi.pSwapchains = &d->sc; pi.pImageIndices = &img;
    r = check(d, d->f.QueuePresentKHR(d->queue, &pi));
    if (r != VK_SUCCESS) d->sc_stale = true;
}

/* one AMD pass (EASU or RCAS) from a sw x sh picture into the target t */
static void ffx_pass(vk *d, int pso, vtex *src, int sw, int sh, vtex *t, float sharpness, bool grade)
{
    d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)t->w; d->cbd.psize[3] = (float)t->h;
    d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
    d->cbd.color[0] = sharpness;
    d->cbd.color[1] = grade ? 1.0f : 0.0f;
    quad(d, pso, src, 0, 0, t->w, t->h, 0, 0, t);
}

/* tone mapping and colour adjustments of the settings, or none */
static void grade_cb(vk *d, bool on)
{
    d->cbd.pfx[3] = on ? (float)d->s.tonemap : 0.0f;
    d->cbd.pgrade[0] = on ? d->s.brightness : 0.0f; d->cbd.pgrade[1] = on ? d->s.contrast : 1.0f;
    d->cbd.pgrade[2] = on ? d->s.saturation : 1.0f; d->cbd.pgrade[3] = on ? d->s.gamma : 1.0f;
}

/* the finished picture for whoever asked for it (nr_vbackend.capture_next) */
static bool read_final(vk *d)
{
    const VkDeviceSize size = (VkDeviceSize)d->final.w * (VkDeviceSize)d->final.h * 4;
    VkBufferImageCopy c;
    VkMemoryBarrier b = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    if (d->readback.size < size) {
        submit(d);
        b_free(d, &d->readback);
        if (!b_make(d, &d->readback, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return false;
        begin(d);
    }
    memset(&c, 0, sizeof(c));
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageExtent.width = (u32)d->final.w; c.imageExtent.height = (u32)d->final.h; c.imageExtent.depth = 1;
    to(d, &d->final, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    end_pass(d);
    d->f.CmdCopyImageToBuffer(cb(d), d->final.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->readback.buf, 1, &c);
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    d->f.CmdPipelineBarrier(cb(d), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &b, 0, NULL, 0, NULL);
    return true;
}

static void vk_present(nr_vbackend *b, const nr_vpresent *p)
{
    static const float black[4] = { 0, 0, 0, 1 };
    vk *d = (vk *)b->impl;
    vtex *src = NULL;
    int sw = 0, sh = 0, x = 0, y = 0, w = 0, h = 0, scaling = (int)d->s.scaling, W, H;
    nr_ffx_plan fx;
    bool cap = b->capture_next;
    W = p->win_w > 0 ? p->win_w : d->final.w; H = p->win_h > 0 ? p->win_h : d->final.h;
    if (W <= 0 || H <= 0) return;
    if (W != d->final.w || H != d->final.h) d->sc_stale = true;
    if (!t_make(d, &d->final, W, H, true)) return;
    begin(d);
    if (p->use_hires && p->display && !p->display->rgb24) {
        int ow = (p->display->width > 0 ? p->display->width : 320) * d->S, oh = (p->display->height > 0 ? p->display->height : 240) * d->S;
        int id = nr_fx_picture(d->fx, p->display, &sw, &sh);   /* with the scene effects */
        begin(d);
        if (id >= 0) src = &d->fxt[id];
        else if (p->display->enabled && t_make(d, &d->internal, ow, oh, true)) {
            begin(d);
            resolve_area(d, &d->internal, (int)p->display->disp_x, (int)p->display->disp_y, ow, oh);
            src = &d->internal; sw = ow; sh = oh;
        }
    } else if (p->picture && p->pic_w > 0 && p->pic_h > 0 && t_make(d, &d->picture, p->pic_w, p->pic_h, false)) {
        upload_region(d, &d->picture, 0, 0, p->pic_w, p->pic_h, p->picture, p->pic_w);
        src = &d->picture; sw = p->pic_w; sh = p->pic_h;
    }
    if (p->overlay && p->overlay->px && t_make(d, &d->overlay, p->overlay->w, p->overlay->h, false))
        upload_region(d, &d->overlay, 0, 0, p->overlay->w, p->overlay->h, p->overlay->px, p->overlay->w);
    fx.fsr1 = fx.cas = false;
    /* FXAA at the internal resolution, before everything else */
    if (src && d->s.fxaa && t_make(d, &d->aa, sw, sh, true)) {
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)sw; d->cbd.psize[3] = (float)sh;
        d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
        quad(d, PSO_FXAA, src, 0, 0, sw, sh, 0, 0, &d->aa);
        src = &d->aa;
    }
    if (src) {
        int native_h = p->native_h > 0 ? p->native_h : sh;
        bool effects = d->s.post_fx != GFX_FX_OFF, hud, grade;
        nr_video_frame_rect(&d->s, p, W, H, sw, sh, &x, &y, &w, &h);
        fx = nr_ffx_plan_frame(&d->s, d->pso[PSO_EASU] && d->pso[PSO_RCAS], d->pso[PSO_CAS] != VK_NULL_HANDLE, sw, sh, w, h);
        /* the HUD waits in a layer: everything before it is drawn off screen,
         * and the colour and the effects come last, over both */
        hud = p->use_hires && nr_fx_hud(d->fx, p->display, w, h);
        if ((fx.fsr1 || fx.cas || hud) && !t_make(d, &d->ffx_a, w, h, true)) fx.fsr1 = fx.cas = hud = false;
        if ((fx.fsr1 || (fx.cas && (effects || hud))) && !t_make(d, &d->ffx_b, w, h, true)) fx.fsr1 = fx.cas = false;
        grade = !hud;
        d->cbd.pfx[0] = (float)native_h;
        d->cbd.pfx[1] = (float)d->s.post_fx; d->cbd.pfx[2] = d->s.post_fx_strength;
        grade_cb(d, grade);
        d->cbd.pmisc[0] = (float)(p->frame & 0xFFFF);
        /* order (src/render/ffx.h): tone mapping and colour, then FSR 1.0 or
         * CAS, then the screen effects */
        if (fx.fsr1) {
            ffx_pass(d, PSO_EASU, src, sw, sh, &d->ffx_a, 0.0f, grade);
            ffx_pass(d, PSO_RCAS, &d->ffx_a, w, h, &d->ffx_b, d->s.fsr1_sharpness, false);
            src = &d->ffx_b; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
            grade_cb(d, false);
        }
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
        d->cbd.pmisc[1] = (float)scaling;
        if (fx.cas || (hud && !fx.fsr1)) {
            /* scaling, tone mapping and colour off screen, then CAS; the
             * effects are applied to CAS's result */
            d->cbd.pfx[1] = (float)GFX_FX_OFF;
            d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
            quad(d, PSO_PRESENT, src, 0, 0, w, h, 0, 0, &d->ffx_a);
            d->cbd.psize[0] = (float)w; d->cbd.psize[1] = (float)h;
            d->cbd.color[0] = d->s.cas_sharpness;
            if (!fx.cas) { src = &d->ffx_a; sw = w; sh = h; scaling = GFX_SCALE_NEAREST; }
            else if (effects || hud) {
                quad(d, PSO_CAS, &d->ffx_a, 0, 0, w, h, 0, 0, &d->ffx_b);
                src = &d->ffx_b; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
                d->cbd.pfx[1] = (float)d->s.post_fx;
                grade_cb(d, false);
                fx.cas = false;
            }
        }
        if (hud) {
            int id;
            d->scaled = src;
            id = nr_fx_mix(d->fx, p->display, w, h);
            begin(d);
            if (id >= 0) src = &d->fxt[id];
            d->cbd.pfx[1] = (float)d->s.post_fx;
            grade_cb(d, true);
        }
    }
    begin(d);
    t_clear(d, &d->final, black);
    if (src) {
        d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
        if (fx.cas) quad(d, PSO_CAS, &d->ffx_a, x, y, x + w, y + h, 0, 0, &d->final);
        else {
            d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
            d->cbd.pmisc[1] = (float)scaling;
            quad(d, PSO_PRESENT, src, x, y, x + w, y + h, 0, 0, &d->final);
        }
    }
    if (p->overlay && p->overlay->px && d->overlay.img)
        quad(d, PSO_OVERLAY, &d->overlay, 0, 0, W, H, (float)p->overlay->w, (float)p->overlay->h, &d->final);
    if (cap) cap = read_final(d);
    if (cap) {
        u32 *px;
        submit(d);
        b->capture_next = false;
        px = (u32 *)realloc(b->cap_px, (size_t)W * (size_t)H * 4);
        if (px) {
            const u32 *s = (const u32 *)(const void *)d->readback.map;
            size_t i, n = (size_t)W * (size_t)H;
            b->cap_px = px;
            for (i = 0; i < n; i++) px[i] = s[i] | 0xFF000000u;
            b->cap_w = W; b->cap_h = H;
        }
        begin(d);
    }
    show(d, W, H);
}

static void vk_shutdown(nr_vbackend *b)
{
    vk *d = (vk *)b->impl;
    int i, j, k;
    if (!d) return;
    if (d->dev && d->f.DestroyDevice) {
        if (d->slot[0].cb && d->slot[SLOTS - 1].cb) submit(d);
        d->f.DeviceWaitIdle(d->dev);
        if (d->tell && d->gpu_frames)
            NR_INFO("video", "time of the card: %.2f ms per 3D frame, %.2f of them passes with rays, %.3f trees, %.2f the upscaler (%llu frames)", d->gpu_ms[0] / (double)d->gpu_frames,
                    d->gpu_ms[1] / (double)d->gpu_frames, d->gpu_ms[2] / (double)d->gpu_frames, d->gpu_ms[3] / (double)d->gpu_frames, (unsigned long long)d->gpu_frames);
        nr_ups_close(d->up);
        t_free(d, &d->vram); t_free(d, &d->vread); t_free(d, &d->internal); t_free(d, &d->upload); t_free(d, &d->picture); t_free(d, &d->overlay); t_free(d, &d->final);
        t_free(d, &d->ffx_a); t_free(d, &d->ffx_b); t_free(d, &d->aa); t_free(d, &d->atlas); t_free(d, &d->dummy);
        nr_fx_free(d->fx);
        for (i = 0; i < NR_FXT_COUNT; i++) t_free(d, &d->fxt[i]);
        for (i = 0; i < NR_FXZ_COUNT; i++) t_free(d, &d->fxz[i]);
        fb_drop(d, VK_NULL_HANDLE);
        for (i = 0; i < NR_RTG_MESHES; i++) tree_free(d, &d->blas[i].as, &d->blas[i].buf);
        tree_free(d, &d->tlas, &d->tlas_buf);
        b_free(d, &d->tlas_tmp);
        b_free(d, &d->readback);
        for (i = 0; i < PSO_COUNT; i++) if (d->pso[i]) d->f.DestroyPipeline(d->dev, d->pso[i], NULL);
        for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) for (k = 0; k < 2; k++) if (d->rp[i][j][k]) d->f.DestroyRenderPass(d->dev, d->rp[i][j][k], NULL);
        for (i = 0; i < SLOTS; i++) {
            vslot *s = &d->slot[i];
            b_free(d, &s->ring);
            if (s->sets_pool) d->f.DestroyDescriptorPool(d->dev, s->sets_pool, NULL);
            if (s->acquired) d->f.DestroySemaphore(d->dev, s->acquired, NULL);
            if (s->fence) d->f.DestroyFence(d->dev, s->fence, NULL);
            if (s->pool) d->f.DestroyCommandPool(d->dev, s->pool, NULL);
        }
        if (d->sc) sc_free(d);
        if (d->tq) d->f.DestroyQueryPool(d->dev, d->tq, NULL);
        if (d->consts_pool) d->f.DestroyDescriptorPool(d->dev, d->consts_pool, NULL);
        if (d->rays_pool) d->f.DestroyDescriptorPool(d->dev, d->rays_pool, NULL);
        if (d->pl) d->f.DestroyPipelineLayout(d->dev, d->pl, NULL);
        if (d->pl_rays) d->f.DestroyPipelineLayout(d->dev, d->pl_rays, NULL);
        if (d->sl_consts) d->f.DestroyDescriptorSetLayout(d->dev, d->sl_consts, NULL);
        if (d->sl_tex) d->f.DestroyDescriptorSetLayout(d->dev, d->sl_tex, NULL);
        if (d->sl_rays) d->f.DestroyDescriptorSetLayout(d->dev, d->sl_rays, NULL);
        if (d->linear) d->f.DestroySampler(d->dev, d->linear, NULL);
        d->f.DestroyDevice(d->dev, NULL);
    }
    if (d->surface && d->f.DestroySurfaceKHR) d->f.DestroySurfaceKHR(d->inst, d->surface, NULL);
    if (d->messenger && d->f.DestroyDebugUtilsMessengerEXT) d->f.DestroyDebugUtilsMessengerEXT(d->inst, d->messenger, NULL);
    if (d->inst && d->f.DestroyInstance) d->f.DestroyInstance(d->inst, NULL);
    if (d->lib) SDL_UnloadObject(d->lib);
    nr_gpu_replay_free(&d->rp_state);
    free(d->spirv);
    free(d);
    free(b->cap_px);
    b->cap_px = NULL;
    b->impl = NULL;
}

bool nr_vb_vulkan_create(nr_vbackend *b)
{
    memset(b, 0, sizeof(*b));
    b->name = "vulkan";
    b->gpu_hires = true;
    b->any_thread = true;
    b->needs_vk_window = true;
    b->max_vram_scale = 16;
    b->init = vk_init;
    b->configure = vk_configure;
    b->sync = vk_sync;
    b->execute = vk_execute;
    b->present = vk_present;
    b->shutdown = vk_shutdown;
    return true;
}
