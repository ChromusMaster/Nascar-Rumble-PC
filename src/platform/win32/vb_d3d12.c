/* Direct3D 12 video backend.
 *
 * Same pipeline as vb_d3d11.c (high-resolution VRAM render target,
 * supersampling resolve, present shader), expressed with explicit D3D12
 * objects: one root signature (44 root constants = the shader constant
 * buffer, one SRV each for t0 and t1, and the constants, textures and
 * sampler of the scene effects), one pipeline state object per blend mode/shader,
 * an upload ring for vertices and texture data, and explicit resource
 * barriers. A few command lists are in flight at once (SLOTS); before a
 * resource goes away the card finishes them all. Rays of the scene effects
 * are traced by the card itself where it has DXR 1.1 (rt_dxr). AMD
 * FSR 1.0 or CAS run around the present pass when the build includes them
 * (render/ffx.h). Requires Windows 10 and a feature level 11_0 GPU. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../video.h"
#include "../../render/cas.h"
#include "../../render/ffx.h"
#include "../../render/fsr1.h"
#include "../../render/scenefx.h"
#include "../../render/texrep.h"
#include "d3d_common.h"
#include "d3d_shaders.h"
#include "d3d12_dxil.h"
#include "../upscalers.h"

typedef HRESULT(WINAPI *pfn_D3D12CreateDevice)(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **);
typedef HRESULT(WINAPI *pfn_D3D12SerializeRootSignature)(const D3D12_ROOT_SIGNATURE_DESC *, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob **, ID3DBlob **);
typedef HRESULT(WINAPI *pfn_CreateDXGIFactory1)(REFIID, void **);

enum { SRV_VREAD = 0, SRV_VRAM, SRV_UPLOAD, SRV_INTERNAL, SRV_PICTURE, SRV_OVERLAY, SRV_FFX_A, SRV_FFX_B, SRV_ATLAS, SRV_AA,
       SRV_FX, SRV_SETS = SRV_FX + NR_FXT_COUNT, SRV_COUNT = SRV_SETS + 1024 };   /* scene effects; sets of SET for t2..t7 of their passes */
enum { RTV_VRAM = 0, RTV_INTERNAL, RTV_BB0, RTV_BB1, RTV_FFX_A, RTV_FFX_B, RTV_AA, RTV_FX, RTV_COUNT = RTV_FX + NR_FXT_COUNT };
/* PSO_CAS.. are the AMD passes, built only when their setting is on */
enum { PSO_PRIM_OPAQUE = 0, PSO_PRIM_SEMI0, PSO_PRIM_SEMI1, PSO_PRIM_SEMI2, PSO_PRIM_SEMI3, PSO_UPLOAD, PSO_COPY, PSO_FILL,
       PSO_RESOLVE, PSO_PRESENT, PSO_OVERLAY, PSO_FXAA, PSO_CAS, PSO_EASU, PSO_RCAS,
       /* scene effects: into float targets, and console primitives over the finished picture */
       PSO_FX_SCENE16, PSO_FX_SCENE32, PSO_FX_SHADOW, PSO_FX_PRIM0, PSO_FX_PRIM_SEMI0, PSO_FX = PSO_FX_PRIM_SEMI0 + 4,
       PSO_FXZ = PSO_FX + NR_FXP_COUNT,                  /* the seven above with a depth buffer: written, then only tested */
       PSO_FX_LAYER = PSO_FXZ + 14,                      /* console primitives into the layer of the HUD: opaque, then the four blends */
       PSO_COUNT = PSO_FX_LAYER + 5 };

#define NBB 2
#define SLOTS 3      /* command lists in flight: a picture takes two (its 3D, the window), so the next one is
                      * prepared while the card still works on the last */
#define SET (NR_FX_INPUTS - 2)
#define RING_SIZE (64u << 20)
#define MARKS 64     /* measured stretches per command list (NR_GPU_TIME) */

typedef struct {
    ID3D12Resource *res;
    int w, h, samples, fmt;   /* fmt: NR_FXF_* */
    D3D12_RESOURCE_STATES state;
} tex12;

typedef struct {
    HWND hwnd;
    ID3D12Device *dev;
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *alloc;     /* of the slot in use, like ring and ring_map */
    struct { ID3D12CommandAllocator *alloc; ID3D12Resource *ring; u8 *ring_map; UINT64 fence; } slot[SLOTS];
    int slot_now;
    ID3D12GraphicsCommandList *cl;
    ID3D12GraphicsCommandList1 *cl1;   /* region resolves (MSAA); NULL when the runtime lacks it */
    int ms;                            /* MSAA samples of the VRAM target (1 = off) */
    int pso_ms;                        /* sample count the VRAM pipelines were built for */
    ID3D12Fence *fence;
    HANDLE fence_ev;
    UINT64 fence_val;
    IDXGISwapChain3 *sc;
    ID3D12Resource *bb[NBB];
    int bb_w, bb_h;
    ID3D12DescriptorHeap *srv_heap, *rtv_heap;
    UINT srv_inc, rtv_inc;
    ID3D12RootSignature *rs;
    ID3D12PipelineState *pso[PSO_COUNT];
    ID3D12Resource *ring;
    u8 *ring_map;
    UINT64 ring_pos;
    ID3D12Resource *readback;
    UINT64 readback_size;
    tex12 vram, vread, internal, upload, picture, overlay;
    tex12 ffx_a, ffx_b;   /* output-size targets of the AMD passes */
    tex12 aa;             /* the picture after FXAA (internal size) */
    tex12 atlas;          /* texture replacements (render/texrep.h), t1 (1x1 until needed) */
    int atlas_n;
    void *vs_blob;        /* kept for the AMD pipelines built later */
    bool cas_tried, fsr_tried;
    int sx, sy, S, ax, ay;
    nr_gfx_settings s;
    nr_gcb cbd;
    nr_gpu_replay_state rp;
    nr_gpu_ops ops;
    bool recording;
    ID3D12PipelineState *cur_pso;
    /* scene effects (render/scenefx.h) */
    nr_fx *fx;
    tex12 fxt[NR_FXT_COUNT];
    int sets;             /* descriptor sets used since the last submission */
    void *scene_blob, *prim_blob;     /* compiled pixel shaders of PSO_FX_SCENE.. and PSO_FX_PRIM.. */
    struct { ID3D12Resource *res; int w, h; } fxz[NR_FXZ_COUNT];
    ID3D12DescriptorHeap *dsv_heap;
    UINT dsv_inc;
    int fxz_now;
    /* rays by the card (DXR 1.1): one tree per mesh, one over the instances */
    ID3D12Device5 *dev5;               /* NULL: not on this card */
    ID3D12GraphicsCommandList4 *cl4;
    struct { ID3D12Resource *res; u32 serial; } blas[NR_RTG_MESHES];
    ID3D12Resource *tlas, *tlas_tmp;
    /* temporal upscalers (upscalers.h) */
    nr_ups *up;
    int up_which, up_model;            /* what `up` was opened for */
    nr_vbackend *vb;
    int scaled;                        /* view of the picture that nr_fx_mix reads */
    /* NR_GPU_TIME: how long the card worked, by kind (mark) */
    ID3D12QueryHeap *tq;
    ID3D12Resource *tq_out;
    int nmark[SLOTS];
    u8 mark[SLOTS][MARKS];
    double gpu_ms[4];
    u64 gpu_frames;
} d12;

static const DXGI_FORMAT k_formats[4] = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_FLOAT };

/* ------------------------------------------------------------ helpers */

static D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle(ID3D12DescriptorHeap *h, UINT inc, int i)
{
    D3D12_CPU_DESCRIPTOR_HANDLE r;
    h->lpVtbl->GetCPUDescriptorHandleForHeapStart(h, &r);
    r.ptr += (SIZE_T)inc * (SIZE_T)i;
    return r;
}

static D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle(ID3D12DescriptorHeap *h, UINT inc, int i)
{
    D3D12_GPU_DESCRIPTOR_HANDLE r;
    h->lpVtbl->GetGPUDescriptorHandleForHeapStart(h, &r);
    r.ptr += (UINT64)inc * (UINT64)i;
    return r;
}

static void barrier(d12 *d, tex12 *t, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b;
    if (!t->res || t->state == to) return;
    memset(&b, 0, sizeof(b));
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t->res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = t->state;
    b.Transition.StateAfter = to;
    ID3D12GraphicsCommandList_ResourceBarrier(d->cl, 1, &b);
    t->state = to;
}

static void barrier_res(d12 *d, ID3D12Resource *r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof(b));
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    ID3D12GraphicsCommandList_ResourceBarrier(d->cl, 1, &b);
}

static void wait_for(d12 *d, UINT64 value)
{
    if (ID3D12Fence_GetCompletedValue(d->fence) < value) {
        ID3D12Fence_SetEventOnCompletion(d->fence, value, d->fence_ev);
        WaitForSingleObject(d->fence_ev, INFINITE);
    }
}

static void wait_idle(d12 *d)
{
    d->fence_val++;
    ID3D12CommandQueue_Signal(d->queue, d->fence, d->fence_val);
    wait_for(d, d->fence_val);
}

/* what every draw relies on */
static void bind_common(d12 *d)
{
    ID3D12DescriptorHeap *heaps[1];
    heaps[0] = d->srv_heap;
    ID3D12GraphicsCommandList_SetDescriptorHeaps(d->cl, 1, heaps);
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(d->cl, d->rs);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(d->cl, 2, gpu_handle(d->srv_heap, d->srv_inc, SRV_ATLAS));
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(d->cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d->cur_pso = NULL;
}

static void begin(d12 *d)
{
    if (d->recording) return;
    ID3D12CommandAllocator_Reset(d->alloc);
    ID3D12GraphicsCommandList_Reset(d->cl, d->alloc, NULL);
    bind_common(d);
    d->recording = true;
}

/* NR_GPU_TIME: 0 a frame of the 3D, 1 a pass with rays, 2 the trees for them, 3 the upscaler */
static int mark_begin(d12 *d, int kind)
{
    int i = d->nmark[d->slot_now];
    if (!d->tq || i == MARKS || !d->recording) return -1;
    d->mark[d->slot_now][i] = (u8)kind;
    ID3D12GraphicsCommandList_EndQuery(d->cl, d->tq, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)((d->slot_now * MARKS + i) * 2));
    ID3D12GraphicsCommandList_EndQuery(d->cl, d->tq, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)((d->slot_now * MARKS + i) * 2 + 1));
    d->nmark[d->slot_now]++;
    return d->slot_now * MARKS + i;
}

static void mark_end(d12 *d, int m)
{
    if (m >= 0 && d->recording && m / MARKS == d->slot_now) ID3D12GraphicsCommandList_EndQuery(d->cl, d->tq, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)(m * 2 + 1));
}

/* the slot in use was drawn: adds up what was measured in it */
static void marks_read(d12 *d)
{
    int s = d->slot_now, i;
    UINT64 *t = NULL, hz = 0;
    D3D12_RANGE r;
    if (!d->tq || !d->nmark[s]) return;
    r.Begin = (SIZE_T)s * MARKS * 16; r.End = r.Begin + (SIZE_T)d->nmark[s] * 16;
    if (SUCCEEDED(ID3D12CommandQueue_GetTimestampFrequency(d->queue, &hz)) && hz && SUCCEEDED(ID3D12Resource_Map(d->tq_out, 0, &r, (void **)&t))) {
        for (i = 0; i < d->nmark[s]; i++) {
            const UINT64 *q = t + (s * MARKS + i) * 2;
            if (q[1] <= q[0]) continue;
            d->gpu_ms[d->mark[s][i]] += (double)(q[1] - q[0]) * 1e3 / (double)hz;
            if (d->mark[s][i] == 0) d->gpu_frames++;
        }
        r.Begin = r.End = 0;
        ID3D12Resource_Unmap(d->tq_out, 0, &r);
    }
    d->nmark[s] = 0;
}

/* sends what was recorded and goes on with the other slot, once the card is
 * done with what that one holds */
static void kick(d12 *d)
{
    ID3D12CommandList *lists[1];
    if (!d->recording) return;
    if (d->tq && d->nmark[d->slot_now])
        ID3D12GraphicsCommandList_ResolveQueryData(d->cl, d->tq, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)(d->slot_now * MARKS * 2), (UINT)(d->nmark[d->slot_now] * 2), d->tq_out,
                                                   (UINT64)d->slot_now * MARKS * 16);
    ID3D12GraphicsCommandList_Close(d->cl);
    lists[0] = (ID3D12CommandList *)d->cl;
    ID3D12CommandQueue_ExecuteCommandLists(d->queue, 1, lists);
    ID3D12CommandQueue_Signal(d->queue, d->fence, ++d->fence_val);
    d->slot[d->slot_now].fence = d->fence_val;
    d->recording = false;
    d->slot_now = (d->slot_now + 1) % SLOTS;
    wait_for(d, d->slot[d->slot_now].fence);
    marks_read(d);
    d->alloc = d->slot[d->slot_now].alloc;
    d->ring = d->slot[d->slot_now].ring;
    d->ring_map = d->slot[d->slot_now].ring_map;
    d->ring_pos = 0;
    d->sets = 0;
}

/* the same, and waits until the card has nothing left to do: before a
 * resource goes away or its content is read */
static void submit(d12 *d)
{
    kick(d);
    wait_idle(d);
}

/* allocation in the upload ring; submits and waits when full */
static UINT64 ring_alloc(d12 *d, UINT64 size, UINT64 align)
{
    UINT64 at = (d->ring_pos + align - 1) & ~(align - 1);
    if (at + size > RING_SIZE) {
        /* flush and continue recording; draw() binds its render target again
         * for every call because the flush loses that binding */
        bool had = d->recording;
        if (size > RING_SIZE) {
            static bool warned;
            if (!warned) { warned = true; NR_WARN("d3d12", "upload of %llu bytes larger than the %u MB ring; skipped", (unsigned long long)size, RING_SIZE >> 20); }
            return (UINT64)-1;
        }
        kick(d);
        if (had) begin(d);
        at = 0;
    }
    d->ring_pos = at + size;
    return at;
}

/* dsv: 1 + depth buffer, 0 = none */
static void set_target_z(d12 *d, int rtv, int w, int h, int dsv)
{
    D3D12_CPU_DESCRIPTOR_HANDLE h2 = cpu_handle(d->rtv_heap, d->rtv_inc, rtv), hz;
    D3D12_VIEWPORT vp;
    if (dsv) hz = cpu_handle(d->dsv_heap, d->dsv_inc, dsv - 1);
    ID3D12GraphicsCommandList_OMSetRenderTargets(d->cl, 1, &h2, FALSE, dsv ? &hz : NULL);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)w; vp.Height = (float)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D12GraphicsCommandList_RSSetViewports(d->cl, 1, &vp);
    d->cbd.target[0] = (float)w; d->cbd.target[1] = (float)h; d->cbd.target[2] = 0;
}

static void set_target(d12 *d, int rtv, int w, int h) { set_target_z(d, rtv, w, h, 0); }

/* the RTV binding is lost when the ring flushes in the middle of a pass, so
 * every draw re-binds its target */
typedef struct { int rtv, w, h, dsv; } target_info;
static target_info g_target_dummy;

static void draw(d12 *d, int pso, int srv, const nr_gvtx *v, int n, const int *sc, float factor, const target_info *t)
{
    D3D12_VERTEX_BUFFER_VIEW vbv;
    D3D12_RECT r;
    float bf[4];
    UINT64 bytes = (UINT64)n * sizeof(nr_gvtx);
    UINT64 at = ring_alloc(d, bytes, 16);
    if (at == (UINT64)-1) return;
    if (t) set_target_z(d, t->rtv, t->w, t->h, t->dsv);
    memcpy(d->ring_map + at, v, (size_t)bytes);
    vbv.BufferLocation = ID3D12Resource_GetGPUVirtualAddress(d->ring) + at;
    vbv.SizeInBytes = (UINT)bytes;
    vbv.StrideInBytes = sizeof(nr_gvtx);
    ID3D12GraphicsCommandList_IASetVertexBuffers(d->cl, 0, 1, &vbv);
    if (d->cur_pso != d->pso[pso]) { ID3D12GraphicsCommandList_SetPipelineState(d->cl, d->pso[pso]); d->cur_pso = d->pso[pso]; }
    bf[0] = bf[1] = bf[2] = bf[3] = factor;
    ID3D12GraphicsCommandList_OMSetBlendFactor(d->cl, bf);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(d->cl, 0, sizeof(nr_gcb) / 4, &d->cbd, 0);
    if (srv >= 0) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(d->cl, 1, gpu_handle(d->srv_heap, d->srv_inc, srv));
    r.left = sc[0]; r.top = sc[1]; r.right = sc[2]; r.bottom = sc[3];
    ID3D12GraphicsCommandList_RSSetScissorRects(d->cl, 1, &r);
    ID3D12GraphicsCommandList_DrawInstanced(d->cl, (UINT)n, 1, 0, 0);
}

static void quad(d12 *d, int pso, int srv, int x0, int y0, int x1, int y1, float u1, float v1, const target_info *t)
{
    nr_gvtx q[6];
    int sc[4];
    sc[0] = x0; sc[1] = y0; sc[2] = x1; sc[3] = y1;
    nr_gpu_quad(q, (float)x0, (float)y0, (float)x1, (float)y1, 0, 0, u1, v1);
    draw(d, pso, srv, q, 6, sc, 0, t);
}

/* copies rows of pixels into a texture region through the ring */
static void upload_region(d12 *d, tex12 *t, int x, int y, int w, int h, const void *px, int pitch_px)
{
    static const size_t size[4] = { 4, 8, 16, 4 };
    const size_t bpp = size[t->fmt];
    UINT pitch = ((UINT)((size_t)w * bpp) + 255) & ~255u;
    UINT64 at = ring_alloc(d, (UINT64)pitch * (UINT)h, 512);
    D3D12_TEXTURE_COPY_LOCATION dst, src;
    D3D12_RESOURCE_STATES prev = t->state;
    int j;
    if (at == (UINT64)-1) return;
    for (j = 0; j < h; j++) memcpy(d->ring_map + at + (UINT64)j * pitch, (const u8 *)px + (size_t)j * (size_t)pitch_px * bpp, (size_t)w * bpp);
    memset(&dst, 0, sizeof(dst));
    memset(&src, 0, sizeof(src));
    dst.pResource = t->res;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    src.pResource = d->ring;
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = at;
    src.PlacedFootprint.Footprint.Format = k_formats[t->fmt];
    src.PlacedFootprint.Footprint.Width = (UINT)w;
    src.PlacedFootprint.Footprint.Height = (UINT)h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = pitch;
    barrier(d, t, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList_CopyTextureRegion(d->cl, &dst, (UINT)x, (UINT)y, 0, &src, NULL);
    barrier(d, t, prev == D3D12_RESOURCE_STATE_COPY_DEST ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : prev);
}

static void t_free(tex12 *t)
{
    if (t->res) ID3D12Resource_Release(t->res);
    memset(t, 0, sizeof(*t));
}

/* uav: a compute shader writes it too */
static bool t_make_as(d12 *d, tex12 *t, int w, int h, int rtv, int srv, int samples, int fmt, bool uav)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    D3D12_CLEAR_VALUE cv;
    D3D12_SHADER_RESOURCE_VIEW_DESC sv;
    D3D12_RESOURCE_STATES st = rtv >= 0 ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    if (t->res && t->w == w && t->h == h && t->samples == samples && t->fmt == fmt) return true;
    if (t->res) { submit(d); t_free(t); }
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    memset(&rd, 0, sizeof(rd));
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = (UINT64)w; rd.Height = (UINT)h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = k_formats[fmt];
    rd.SampleDesc.Count = (UINT)samples;
    rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    rd.Flags = rtv >= 0 ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE;
    if (uav) rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    memset(&cv, 0, sizeof(cv));
    cv.Format = k_formats[fmt];
    if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, st, rtv >= 0 ? &cv : NULL,
                                                    &IID_ID3D12Resource, (void **)&t->res)))
        return false;
    t->w = w; t->h = h; t->state = st; t->samples = samples; t->fmt = fmt;
    if (rtv >= 0) ID3D12Device_CreateRenderTargetView(d->dev, t->res, NULL, cpu_handle(d->rtv_heap, d->rtv_inc, rtv));
    memset(&sv, 0, sizeof(sv));
    sv.Format = k_formats[fmt];
    sv.ViewDimension = samples > 1 ? D3D12_SRV_DIMENSION_TEXTURE2DMS : D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (samples == 1) sv.Texture2D.MipLevels = 1;
    ID3D12Device_CreateShaderResourceView(d->dev, t->res, &sv, cpu_handle(d->srv_heap, d->srv_inc, srv));
    return true;
}

static bool t_make_ms(d12 *d, tex12 *t, int w, int h, int rtv, int srv, int samples, int fmt) { return t_make_as(d, t, w, h, rtv, srv, samples, fmt, false); }

static bool t_make(d12 *d, tex12 *t, int w, int h, int rtv, int srv) { return t_make_ms(d, t, w, h, rtv, srv, 1, NR_FXF_RGBA8); }

/* ------------------------------------------------------------ replay ops */

static const target_info *vram_target(d12 *d)
{
    static target_info t;
    t.rtv = RTV_VRAM; t.w = d->vram.w; t.h = d->vram.h;
    return &t;
}

static void op_draw(void *ctx, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    d12 *d = (d12 *)ctx;
    d->cbd.pass[0] = (float)pass;
    draw(d, pass ? PSO_PRIM_SEMI0 + (mode & 3) : PSO_PRIM_OPAQUE, SRV_VREAD, v, n, sc, (mode & 3) == 3 ? 0.25f : 0.5f, vram_target(d));
}

static void op_upload(void *ctx, int x, int y, int w, int h, const u32 *rgba)
{
    d12 *d = (d12 *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    upload_region(d, &d->upload, x, y, cw, ch, rgba, w);
    quad(d, PSO_UPLOAD, SRV_UPLOAD, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy, 0, 0, vram_target(d));
}

static void op_fill(void *ctx, int x, int y, int w, int h, const float col[4])
{
    d12 *d = (d12 *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    memcpy(d->cbd.color, col, sizeof(d->cbd.color));
    quad(d, PSO_FILL, -1, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy, 0, 0, vram_target(d));
}

static void op_copy(void *ctx, int sx, int sy, int dx, int dy, int w, int h, int mask)
{
    d12 *d = (d12 *)ctx;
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
    quad(d, PSO_COPY, SRV_VREAD, dx * d->sx, dy * d->sy, (dx + cw) * d->sx, (dy + ch) * d->sy, 0, 0, vram_target(d));
}

static void op_refresh(void *ctx, int x0, int y0, int x1, int y1)
{
    d12 *d = (d12 *)ctx;
    D3D12_TEXTURE_COPY_LOCATION dst, src;
    D3D12_BOX b;
    if (d->ms > 1) {
        /* MSAA: the samples of the region averaged into the read copy */
        D3D12_RECT r;
        r.left = x0 * d->sx; r.top = y0 * d->sy; r.right = x1 * d->sx; r.bottom = y1 * d->sy;
        barrier(d, &d->vram, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        barrier(d, &d->vread, D3D12_RESOURCE_STATE_RESOLVE_DEST);
        ID3D12GraphicsCommandList1_ResolveSubresourceRegion(d->cl1, d->vread.res, 0, (UINT)r.left, (UINT)r.top, d->vram.res, 0, &r,
                                                            DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOLVE_MODE_AVERAGE);
        barrier(d, &d->vread, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        barrier(d, &d->vram, D3D12_RESOURCE_STATE_RENDER_TARGET);
        return;
    }
    memset(&dst, 0, sizeof(dst));
    memset(&src, 0, sizeof(src));
    dst.pResource = d->vread.res; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.pResource = d->vram.res; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    b.left = (UINT)(x0 * d->sx); b.top = (UINT)(y0 * d->sy); b.front = 0;
    b.right = (UINT)(x1 * d->sx); b.bottom = (UINT)(y1 * d->sy); b.back = 1;
    barrier(d, &d->vram, D3D12_RESOURCE_STATE_COPY_SOURCE);
    barrier(d, &d->vread, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList_CopyTextureRegion(d->cl, &dst, b.left, b.top, 0, &src, &b);
    barrier(d, &d->vread, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->vram, D3D12_RESOURCE_STATE_RENDER_TARGET);
}

/* ------------------------------------------------------------ setup */

/* depth: 0 none, 1 tested and written, 2 only tested */
static bool make_pso_code(d12 *d, int idx, D3D12_SHADER_BYTECODE vs, D3D12_SHADER_BYTECODE ps, const char *entry, int blend_kind, int fmt, int samples, int depth, char *err, size_t n)
{
    static const D3D12_INPUT_ELEMENT_DESC il[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd;
    D3D12_RENDER_TARGET_BLEND_DESC *bt;
    HRESULT hr;
    memset(&pd, 0, sizeof(pd));
    pd.pRootSignature = d->rs;
    pd.VS = vs; pd.PS = ps;
    bt = &pd.BlendState.RenderTarget[0];
    bt->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    bt->LogicOp = D3D12_LOGIC_OP_NOOP;
    bt->SrcBlendAlpha = D3D12_BLEND_ONE; bt->DestBlendAlpha = D3D12_BLEND_ZERO; bt->BlendOpAlpha = D3D12_BLEND_OP_ADD;
    bt->SrcBlend = D3D12_BLEND_ONE; bt->DestBlend = D3D12_BLEND_ZERO; bt->BlendOp = D3D12_BLEND_OP_ADD;
    switch (blend_kind) {
    case 1: bt->BlendEnable = TRUE; bt->SrcBlend = D3D12_BLEND_BLEND_FACTOR; bt->DestBlend = D3D12_BLEND_BLEND_FACTOR; break;
    case 2: bt->BlendEnable = TRUE; bt->DestBlend = D3D12_BLEND_ONE; break;
    case 3: bt->BlendEnable = TRUE; bt->DestBlend = D3D12_BLEND_ONE; bt->BlendOp = D3D12_BLEND_OP_REV_SUBTRACT; break;
    case 4: bt->BlendEnable = TRUE; bt->SrcBlend = D3D12_BLEND_BLEND_FACTOR; bt->DestBlend = D3D12_BLEND_ONE; break;
    case 5: bt->BlendEnable = TRUE; bt->SrcBlend = D3D12_BLEND_SRC_ALPHA; bt->DestBlend = D3D12_BLEND_INV_SRC_ALPHA; break;
    case 6: bt->BlendEnable = TRUE; bt->DestBlend = D3D12_BLEND_ONE; bt->BlendOp = D3D12_BLEND_OP_MAX; break;
    /* the layer of the HUD (NR_FXD_LAYER): the same, and alpha is what is left
     * of the picture under it */
    case 10: bt->BlendEnable = TRUE; bt->SrcBlendAlpha = D3D12_BLEND_ZERO; break;
    case 11: bt->BlendEnable = TRUE; bt->SrcBlend = D3D12_BLEND_BLEND_FACTOR; bt->DestBlend = D3D12_BLEND_BLEND_FACTOR; bt->SrcBlendAlpha = D3D12_BLEND_ZERO; bt->DestBlendAlpha = D3D12_BLEND_BLEND_FACTOR; break;
    case 12: bt->BlendEnable = TRUE; bt->DestBlend = D3D12_BLEND_ONE; bt->SrcBlendAlpha = D3D12_BLEND_ZERO; bt->DestBlendAlpha = D3D12_BLEND_ONE; break;
    case 13: bt->BlendEnable = TRUE; bt->DestBlend = D3D12_BLEND_ONE; bt->BlendOp = D3D12_BLEND_OP_REV_SUBTRACT; bt->SrcBlendAlpha = D3D12_BLEND_ZERO; bt->DestBlendAlpha = D3D12_BLEND_ONE; break;
    case 14: bt->BlendEnable = TRUE; bt->SrcBlend = D3D12_BLEND_BLEND_FACTOR; bt->DestBlend = D3D12_BLEND_ONE; bt->SrcBlendAlpha = D3D12_BLEND_ZERO; bt->DestBlendAlpha = D3D12_BLEND_ONE; break;
    default: break;
    }
    pd.SampleMask = 0xFFFFFFFFu;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.InputLayout.pInputElementDescs = il;
    pd.InputLayout.NumElements = 7;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = k_formats[fmt];
    pd.SampleDesc.Count = (UINT)samples;
    if (depth) {
        pd.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        pd.DepthStencilState.DepthEnable = TRUE;
        pd.DepthStencilState.DepthWriteMask = depth == 1 ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    }
    if (d->pso[idx]) { ID3D12PipelineState_Release(d->pso[idx]); d->pso[idx] = NULL; }
    hr = ID3D12Device_CreateGraphicsPipelineState(d->dev, &pd, &IID_ID3D12PipelineState, (void **)&d->pso[idx]);
    if (FAILED(hr)) { snprintf(err, n, "CreateGraphicsPipelineState(%s) failed (0x%08lX)", entry, (unsigned long)hr); return false; }
    return true;
}

static bool make_pso_blob(d12 *d, int idx, void *vs, void *ps, const char *entry, int blend_kind, int fmt, int samples, int depth, char *err, size_t n)
{
    D3D12_SHADER_BYTECODE v, p;
    v.pShaderBytecode = nr_d3d_blob_ptr(vs); v.BytecodeLength = nr_d3d_blob_size(vs);
    p.pShaderBytecode = nr_d3d_blob_ptr(ps); p.BytecodeLength = nr_d3d_blob_size(ps);
    return make_pso_code(d, idx, v, p, entry, blend_kind, fmt, samples, depth, err, n);
}

static bool make_pso_to(d12 *d, int idx, void *vs, const char *src, const char *entry, int blend_kind, int fmt, int samples, char *err, size_t n)
{
    void *ps = nr_d3d_compile(src, entry, "ps_5_0", err, n);
    bool ok;
    if (!ps) return false;
    ok = make_pso_blob(d, idx, vs, ps, entry, blend_kind, fmt, samples, 0, err, n);
    nr_d3d_blob_release(ps);
    return ok;
}

static bool make_pso_src(d12 *d, int idx, void *vs, const char *src, const char *entry, int blend_kind, char *err, size_t n)
{
    /* the pipelines that draw into the VRAM target follow its sample count */
    return make_pso_to(d, idx, vs, src, entry, blend_kind, NR_FXF_RGBA8, idx <= PSO_FILL && d->pso_ms > 1 ? d->pso_ms : 1, err, n);
}

static bool make_pso(d12 *d, int idx, void *vs, const char *entry, int blend_kind, char *err, size_t n)
{
    return make_pso_src(d, idx, vs, k_hlsl_sm4, entry, blend_kind, err, n);
}

/* AMD pass: k_hlsl_sm4 + the AMD headers a and h around the glue, then the
 * entry points (see d3d_shaders.h) */
static bool make_ffx_pso(d12 *d, int idx, const char *glue, nr_ffx_src a, nr_ffx_src h, const char *main_src, const char *entry,
                         char *err, size_t n)
{
    const char *parts[6];
    char *src;
    bool ok;
    if (!d->vs_blob) { snprintf(err, n, "no vertex shader"); return false; }
    parts[0] = k_hlsl_sm4; parts[1] = k_hlsl_ffx_defs; parts[2] = nr_ffx_source(a);
    parts[3] = glue; parts[4] = nr_ffx_source(h); parts[5] = main_src;
    src = nr_ffx_join(parts, 6);
    if (!src) { snprintf(err, n, "the AMD code is not in this build"); return false; }
    ok = make_pso_src(d, idx, d->vs_blob, src, entry, 0, err, n);
    free(src);
    return ok;
}

/* builds the AMD passes the settings need (once; a failure is logged and
 * the frame falls back to the scaling filter / no sharpening) */
static void ffx_prepare(d12 *d, const nr_gfx_settings *s)
{
    char err[700];
    if (s->cas && nr_cas_backend_available() && !d->cas_tried) {
        d->cas_tried = true;
        if (make_ffx_pso(d, PSO_CAS, k_hlsl_cas_glue, NR_FFX_CAS_A, NR_FFX_CAS_H, k_hlsl_cas_main, "ps_cas", err, sizeof(err)))
            NR_INFO("video", "AMD FidelityFX CAS ready (d3d12)");
        else
            NR_WARN("video", "CAS not used: %s", err);
    }
    if (s->fsr1 && nr_fsr1_backend_available() && !d->fsr_tried) {
        d->fsr_tried = true;
        if (make_ffx_pso(d, PSO_EASU, k_hlsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_hlsl_fsr_main, "ps_easu", err, sizeof(err)) &&
            make_ffx_pso(d, PSO_RCAS, k_hlsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_hlsl_fsr_main, "ps_rcas", err, sizeof(err))) {
            NR_INFO("video", "AMD FSR 1.0 ready (d3d12)");
        } else {
            if (d->pso[PSO_EASU]) { ID3D12PipelineState_Release(d->pso[PSO_EASU]); d->pso[PSO_EASU] = NULL; }
            if (d->pso[PSO_RCAS]) { ID3D12PipelineState_Release(d->pso[PSO_RCAS]); d->pso[PSO_RCAS] = NULL; }
            NR_WARN("video", "FSR 1.0 not used (the scaling filter is used instead): %s", err);
        }
    }
}

static bool get_backbuffers(d12 *d)
{
    int i;
    for (i = 0; i < NBB; i++) {
        if (FAILED(IDXGISwapChain3_GetBuffer(d->sc, (UINT)i, &IID_ID3D12Resource, (void **)&d->bb[i]))) return false;
        ID3D12Device_CreateRenderTargetView(d->dev, d->bb[i], NULL, cpu_handle(d->rtv_heap, d->rtv_inc, RTV_BB0 + i));
    }
    return true;
}

/* the native rectangle x, y of the VRAM, ow x oh pixels at the internal
 * resolution, into the target t: supersampling averaged; MSAA resolved first */
static void resolve_area(d12 *d, tex12 *t, int rtv, int x, int y, int ow, int oh)
{
    target_info ti = { 0, 0, 0, 0 };
    if (d->ms > 1) {
        int x1 = x + ow / d->S, y1 = y + oh / d->S;
        op_refresh(d, x, y, x1 > 1024 ? 1024 : x1, y1 > 512 ? 512 : y1);
    } else barrier(d, &d->vram, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    barrier(d, t, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ti.rtv = rtv; ti.w = ow; ti.h = oh;
    d->cbd.resolve[0] = (float)(x * d->sx);
    d->cbd.resolve[1] = (float)(y * d->sy);
    d->cbd.resolve[2] = (float)d->ax; d->cbd.resolve[3] = (float)d->ay;
    set_target(d, rtv, ow, oh);
    quad(d, PSO_RESOLVE, d->ms > 1 ? SRV_VREAD : SRV_VRAM, 0, 0, ow, oh, 0, 0, &ti);
    barrier(d, t, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->vram, D3D12_RESOURCE_STATE_RENDER_TARGET);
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

static bool fx_program(void *ctx, int id, const char *src, char *err, size_t n)
{
    d12 *d = (d12 *)ctx;
    if (!d->pso[PSO_FX_SHADOW]) {
        const char *parts[2];
        char *full;
        bool ok;
        int i;
        parts[0] = k_hlsl_sm4; parts[1] = k_hlsl_scene;
        full = nr_ffx_join(parts, 2);
        if (!d->scene_blob && full) d->scene_blob = nr_d3d_compile(full, "ps_scene", "ps_5_0", err, n);
        if (!d->prim_blob) d->prim_blob = nr_d3d_compile(k_hlsl_sm4, "ps_prim", "ps_5_0", err, n);
        free(full);
        ok = d->scene_blob && d->prim_blob;
        for (i = 0; i < 3 && ok; i++) {        /* without, with and only testing depth */
            int at = i ? PSO_FXZ + (i - 1) * 7 : PSO_FX_SCENE16, prim = i ? at + 2 : PSO_FX_PRIM0, k;
            ok = make_pso_blob(d, at, d->vs_blob, d->scene_blob, "ps_scene", 0, NR_FXF_RGBA16F, 1, i, err, n) &&
                 make_pso_blob(d, at + 1, d->vs_blob, d->scene_blob, "ps_scene", 0, NR_FXF_RGBA32F, 1, i, err, n);
            for (k = 0; k < 5 && ok; k++) ok = make_pso_blob(d, prim + k, d->vs_blob, d->prim_blob, "ps_prim", k, NR_FXF_RGBA8, 1, i, err, n);
        }
        for (i = 0; i < 5 && ok; i++) ok = make_pso_blob(d, PSO_FX_LAYER + i, d->vs_blob, d->prim_blob, "ps_prim", 10 + i, NR_FXF_RGBA16F, 1, 0, err, n);
        ok = ok && make_pso_blob(d, PSO_FX_SHADOW, d->vs_blob, d->scene_blob, "ps_scene", 6, NR_FXF_RGBA16F, 1, 0, err, n);
        if (!ok) return false;
    }
    return make_pso_to(d, PSO_FX + id, d->vs_blob, src, "ps_fx", 0, fx_format(id), 1, err, n);
}

static bool fx_texture(void *ctx, int id, int w, int h, int fmt, bool target)
{
    d12 *d = (d12 *)ctx;
    tex12 *t = &d->fxt[id];
    float zero[4] = { 0, 0, 0, 0 };
    bool ok;
    if (t->res && t->w == w && t->h == h && t->fmt == fmt) return true;
    ok = t_make_as(d, t, w, h, target ? RTV_FX + id : -1, SRV_FX + id, 1, fmt, id >= NR_FXT_UPO0 && id <= NR_FXT_UPO3);
    begin(d);     /* replacing a texture submits the list */
    if (ok && target) ID3D12GraphicsCommandList_ClearRenderTargetView(d->cl, cpu_handle(d->rtv_heap, d->rtv_inc, RTV_FX + id), zero, 0, NULL);
    return ok;
}

static void fx_upload(void *ctx, int id, int w, int h, int fmt, const void *px)
{
    d12 *d = (d12 *)ctx;
    (void)fmt;
    begin(d);
    upload_region(d, &d->fxt[id], 0, 0, w, h, px, w);
}

static void fx_clear(void *ctx, int id, const float rgba[4])
{
    d12 *d = (d12 *)ctx;
    barrier(d, &d->fxt[id], D3D12_RESOURCE_STATE_RENDER_TARGET);
    ID3D12GraphicsCommandList_ClearRenderTargetView(d->cl, cpu_handle(d->rtv_heap, d->rtv_inc, RTV_FX + id), rgba, 0, NULL);
}

static void fx_pass(void *ctx, int prog, int out, const int *in, int nin, const float (*k)[4], const int r[4])
{
    d12 *d = (d12 *)ctx;
    target_info t;
    UINT64 at;
    int i, set, m;
    if (d->sets >= (SRV_COUNT - SRV_SETS) / SLOTS / SET) { kick(d); begin(d); }
    at = ring_alloc(d, NR_FX_CONSTS * 16 + 4096, 256);
    if (at == (UINT64)-1) return;
    d->ring_pos -= 4096;     /* room for the corners of the pass: a flush there would lose what is bound below */
    memcpy(d->ring_map + at, k, NR_FX_CONSTS * 16);
    for (i = 0; i < nin; i++) if (in[i] != NR_FXT_SCALED) barrier(d, in[i] == NR_FXT_VRAM ? &d->vread : &d->fxt[in[i]], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->fxt[out], D3D12_RESOURCE_STATE_RENDER_TARGET);
    /* t2..t7: copies of the textures' views side by side */
    set = SRV_SETS + (SRV_COUNT - SRV_SETS) / SLOTS * d->slot_now + d->sets++ * SET;
    for (i = 0; i < SET; i++) {
        tex12 *x = i + 2 < nin && in[i + 2] == NR_FXT_VRAM ? &d->vread : &d->fxt[i + 2 < nin ? in[i + 2] : NR_FXT_NOISE];
        D3D12_SHADER_RESOURCE_VIEW_DESC sv;
        memset(&sv, 0, sizeof(sv));
        sv.Format = k_formats[x->fmt];
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        ID3D12Device_CreateShaderResourceView(d->dev, x->res, &sv, cpu_handle(d->srv_heap, d->srv_inc, set + i));
    }
    ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(d->cl, 3, ID3D12Resource_GetGPUVirtualAddress(d->ring) + at);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(d->cl, 4, gpu_handle(d->srv_heap, d->srv_inc, set));
    ID3D12GraphicsCommandList_SetGraphicsRootShaderResourceView(d->cl, 5, d->tlas ? ID3D12Resource_GetGPUVirtualAddress(d->tlas) : 0);
    if (nin > 1) ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(d->cl, 2, gpu_handle(d->srv_heap, d->srv_inc, SRV_FX + in[1]));
    t.rtv = RTV_FX + out; t.w = d->fxt[out].w; t.h = d->fxt[out].h; t.dsv = 0;
    set_target(d, t.rtv, t.w, t.h);
    m = nin > 3 && in[3] == NR_FXT_RTTRI ? mark_begin(d, 1) : -1;
    quad(d, PSO_FX + prog, in[0] == NR_FXT_SCALED ? d->scaled : SRV_FX + in[0], r[0], r[1], r[2], r[3], 0, 0, &t);
    mark_end(d, m);
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(d->cl, 2, gpu_handle(d->srv_heap, d->srv_inc, SRV_ATLAS));
    barrier(d, &d->fxt[out], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

static void fx_grab(void *ctx, int id, int x, int y, int w, int h)
{
    d12 *d = (d12 *)ctx;
    begin(d);
    resolve_area(d, &d->fxt[id], RTV_FX + id, x, y, w * d->S, h * d->S);
}

static void fx_resume(void *ctx) { (void)ctx; }     /* every draw binds its target */

static void fx_prims(void *ctx, int what, int out, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    d12 *d = (d12 *)ctx;
    const int z = what & (NR_FXD_DEPTH | NR_FXD_TEST);
    target_info t;
    int pso;
    what &= NR_FXD_KIND;
    if (z) pso = PSO_FXZ + (z & NR_FXD_DEPTH ? 0 : 7) + (what == NR_FXD_PRIM ? 2 + (pass ? 1 + (mode & 3) : 0) : d->fxt[out].fmt == NR_FXF_RGBA32F ? 1 : 0);
    else if (what == NR_FXD_LAYER) pso = PSO_FX_LAYER + (pass ? 1 + (mode & 3) : 0);
    else if (what == NR_FXD_PRIM) pso = pass ? PSO_FX_PRIM_SEMI0 + (mode & 3) : PSO_FX_PRIM0;
    else pso = what == NR_FXD_SHADOW ? PSO_FX_SHADOW : d->fxt[out].fmt == NR_FXF_RGBA32F ? PSO_FX_SCENE32 : PSO_FX_SCENE16;
    barrier(d, &d->fxt[out], D3D12_RESOURCE_STATE_RENDER_TARGET);
    t.rtv = RTV_FX + out; t.w = d->fxt[out].w; t.h = d->fxt[out].h; t.dsv = z ? 1 + d->fxz_now : 0;
    d->cbd.pass[0] = (float)pass;
    set_target(d, t.rtv, t.w, t.h);     /* also the size in the constants */
    draw(d, pso, SRV_VREAD, v, n, sc, (mode & 3) == 3 ? 0.25f : 0.5f, &t);
}

static bool fx_depth(void *ctx, int id, int w, int h)
{
    d12 *d = (d12 *)ctx;
    if (w <= 0) { d->fxz_now = id; return true; }      /* the one of before, with what it holds */
    if (!d->dsv_heap) {
        D3D12_DESCRIPTOR_HEAP_DESC hd;
        memset(&hd, 0, sizeof(hd));
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        hd.NumDescriptors = NR_FXZ_COUNT;
        if (FAILED(ID3D12Device_CreateDescriptorHeap(d->dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&d->dsv_heap))) return false;
        d->dsv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(d->dev, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    }
    if (!d->fxz[id].res || d->fxz[id].w != w || d->fxz[id].h != h) {
        D3D12_HEAP_PROPERTIES hp;
        D3D12_RESOURCE_DESC rd;
        D3D12_CLEAR_VALUE cv;
        if (d->fxz[id].res) { submit(d); ID3D12Resource_Release(d->fxz[id].res); d->fxz[id].res = NULL; }
        memset(&hp, 0, sizeof(hp));
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        memset(&rd, 0, sizeof(rd));
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = (UINT64)w; rd.Height = (UINT)h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_D32_FLOAT;
        rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        memset(&cv, 0, sizeof(cv));
        cv.Format = DXGI_FORMAT_D32_FLOAT;
        if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
                                                        &IID_ID3D12Resource, (void **)&d->fxz[id].res)))
            return false;
        ID3D12Device_CreateDepthStencilView(d->dev, d->fxz[id].res, NULL, cpu_handle(d->dsv_heap, d->dsv_inc, id));
        d->fxz[id].w = w; d->fxz[id].h = h;
    }
    begin(d);
    ID3D12GraphicsCommandList_ClearDepthStencilView(d->cl, cpu_handle(d->dsv_heap, d->dsv_inc, id), D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, NULL);
    d->fxz_now = id;
    return true;
}

/* ------------------------------------------------------------ rays by the card (DXR 1.1) */

static bool fx_program_dxr(void *ctx, int id, const char *src, char *err, size_t n)
{
    d12 *d = (d12 *)ctx;
    u32 crc = nr_crc32(0, src, strlen(src));
    int i;
    for (i = 1; i < NR_DXIL_COUNT; i++) {
        D3D12_SHADER_BYTECODE v, p;
        if (k_dxil[i].crc != crc) continue;
        v.pShaderBytecode = k_dxil[0].code; v.BytecodeLength = k_dxil[0].size;
        p.pShaderBytecode = k_dxil[i].code; p.BytecodeLength = k_dxil[i].size;
        return make_pso_code(d, PSO_FX + id, v, p, "ps_fx (DXR)", 0, fx_format(id), 1, 0, err, n);
    }
    snprintf(err, n, "not among the compiled ones (scripts/gen_dxr.py)");
    return false;
}

static ID3D12Resource *gpu_buffer(d12 *d, UINT64 size, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    ID3D12Resource *r = NULL;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    memset(&rd, 0, sizeof(rd));
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, state, NULL, &IID_ID3D12Resource, (void **)&r))) return NULL;
    return r;
}

static void uav_barrier(d12 *d, ID3D12Resource *r)
{
    D3D12_RESOURCE_BARRIER b;
    memset(&b, 0, sizeof(b));
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b.UAV.pResource = r;
    ID3D12GraphicsCommandList_ResourceBarrier(d->cl, 1, &b);
}

/* The tree of one mesh. Its triangles go in twice, in the same order and with
 * the same numbers: first the solid ones, which the card accepts by itself,
 * then those with holes in their picture, which the shader looks at. The
 * others are not a number in each (the card skips them). */
static bool build_mesh(d12 *d, const nr_rtgeo *g, int m, ID3D12Resource **tmp)
{
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bd;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO pi;
    D3D12_RAYTRACING_GEOMETRY_DESC gd[2];
    const u32 n = g->mesh[m].count, none = 0x7FC00000u;
    const UINT64 bytes = (UINT64)n * 36;
    const float (*t)[4] = (const float (*)[4])g->tri + (size_t)g->mesh[m].first * NR_RTG_TRI;
    bool holes = false;
    UINT64 at = ring_alloc(d, bytes * 2, 16);
    float *v;
    u32 i;
    int j, k;
    if (at == (UINT64)-1) return false;
    v = (float *)(void *)(d->ring_map + at);
    for (i = 0; i < n; i++, t += NR_RTG_TRI) {
        const bool cut = ((int)t[5][3] & 4) != 0;
        float p[9];
        for (k = 0; k < 3; k++) { p[k] = t[0][k]; p[3 + k] = t[0][k] + t[1][k]; p[6 + k] = t[0][k] + t[2][k]; }
        holes = holes || cut;
        memcpy(v + (size_t)(cut ? n + i : i) * 9, p, sizeof(p));
        for (j = 0; j < 9; j++) memcpy(v + (size_t)(cut ? i : n + i) * 9 + j, &none, 4);
    }
    memset(gd, 0, sizeof(gd));
    for (j = 0; j < 2; j++) {
        gd[j].Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        gd[j].Flags = j ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        gd[j].Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        gd[j].Triangles.VertexCount = n * 3;
        gd[j].Triangles.VertexBuffer.StartAddress = ID3D12Resource_GetGPUVirtualAddress(d->ring) + at + (UINT64)j * bytes;
        gd[j].Triangles.VertexBuffer.StrideInBytes = 12;
    }
    memset(&bd, 0, sizeof(bd));
    bd.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    bd.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    bd.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    bd.Inputs.NumDescs = holes ? 2 : 1;
    bd.Inputs.pGeometryDescs = gd;
    memset(&pi, 0, sizeof(pi));
    ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(d->dev5, &bd.Inputs, &pi);
    if (!pi.ResultDataMaxSizeInBytes) return false;
    d->blas[m].res = gpu_buffer(d, pi.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    *tmp = gpu_buffer(d, pi.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (!d->blas[m].res || !*tmp) return false;
    bd.DestAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(d->blas[m].res);
    bd.ScratchAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(*tmp);
    ID3D12GraphicsCommandList4_BuildRaytracingAccelerationStructure(d->cl4, &bd, 0, NULL);
    uav_barrier(d, d->blas[m].res);
    d->blas[m].serial = g->mesh[m].serial;
    return true;
}

static bool fx_rays(void *ctx, const nr_rtgeo *g, const float (*k)[4], int n)
{
    d12 *d = (d12 *)ctx;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bd;
    D3D12_RAYTRACING_INSTANCE_DESC in[NR_FX_INSTANCES + 1];
    UINT64 at;
    int i, m, mk;
    bool fresh = false, ok = true;
    if (!d->dev5 || n > NR_FX_INSTANCES) return false;
    begin(d);
    for (i = 0; i < g->meshes; i++) {
        if (d->blas[i].res && d->blas[i].serial == g->mesh[i].serial) continue;
        if (d->blas[i].res) { submit(d); begin(d); }     /* another track: nothing may use the old ones */
        fresh = true;
        break;
    }
    if (fresh) {
        ID3D12Resource *tmp[NR_RTG_MESHES] = { NULL };
        for (i = 0; i < g->meshes && ok; i++) {
            if (d->blas[i].res && d->blas[i].serial == g->mesh[i].serial) continue;
            if (d->blas[i].res) { ID3D12Resource_Release(d->blas[i].res); d->blas[i].res = NULL; }
            ok = build_mesh(d, g, i, &tmp[i]);
            if (!ok && d->blas[i].res) { ID3D12Resource_Release(d->blas[i].res); d->blas[i].res = NULL; }
        }
        submit(d);
        for (i = 0; i < NR_RTG_MESHES; i++) if (tmp[i]) ID3D12Resource_Release(tmp[i]);
        begin(d);
        if (!ok) return false;
    }
    memset(in, 0, sizeof(in));
    for (i = 0; i <= n; i++) {
        const float (*r)[4] = k + 40 + (i - 1) * 4;
        m = 0;
        if (i) while (m < g->meshes && (float)g->mesh[m].root != r[3][0]) m++;
        if (m == g->meshes) return false;
        if (i) { if (!nr_rtgeo_inverse(r, in[i].Transform)) return false; }      /* model -> world: k holds the way back */
        else in[i].Transform[0][0] = in[i].Transform[1][1] = in[i].Transform[2][2] = 1.0f;
        in[i].InstanceID = g->mesh[m].first;
        in[i].InstanceMask = i ? 2 : 1;
        in[i].AccelerationStructure = ID3D12Resource_GetGPUVirtualAddress(d->blas[m].res);
    }
    at = ring_alloc(d, sizeof(in), 16);
    if (at == (UINT64)-1) return false;
    memcpy(d->ring_map + at, in, sizeof(in));
    memset(&bd, 0, sizeof(bd));
    bd.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    bd.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    bd.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    if (!d->tlas) {
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO pi;
        memset(&pi, 0, sizeof(pi));
        bd.Inputs.NumDescs = NR_FX_INSTANCES + 1;
        ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(d->dev5, &bd.Inputs, &pi);
        if (!pi.ResultDataMaxSizeInBytes) return false;
        if (!d->tlas_tmp) d->tlas_tmp = gpu_buffer(d, pi.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if (d->tlas_tmp) d->tlas = gpu_buffer(d, pi.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        if (!d->tlas) return false;
    }
    bd.Inputs.NumDescs = (UINT)n + 1;
    bd.Inputs.InstanceDescs = ID3D12Resource_GetGPUVirtualAddress(d->ring) + at;
    bd.DestAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(d->tlas);
    bd.ScratchAccelerationStructureData = ID3D12Resource_GetGPUVirtualAddress(d->tlas_tmp);
    /* after the rays of the frame before, before those of this one */
    uav_barrier(d, d->tlas); uav_barrier(d, d->tlas_tmp);
    mk = mark_begin(d, 2);
    ID3D12GraphicsCommandList4_BuildRaytracingAccelerationStructure(d->cl4, &bd, 0, NULL);
    uav_barrier(d, d->tlas);
    mark_end(d, mk);
    return true;
}

/* the card traces rays from pixel shaders, and Windows takes the shaders */
static bool dxr_open(d12 *d)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5;
    D3D12_FEATURE_DATA_SHADER_MODEL sm;
    memset(&o5, 0, sizeof(o5));
    sm.HighestShaderModel = (D3D_SHADER_MODEL)0x65;
    if (FAILED(ID3D12Device_CheckFeatureSupport(d->dev, D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5))) || (int)o5.RaytracingTier < 11 ||
        FAILED(ID3D12Device_CheckFeatureSupport(d->dev, D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) || (int)sm.HighestShaderModel < 0x65) return false;
    if (FAILED(ID3D12Device_QueryInterface(d->dev, &IID_ID3D12Device5, (void **)&d->dev5))) { d->dev5 = NULL; return false; }
    if (FAILED(ID3D12GraphicsCommandList_QueryInterface(d->cl, &IID_ID3D12GraphicsCommandList4, (void **)&d->cl4))) {
        ID3D12Device5_Release(d->dev5);
        d->dev5 = NULL; d->cl4 = NULL;
        return false;
    }
    return true;
}

static void marks_open(d12 *d)
{
    D3D12_QUERY_HEAP_DESC qh;
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    if (!getenv("NR_GPU_TIME")) return;
    memset(&qh, 0, sizeof(qh));
    qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qh.Count = SLOTS * MARKS * 2;
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    memset(&rd, 0, sizeof(rd));
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = SLOTS * MARKS * 16; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void **)&d->tq_out))) return;
    if (FAILED(ID3D12Device_CreateQueryHeap(d->dev, &qh, &IID_ID3D12QueryHeap, (void **)&d->tq))) d->tq = NULL;
}

/* ------------------------------------------------------------ temporal upscalers */

static bool fx_upscale(void *ctx, const nr_fx_up *u)
{
    d12 *d = (d12 *)ctx;
    nr_ups_frame f;
    char err[300];
    bool ok;
    int m;
    if (!d->up) return false;
    memset(&f, 0, sizeof(f));
    f.view = u->view;
    f.color.image = d->fxt[u->color].res; f.depth.image = d->fxt[u->depth].res; f.motion.image = d->fxt[u->motion].res; f.mask.image = d->fxt[u->mask].res; f.output.image = d->fxt[u->out].res;
    f.in_w = u->in_w; f.in_h = u->in_h; f.out_w = u->out_w; f.out_h = u->out_h;
    f.jitter[0] = u->jitter[0]; f.jitter[1] = u->jitter[1];
    f.near_z = u->near_z; f.fov_y = u->fov_y; f.ms = u->ms;
    f.reset = u->reset;
    if (nr_ups_resizes(d->up, &f)) submit(d);
    begin(d);
    barrier(d, &d->fxt[u->color], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->fxt[u->depth], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->fxt[u->motion], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->fxt[u->mask], D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    barrier(d, &d->fxt[u->out], D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    m = mark_begin(d, 3);
    ok = nr_ups_run(d->up, d->cl, &f, err, sizeof(err));
    mark_end(d, m);
    bind_common(d);     /* it left its own heaps and pipeline behind */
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
static void up_configure(d12 *d, const nr_gfx_settings *s)
{
    const int want = s->upscale_out > 0.0f ? (int)s->upscaler : GFX_UPSCALER_OFF;
    char err[300];
    if (d->up && (want != d->up_which || (int)s->dlss_model != d->up_model)) { nr_ups_close(d->up); d->up = NULL; d->up_which = GFX_UPSCALER_OFF; }
    if (want == GFX_UPSCALER_OFF) { d->up_which = GFX_UPSCALER_OFF; d->vb->upscaler[0] = 0; d->vb->upscaler_failed = false; return; }
    if (want != d->up_which || (int)s->dlss_model != d->up_model) {
        nr_ups_device dev = { NR_UPS_D3D12, NULL, NULL, NULL, NULL };
        d->up_which = want; d->up_model = (int)s->dlss_model;
        dev.device = d->dev;
        d->up = nr_ups_open(&dev, s->upscaler, s->dlss_model, err, sizeof(err));
        if (d->up) NR_INFO("video", "upscaler: %s", nr_ups_name(d->up));
        else NR_WARN("video", "upscaler not used: %s", err);
        nr_strlcpy(d->vb->upscaler, d->up ? nr_ups_name(d->up) : err, sizeof(d->vb->upscaler));
    }
    d->vb->upscaler_failed = !d->up;
}

static void fx_start(d12 *d)
{
    nr_fx_ops o;
    memset(&o, 0, sizeof(o));
    o.ctx = d; o.language = NR_FXL_SM4;
    o.program = fx_program; o.texture = fx_texture; o.upload = fx_upload; o.clear = fx_clear; o.pass = fx_pass; o.grab = fx_grab;
    o.resume = fx_resume; o.prims = fx_prims; o.depth = fx_depth; o.upscale = fx_upscale;
    if (dxr_open(d)) { o.program_dxr = fx_program_dxr; o.rays = fx_rays; }
    marks_open(d);
    d->fx = nr_fx_new(&o);
}

static bool d12_configure(nr_vbackend *b, const nr_gfx_settings *s);

static bool d12_init(nr_vbackend *b, void *window, const nr_gfx_settings *s, char *err, size_t n)
{
    nr_gfx_settings fit;
    d12 *d;
    HMODULE lib, dxgi;
    pfn_D3D12CreateDevice create;
    pfn_D3D12SerializeRootSignature serialize;
    pfn_CreateDXGIFactory1 mkfactory;
    IDXGIFactory4 *fac = NULL;
    IDXGISwapChain1 *sc1 = NULL;
    DXGI_SWAP_CHAIN_DESC1 sd;
    D3D12_COMMAND_QUEUE_DESC qd;
    D3D12_DESCRIPTOR_HEAP_DESC hd;
    D3D12_ROOT_PARAMETER rp[6];
    D3D12_DESCRIPTOR_RANGE range, range1, range2;
    D3D12_STATIC_SAMPLER_DESC ss;
    D3D12_ROOT_SIGNATURE_DESC rsd;
    ID3DBlob *sig = NULL, *sig_err = NULL;
    D3D12_HEAP_PROPERTIES hp;
    D3D12_RESOURCE_DESC rd;
    RECT rc;
    HRESULT hr;
    void *vs;
    int i;
    if (!window) { snprintf(err, n, "window has no HWND"); return false; }
    lib = LoadLibraryA("d3d12.dll");
    dxgi = LoadLibraryA("dxgi.dll");
    if (!lib || !dxgi) { snprintf(err, n, "d3d12.dll not available (requires Windows 10 or later)"); return false; }
    create = (pfn_D3D12CreateDevice)(void *)GetProcAddress(lib, "D3D12CreateDevice");
    serialize = (pfn_D3D12SerializeRootSignature)(void *)GetProcAddress(lib, "D3D12SerializeRootSignature");
    mkfactory = (pfn_CreateDXGIFactory1)(void *)GetProcAddress(dxgi, "CreateDXGIFactory1");
    if (!create || !serialize || !mkfactory) { snprintf(err, n, "Direct3D 12 functions missing"); return false; }
    d = (d12 *)calloc(1, sizeof(d12));
    if (!d) return false;
    b->impl = d;
    d->vb = b;
    d->hwnd = (HWND)window;
    if (FAILED(mkfactory(&IID_IDXGIFactory4, (void **)&fac))) { snprintf(err, n, "IDXGIFactory4 not available"); return false; }
    hr = create(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&d->dev);
    if (FAILED(hr)) { IDXGIFactory4_Release(fac); snprintf(err, n, "D3D12CreateDevice failed (0x%08lX)", (unsigned long)hr); return false; }
    memset(&qd, 0, sizeof(qd));
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (FAILED(ID3D12Device_CreateCommandQueue(d->dev, &qd, &IID_ID3D12CommandQueue, (void **)&d->queue))) { snprintf(err, n, "command queue"); return false; }
    GetClientRect(d->hwnd, &rc);
    memset(&sd, 0, sizeof(sd));
    sd.Width = (UINT)(rc.right - rc.left > 0 ? rc.right - rc.left : 640);
    sd.Height = (UINT)(rc.bottom - rc.top > 0 ? rc.bottom - rc.top : 480);
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = NBB;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = IDXGIFactory4_CreateSwapChainForHwnd(fac, (IUnknown *)d->queue, d->hwnd, &sd, NULL, NULL, &sc1);
    if (SUCCEEDED(hr)) IDXGIFactory4_MakeWindowAssociation(fac, d->hwnd, DXGI_MWA_NO_ALT_ENTER);
    IDXGIFactory4_Release(fac);
    if (FAILED(hr)) { snprintf(err, n, "CreateSwapChainForHwnd failed (0x%08lX)", (unsigned long)hr); return false; }
    hr = IDXGISwapChain1_QueryInterface(sc1, &IID_IDXGISwapChain3, (void **)&d->sc);
    IDXGISwapChain1_Release(sc1);
    if (FAILED(hr)) { snprintf(err, n, "IDXGISwapChain3 not available"); return false; }
    d->bb_w = (int)sd.Width; d->bb_h = (int)sd.Height;
    for (i = 0; i < SLOTS; i++)
        if (FAILED(ID3D12Device_CreateCommandAllocator(d->dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&d->slot[i].alloc))) {
            snprintf(err, n, "command allocator"); return false;
        }
    d->alloc = d->slot[0].alloc;
    if (FAILED(ID3D12Device_CreateCommandList(d->dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, d->alloc, NULL, &IID_ID3D12GraphicsCommandList, (void **)&d->cl)) ||
        FAILED(ID3D12Device_CreateFence(d->dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&d->fence))) {
        snprintf(err, n, "command list/fence"); return false;
    }
    ID3D12GraphicsCommandList_Close(d->cl);
    if (FAILED(ID3D12GraphicsCommandList_QueryInterface(d->cl, &IID_ID3D12GraphicsCommandList1, (void **)&d->cl1))) d->cl1 = NULL;
    d->fence_ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    memset(&hd, 0, sizeof(hd));
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = SRV_COUNT; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(ID3D12Device_CreateDescriptorHeap(d->dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&d->srv_heap))) { snprintf(err, n, "descriptor heap"); return false; }
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = RTV_COUNT; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(ID3D12Device_CreateDescriptorHeap(d->dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&d->rtv_heap))) { snprintf(err, n, "rtv heap"); return false; }
    d->srv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(d->dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    d->rtv_inc = ID3D12Device_GetDescriptorHandleIncrementSize(d->dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    if (!get_backbuffers(d)) { snprintf(err, n, "backbuffers"); return false; }
    /* root signature: b0 = 44 constants, t0 = SRV table */
    memset(rp, 0, sizeof(rp));
    memset(&range, 0, sizeof(range));
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.ShaderRegister = 0;
    rp[0].Constants.Num32BitValues = sizeof(nr_gcb) / 4;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.OffsetInDescriptorsFromTableStart = 0;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable.NumDescriptorRanges = 1;
    rp[1].DescriptorTable.pDescriptorRanges = &range;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    /* t1: the texture replacement atlas */
    range1 = range;
    range1.BaseShaderRegister = 1;
    rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[2].DescriptorTable.NumDescriptorRanges = 1;
    rp[2].DescriptorTable.pDescriptorRanges = &range1;
    rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    /* scene effects: b1 = their constants, t2..t5, s0 = filtered sampler */
    rp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rp[3].Descriptor.ShaderRegister = 1;
    rp[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    range2 = range;
    range2.BaseShaderRegister = 2;
    range2.NumDescriptors = SET;
    rp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[4].DescriptorTable.NumDescriptorRanges = 1;
    rp[4].DescriptorTable.pDescriptorRanges = &range2;
    rp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    /* t8: the tree of the rays */
    rp[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[5].Descriptor.ShaderRegister = 8;
    rp[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(&ss, 0, sizeof(ss));
    ss.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    ss.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(&rsd, 0, sizeof(rsd));
    rsd.NumStaticSamplers = 1;
    rsd.pStaticSamplers = &ss;
    rsd.NumParameters = 6;
    rsd.pParameters = rp;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    hr = serialize(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &sig_err);
    if (FAILED(hr)) { snprintf(err, n, "root signature: %s", sig_err ? (const char *)ID3D10Blob_GetBufferPointer(sig_err) : "?"); return false; }
    hr = ID3D12Device_CreateRootSignature(d->dev, 0, ID3D10Blob_GetBufferPointer(sig), ID3D10Blob_GetBufferSize(sig), &IID_ID3D12RootSignature, (void **)&d->rs);
    ID3D10Blob_Release(sig);
    if (sig_err) ID3D10Blob_Release(sig_err);
    if (FAILED(hr)) { snprintf(err, n, "CreateRootSignature (0x%08lX)", (unsigned long)hr); return false; }
    vs = nr_d3d_compile(k_hlsl_sm4, "vs_main", "vs_5_0", err, n);
    if (!vs) return false;
    {
        static const struct { int idx; const char *ps; int blend; } list[] = {
            { PSO_PRIM_OPAQUE, "ps_prim", 0 }, { PSO_PRIM_SEMI0, "ps_prim", 1 }, { PSO_PRIM_SEMI1, "ps_prim", 2 },
            { PSO_PRIM_SEMI2, "ps_prim", 3 }, { PSO_PRIM_SEMI3, "ps_prim", 4 }, { PSO_UPLOAD, "ps_upload", 0 },
            { PSO_COPY, "ps_copy", 0 }, { PSO_FILL, "ps_fill", 0 }, { PSO_RESOLVE, "ps_resolve", 0 },
            { PSO_PRESENT, "ps_present", 0 }, { PSO_OVERLAY, "ps_overlay", 5 }, { PSO_FXAA, "ps_fxaa", 0 },
        };
        d->vs_blob = vs;   /* released at shutdown */
        d->pso_ms = 1;
        for (i = 0; i < (int)(sizeof(list) / sizeof(list[0])); i++)
            if (!make_pso(d, list[i].idx, vs, list[i].ps, list[i].blend, err, n)) return false;
    }
    /* upload ring (persistently mapped) */
    memset(&hp, 0, sizeof(hp));
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    memset(&rd, 0, sizeof(rd));
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = RING_SIZE; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_UNKNOWN; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    for (i = 0; i < SLOTS; i++)
        if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
                                                    &IID_ID3D12Resource, (void **)&d->slot[i].ring)) ||
        FAILED(ID3D12Resource_Map(d->slot[i].ring, 0, NULL, (void **)&d->slot[i].ring_map))) {
        snprintf(err, n, "upload ring"); return false;
    }
    d->ring = d->slot[0].ring; d->ring_map = d->slot[0].ring_map;
    if (!t_make(d, &d->upload, 1024, 512, -1, SRV_UPLOAD)) { snprintf(err, n, "upload texture"); return false; }
    if (!t_make(d, &d->atlas, 1, 1, -1, SRV_ATLAS)) { snprintf(err, n, "atlas texture"); return false; }
    nr_gpu_replay_init(&d->rp);
    fx_start(d);
    d->ops.ctx = d;
    d->ops.draw = op_draw; d->ops.upload = op_upload; d->ops.fill = op_fill; d->ops.copy = op_copy; d->ops.refresh = op_refresh;
    b->max_vram_scale = 16;
    {
        LUID luid;
        d->dev->lpVtbl->GetAdapterLuid(d->dev, &luid);
        IDXGIFactory4 *f2 = NULL;
        char name[128] = "?";
        if (SUCCEEDED(mkfactory(&IID_IDXGIFactory4, (void **)&f2))) {
            IDXGIAdapter1 *ad = NULL;
            UINT k;
            for (k = 0; IDXGIFactory4_EnumAdapters1(f2, k, &ad) == S_OK; k++) {
                DXGI_ADAPTER_DESC1 ds;
                if (SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &ds)) && ds.AdapterLuid.LowPart == luid.LowPart && ds.AdapterLuid.HighPart == luid.HighPart)
                    WideCharToMultiByte(CP_UTF8, 0, ds.Description, -1, name, sizeof(name), NULL, NULL);
                IDXGIAdapter1_Release(ad);
            }
            IDXGIFactory4_Release(f2);
        }
        snprintf(b->description, sizeof(b->description), "Direct3D 12 (feature level 11_0), %.100s", name);
    }
    if (!d12_configure(b, nr_gfx_fit(s, b->max_vram_scale, &fit))) { snprintf(err, n, "initial configuration not supported"); return false; }
    return true;
}

static bool d12_configure(nr_vbackend *b, const nr_gfx_settings *s)
{
    d12 *d = (d12 *)b->impl;
    int S = s->internal_scale < 1 ? 1 : s->internal_scale, ax, ay;
    nr_gfx_aa_grid(s->antialias, &ax, &ay);
    if (S * ax > b->max_vram_scale || S * ay > b->max_vram_scale) return false;
    submit(d);
    {
        /* MSAA: the largest count up to the setting that the device offers;
         * the pipelines that draw into VRAM are rebuilt for it */
        int ms = s->msaa == 2 || s->msaa == 4 || s->msaa == 8 ? s->msaa : 1, i;
        char err[512];
        if (!d->cl1) ms = 1;
        while (ms > 1) {
            D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q;
            memset(&q, 0, sizeof(q));
            q.Format = DXGI_FORMAT_R8G8B8A8_UNORM; q.SampleCount = (UINT)ms;
            if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(d->dev, D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &q, sizeof(q))) && q.NumQualityLevels > 0) break;
            ms /= 2;
        }
        if (ms > 1 && (!t_make_ms(d, &d->vram, 1024 * S * ax, 512 * S * ay, RTV_VRAM, SRV_VRAM, ms, NR_FXF_RGBA8) ||
                       !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, -1, SRV_VREAD))) {
            NR_WARN("video", "MSAA %dx not used: no memory for the multisampled VRAM", ms);
            t_free(&d->vram); t_free(&d->vread);
            ms = 1;
        }
        if (ms == 1 && (!t_make(d, &d->vram, 1024 * S * ax, 512 * S * ay, RTV_VRAM, SRV_VRAM) ||
                        !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, -1, SRV_VREAD))) {
            t_free(&d->vram); t_free(&d->vread);
            return false;
        }
        if (ms != d->pso_ms) {
            static const struct { int idx; const char *ps; int blend; } list[] = {
                { PSO_PRIM_OPAQUE, "ps_prim", 0 }, { PSO_PRIM_SEMI0, "ps_prim", 1 }, { PSO_PRIM_SEMI1, "ps_prim", 2 },
                { PSO_PRIM_SEMI2, "ps_prim", 3 }, { PSO_PRIM_SEMI3, "ps_prim", 4 }, { PSO_UPLOAD, "ps_upload", 0 },
                { PSO_COPY, "ps_copy", 0 }, { PSO_FILL, "ps_fill", 0 },
            };
            d->pso_ms = ms;
            for (i = 0; i < (int)(sizeof(list) / sizeof(list[0])); i++) {
                if (d->pso[list[i].idx]) { ID3D12PipelineState_Release(d->pso[list[i].idx]); d->pso[list[i].idx] = NULL; }
                if (!make_pso(d, list[i].idx, d->vs_blob, list[i].ps, list[i].blend, err, sizeof(err))) {
                    NR_ERR("video", "Direct3D 12 pipelines for MSAA %dx: %s", ms, err);
                    return false;
                }
            }
        }
        if (ms != d->ms && ms > 1) NR_INFO("video", "MSAA %dx (d3d12)", ms);
        d->ms = ms;
    }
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
    return true;
}

static void d12_sync(nr_vbackend *b, const u16 *vram)
{
    d12 *d = (d12 *)b->impl;
    begin(d);
    nr_gpu_sync(&d->rp, vram, &d->ops);
    nr_fx_reset(d->fx);
    submit(d);
}

/* new texture replacements go to the atlas (t1) */
static void atlas_update(d12 *d)
{
    int n = nr_texrep_placed();
    if (n <= d->atlas_n) return;
    if (d->atlas.w != NR_TEXREP_ATLAS && !t_make(d, &d->atlas, NR_TEXREP_ATLAS, NR_TEXREP_ATLAS, -1, SRV_ATLAS)) { d->atlas_n = n; return; }
    if (!d->recording) begin(d);
    for (; d->atlas_n < n; d->atlas_n++) {
        nr_texrep_image im;
        if (nr_texrep_image_get(d->atlas_n + 1, &im)) upload_region(d, &d->atlas, im.ax, im.ay, im.w, im.h, im.rgba, im.w);
    }
}

static void d12_execute(nr_vbackend *b, const nr_rlist *l)
{
    d12 *d = (d12 *)b->impl;
    int m;
    atlas_update(d);
    begin(d);
    m = l->nview ? mark_begin(d, 0) : -1;
    if (nr_fx_active(d->fx)) nr_fx_execute(d->fx, l, &d->rp, d->sx, d->sy, &d->ops);
    else nr_gpu_replay(&d->rp, l, &d->s, d->sx, d->sy, &d->ops);
    mark_end(d, m);
    kick(d);
}

static bool resize(d12 *d, int w, int h)
{
    int i;
    submit(d);
    for (i = 0; i < NBB; i++) if (d->bb[i]) { ID3D12Resource_Release(d->bb[i]); d->bb[i] = NULL; }
    if (FAILED(IDXGISwapChain3_ResizeBuffers(d->sc, NBB, (UINT)w, (UINT)h, DXGI_FORMAT_R8G8B8A8_UNORM, 0))) return false;
    d->bb_w = w; d->bb_h = h;
    return get_backbuffers(d);
}

/* one AMD pass (EASU or RCAS) from a sw x sh picture into the target t,
 * whose texture dst is moved to the render-target state and back */
static void ffx_pass(d12 *d, int pso, int src, int sw, int sh, tex12 *dst, const target_info *t, float sharpness, bool grade)
{
    barrier(d, dst, D3D12_RESOURCE_STATE_RENDER_TARGET);
    d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)t->w; d->cbd.psize[3] = (float)t->h;
    d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
    d->cbd.color[0] = sharpness;
    d->cbd.color[1] = grade ? 1.0f : 0.0f;
    set_target(d, t->rtv, t->w, t->h);
    quad(d, pso, src, 0, 0, t->w, t->h, 0, 0, t);
    barrier(d, dst, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

/* tone mapping and colour adjustments of the settings, or none */
static void grade_cb(d12 *d, bool on)
{
    d->cbd.pfx[3] = on ? (float)d->s.tonemap : 0.0f;
    d->cbd.pgrade[0] = on ? d->s.brightness : 0.0f; d->cbd.pgrade[1] = on ? d->s.contrast : 1.0f;
    d->cbd.pgrade[2] = on ? d->s.saturation : 1.0f; d->cbd.pgrade[3] = on ? d->s.gamma : 1.0f;
}

static void d12_present(nr_vbackend *b, const nr_vpresent *p)
{
    d12 *d = (d12 *)b->impl;
    int src = -1, sw = 0, sh = 0, x = 0, y = 0, w = 0, h = 0, cur, scaling;
    nr_ffx_plan fx;
    target_info tbb = { 0, 0, 0, 0 }, ta = { 0, 0, 0, 0 }, tb = { 0, 0, 0, 0 };
    float black[4] = { 0, 0, 0, 1 };
    bool cap = b->capture_next;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    if (p->win_w > 0 && p->win_h > 0 && (p->win_w != d->bb_w || p->win_h != d->bb_h)) resize(d, p->win_w, p->win_h);
    cur = (int)IDXGISwapChain3_GetCurrentBackBufferIndex(d->sc);
    if (!d->bb[cur]) return;
    begin(d);
    if (p->use_hires && p->display && !p->display->rgb24) {
        int ow = (p->display->width > 0 ? p->display->width : 320) * d->S, oh = (p->display->height > 0 ? p->display->height : 240) * d->S;
        int id = nr_fx_picture(d->fx, p->display, &sw, &sh);   /* with the scene effects */
        if (!d->recording) begin(d);
        if (id >= 0) {
            barrier(d, &d->fxt[id], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            src = SRV_FX + id;
        } else if (p->display->enabled && t_make(d, &d->internal, ow, oh, RTV_INTERNAL, SRV_INTERNAL)) {
            if (!d->recording) begin(d);
            resolve_area(d, &d->internal, RTV_INTERNAL, (int)p->display->disp_x, (int)p->display->disp_y, ow, oh);
            src = SRV_INTERNAL; sw = ow; sh = oh;
        }
    } else if (p->picture && p->pic_w > 0 && p->pic_h > 0) {
        if (t_make(d, &d->picture, p->pic_w, p->pic_h, -1, SRV_PICTURE)) {
            if (!d->recording) begin(d);
            upload_region(d, &d->picture, 0, 0, p->pic_w, p->pic_h, p->picture, p->pic_w);
            src = SRV_PICTURE; sw = p->pic_w; sh = p->pic_h;
        }
    }
    if (p->overlay && p->overlay->px && t_make(d, &d->overlay, p->overlay->w, p->overlay->h, -1, SRV_OVERLAY)) {
        if (!d->recording) begin(d);
        upload_region(d, &d->overlay, 0, 0, p->overlay->w, p->overlay->h, p->overlay->px, p->overlay->w);
    }
    fx.fsr1 = fx.cas = false;
    scaling = (int)d->s.scaling;
    /* FXAA at the internal resolution, before everything else (t_make may
     * submit the list when it replaces a texture) */
    if (src >= 0 && d->s.fxaa && t_make(d, &d->aa, sw, sh, RTV_AA, SRV_AA)) {
        target_info tg = { 0, 0, 0, 0 };
        if (!d->recording) begin(d);
        tg.rtv = RTV_AA; tg.w = sw; tg.h = sh;
        barrier(d, &d->aa, D3D12_RESOURCE_STATE_RENDER_TARGET);
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)sw; d->cbd.psize[3] = (float)sh;
        d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
        set_target(d, tg.rtv, sw, sh);
        quad(d, PSO_FXAA, src, 0, 0, sw, sh, 0, 0, &tg);
        barrier(d, &d->aa, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        src = SRV_AA;
    }
    if (src >= 0) {
        int native_h = p->native_h > 0 ? p->native_h : sh;
        bool effects = d->s.post_fx != GFX_FX_OFF, hud, grade;
        nr_video_frame_rect(&d->s, p, d->bb_w, d->bb_h, sw, sh, &x, &y, &w, &h);
        fx = nr_ffx_plan_frame(&d->s, d->pso[PSO_EASU] && d->pso[PSO_RCAS], d->pso[PSO_CAS] != NULL, sw, sh, w, h);
        /* the HUD waits in a layer: everything before it is drawn off screen,
         * and the colour and the effects come last, over both */
        hud = p->use_hires && nr_fx_hud(d->fx, p->display, w, h);
        /* t_make may submit the list when it replaces a texture */
        if ((fx.fsr1 || fx.cas || hud) && !t_make(d, &d->ffx_a, w, h, RTV_FFX_A, SRV_FFX_A)) fx.fsr1 = fx.cas = hud = false;
        if ((fx.fsr1 || (fx.cas && (effects || hud))) && !t_make(d, &d->ffx_b, w, h, RTV_FFX_B, SRV_FFX_B)) fx.fsr1 = fx.cas = false;
        grade = !hud;
        if (!d->recording) begin(d);
        ta.rtv = RTV_FFX_A; ta.w = w; ta.h = h;
        tb.rtv = RTV_FFX_B; tb.w = w; tb.h = h;
        d->cbd.pfx[0] = (float)native_h;
        d->cbd.pfx[1] = (float)d->s.post_fx; d->cbd.pfx[2] = d->s.post_fx_strength;
        grade_cb(d, grade);
        d->cbd.pmisc[0] = (float)(p->frame & 0xFFFF);
        /* order (src/render/ffx.h): tone mapping and colour, then FSR 1.0 or
         * CAS, then the screen effects */
        if (fx.fsr1) {
            /* EASU grades its input and enlarges to the output size; present
             * then maps 1:1 and adds the effects only */
            ffx_pass(d, PSO_EASU, src, sw, sh, &d->ffx_a, &ta, 0.0f, grade);
            ffx_pass(d, PSO_RCAS, SRV_FFX_A, w, h, &d->ffx_b, &tb, d->s.fsr1_sharpness, false);
            src = SRV_FFX_B; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
            grade_cb(d, false);
        }
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
        d->cbd.pmisc[1] = (float)scaling;
        if (fx.cas || (hud && !fx.fsr1)) {
            /* scaling, tone mapping and colour off screen, then CAS; the
             * effects are applied to CAS's result */
            barrier(d, &d->ffx_a, D3D12_RESOURCE_STATE_RENDER_TARGET);
            d->cbd.pfx[1] = (float)GFX_FX_OFF;
            d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
            set_target(d, ta.rtv, ta.w, ta.h);
            quad(d, PSO_PRESENT, src, 0, 0, w, h, 0, 0, &ta);
            barrier(d, &d->ffx_a, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            d->cbd.psize[0] = (float)w; d->cbd.psize[1] = (float)h;
            d->cbd.color[0] = d->s.cas_sharpness;
            if (!fx.cas) { src = SRV_FFX_A; sw = w; sh = h; scaling = GFX_SCALE_NEAREST; }
            else if (effects || hud) {
                barrier(d, &d->ffx_b, D3D12_RESOURCE_STATE_RENDER_TARGET);
                set_target(d, tb.rtv, tb.w, tb.h);
                quad(d, PSO_CAS, SRV_FFX_A, 0, 0, w, h, 0, 0, &tb);
                barrier(d, &d->ffx_b, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                src = SRV_FFX_B; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
                d->cbd.pfx[1] = (float)d->s.post_fx;
                grade_cb(d, false);
                fx.cas = false;
            }
        }
        if (hud) {
            int id;
            d->scaled = src;
            id = nr_fx_mix(d->fx, p->display, w, h);
            if (!d->recording) begin(d);
            if (id >= 0) src = SRV_FX + id;
            d->cbd.pfx[1] = (float)d->s.post_fx;
            grade_cb(d, true);
        }
    }
    if (!d->recording) begin(d);
    barrier_res(d, d->bb[cur], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    tbb.rtv = RTV_BB0 + cur; tbb.w = d->bb_w; tbb.h = d->bb_h;
    set_target(d, tbb.rtv, tbb.w, tbb.h);
    ID3D12GraphicsCommandList_ClearRenderTargetView(d->cl, cpu_handle(d->rtv_heap, d->rtv_inc, tbb.rtv), black, 0, NULL);
    if (src >= 0) {
        d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
        if (fx.cas) {
            quad(d, PSO_CAS, SRV_FFX_A, x, y, x + w, y + h, 0, 0, &tbb);
        } else {
            d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
            d->cbd.pmisc[1] = (float)scaling;
            quad(d, PSO_PRESENT, src, x, y, x + w, y + h, 0, 0, &tbb);
        }
    }
    if (p->overlay && p->overlay->px && d->overlay.res)
        quad(d, PSO_OVERLAY, SRV_OVERLAY, 0, 0, d->bb_w, d->bb_h, (float)p->overlay->w, (float)p->overlay->h, &tbb);
    if (cap) {
        D3D12_RESOURCE_DESC bd;
        UINT64 total = 0;
        D3D12_TEXTURE_COPY_LOCATION dst, srcl;
        d->bb[cur]->lpVtbl->GetDesc(d->bb[cur], &bd);
        ID3D12Device_GetCopyableFootprints(d->dev, &bd, 0, 1, 0, &fp, NULL, NULL, &total);
        if (!d->readback || d->readback_size < total) {
            D3D12_HEAP_PROPERTIES hp;
            D3D12_RESOURCE_DESC rd;
            if (d->readback) ID3D12Resource_Release(d->readback);
            d->readback = NULL;
            memset(&hp, 0, sizeof(hp)); hp.Type = D3D12_HEAP_TYPE_READBACK;
            memset(&rd, 0, sizeof(rd));
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = total; rd.Height = 1; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
            rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(ID3D12Device_CreateCommittedResource(d->dev, &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                            &IID_ID3D12Resource, (void **)&d->readback)))
                cap = false;
            else d->readback_size = total;
        }
        if (cap) {
            memset(&dst, 0, sizeof(dst)); memset(&srcl, 0, sizeof(srcl));
            dst.pResource = d->readback; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
            srcl.pResource = d->bb[cur]; srcl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            barrier_res(d, d->bb[cur], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            ID3D12GraphicsCommandList_CopyTextureRegion(d->cl, &dst, 0, 0, 0, &srcl, NULL);
            barrier_res(d, d->bb[cur], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
        }
    }
    if (!cap) barrier_res(d, d->bb[cur], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    if (cap) submit(d); else kick(d);
    if (cap) {
        u8 *m = NULL;
        D3D12_RANGE r;
        r.Begin = 0; r.End = (SIZE_T)d->readback_size;
        b->capture_next = false;
        if (SUCCEEDED(ID3D12Resource_Map(d->readback, 0, &r, (void **)&m))) {
            int yy, xx;
            u32 *px = (u32 *)realloc(b->cap_px, (size_t)d->bb_w * d->bb_h * 4);
            if (px) {
                b->cap_px = px;
                for (yy = 0; yy < d->bb_h; yy++) {
                    const u32 *s = (const u32 *)(m + fp.Offset + (size_t)yy * fp.Footprint.RowPitch);
                    for (xx = 0; xx < d->bb_w; xx++) px[(size_t)yy * d->bb_w + xx] = s[xx] | 0xFF000000u;
                }
                b->cap_w = d->bb_w; b->cap_h = d->bb_h;
            }
            r.End = 0;
            ID3D12Resource_Unmap(d->readback, 0, &r);
        }
    }
    {
        HRESULT hr = IDXGISwapChain3_Present(d->sc, d->s.vsync ? 1 : 0, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) b->device_lost = true;
    }
}

static void d12_shutdown(nr_vbackend *b)
{
    d12 *d = (d12 *)b->impl;
    int i;
    if (!d) return;
    if (d->queue && d->fence) submit(d);
    if (d->gpu_frames)
        NR_INFO("video", "time of the card: %.2f ms per 3D frame, %.2f of them passes with rays, %.3f trees, %.2f the upscaler (%llu frames)", d->gpu_ms[0] / (double)d->gpu_frames,
                d->gpu_ms[1] / (double)d->gpu_frames, d->gpu_ms[2] / (double)d->gpu_frames, d->gpu_ms[3] / (double)d->gpu_frames, (unsigned long long)d->gpu_frames);
    nr_ups_close(d->up);
    t_free(&d->vram); t_free(&d->vread); t_free(&d->internal); t_free(&d->upload); t_free(&d->picture); t_free(&d->overlay);
    t_free(&d->ffx_a); t_free(&d->ffx_b); t_free(&d->aa); t_free(&d->atlas);
    nr_fx_free(d->fx);
    for (i = 0; i < NR_FXT_COUNT; i++) t_free(&d->fxt[i]);
    for (i = 0; i < NR_FXZ_COUNT; i++) if (d->fxz[i].res) ID3D12Resource_Release(d->fxz[i].res);
    if (d->dsv_heap) ID3D12DescriptorHeap_Release(d->dsv_heap);
    if (d->scene_blob) nr_d3d_blob_release(d->scene_blob);
    if (d->prim_blob) nr_d3d_blob_release(d->prim_blob);
    nr_d3d_blob_release(d->vs_blob);
#define REL(x, T) if (x) T##_Release(x)
    for (i = 0; i < PSO_COUNT; i++) REL(d->pso[i], ID3D12PipelineState);
    for (i = 0; i < NBB; i++) REL(d->bb[i], ID3D12Resource);
    for (i = 0; i < SLOTS; i++) {
        if (d->slot[i].ring && d->slot[i].ring_map) ID3D12Resource_Unmap(d->slot[i].ring, 0, NULL);
        REL(d->slot[i].ring, ID3D12Resource); REL(d->slot[i].alloc, ID3D12CommandAllocator);
    }
    REL(d->readback, ID3D12Resource);
    for (i = 0; i < NR_RTG_MESHES; i++) REL(d->blas[i].res, ID3D12Resource);
    REL(d->tlas, ID3D12Resource); REL(d->tlas_tmp, ID3D12Resource);
    REL(d->tq, ID3D12QueryHeap); REL(d->tq_out, ID3D12Resource);
    REL(d->cl4, ID3D12GraphicsCommandList4); REL(d->dev5, ID3D12Device5);
    REL(d->rs, ID3D12RootSignature); REL(d->srv_heap, ID3D12DescriptorHeap); REL(d->rtv_heap, ID3D12DescriptorHeap);
    REL(d->cl1, ID3D12GraphicsCommandList1);
    REL(d->cl, ID3D12GraphicsCommandList); REL(d->fence, ID3D12Fence);
    REL(d->sc, IDXGISwapChain3); REL(d->queue, ID3D12CommandQueue); REL(d->dev, ID3D12Device);
#undef REL
    if (d->fence_ev) CloseHandle(d->fence_ev);
    nr_gpu_replay_free(&d->rp);
    free(d);
    free(b->cap_px);
    b->cap_px = NULL;
    b->impl = NULL;
    (void)g_target_dummy;
}

bool nr_vb_d3d12_create(nr_vbackend *b)
{
    memset(b, 0, sizeof(*b));
    b->name = "d3d12";
    b->gpu_hires = true;
    b->any_thread = true;
    b->max_vram_scale = 16;
    b->init = d12_init;
    b->configure = d12_configure;
    b->sync = d12_sync;
    b->execute = d12_execute;
    b->present = d12_present;
    b->shutdown = d12_shutdown;
    return true;
}
