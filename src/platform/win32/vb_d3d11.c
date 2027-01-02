/* Direct3D 11 video backend.
 *
 * Rasterises the render command list into a high-resolution VRAM render
 * target (internal resolution x supersampling), resolves the displayed area
 * with a box filter (the anti-aliasing step) and presents it with the
 * scaling filters / effects / colour grading of the present shader; AMD FSR
 * 1.0 or CAS run around the present pass when the build includes them
 * (render/ffx.h).
 * Direct3D is loaded at run time, so the executable also starts on systems
 * without it (the frontend then falls back to another renderer). */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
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

typedef HRESULT(WINAPI *pfn_D3D11CreateDeviceAndSwapChain)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT,
                                                           UINT, const DXGI_SWAP_CHAIN_DESC *, IDXGISwapChain **, ID3D11Device **,
                                                           D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

typedef struct {
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *srv;
    int w, h, samples, fmt;   /* fmt: NR_FXF_* */
} rt_tex;

typedef struct {
    HWND hwnd;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGISwapChain *sc;
    ID3D11RenderTargetView *bb_rtv;
    int bb_w, bb_h;
    D3D_FEATURE_LEVEL fl;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps_prim, *ps_upload, *ps_copy, *ps_fill, *ps_resolve, *ps_present, *ps_overlay, *ps_fxaa;
    ID3D11PixelShader *ps_cas, *ps_easu, *ps_rcas;   /* AMD passes, built when first enabled */
    ID3D11PixelShader *ps_msresolve;                 /* MSAA: built for the sample count in use */
    int ms, ms_built;                                /* MSAA samples of the VRAM target (1 = off) */
    bool cas_tried, fsr_tried;
    ID3D11InputLayout *layout;
    ID3D11Buffer *vb, *cb;
    UINT vb_size, vb_pos;
    ID3D11BlendState *bs_opaque, *bs_semi[4], *bs_alpha;
    ID3D11RasterizerState *rs;
    ID3D11SamplerState *smp;
    rt_tex vram, vread, internal;
    rt_tex upload, picture, overlay;   /* no rtv */
    rt_tex ffx_a, ffx_b;               /* output-size targets of the AMD passes */
    rt_tex aa;                         /* the picture after FXAA (internal size) */
    rt_tex atlas;                      /* texture replacements (render/texrep.h), t1 */
    int atlas_n;
    int sx, sy, S, ax, ay;
    nr_gfx_settings s;
    nr_gcb cbd;
    nr_gpu_replay_state rp;
    nr_gpu_ops ops;
    ID3D11Texture2D *staging;
    int st_w, st_h;
    /* scene effects (render/scenefx.h) */
    nr_fx *fx;
    rt_tex fxt[NR_FXT_COUNT];
    ID3D11PixelShader *fxp[NR_FXP_COUNT], *ps_scene;
    ID3D11Buffer *fxcb;
    ID3D11BlendState *bs_max, *bs_layer[5];   /* opaque, then the four blends */
    ID3D11ShaderResourceView *scaled;         /* the picture nr_fx_mix reads */
    struct { ID3D11Texture2D *tex; ID3D11DepthStencilView *view; int w, h; } fxz[NR_FXZ_COUNT];
    int fxz_now;
    ID3D11DepthStencilState *dss_write, *dss_test;
} d11;

static void rt_free(rt_tex *t)
{
    if (t->rtv) ID3D11RenderTargetView_Release(t->rtv);
    if (t->srv) ID3D11ShaderResourceView_Release(t->srv);
    if (t->tex) ID3D11Texture2D_Release(t->tex);
    memset(t, 0, sizeof(*t));
}

static bool rt_make_ms(d11 *d, rt_tex *t, int w, int h, bool rtv, int samples, int fmt)
{
    static const DXGI_FORMAT formats[3] = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT };
    D3D11_TEXTURE2D_DESC td;
    if (t->tex && t->w == w && t->h == h && t->samples == samples && t->fmt == fmt) return true;
    rt_free(t);
    memset(&td, 0, sizeof(td));
    td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = formats[fmt];
    td.SampleDesc.Count = (UINT)samples;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rtv ? D3D11_BIND_RENDER_TARGET : 0);
    if (FAILED(ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &t->tex))) return false;
    if (FAILED(ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) { rt_free(t); return false; }
    if (rtv && FAILED(ID3D11Device_CreateRenderTargetView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->rtv))) { rt_free(t); return false; }
    t->w = w; t->h = h; t->samples = samples; t->fmt = fmt;
    return true;
}

static bool rt_make(d11 *d, rt_tex *t, int w, int h, bool rtv) { return rt_make_ms(d, t, w, h, rtv, 1, NR_FXF_RGBA8); }

static void set_cb(d11 *d)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)d->cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, &d->cbd, sizeof(d->cbd));
        ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)d->cb, 0);
    }
}

static void draw_verts(d11 *d, const nr_gvtx *v, int n)
{
    D3D11_MAPPED_SUBRESOURCE m;
    UINT bytes = (UINT)n * sizeof(nr_gvtx), stride = sizeof(nr_gvtx), off;
    if (bytes > d->vb_size) {
        /* larger than the ring: split */
        int chunk = (int)(d->vb_size / sizeof(nr_gvtx)) / 3 * 3;
        while (n > 0) { int k = n < chunk ? n : chunk; draw_verts(d, v, k); v += k; n -= k; }
        return;
    }
    if (d->vb_pos + bytes > d->vb_size) d->vb_pos = 0;
    if (FAILED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)d->vb, 0, d->vb_pos ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    memcpy((u8 *)m.pData + d->vb_pos, v, bytes);
    ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)d->vb, 0);
    off = d->vb_pos;
    ID3D11DeviceContext_IASetVertexBuffers(d->ctx, 0, 1, &d->vb, &stride, &off);
    ID3D11DeviceContext_Draw(d->ctx, (UINT)n, 0);
    d->vb_pos += bytes;
}

static void set_target(d11 *d, ID3D11RenderTargetView *rtv, int w, int h)
{
    D3D11_VIEWPORT vp;
    ID3D11ShaderResourceView *null_srv = NULL;
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 0, 1, &null_srv);
    ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 1, &rtv, NULL);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)w; vp.Height = (float)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(d->ctx, 1, &vp);
    d->cbd.target[0] = (float)w; d->cbd.target[1] = (float)h; d->cbd.target[2] = 0;
}

static void scissor(d11 *d, int x0, int y0, int x1, int y1)
{
    D3D11_RECT r;
    r.left = x0; r.top = y0; r.right = x1; r.bottom = y1;
    ID3D11DeviceContext_RSSetScissorRects(d->ctx, 1, &r);
}

static ID3D11BlendState *blend(d11 *d, BOOL on, D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND_OP op, D3D11_BLEND srca, D3D11_BLEND dsta);

static void bind(d11 *d, ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, ID3D11BlendState *bs, float factor)
{
    float bf[4] = { factor, factor, factor, factor };
    ID3D11DeviceContext_PSSetShader(d->ctx, ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 0, 1, &srv);
    ID3D11DeviceContext_OMSetBlendState(d->ctx, bs, bf, 0xFFFFFFFFu);
}

/* ------------------------------------------------------------ replay ops */

static void op_draw(void *ctx, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    d11 *d = (d11 *)ctx;
    d->cbd.pass[0] = (float)pass;
    set_cb(d);
    bind(d, d->ps_prim, d->vread.srv, pass ? d->bs_semi[mode & 3] : d->bs_opaque, (mode & 3) == 3 ? 0.25f : 0.5f);
    scissor(d, sc[0], sc[1], sc[2], sc[3]);
    draw_verts(d, v, n);
}

static void quad_draw(d11 *d, ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, int x0, int y0, int x1, int y1)
{
    nr_gvtx q[6];
    set_cb(d);
    bind(d, ps, srv, d->bs_opaque, 0);
    scissor(d, x0, y0, x1, y1);
    nr_gpu_quad(q, (float)x0, (float)y0, (float)x1, (float)y1, 0, 0, 0, 0);
    draw_verts(d, q, 6);
}

static void op_upload(void *ctx, int x, int y, int w, int h, const u32 *rgba)
{
    d11 *d = (d11 *)ctx;
    D3D11_BOX box;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    box.left = (UINT)x; box.top = (UINT)y; box.front = 0; box.right = (UINT)(x + cw); box.bottom = (UINT)(y + ch); box.back = 1;
    ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)d->upload.tex, 0, &box, rgba, (UINT)w * 4, 0);
    quad_draw(d, d->ps_upload, d->upload.srv, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy);
}

static void op_fill(void *ctx, int x, int y, int w, int h, const float col[4])
{
    d11 *d = (d11 *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    memcpy(d->cbd.color, col, sizeof(d->cbd.color));
    quad_draw(d, d->ps_fill, NULL, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy);
}

static void op_copy(void *ctx, int sx, int sy, int dx, int dy, int w, int h, int mask)
{
    d11 *d = (d11 *)ctx;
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
    quad_draw(d, d->ps_copy, d->vread.srv, dx * d->sx, dy * d->sy, (dx + cw) * d->sx, (dy + ch) * d->sy);
}

static void op_refresh(void *ctx, int x0, int y0, int x1, int y1)
{
    d11 *d = (d11 *)ctx;
    D3D11_BOX b;
    if (d->ms > 1) {
        /* MSAA: average the samples of the region into the read copy, then
         * draw into the VRAM target again */
        ID3D11ShaderResourceView *null_srv = NULL;
        set_target(d, d->vread.rtv, d->vread.w, d->vread.h);
        ID3D11DeviceContext_PSSetShaderResources(d->ctx, 2, 1, &d->vram.srv);
        quad_draw(d, d->ps_msresolve, NULL, x0 * d->sx, y0 * d->sy, x1 * d->sx, y1 * d->sy);
        ID3D11DeviceContext_PSSetShaderResources(d->ctx, 2, 1, &null_srv);
        set_target(d, d->vram.rtv, d->vram.w, d->vram.h);
        return;
    }
    b.left = (UINT)(x0 * d->sx); b.top = (UINT)(y0 * d->sy); b.front = 0;
    b.right = (UINT)(x1 * d->sx); b.bottom = (UINT)(y1 * d->sy); b.back = 1;
    ID3D11DeviceContext_CopySubresourceRegion(d->ctx, (ID3D11Resource *)d->vread.tex, 0, b.left, b.top, 0,
                                              (ID3D11Resource *)d->vram.tex, 0, &b);
}

/* the native rectangle x, y of the VRAM, ow x oh pixels at the internal
 * resolution, into rt: supersampling averaged; MSAA resolved first */
static void resolve_area(d11 *d, rt_tex *rt, int x, int y, int ow, int oh)
{
    ID3D11ShaderResourceView *from = d->vram.srv;
    d->cbd.resolve[0] = (float)(x * d->sx);
    d->cbd.resolve[1] = (float)(y * d->sy);
    d->cbd.resolve[2] = (float)d->ax; d->cbd.resolve[3] = (float)d->ay;
    if (d->ms > 1) {
        int x1 = x + ow / d->S, y1 = y + oh / d->S;
        op_refresh(d, x, y, x1 > 1024 ? 1024 : x1, y1 > 512 ? 512 : y1);
        from = d->vread.srv;
    }
    set_target(d, rt->rtv, ow, oh);
    quad_draw(d, d->ps_resolve, from, 0, 0, ow, oh);
}

/* ------------------------------------------------------------ scene effects */

static bool make_ps_src(d11 *d, const char *src, const char *entry, const char *target, ID3D11PixelShader **ps, char *err, size_t n);

static bool fx_program(void *ctx, int id, const char *src, char *err, size_t n)
{
    d11 *d = (d11 *)ctx;
    if (d->fxp[id]) { ID3D11PixelShader_Release(d->fxp[id]); d->fxp[id] = NULL; }
    if (!d->fxcb) {
        /* built with the first program: constants, sampler, blend state and
         * the shader that fills the scene buffer */
        D3D11_BUFFER_DESC bd;
        D3D11_SAMPLER_DESC sd;
        const char *parts[2];
        char *full;
        bool ok;
        int i;
        memset(&bd, 0, sizeof(bd));
        bd.ByteWidth = NR_FX_CONSTS * 16; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        memset(&sd, 0, sizeof(sd));
        sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        parts[0] = k_hlsl_sm4; parts[1] = k_hlsl_scene;
        full = nr_ffx_join(parts, 2);
        ok = full && make_ps_src(d, full, "ps_scene", "ps_4_0", &d->ps_scene, err, n);
        free(full);
        if (!ok) return false;
        d->bs_max = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MAX, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
        d->bs_layer[0] = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ZERO);
        d->bs_layer[1] = blend(d, TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_BLEND_FACTOR);
        d->bs_layer[2] = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE);
        d->bs_layer[3] = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT, D3D11_BLEND_ZERO, D3D11_BLEND_ONE);
        d->bs_layer[4] = blend(d, TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE);
        for (i = 0; i < 5; i++) if (!d->bs_layer[i]) { snprintf(err, n, "blend states of the HUD"); return false; }
        if (!d->bs_max || (!d->smp && FAILED(ID3D11Device_CreateSamplerState(d->dev, &sd, &d->smp))) ||
            FAILED(ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->fxcb))) { snprintf(err, n, "states of the scene effects"); return false; }
    }
    return make_ps_src(d, src, "ps_fx", "ps_4_0", &d->fxp[id], err, n);
}

static bool fx_texture(void *ctx, int id, int w, int h, int fmt, bool target)
{
    d11 *d = (d11 *)ctx;
    rt_tex *t = &d->fxt[id];
    float zero[4] = { 0, 0, 0, 0 };
    if (t->tex && t->w == w && t->h == h && t->fmt == fmt) return true;
    if (!rt_make_ms(d, t, w, h, target, 1, fmt)) return false;
    if (target) ID3D11DeviceContext_ClearRenderTargetView(d->ctx, t->rtv, zero);
    return true;
}

static void fx_upload(void *ctx, int id, int w, int h, int fmt, const void *px)
{
    d11 *d = (d11 *)ctx;
    static const UINT size[3] = { 4, 8, 16 };
    (void)h;
    ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)d->fxt[id].tex, 0, NULL, px, (UINT)w * size[fmt], 0);
}

static void fx_clear(void *ctx, int id, const float rgba[4])
{
    d11 *d = (d11 *)ctx;
    ID3D11DeviceContext_ClearRenderTargetView(d->ctx, d->fxt[id].rtv, rgba);
}

static void fx_unbind(d11 *d)
{
    /* no texture may stay bound while it is a target; t1 is the atlas again */
    ID3D11ShaderResourceView *none[NR_FX_INPUTS] = { NULL };
    none[1] = d->atlas.srv;
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 0, NR_FX_INPUTS, none);
}

static void fx_pass(void *ctx, int prog, int out, const int *in, int nin, const float (*k)[4], const int r[4])
{
    d11 *d = (d11 *)ctx;
    ID3D11ShaderResourceView *srv[NR_FX_INPUTS] = { NULL };
    nr_gvtx q[6];
    int i;
    for (i = 0; i < nin; i++) srv[i] = in[i] == NR_FXT_VRAM ? d->vread.srv : in[i] == NR_FXT_SCALED ? d->scaled : d->fxt[in[i]].srv;
    set_target(d, d->fxt[out].rtv, d->fxt[out].w, d->fxt[out].h);
    set_cb(d);
    ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)d->fxcb, 0, NULL, k, 0, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(d->ctx, 1, 1, &d->fxcb);
    ID3D11DeviceContext_PSSetSamplers(d->ctx, 0, 1, &d->smp);
    bind(d, d->fxp[prog], NULL, d->bs_opaque, 0);
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 0, NR_FX_INPUTS, srv);
    scissor(d, r[0], r[1], r[2], r[3]);
    nr_gpu_quad(q, (float)r[0], (float)r[1], (float)r[2], (float)r[3], 0, 0, 0, 0);
    draw_verts(d, q, 6);
    fx_unbind(d);
}

static void fx_grab(void *ctx, int id, int x, int y, int w, int h)
{
    d11 *d = (d11 *)ctx;
    resolve_area(d, &d->fxt[id], x, y, w * d->S, h * d->S);
}

static void fx_resume(void *ctx)
{
    d11 *d = (d11 *)ctx;
    set_target(d, d->vram.rtv, d->vram.w, d->vram.h);
}

static bool fx_depth(void *ctx, int id, int w, int h)
{
    d11 *d = (d11 *)ctx;
    if (w <= 0) { d->fxz_now = id; return true; }      /* the one of before, with what it holds */
    if (!d->dss_write) {
        D3D11_DEPTH_STENCIL_DESC sd;
        memset(&sd, 0, sizeof(sd));
        sd.DepthEnable = TRUE; sd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; sd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
        if (FAILED(ID3D11Device_CreateDepthStencilState(d->dev, &sd, &d->dss_write))) return false;
        sd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        if (FAILED(ID3D11Device_CreateDepthStencilState(d->dev, &sd, &d->dss_test))) return false;
    }
    if (!d->fxz[id].view || d->fxz[id].w != w || d->fxz[id].h != h) {
        D3D11_TEXTURE2D_DESC td;
        if (d->fxz[id].view) ID3D11DepthStencilView_Release(d->fxz[id].view);
        if (d->fxz[id].tex) ID3D11Texture2D_Release(d->fxz[id].tex);
        d->fxz[id].view = NULL; d->fxz[id].tex = NULL;
        memset(&td, 0, sizeof(td));
        td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_D32_FLOAT;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &d->fxz[id].tex))) return false;
        if (FAILED(ID3D11Device_CreateDepthStencilView(d->dev, (ID3D11Resource *)d->fxz[id].tex, NULL, &d->fxz[id].view))) return false;
        d->fxz[id].w = w; d->fxz[id].h = h;
    }
    ID3D11DeviceContext_ClearDepthStencilView(d->ctx, d->fxz[id].view, D3D11_CLEAR_DEPTH, 0.0f, 0);
    d->fxz_now = id;
    return true;
}

static void fx_prims(void *ctx, int what, int out, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    d11 *d = (d11 *)ctx;
    const int z = what & (NR_FXD_DEPTH | NR_FXD_TEST);
    what &= NR_FXD_KIND;
    set_target(d, d->fxt[out].rtv, d->fxt[out].w, d->fxt[out].h);
    if (z) {
        ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 1, &d->fxt[out].rtv, d->fxz[d->fxz_now].view);
        ID3D11DeviceContext_OMSetDepthStencilState(d->ctx, z & NR_FXD_DEPTH ? d->dss_write : d->dss_test, 0);
    }
    d->cbd.pass[0] = (float)pass;
    set_cb(d);
    if (what == NR_FXD_LAYER) bind(d, d->ps_prim, d->vread.srv, d->bs_layer[pass ? 1 + (mode & 3) : 0], (mode & 3) == 3 ? 0.25f : 0.5f);
    else if (what == NR_FXD_PRIM) bind(d, d->ps_prim, d->vread.srv, pass ? d->bs_semi[mode & 3] : d->bs_opaque, (mode & 3) == 3 ? 0.25f : 0.5f);
    else bind(d, d->ps_scene, d->vread.srv, what == NR_FXD_SHADOW ? d->bs_max : d->bs_opaque, 0);
    scissor(d, sc[0], sc[1], sc[2], sc[3]);
    draw_verts(d, v, n);
}

static void fx_start(d11 *d)
{
    nr_fx_ops o;
    memset(&o, 0, sizeof(o));
    o.ctx = d; o.language = NR_FXL_SM4;
    o.program = fx_program; o.texture = fx_texture; o.upload = fx_upload; o.clear = fx_clear; o.pass = fx_pass; o.grab = fx_grab;
    o.resume = fx_resume; o.prims = fx_prims; o.depth = fx_depth;
    d->fx = nr_fx_new(&o);
}

/* ------------------------------------------------------------ setup */

static bool make_ps_src(d11 *d, const char *src, const char *entry, const char *target, ID3D11PixelShader **ps, char *err, size_t n)
{
    void *blob = nr_d3d_compile(src, entry, target, err, n);
    HRESULT hr;
    if (!blob) return false;
    hr = ID3D11Device_CreatePixelShader(d->dev, nr_d3d_blob_ptr(blob), nr_d3d_blob_size(blob), NULL, ps);
    nr_d3d_blob_release(blob);
    if (FAILED(hr)) { snprintf(err, n, "CreatePixelShader(%s) failed (0x%08lX)", entry, (unsigned long)hr); return false; }
    return true;
}

static bool make_ps(d11 *d, const char *entry, const char *target, ID3D11PixelShader **ps, char *err, size_t n)
{
    return make_ps_src(d, k_hlsl_sm4, entry, target, ps, err, n);
}

/* AMD pass: k_hlsl_sm4 + the AMD headers a and h around the glue, then the
 * entry points (see d3d_shaders.h) */
static bool make_ffx_ps(d11 *d, const char *glue, nr_ffx_src a, nr_ffx_src h, const char *main_src, const char *entry,
                        ID3D11PixelShader **ps, char *err, size_t n)
{
    const char *parts[6];
    char *src;
    bool ok;
    parts[0] = k_hlsl_sm4; parts[1] = k_hlsl_ffx_defs; parts[2] = nr_ffx_source(a);
    parts[3] = glue; parts[4] = nr_ffx_source(h); parts[5] = main_src;
    src = nr_ffx_join(parts, 6);
    if (!src) { snprintf(err, n, "the AMD code is not in this build"); return false; }
    ok = make_ps_src(d, src, entry, "ps_4_0", ps, err, n);
    free(src);
    return ok;
}

/* builds the AMD passes the settings need (once; a failure is logged and
 * the frame falls back to the scaling filter / no sharpening) */
static void ffx_prepare(d11 *d, const nr_gfx_settings *s)
{
    char err[700];
    if (s->cas && nr_cas_backend_available() && !d->cas_tried) {
        d->cas_tried = true;
        if (make_ffx_ps(d, k_hlsl_cas_glue, NR_FFX_CAS_A, NR_FFX_CAS_H, k_hlsl_cas_main, "ps_cas", &d->ps_cas, err, sizeof(err)))
            NR_INFO("video", "AMD FidelityFX CAS ready (d3d11)");
        else
            NR_WARN("video", "CAS not used: %s", err);
    }
    if (s->fsr1 && nr_fsr1_backend_available() && !d->fsr_tried) {
        d->fsr_tried = true;
        if (make_ffx_ps(d, k_hlsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_hlsl_fsr_main, "ps_easu", &d->ps_easu, err, sizeof(err)) &&
            make_ffx_ps(d, k_hlsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_hlsl_fsr_main, "ps_rcas", &d->ps_rcas, err, sizeof(err))) {
            NR_INFO("video", "AMD FSR 1.0 ready (d3d11)");
        } else {
            if (d->ps_easu) { ID3D11PixelShader_Release(d->ps_easu); d->ps_easu = NULL; }
            if (d->ps_rcas) { ID3D11PixelShader_Release(d->ps_rcas); d->ps_rcas = NULL; }
            NR_WARN("video", "FSR 1.0 not used (the scaling filter is used instead): %s", err);
        }
    }
}

static ID3D11BlendState *blend(d11 *d, BOOL on, D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND_OP op, D3D11_BLEND srca, D3D11_BLEND dsta)
{
    D3D11_BLEND_DESC bd;
    ID3D11BlendState *s = NULL;
    memset(&bd, 0, sizeof(bd));
    bd.RenderTarget[0].BlendEnable = on;
    bd.RenderTarget[0].SrcBlend = src;
    bd.RenderTarget[0].DestBlend = dst;
    bd.RenderTarget[0].BlendOp = op;
    bd.RenderTarget[0].SrcBlendAlpha = srca;
    bd.RenderTarget[0].DestBlendAlpha = dsta;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11Device_CreateBlendState(d->dev, &bd, &s);
    return s;
}

static bool make_backbuffer(d11 *d, int w, int h)
{
    ID3D11Texture2D *bb = NULL;
    HRESULT hr;
    if (d->bb_rtv) { ID3D11RenderTargetView_Release(d->bb_rtv); d->bb_rtv = NULL; }
    if (d->bb_w != w || d->bb_h != h) {
        ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 0, NULL, NULL);
        hr = IDXGISwapChain_ResizeBuffers(d->sc, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr)) return false;
    }
    if (FAILED(IDXGISwapChain_GetBuffer(d->sc, 0, &IID_ID3D11Texture2D, (void **)&bb))) return false;
    hr = ID3D11Device_CreateRenderTargetView(d->dev, (ID3D11Resource *)bb, NULL, &d->bb_rtv);
    ID3D11Texture2D_Release(bb);
    if (FAILED(hr)) return false;
    d->bb_w = w; d->bb_h = h;
    return true;
}

static bool d11_configure(nr_vbackend *b, const nr_gfx_settings *s);

static bool d11_init(nr_vbackend *b, void *window, const nr_gfx_settings *s, char *err, size_t n)
{
    nr_gfx_settings fit;
    d11 *d;
    HMODULE lib;
    pfn_D3D11CreateDeviceAndSwapChain create;
    DXGI_SWAP_CHAIN_DESC sd;
    RECT rc;
    HRESULT hr;
    static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    D3D11_BUFFER_DESC bd;
    D3D11_RASTERIZER_DESC rd;
    void *vsb;
    int i;
    static const D3D11_INPUT_ELEMENT_DESC il[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (!window) { snprintf(err, n, "window has no HWND"); return false; }
    lib = LoadLibraryA("d3d11.dll");
    if (!lib) { snprintf(err, n, "d3d11.dll not available"); return false; }
    create = (pfn_D3D11CreateDeviceAndSwapChain)(void *)GetProcAddress(lib, "D3D11CreateDeviceAndSwapChain");
    if (!create) { snprintf(err, n, "D3D11CreateDeviceAndSwapChain missing"); return false; }
    d = (d11 *)calloc(1, sizeof(d11));
    if (!d) return false;
    b->impl = d;
    d->hwnd = (HWND)window;
    GetClientRect(d->hwnd, &rc);
    memset(&sd, 0, sizeof(sd));
    sd.BufferDesc.Width = (UINT)(rc.right - rc.left > 0 ? rc.right - rc.left : 640);
    sd.BufferDesc.Height = (UINT)(rc.bottom - rc.top > 0 ? rc.bottom - rc.top : 480);
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.OutputWindow = d->hwnd;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, levels, 3, D3D11_SDK_VERSION, &sd, &d->sc, &d->dev, &d->fl, &d->ctx);
    if (FAILED(hr)) {
        snprintf(err, n, "D3D11CreateDeviceAndSwapChain failed (0x%08lX)", (unsigned long)hr);
        return false;
    }
    d->bb_w = (int)sd.BufferDesc.Width; d->bb_h = (int)sd.BufferDesc.Height;
    if (!make_backbuffer(d, d->bb_w, d->bb_h)) { snprintf(err, n, "backbuffer"); return false; }
    vsb = nr_d3d_compile(k_hlsl_sm4, "vs_main", "vs_4_0", err, n);
    if (!vsb) return false;
    hr = ID3D11Device_CreateVertexShader(d->dev, nr_d3d_blob_ptr(vsb), nr_d3d_blob_size(vsb), NULL, &d->vs);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateInputLayout(d->dev, il, 7, nr_d3d_blob_ptr(vsb), nr_d3d_blob_size(vsb), &d->layout);
    nr_d3d_blob_release(vsb);
    if (FAILED(hr)) { snprintf(err, n, "vertex shader/input layout (0x%08lX)", (unsigned long)hr); return false; }
    if (!make_ps(d, "ps_prim", "ps_4_0", &d->ps_prim, err, n) || !make_ps(d, "ps_upload", "ps_4_0", &d->ps_upload, err, n) ||
        !make_ps(d, "ps_copy", "ps_4_0", &d->ps_copy, err, n) || !make_ps(d, "ps_fill", "ps_4_0", &d->ps_fill, err, n) ||
        !make_ps(d, "ps_resolve", "ps_4_0", &d->ps_resolve, err, n) || !make_ps(d, "ps_present", "ps_4_0", &d->ps_present, err, n) ||
        !make_ps(d, "ps_overlay", "ps_4_0", &d->ps_overlay, err, n) || !make_ps(d, "ps_fxaa", "ps_4_0", &d->ps_fxaa, err, n))
        return false;
    memset(&bd, 0, sizeof(bd));
    d->vb_size = 16u << 20;
    bd.ByteWidth = d->vb_size; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->vb))) { snprintf(err, n, "vertex buffer"); return false; }
    bd.ByteWidth = (UINT)((sizeof(nr_gcb) + 15) & ~15u); bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->cb))) { snprintf(err, n, "constant buffer"); return false; }
    d->bs_opaque = blend(d, FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    d->bs_semi[0] = blend(d, TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    d->bs_semi[1] = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    d->bs_semi[2] = blend(d, TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    d->bs_semi[3] = blend(d, TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    d->bs_alpha = blend(d, TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
    for (i = 0; i < 4; i++) if (!d->bs_semi[i]) { snprintf(err, n, "blend state"); return false; }
    memset(&rd, 0, sizeof(rd));
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.ScissorEnable = TRUE; rd.DepthClipEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(d->dev, &rd, &d->rs))) { snprintf(err, n, "rasterizer state"); return false; }
    if (!rt_make(d, &d->upload, 1024, 512, false)) { snprintf(err, n, "upload texture"); return false; }
    ID3D11DeviceContext_IASetInputLayout(d->ctx, d->layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(d->ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(d->ctx, d->vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(d->ctx, 0, 1, &d->cb);
    ID3D11DeviceContext_PSSetConstantBuffers(d->ctx, 0, 1, &d->cb);
    ID3D11DeviceContext_RSSetState(d->ctx, d->rs);
    nr_gpu_replay_init(&d->rp);
    fx_start(d);
    d->ops.ctx = d;
    d->ops.draw = op_draw; d->ops.upload = op_upload; d->ops.fill = op_fill; d->ops.copy = op_copy; d->ops.refresh = op_refresh;
    b->max_vram_scale = d->fl >= D3D_FEATURE_LEVEL_11_0 ? 16 : 8;
    {
        IDXGIDevice *xd = NULL;
        IDXGIAdapter *ad = NULL;
        DXGI_ADAPTER_DESC desc;
        char name[128] = "?";
        if (SUCCEEDED(ID3D11Device_QueryInterface(d->dev, &IID_IDXGIDevice, (void **)&xd))) {
            if (SUCCEEDED(IDXGIDevice_GetAdapter(xd, &ad))) {
                if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &desc))) WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), NULL, NULL);
                IDXGIAdapter_Release(ad);
            }
            IDXGIDevice_Release(xd);
        }
        snprintf(b->description, sizeof(b->description), "Direct3D 11 (feature level %d_%d), %.100s", (d->fl >> 12) & 0xF, (d->fl >> 8) & 0xF, name);
    }
    if (!d11_configure(b, nr_gfx_fit(s, b->max_vram_scale, &fit))) { snprintf(err, n, "initial configuration not supported"); return false; }
    return true;
}

static bool d11_configure(nr_vbackend *b, const nr_gfx_settings *s)
{
    d11 *d = (d11 *)b->impl;
    int S = s->internal_scale < 1 ? 1 : s->internal_scale, ax, ay;
    nr_gfx_aa_grid(s->antialias, &ax, &ay);
    if (S * ax > b->max_vram_scale || S * ay > b->max_vram_scale) return false;
    {
        /* MSAA: the largest count up to the setting that the device offers for
         * the VRAM format, and the resolve shader for it; without memory for
         * it, no MSAA */
        int ms = s->msaa == 2 || s->msaa == 4 || s->msaa == 8 ? s->msaa : 1;
        UINT q = 0;
        char err[512];
        while (ms > 1 && (FAILED(ID3D11Device_CheckMultisampleQualityLevels(d->dev, DXGI_FORMAT_R8G8B8A8_UNORM, (UINT)ms, &q)) || q == 0)) ms /= 2;
        if (ms > 1 && ms != d->ms_built) {
            char def[32];
            const char *parts[3];
            char *src;
            if (d->ps_msresolve) { ID3D11PixelShader_Release(d->ps_msresolve); d->ps_msresolve = NULL; }
            d->ms_built = 0;
            snprintf(def, sizeof(def), "#define NR_MS %d\n", ms);
            parts[0] = def; parts[1] = k_hlsl_sm4; parts[2] = k_hlsl_msresolve;
            src = nr_ffx_join(parts, 3);
            if (src && make_ps_src(d, src, "ps_msresolve", "ps_4_0", &d->ps_msresolve, err, sizeof(err))) d->ms_built = ms;
            else { NR_WARN("video", "MSAA not used: %s", src ? err : "out of memory"); ms = 1; }
            free(src);
        }
        if (ms > 1 && (!rt_make_ms(d, &d->vram, 1024 * S * ax, 512 * S * ay, true, ms, NR_FXF_RGBA8) || !rt_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, true))) {
            NR_WARN("video", "MSAA %dx not used: no memory for the multisampled VRAM", ms);
            rt_free(&d->vram); rt_free(&d->vread);
            ms = 1;
        }
        if (ms == 1 && (!rt_make(d, &d->vram, 1024 * S * ax, 512 * S * ay, true) || !rt_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, false))) {
            rt_free(&d->vram); rt_free(&d->vread);
            return false;
        }
        if (ms != d->ms && ms > 1) NR_INFO("video", "MSAA %dx (d3d11)", ms);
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
    nr_fx_configure(d->fx, s);
    return true;
}

static void d11_sync(nr_vbackend *b, const u16 *vram)
{
    d11 *d = (d11 *)b->impl;
    set_target(d, d->vram.rtv, d->vram.w, d->vram.h);
    nr_gpu_sync(&d->rp, vram, &d->ops);
    nr_fx_reset(d->fx);
}

/* new texture replacements go to the atlas (slot t1) */
static void atlas_update(d11 *d)
{
    int n = nr_texrep_placed();
    if (n <= d->atlas_n) return;
    if (!d->atlas.tex && !rt_make(d, &d->atlas, NR_TEXREP_ATLAS, NR_TEXREP_ATLAS, false)) { d->atlas_n = n; return; }
    for (; d->atlas_n < n; d->atlas_n++) {
        nr_texrep_image im;
        D3D11_BOX box;
        if (!nr_texrep_image_get(d->atlas_n + 1, &im)) continue;
        box.left = (UINT)im.ax; box.top = (UINT)im.ay; box.front = 0; box.right = (UINT)(im.ax + im.w); box.bottom = (UINT)(im.ay + im.h); box.back = 1;
        ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)d->atlas.tex, 0, &box, im.rgba, (UINT)im.w * 4, 0);
    }
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 1, 1, &d->atlas.srv);
}

static void d11_execute(nr_vbackend *b, const nr_rlist *l)
{
    d11 *d = (d11 *)b->impl;
    atlas_update(d);
    set_target(d, d->vram.rtv, d->vram.w, d->vram.h);
    if (nr_fx_active(d->fx)) nr_fx_execute(d->fx, l, &d->rp, d->sx, d->sy, &d->ops);
    else nr_gpu_replay(&d->rp, l, &d->s, d->sx, d->sy, &d->ops);
}

static bool upload_rgba(d11 *d, rt_tex *t, const u32 *px, int w, int h)
{
    if (!rt_make(d, t, w, h, false)) return false;
    ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)t->tex, 0, NULL, px, (UINT)w * 4, 0);
    return true;
}

static void capture(nr_vbackend *b, d11 *d)
{
    ID3D11Texture2D *bb = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_MAPPED_SUBRESOURCE m;
    int y;
    if (FAILED(IDXGISwapChain_GetBuffer(d->sc, 0, &IID_ID3D11Texture2D, (void **)&bb))) return;
    ID3D11Texture2D_GetDesc(bb, &td);
    if (!d->staging || d->st_w != (int)td.Width || d->st_h != (int)td.Height) {
        if (d->staging) ID3D11Texture2D_Release(d->staging);
        td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
        d->staging = NULL;
        if (FAILED(ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &d->staging))) { ID3D11Texture2D_Release(bb); return; }
        d->st_w = (int)td.Width; d->st_h = (int)td.Height;
    }
    ID3D11DeviceContext_CopyResource(d->ctx, (ID3D11Resource *)d->staging, (ID3D11Resource *)bb);
    ID3D11Texture2D_Release(bb);
    if (FAILED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)d->staging, 0, D3D11_MAP_READ, 0, &m))) return;
    {
        u32 *px = (u32 *)realloc(b->cap_px, (size_t)d->st_w * d->st_h * 4);
        if (px) {
            b->cap_px = px;
            for (y = 0; y < d->st_h; y++) {
                int x;
                const u32 *src = (const u32 *)((const u8 *)m.pData + (size_t)y * m.RowPitch);
                for (x = 0; x < d->st_w; x++) px[(size_t)y * d->st_w + x] = src[x] | 0xFF000000u;
            }
            b->cap_w = d->st_w; b->cap_h = d->st_h;
        }
    }
    ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)d->staging, 0);
}

/* one AMD pass (EASU or RCAS) from a sw x sh picture into dst */
static void ffx_pass(d11 *d, ID3D11PixelShader *ps, ID3D11ShaderResourceView *src, int sw, int sh, rt_tex *dst, float sharpness, bool grade)
{
    set_target(d, dst->rtv, dst->w, dst->h);
    d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)dst->w; d->cbd.psize[3] = (float)dst->h;
    d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
    d->cbd.color[0] = sharpness;
    d->cbd.color[1] = grade ? 1.0f : 0.0f;
    quad_draw(d, ps, src, 0, 0, dst->w, dst->h);
}

/* tone mapping and colour adjustments of the settings, or none */
static void grade_cb(d11 *d, bool on)
{
    d->cbd.pfx[3] = on ? (float)d->s.tonemap : 0.0f;
    d->cbd.pgrade[0] = on ? d->s.brightness : 0.0f; d->cbd.pgrade[1] = on ? d->s.contrast : 1.0f;
    d->cbd.pgrade[2] = on ? d->s.saturation : 1.0f; d->cbd.pgrade[3] = on ? d->s.gamma : 1.0f;
}

static void d11_present(nr_vbackend *b, const nr_vpresent *p)
{
    d11 *d = (d11 *)b->impl;
    float black[4] = { 0, 0, 0, 1 };
    ID3D11ShaderResourceView *src = NULL;
    int sw = 0, sh = 0, x, y, w, h;
    if (p->win_w > 0 && p->win_h > 0 && (p->win_w != d->bb_w || p->win_h != d->bb_h)) make_backbuffer(d, p->win_w, p->win_h);
    if (!d->bb_rtv) return;
    if (p->use_hires && p->display && !p->display->rgb24) {
        int ow = (p->display->width > 0 ? p->display->width : 320) * d->S, oh = (p->display->height > 0 ? p->display->height : 240) * d->S;
        int id = nr_fx_picture(d->fx, p->display, &sw, &sh);   /* with the scene effects */
        if (id >= 0) src = d->fxt[id].srv;
        else if (p->display->enabled && rt_make(d, &d->internal, ow, oh, true)) {
            resolve_area(d, &d->internal, (int)p->display->disp_x, (int)p->display->disp_y, ow, oh);
            src = d->internal.srv; sw = ow; sh = oh;
        }
    } else if (p->picture && p->pic_w > 0 && p->pic_h > 0) {
        if (upload_rgba(d, &d->picture, p->picture, p->pic_w, p->pic_h)) { src = d->picture.srv; sw = p->pic_w; sh = p->pic_h; }
    }
    if (src && d->s.fxaa && rt_make(d, &d->aa, sw, sh, true)) {
        /* FXAA at the internal resolution, before everything else */
        set_target(d, d->aa.rtv, sw, sh);
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)sw; d->cbd.psize[3] = (float)sh;
        d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
        quad_draw(d, d->ps_fxaa, src, 0, 0, sw, sh);
        src = d->aa.srv;
    }
    if (src) {
        nr_ffx_plan fx;
        int scaling = (int)d->s.scaling, native_h = p->native_h > 0 ? p->native_h : sh;
        bool effects = d->s.post_fx != GFX_FX_OFF, hud, grade, big = false;
        nr_video_frame_rect(&d->s, p, d->bb_w, d->bb_h, sw, sh, &x, &y, &w, &h);
        fx = nr_ffx_plan_frame(&d->s, d->ps_easu && d->ps_rcas, d->ps_cas != NULL, sw, sh, w, h);
        /* the HUD waits in a layer: everything before it is drawn off screen,
         * and the colour and the effects come last, over both */
        hud = p->use_hires && nr_fx_hud(d->fx, p->display, w, h);
        grade = !hud;
        d->cbd.pfx[0] = (float)native_h;
        d->cbd.pfx[1] = (float)d->s.post_fx; d->cbd.pfx[2] = d->s.post_fx_strength;
        grade_cb(d, grade);
        d->cbd.pmisc[0] = (float)(p->frame & 0xFFFF);
        /* order (src/render/ffx.h): tone mapping and colour, then FSR 1.0 or
         * CAS, then the screen effects */
        if (fx.fsr1 && rt_make(d, &d->ffx_a, w, h, true) && rt_make(d, &d->ffx_b, w, h, true)) {
            /* EASU grades its input and enlarges to the output size; present
             * then maps 1:1 and adds the effects only */
            ffx_pass(d, d->ps_easu, src, sw, sh, &d->ffx_a, 0.0f, grade);
            ffx_pass(d, d->ps_rcas, d->ffx_a.srv, w, h, &d->ffx_b, d->s.fsr1_sharpness, false);
            src = d->ffx_b.srv; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
            big = true;
            grade_cb(d, false);
        }
        if (fx.cas && (!rt_make(d, &d->ffx_a, w, h, true) || ((effects || hud) && !rt_make(d, &d->ffx_b, w, h, true)))) fx.cas = false;
        if (hud && !big && !fx.cas) big = !rt_make(d, &d->ffx_a, w, h, true);
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
        d->cbd.pmisc[1] = (float)scaling;
        if (fx.cas || (hud && !big)) {
            /* scaling, tone mapping and colour off screen, then CAS; the
             * effects are applied to CAS's result */
            set_target(d, d->ffx_a.rtv, w, h);
            d->cbd.pfx[1] = (float)GFX_FX_OFF;
            d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
            quad_draw(d, d->ps_present, src, 0, 0, w, h);
            d->cbd.psize[0] = (float)w; d->cbd.psize[1] = (float)h;
            d->cbd.color[0] = d->s.cas_sharpness;
            if (!fx.cas) { src = d->ffx_a.srv; sw = w; sh = h; d->cbd.pmisc[1] = (float)GFX_SCALE_NEAREST; }
            else if (effects || hud) {
                set_target(d, d->ffx_b.rtv, w, h);
                quad_draw(d, d->ps_cas, d->ffx_a.srv, 0, 0, w, h);
                src = d->ffx_b.srv; sw = w; sh = h;
                d->cbd.pfx[1] = (float)d->s.post_fx;
                d->cbd.pmisc[1] = (float)GFX_SCALE_NEAREST;
                grade_cb(d, false);
                fx.cas = false;
            }
        }
        if (hud) {
            int id;
            d->scaled = src;
            id = nr_fx_mix(d->fx, p->display, w, h);
            if (id >= 0) { src = d->fxt[id].srv; sw = w; sh = h; d->cbd.pmisc[1] = (float)GFX_SCALE_NEAREST; }
            d->cbd.pfx[1] = (float)d->s.post_fx;
            grade_cb(d, true);
        }
        set_target(d, d->bb_rtv, d->bb_w, d->bb_h);
        ID3D11DeviceContext_ClearRenderTargetView(d->ctx, d->bb_rtv, black);
        if (fx.cas) {
            d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
            quad_draw(d, d->ps_cas, d->ffx_a.srv, x, y, x + w, y + h);
        } else {
            d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
            d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
            quad_draw(d, d->ps_present, src, x, y, x + w, y + h);
        }
    } else {
        set_target(d, d->bb_rtv, d->bb_w, d->bb_h);
        ID3D11DeviceContext_ClearRenderTargetView(d->ctx, d->bb_rtv, black);
    }
    if (p->overlay && p->overlay->px && upload_rgba(d, &d->overlay, p->overlay->px, p->overlay->w, p->overlay->h)) {
        nr_gvtx q[6];
        set_cb(d);
        bind(d, d->ps_overlay, d->overlay.srv, d->bs_alpha, 0);
        scissor(d, 0, 0, d->bb_w, d->bb_h);
        nr_gpu_quad(q, 0, 0, (float)d->bb_w, (float)d->bb_h, 0, 0, (float)p->overlay->w, (float)p->overlay->h);
        draw_verts(d, q, 6);
    }
    if (b->capture_next) { b->capture_next = false; capture(b, d); }
    {
        HRESULT hr = IDXGISwapChain_Present(d->sc, d->s.vsync ? 1 : 0, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) b->device_lost = true;
    }
}

static void d11_shutdown(nr_vbackend *b)
{
    d11 *d = (d11 *)b->impl;
    int i;
    if (!d) return;
    if (d->ctx) ID3D11DeviceContext_ClearState(d->ctx);
    rt_free(&d->vram); rt_free(&d->vread); rt_free(&d->internal); rt_free(&d->upload); rt_free(&d->picture); rt_free(&d->overlay);
    rt_free(&d->ffx_a); rt_free(&d->ffx_b); rt_free(&d->aa); rt_free(&d->atlas);
    nr_fx_free(d->fx);
    for (i = 0; i < NR_FXT_COUNT; i++) rt_free(&d->fxt[i]);
    if (d->staging) ID3D11Texture2D_Release(d->staging);
#define REL(x, T) if (x) T##_Release(x)
    for (i = 0; i < NR_FXZ_COUNT; i++) { REL(d->fxz[i].view, ID3D11DepthStencilView); REL(d->fxz[i].tex, ID3D11Texture2D); }
    REL(d->dss_write, ID3D11DepthStencilState); REL(d->dss_test, ID3D11DepthStencilState);
    REL(d->ps_prim, ID3D11PixelShader); REL(d->ps_upload, ID3D11PixelShader); REL(d->ps_copy, ID3D11PixelShader);
    REL(d->ps_fill, ID3D11PixelShader); REL(d->ps_resolve, ID3D11PixelShader); REL(d->ps_present, ID3D11PixelShader); REL(d->ps_fxaa, ID3D11PixelShader);
    REL(d->ps_overlay, ID3D11PixelShader); REL(d->vs, ID3D11VertexShader); REL(d->layout, ID3D11InputLayout);
    REL(d->ps_cas, ID3D11PixelShader); REL(d->ps_easu, ID3D11PixelShader); REL(d->ps_rcas, ID3D11PixelShader);
    REL(d->ps_msresolve, ID3D11PixelShader); REL(d->ps_scene, ID3D11PixelShader);
    for (i = 0; i < NR_FXP_COUNT; i++) REL(d->fxp[i], ID3D11PixelShader);
    REL(d->fxcb, ID3D11Buffer); REL(d->bs_max, ID3D11BlendState); for (i = 0; i < 5; i++) REL(d->bs_layer[i], ID3D11BlendState); REL(d->smp, ID3D11SamplerState);
    REL(d->vb, ID3D11Buffer); REL(d->cb, ID3D11Buffer);
    for (i = 0; i < 4; i++) REL(d->bs_semi[i], ID3D11BlendState);
    REL(d->bs_opaque, ID3D11BlendState); REL(d->bs_alpha, ID3D11BlendState); REL(d->rs, ID3D11RasterizerState);
    REL(d->bb_rtv, ID3D11RenderTargetView); REL(d->sc, IDXGISwapChain); REL(d->ctx, ID3D11DeviceContext); REL(d->dev, ID3D11Device);
#undef REL
    nr_gpu_replay_free(&d->rp);
    free(d);
    free(b->cap_px);
    b->cap_px = NULL;
    b->impl = NULL;
}

bool nr_vb_d3d11_create(nr_vbackend *b)
{
    memset(b, 0, sizeof(*b));
    b->name = "d3d11";
    b->gpu_hires = true;
    b->any_thread = true;
    b->max_vram_scale = 16;
    b->init = d11_init;
    b->configure = d11_configure;
    b->sync = d11_sync;
    b->execute = d11_execute;
    b->present = d11_present;
    b->shutdown = d11_shutdown;
    return true;
}
