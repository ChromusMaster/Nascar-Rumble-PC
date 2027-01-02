/* Scene effects of the GPU renderers (see scenefx.h). */
#include "scenefx.h"
#include "scene_files.h"
#include "scenefx_src.h"
#include "ffx.h"
#include "../common/thread.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UPM NR_SCENE_UNITS_PER_M
#define SHADOW_SIZE 2048          /* four cascades of 1024 (SM_SIZE in scenefx.fx) */
#define CASCADES 4
#define NORMAL_SLOTS 16384u
#define WORLD_WRAP 5100.0         /* period of the noise coordinates, metres */
#define PI_F 3.14159265f

#define LANES 4
static const float k_cascade_radius[CASCADES] = { 9.0f, 28.0f, 85.0f, 260.0f };

typedef struct { float x[3], y[3], l[3]; double c[3]; float r; } cascade;   /* world axes, centre, radius */

/* one display buffer */
typedef struct {
    bool valid;
    int x, y, w, h;               /* VRAM rectangle */
    int tw, th;                   /* pixels of its finished picture: they differ when one of two is without effects */
    u64 used;
} slot;

typedef struct { float key[3], n[3]; u32 stamp; } vnormal;

typedef struct {
    float a[9], b[3];             /* view position now -> the frame before */
    bool ok;
} move;

/* a semi-transparent or 2D primitive among the 3D, drawn after the solid ones */
typedef struct { float z; u32 i; u8 pass; bool ours, over; } late;     /* over: an effect, not something that lies on the ground */

struct nr_fx {
    nr_fx_ops o;
    nr_gfx_settings s;
    nr_scene_settings built;      /* what the programs were built for */
    bool have, ready, built_once;
    bool prog[NR_FXP_COUNT];
    int debug;
    slot sl[2];
    u64 count;
    u32 frame;                    /* frames drawn with a scene, for the jitter */
    /* A lane is what one camera leaves for its next picture: 0 and 1 the
     * players' own views, 2 and 3 their rear-view mirrors, which are drawn
     * into a corner of the same picture. */
    int lane[NR_SCENE_VIEWS];     /* of the views of this frame */
    nr_scene_view last[LANES];    /* the view of the frame before */
    bool last_ok[LANES];
    int last_w, last_h;
    int hist[LANES];              /* history texture written last */
    bool hist_ok[LANES];
    int expo[2];                  /* per player: the mirror is seen with the same eye */
    bool expo_ok[2];
    int rays[LANES];              /* rays around the sun drawn last, and where the sun was */
    bool rays_ok[LANES];
    float rays_at[LANES][2];
    float jx, jy;                 /* jitter of this frame, native pixels */
    u32 seq[LANES];               /* where in the series of shifts */
    u64 shown[LANES];             /* vblank of the picture before */
    bool layer;                   /* the HUD goes into NR_FXT_HUD0.. */
    int hud_s[2];                 /* pixels of the layer per console pixel */
    int out_w, out_h;             /* what the picture was enlarged to last */
    bool up, up_told;             /* a temporal upscaler is at work; it failed */
    /* vertex batches */
    nr_gvtx *v, *pv;
    int n, cap;
    late *late_list;              /* what is blended over the finished 3D */
    int nlate, late_cap;
    bool ordered;                 /* NR_FXZ_ORDER is of this frame */
    int order_fx;                 /* the buffer with the same for draw_effects, 0 = not drawn */
    bool mask;                    /* NR_FXT_MASK holds where the effects of the game are in this view */
    vnormal *vn;
    u32 stamp;
    /* sky colours of the game, linear */
    float zenith[3], horizon[3];
    struct { u32 id; float light; } lit[2][NR_SCENE_OBJS];     /* per player: baked light of the objects, followed slowly */
    bool sky_seen;                /* once in this race */
    float shake_v, shake_hit, last_speed;
    bool noise_ok, env_ok, lut_ok;
    int lut_n;
    float lut_lo[3], lut_hi[3];
    float k[NR_FX_CONSTS][4];
    double t;                     /* seconds of game time */
    /* targets of the current frame */
    int gw, gh, tw, th;
    int warned;
    cascade cs[CASCADES];         /* as drawn last in the shadow atlas */
    bool cs_ok[CASCADES];
    int cs_lane;                  /* whose view they are for */
    struct { int x, y; bool ok; } org[2];   /* where the display buffers start (the last two shown) */
    /* surroundings of the player's car, two faces of six redrawn per frame */
    double probe_at[6][3], probe_mid[3];
    int probe_next, probe_done, probe_player;
    nr_rtgeo rt;                  /* geometry for the rays */
    bool rt_told, dxr;            /* dxr: some program uses the ray tracing of the card */
    float (*tv)[3];               /* vertices of the track in a cascade */
    u32 tv_cap;
    u64 ns, ns_shadows, drawn;    /* CPU time spent here */
    u32 epoch;                    /* of nr_fx_restart */
};

static nr_fx_probe g_probe;
static void *g_probe_user;
void nr_fx_set_probe(nr_fx_probe fn, void *user) { g_probe = fn; g_probe_user = user; }

/* ------------------------------------------------------------- vectors */

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static void cross3(const float *a, const float *b, float *o)
{
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x; o[1] = y; o[2] = z;
}
static bool norm3(float *v)
{
    float l = sqrtf(dot3(v, v));
    if (l < 1e-12f) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
}
/* world direction -> view (rows of rot) and back */
static void to_view(const nr_scene_view *v, const float *w, float *o)
{
    float a = dot3(v->rot, w), b = dot3(v->rot + 3, w), c = dot3(v->rot + 6, w);
    o[0] = a; o[1] = b; o[2] = c;
}
static void to_world(const nr_scene_view *v, const float *p, float *o)
{
    float a = v->rot[0] * p[0] + v->rot[3] * p[1] + v->rot[6] * p[2];
    float b = v->rot[1] * p[0] + v->rot[4] * p[1] + v->rot[7] * p[2];
    float c = v->rot[2] * p[0] + v->rot[5] * p[1] + v->rot[8] * p[2];
    o[0] = a; o[1] = b; o[2] = c;
}

/* ------------------------------------------------------------- sources */

static const char k_macros_glsl[] =
"#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define lerp mix\n#define frac fract\n#define atan2 atan\n"
"#define saturate(x) clamp(x, 0.0, 1.0)\n#define V2(x) vec2(x)\n#define V3(x) vec3(x)\n#define V4(x) vec4(x)\n#define LOOP\n"
"#define GLOBAL\n#define FETCH(t, x, y) texelFetch(t, ivec2(x, y), 0)\n"
"#define TEX(t, u) textureLod(t, u, 0.0)\n"
"#define PNT(t, u, s) texelFetch(t, ivec2(clamp((u) * (s).xy, vec2(0.0), (s).xy - 1.0)), 0)\n";
static const char k_pro_glsl[] =
"uniform vec4 K[128];\n"
"uniform sampler2D T0; uniform sampler2D T1; uniform sampler2D T2; uniform sampler2D T3; uniform sampler2D T4; uniform sampler2D T5;\n"
"uniform sampler2D T6; uniform sampler2D T7;\n"
"out vec4 o_col;\n";
/* set 0: constants, set 1: textures, set 2: the tree of the rays (vb_vulkan.c) */
static const char k_pro_vk[] =
"layout(set = 0, binding = 1, std140) uniform FX { vec4 K[128]; };\n"
"layout(set = 1, binding = 0) uniform sampler2D T0; layout(set = 1, binding = 1) uniform sampler2D T1; layout(set = 1, binding = 2) uniform sampler2D T2;\n"
"layout(set = 1, binding = 3) uniform sampler2D T3; layout(set = 1, binding = 4) uniform sampler2D T4; layout(set = 1, binding = 5) uniform sampler2D T5;\n"
"layout(set = 1, binding = 6) uniform sampler2D T6; layout(set = 1, binding = 7) uniform sampler2D T7;\n"
"layout(location = 0) out vec4 o_col;\n";
static const char k_end_glsl[] = "void main() { o_col = fx_main(gl_FragCoord.xy); }\n";

static const char k_pro_sm4[] =
"cbuffer FX : register(b1) { float4 K[128]; };\n"
"Texture2D<float4> T0 : register(t0); Texture2D<float4> T1 : register(t1); Texture2D<float4> T2 : register(t2);\n"
"Texture2D<float4> T3 : register(t3); Texture2D<float4> T4 : register(t4); Texture2D<float4> T5 : register(t5);\n"
"Texture2D<float4> T6 : register(t6); Texture2D<float4> T7 : register(t7);\n"
"SamplerState S : register(s0);\n"
"#define GLOBAL static\n#define FETCH(t, x, y) t.Load(int3(x, y, 0))\n"
"#define V2(x) ((float2)(x))\n#define V3(x) ((float3)(x))\n#define V4(x) ((float4)(x))\n#define LOOP [loop]\n"
"#define TEX(t, u) t.SampleLevel(S, u, 0.0)\n"
"#define PNT(t, u, s) t.Load(int3(int2(clamp((u) * (s).xy, 0.0, (s).xy - 1.0)), 0))\n";
static const char k_end_sm4[] = "float4 ps_fx(float4 pos : SV_Position) : SV_Target { return fx_main(pos.xy); }\n";

static const char k_pro_sm3[] =
"float4 K[128] : register(c0);\n"
"sampler2D T0 : register(s0); sampler2D T1 : register(s1); sampler2D T2 : register(s2);\n"
"sampler2D T3 : register(s3); sampler2D T4 : register(s4); sampler2D T5 : register(s5); sampler2D T6 : register(s6); sampler2D T7 : register(s7);\n"
"#define V2(x) ((float2)(x))\n#define V3(x) ((float3)(x))\n#define V4(x) ((float4)(x))\n#define LOOP [loop]\n"
"#define TEX(t, u) tex2Dlod(t, float4(u, 0.0, 0.0))\n"
"#define PNT(t, u, s) tex2Dlod(t, float4((floor(clamp((u) * (s).xy, 0.0, (s).xy - 1.0)) + 0.5) / (s).xy, 0.0, 0.0))\n";
static const char k_end_sm3[] = "float4 ps_fx(float2 pos : VPOS) : COLOR0 { return fx_main(pos + 0.5); }\n";

typedef struct { char *p; size_t n, cap; bool bad; } text;
static void add(text *t, const char *s)
{
    size_t l = strlen(s);
    if (t->bad) return;
    if (t->n + l + 1 > t->cap) {
        size_t c = t->cap ? t->cap * 2 : 32768;
        char *q;
        while (c < t->n + l + 1) c *= 2;
        q = (char *)realloc(t->p, c);
        if (!q) { t->bad = true; return; }
        t->p = q; t->cap = c;
    }
    memcpy(t->p + t->n, s, l + 1);
    t->n += l;
}

/* the maps: for the shadows, unless rays make them, and for the light shafts */
static bool has_shadows(const nr_scene_settings *s) { return s->shadows != NR_SC_SH_OFF && (!s->rt_shadows || (s->light_shafts && (s->fog > 0.0f || s->weather != NR_SC_WX_CLEAR))); }
static bool has_rays(const nr_scene_settings *s) { return s->rt_reflections || s->rt_shadows || s->rt_light; }
static bool has_mirror(const nr_scene_settings *s) { return s->reflections || s->probes || s->rt_reflections; }
static bool has_fog(const nr_scene_settings *s) { return s->fog > 0.0f || s->weather != NR_SC_WX_CLEAR; }
static bool has_bloom(const nr_scene_settings *s) { return s->bloom > 0.0f || s->lens_flare > 0.0f || s->lens_dirt > 0.0f; }
/* the values kept from picture to picture: brightness, sight of the sun */
static bool has_eye(const nr_scene_settings *s) { return s->auto_exposure || s->lens_flare > 0.0f || s->lens_dirt > 0.0f; }
static bool has_air(const nr_scene_settings *s)
{
    return has_fog(s) || s->god_rays || s->clouds > 0.0f || s->sky[0] || s->weather != NR_SC_WX_CLEAR;
}

/* does this program trace rays? */
static bool traces(const nr_scene_settings *s, int p) { return p == NR_FXP_RTSUN || p == NR_FXP_RTLIGHT || (p == NR_FXP_SSR && s->rt_reflections); }

static bool needs_3d(const nr_scene_settings *s) { return s->upscale || nr_scene_needs_3d(s); }

/* does this setting need the program? */
static bool wants(const nr_scene_settings *s, int p)
{
    switch (p) {
    case NR_FXP_AO: return s->ao != NR_SC_AO_OFF && !s->rt_light;
    case NR_FXP_BLUR: return s->ao != NR_SC_AO_OFF || s->rt_light || s->rt_shadows;
    case NR_FXP_SSR: return has_mirror(s);
    case NR_FXP_PROBESKY: case NR_FXP_PROBEBLUR: return s->probes;
    case NR_FXP_RTSUN: return s->rt_shadows;
    case NR_FXP_RTLIGHT: return s->rt_light;
    case NR_FXP_FOG: return has_fog(s);
    case NR_FXP_RAYS: return s->god_rays;
    case NR_FXP_AIR: return has_air(s);
    case NR_FXP_TAA: return s->taa != NR_SC_TAA_OFF;
    case NR_FXP_MBLUR: return s->motion_blur > 0.0f;
    case NR_FXP_DOF: return s->depth_of_field > 0.0f;
    case NR_FXP_BRIGHT: case NR_FXP_DOWN: case NR_FXP_UP: return has_bloom(s);
    case NR_FXP_EXPO: return has_eye(s);
    case NR_FXP_SMAA1: case NR_FXP_SMAA2: case NR_FXP_SMAA3: return s->smaa;
    case NR_FXP_LUT: return s->lut[0] != 0;
    case NR_FXP_LIGHT: case NR_FXP_FINAL: case NR_FXP_SHOW: case NR_FXP_EFFECT: return needs_3d(s);
    case NR_FXP_HUD: case NR_FXP_FILL: return s->hud_apart;
    case NR_FXP_UPC: case NR_FXP_UPZ: case NR_FXP_UPM: case NR_FXP_UPO: case NR_FXP_UPB: return s->upscale;
    case NR_FXP_MASK: return s->auto_exposure || s->upscale || s->taa != NR_SC_TAA_OFF || s->motion_blur > 0.0f || s->depth_of_field > 0.0f;
    case NR_FXP_COPY: case NR_FXP_RESOLVE: return true;
    default: return false;
    }
}

static const char *const k_prog_name[NR_FXP_COUNT] = {
    "ao", "blur", "light", "ssr", "fog", "rays", "air", "taa", "mblur", "dof", "bright", "down", "up", "expo", "final", "lut",
    "smaa1", "smaa2", "smaa3", "copy", "resolve", "probesky", "probeblur", "rtsun", "rtlight", "debug",
    "hud", "fill", "upc", "upz", "upm", "upo", "mask", "upb", "show", "effect"
};

/* the options of the programs, F_... in scenefx.fx */
enum { O_GI, O_SHADOW, O_RTSUN, O_HARD, O_PCSS, O_CONTACT, O_MAT, O_AO, O_BAKED, O_SSR, O_REFL, O_PROBE, O_RT, O_SHAFTS, O_NOISE, O_SKY, O_CLOUDS, O_FOG,
       O_RAYS, O_GREY, O_RAIN, O_SNOW, O_SHAKE, O_HAZE, O_CHROMA, O_BLOOM, O_FLARE, O_DIRT, O_EXPO, O_GRAIN, O_COUNT };
static const char *const k_option[NR_FX_FLAGS] = {
    "F_GI", "F_SHADOW", "F_RTSUN", "F_HARD", "F_PCSS", "F_CONTACT", "F_MAT", "F_AO", "F_BAKED", "F_SSR", "F_REFL", "F_PROBE", "F_RT", "F_SHAFTS", "F_NOISE", "F_SKY", "F_CLOUDS", "F_FOG",
    "F_RAYS", "F_GREY", "F_RAIN", "F_SNOW", "F_SHAKE", "F_HAZE", "F_CHROMA", "F_BLOOM", "F_FLARE", "F_DIRT", "F_EXPO", "F_GRAIN"
};
typedef char nr_fx_flags_check[O_COUNT == NR_FX_FLAGS ? 1 : -1];

u32 nr_fx_flags(int prog, const nr_scene_settings *s)
{
    u32 f = 0;
#define DEF(c, o) if (c) f |= 1u << (o)
    if (prog == NR_FXP_AO) DEF(s->ao == NR_SC_AO_SSGI, O_GI);
    if (prog == NR_FXP_LIGHT) {
        DEF(has_shadows(s) && !s->rt_shadows, O_SHADOW); DEF(s->rt_shadows, O_RTSUN); DEF(s->shadows == NR_SC_SH_HARD, O_HARD); DEF(s->shadows == NR_SC_SH_PCSS, O_PCSS);
        DEF(s->contact_shadows, O_CONTACT); DEF(s->materials, O_MAT); DEF(s->ao || s->rt_light, O_AO); DEF(s->ao == NR_SC_AO_SSGI || s->rt_light, O_GI);
        DEF(s->baked_light, O_BAKED); DEF(has_mirror(s), O_SSR); DEF(s->probes || s->rt_reflections, O_REFL);
    }
    if (prog == NR_FXP_SSR) { DEF(s->probes, O_PROBE); DEF(s->rt_reflections, O_RT); }
    if (prog == NR_FXP_FOG) { DEF(s->light_shafts && has_shadows(s), O_SHAFTS); DEF(s->light_shafts, O_NOISE); }
    if (prog == NR_FXP_AIR) { DEF(s->sky[0], O_SKY); DEF(s->clouds > 0.0f, O_CLOUDS); DEF(has_fog(s), O_FOG); DEF(s->god_rays, O_RAYS); DEF(s->weather != NR_SC_WX_CLEAR && !s->sky[0], O_GREY); }
    if (prog == NR_FXP_LIGHT || prog == NR_FXP_AIR) { DEF(s->weather == NR_SC_WX_RAIN, O_RAIN); DEF(s->weather == NR_SC_WX_SNOW, O_SNOW); }
    if (prog == NR_FXP_FINAL) {
        DEF(s->camera_shake > 0.0f, O_SHAKE); DEF(s->heat_haze > 0.0f, O_HAZE); DEF(s->chromatic > 0.0f, O_CHROMA); DEF(has_bloom(s), O_BLOOM);
        DEF(s->lens_flare > 0.0f, O_FLARE); DEF(s->lens_dirt > 0.0f, O_DIRT); DEF(s->auto_exposure, O_EXPO); DEF(s->grain > 0.0f, O_GRAIN);
    }
#undef DEF
    return f;
}

static int rt_steps(const nr_scene_settings *s) { return s->rt_quality == NR_SC_RT_LOW ? 160 : 420; }

bool nr_fx_can_trace(int p) { return p == NR_FXP_RTSUN || p == NR_FXP_RTLIGHT || p == NR_FXP_SSR; }

static const char *const k_body[NR_FXP_COUNT] = {
    k_fx_ao, k_fx_blur, k_fx_light, k_fx_ssr, k_fx_fog, k_fx_rays, k_fx_air, k_fx_taa, k_fx_mblur, k_fx_dof, k_fx_bright, k_fx_down,
    k_fx_up, k_fx_expo, k_fx_final, k_fx_lut, k_fx_smaa1, k_fx_smaa2, k_fx_smaa3, k_fx_copy, k_fx_resolve, k_fx_probesky, k_fx_probeblur, k_fx_rtsun, k_fx_rtlight, k_fx_debug,
    k_fx_hud, k_fx_fill, k_fx_upc, k_fx_upz, k_fx_upm, k_fx_upo, k_fx_mask, k_fx_upb, k_fx_show, k_fx_effect
};

/* A section of scenefx.fx for the programs with all options in one: "#ifdef
 * F_X ... #else ... #endif" becomes "if (F_X) { ... } else { ... }" inside a
 * function; around whole functions the lines go. Other directives stay. */
static void add_ifs(text *t, const char *src)
{
    enum { DEEP = 16 };
    char kind[DEEP], line[4096];
    int depth = 0, n = 0;
    while (*src) {
        size_t l = strcspn(src, "\n");
        const char *p;
        if (l + 2 > sizeof(line)) { t->bad = true; return; }
        memcpy(line, src, l);
        line[l] = '\n'; line[l + 1] = 0;
        src += l + (src[l] ? 1 : 0);
        if (strncmp(line, "#if", 3) == 0) {
            if (n == DEEP) { t->bad = true; return; }
            kind[n] = strncmp(line, "#ifdef F_", 9) != 0 ? 'k' : depth ? 'i' : 'd';      /* keep, if, drop */
            if (kind[n] == 'i') { line[l] = 0; add(t, "if ("); add(t, line + 7); add(t, ") {\n"); }
            if (kind[n++] != 'k') continue;
        } else if (strncmp(line, "#else", 5) == 0 || strncmp(line, "#elif", 5) == 0) {
            if (!n) { t->bad = true; return; }
            if (kind[n - 1] == 'i') { add(t, "} else {\n"); continue; }
            if (kind[n - 1] == 'd') { t->bad = true; return; }
        } else if (strncmp(line, "#endif", 6) == 0) {
            if (!n) { t->bad = true; return; }
            if (kind[--n] == 'i') { add(t, "}\n"); continue; }
            if (kind[n] == 'd') continue;
        } else if (line[0] != '#') {
            for (p = line; *p; p++) depth += *p == '{' ? 1 : *p == '}' ? -1 : 0;
        }
        add(t, line);
    }
    if (n || depth) t->bad = true;
}

static char *vk_source(int prog, bool rays)
{
    static const char k_light[] = "#define REFL_CAR 0.045\n#define REFL_GLASS (F_REFL ? 0.07 : 0.0)\n#define REFL_RIM (F_REFL ? 0.42 : 0.55)\n";
    text t;
    char s[100];
    int i;
    memset(&t, 0, sizeof(t));
    add(&t, "#version 460\n");
    if (rays) add(&t, "#extension GL_EXT_ray_query : require\n#define RQ 1\n");
    add(&t, k_macros_glsl);
    add(&t, k_pro_vk);
    for (i = 0; i < NR_FX_FLAGS; i++) { snprintf(s, sizeof(s), "layout(constant_id = %d) const bool %s = false;\n", i, k_option[i]); add(&t, s); }
    snprintf(s, sizeof(s), "layout(constant_id = %d) const int RT_STEPS = 420;\n", NR_FX_RT_STEPS_ID);
    add(&t, s);
    if (prog == NR_FXP_LIGHT) add(&t, k_light);
    add_ifs(&t, k_fx_lib);
    if (prog == NR_FXP_LIGHT || prog == NR_FXP_SSR || prog == NR_FXP_FOG || prog == NR_FXP_AIR || prog == NR_FXP_FINAL) add_ifs(&t, k_fx_noise);
    if (prog == NR_FXP_SSR || prog == NR_FXP_AIR || prog == NR_FXP_PROBESKY) add_ifs(&t, k_fx_env);
    if (prog == NR_FXP_SSR) add_ifs(&t, k_fx_probelib);
    if (nr_fx_can_trace(prog)) add_ifs(&t, k_fx_rtlib);
    if (prog == NR_FXP_LIGHT || prog == NR_FXP_FOG) add_ifs(&t, k_fx_shadowlib);
    add_ifs(&t, k_body[prog]);
    add(&t, k_end_glsl);
    if (t.bad) { free(t.p); return NULL; }
    return t.p;
}

char *nr_fx_source(int language, int prog, const nr_scene_settings *s)
{
    text t;
    u32 f;
    int i;
    if (prog < 0 || prog >= NR_FXP_COUNT) return NULL;
    if (language == NR_FXL_VK || language == NR_FXL_VKRQ) return vk_source(prog, language == NR_FXL_VKRQ);
    memset(&t, 0, sizeof(t));
    if (language == NR_FXL_GLSL) { add(&t, "#version 330 core\n"); add(&t, k_macros_glsl); add(&t, k_pro_glsl); }
    else add(&t, language == NR_FXL_SM3 ? k_pro_sm3 : k_pro_sm4);
    if (language == NR_FXL_SM6) add(&t, "#define DXR 1\n");
    f = nr_fx_flags(prog, s);
    for (i = 0; i < NR_FX_FLAGS; i++) if (f >> i & 1u) { add(&t, "#define "); add(&t, k_option[i]); add(&t, " 1\n"); }
    if (prog == NR_FXP_LIGHT) add(&t, f >> O_REFL & 1u ? "#define REFL_CAR 0.045\n#define REFL_GLASS 0.07\n#define REFL_RIM 0.42\n" : "#define REFL_CAR 0.045\n#define REFL_GLASS 0.0\n#define REFL_RIM 0.55\n");
    if (traces(s, prog) && language != NR_FXL_SM6) { char d[40]; snprintf(d, sizeof(d), "#define RT_STEPS %d\n", rt_steps(s)); add(&t, d); }
    add(&t, k_fx_lib);
    if (prog == NR_FXP_LIGHT || prog == NR_FXP_SSR || prog == NR_FXP_FOG || prog == NR_FXP_AIR || prog == NR_FXP_FINAL) add(&t, k_fx_noise);
    if (prog == NR_FXP_SSR || prog == NR_FXP_AIR || prog == NR_FXP_PROBESKY) add(&t, k_fx_env);
    if (prog == NR_FXP_SSR && s->probes) add(&t, k_fx_probelib);
    if (traces(s, prog)) add(&t, k_fx_rtlib);
    if (prog == NR_FXP_LIGHT || prog == NR_FXP_FOG) add(&t, k_fx_shadowlib);
    add(&t, k_body[prog]);
    add(&t, language == NR_FXL_GLSL ? k_end_glsl : language == NR_FXL_SM3 ? k_end_sm3 : k_end_sm4);
    if (t.bad) { free(t.p); return NULL; }
    return t.p;
}

const char *nr_fx_dxr_vs(void) { return k_fx_dxrvs; }

/* ------------------------------------------------------------- setup */

static u32 g_epoch;
void nr_fx_restart(void) { g_epoch++; }

/* what is known of the frames before: as in a new one */
static void forget(nr_fx *fx)
{
    memset(fx->sl, 0, sizeof(fx->sl));
    fx->count = 0;
    fx->frame = 0;
    memset(fx->last, 0, sizeof(fx->last));
    memset(fx->hist, 0, sizeof(fx->hist));
    memset(fx->expo, 0, sizeof(fx->expo));
    fx->expo_ok[0] = fx->expo_ok[1] = false;
    memset(fx->rays_ok, 0, sizeof(fx->rays_ok));
    fx->last_w = fx->last_h = 0;
    fx->jx = fx->jy = 0.0f;
    memset(fx->seq, 0, sizeof(fx->seq));
    memset(fx->shown, 0, sizeof(fx->shown));
    memset(fx->hud_s, 0, sizeof(fx->hud_s));
    fx->out_w = fx->out_h = 0;
    memset(fx->lit, 0, sizeof(fx->lit));
    fx->zenith[0] = 0.10f; fx->zenith[1] = 0.22f; fx->zenith[2] = 0.50f;
    fx->horizon[0] = 0.42f; fx->horizon[1] = 0.50f; fx->horizon[2] = 0.62f;
    fx->shake_v = fx->shake_hit = fx->last_speed = 0.0f;
    fx->t = 0.0;
    memset(fx->cs, 0, sizeof(fx->cs));
    fx->cs_lane = 0;
    memset(fx->org, 0, sizeof(fx->org));
    memset(fx->probe_at, 0, sizeof(fx->probe_at));
    memset(fx->probe_mid, 0, sizeof(fx->probe_mid));
    fx->probe_next = fx->probe_done = fx->probe_player = 0;
    nr_rtgeo_clear(&fx->rt);
    fx->epoch = g_epoch;
}

nr_fx *nr_fx_new(const nr_fx_ops *ops)
{
    nr_fx *fx = (nr_fx *)calloc(1, sizeof(*fx));
    const char *e = getenv("NR_SCENE_DEBUG");
    if (!fx) return NULL;
    fx->vn = (vnormal *)calloc(NORMAL_SLOTS, sizeof(vnormal));
    if (!fx->vn) { free(fx); return NULL; }
    fx->o = *ops;
    fx->debug = e ? atoi(e) : 0;
    forget(fx);
    return fx;
}

void nr_fx_free(nr_fx *fx)
{
    if (!fx) return;
    if (fx->drawn)
        NR_INFO("video", "scene effects: %llu frames, %.2f ms of CPU per frame (%.2f ms of them for the shadow maps)", (unsigned long long)fx->drawn,
                (double)fx->ns / 1e6 / (double)fx->drawn, (double)fx->ns_shadows / 1e6 / (double)fx->drawn);
    free(fx->v); free(fx->pv); free(fx->vn); free(fx->tv); free(fx->late_list);
    nr_rtgeo_free(&fx->rt);
    free(fx);
}

bool nr_fx_sanitize(nr_gfx_settings *s, const char *renderer, char *why, size_t n)
{
    if (!nr_scene_active(&s->scene) || nr_strcasecmp(renderer, "software") != 0) return false;
    snprintf(why, n, "the software renderer does not run them (choose OpenGL, Vulkan or Direct3D)");
    nr_scene_preset(&s->scene, NR_SC_PRESET_OFF);
    s->scene.weather = NR_SC_WX_CLEAR;
    s->scene.clouds = 0.0f;
    s->scene.sky[0] = s->scene.lut[0] = 0;
    s->scene.dynamic_resolution = false;
    return true;
}

static bool make_noise(nr_fx *fx)
{
    /* 256 x 256; the last row and column repeat the first (period 255) */
    u32 *px = (u32 *)malloc(256 * 256 * 4), h = 0x9E3779B9u;
    int x, y;
    if (!px) return false;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            h ^= h << 13; h ^= h >> 17; h ^= h << 5;
            px[y * 256 + x] = h * 2654435761u;
        }
    for (y = 0; y < 256; y++) px[y * 256 + 255] = px[y * 256];
    memcpy(px + 255 * 256, px, 256 * 4);
    if (fx->o.texture(fx->o.ctx, NR_FXT_NOISE, 256, 256, NR_FXF_RGBA8, false)) {
        fx->o.upload(fx->o.ctx, NR_FXT_NOISE, 256, 256, NR_FXF_RGBA8, px);
        free(px);
        return true;
    }
    free(px);
    return false;
}

/* panorama: 1024 x 512, and below it a blurred copy (256 x 128) for rough
 * reflections; the sky colours for the ambient light come from it too */
#define ENV_W 1024
#define ENV_H 512
static bool load_sky(nr_fx *fx, const char *path)
{
    u8 *d = NULL;
    char err[200] = "";
    long n = nr_read_file_limited(path, &d, 256u * 1024u * 1024u);
    float *im = NULL, *a = NULL;
    u16 *px = NULL;
    int w = 0, h = 0, x, y, c;
    bool ok = false;
    double sum = 0, wsum = 0, zen[3] = { 0 }, hor[3] = { 0 }, zw = 0, hw = 0;
    float scale;
    if (n <= 0) { NR_WARN("video", "scene.sky: cannot read %s", path); free(d); return false; }
    im = nr_hdr_read(d, (size_t)n, &w, &h, err, sizeof(err));
    free(d);
    if (!im) { NR_WARN("video", "scene.sky: %s: %s", path, err); return false; }
    a = (float *)calloc(ENV_W * ENV_H * 3, sizeof(float));
    px = (u16 *)calloc(ENV_W * (ENV_H + ENV_H / 4), 8);
    if (!a || !px) goto done;
    for (y = 0; y < ENV_H; y++)
        for (x = 0; x < ENV_W; x++) {
            /* box of source pixels (or the nearest one) */
            int x0 = (int)((long long)x * w / ENV_W), x1 = (int)((long long)(x + 1) * w / ENV_W), y0 = (int)((long long)y * h / ENV_H), y1 = (int)((long long)(y + 1) * h / ENV_H), i, j;
            float s[3] = { 0, 0, 0 };
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            for (j = y0; j < y1; j++) for (i = x0; i < x1; i++) for (c = 0; c < 3; c++) s[c] += im[((size_t)j * (size_t)w + (size_t)i) * 3 + (size_t)c];
            for (c = 0; c < 3; c++) a[(y * ENV_W + x) * 3 + c] = s[c] / (float)((x1 - x0) * (y1 - y0));
            if (y < ENV_H / 2) {
                float *q = a + (y * ENV_W + x) * 3, el = cosf(((float)y + 0.5f) / ENV_H * PI_F), wt = sinf(((float)y + 0.5f) / ENV_H * PI_F);
                float l = q[0] * 0.2126f + q[1] * 0.7152f + q[2] * 0.0722f;
                if (l > 4.0f) l = 4.0f;                 /* the sun does not set the exposure */
                sum += (double)(l * wt); wsum += (double)wt;
                if (el > 0.5f) { for (c = 0; c < 3; c++) zen[c] += (double)((q[c] < 4.0f ? q[c] : 4.0f) * wt); zw += (double)wt; }
                else if (el < 0.2f) { for (c = 0; c < 3; c++) hor[c] += (double)((q[c] < 4.0f ? q[c] : 4.0f) * wt); hw += (double)wt; }
            }
        }
    scale = sum > 0 ? (float)(0.42 / (sum / wsum)) : 1.0f;    /* as bright as the game's daylight sky */
    for (c = 0; c < 3; c++) {
        if (zw > 0) fx->zenith[c] = (float)(zen[c] / zw) * scale;
        if (hw > 0) fx->horizon[c] = (float)(hor[c] / hw) * scale;
    }
    for (y = 0; y < ENV_H; y++)
        for (x = 0; x < ENV_W; x++) {
            u16 *q = px + (y * ENV_W + x) * 4;
            for (c = 0; c < 3; c++) { float v = a[(y * ENV_W + x) * 3 + c] * scale; q[c] = nr_half(v < 60.0f ? v : 60.0f); }
            q[3] = nr_half(1.0f);
        }
    for (y = 0; y < ENV_H / 4; y++)
        for (x = 0; x < ENV_W / 4; x++) {
            u16 *q = px + ((ENV_H + y) * ENV_W + x) * 4;
            float s[3] = { 0, 0, 0 }, ws = 0;
            int i, j;
            for (j = -8; j <= 8; j += 2) for (i = -8; i <= 8; i += 2) {
                int sx = ((x + i) * 4 + 2 + ENV_W * 2) % ENV_W, sy = (y + j) * 4 + 2;
                float k = expf(-(float)(i * i + j * j) / 40.0f);
                if (sy < 0) sy = 0;
                if (sy >= ENV_H) sy = ENV_H - 1;
                for (c = 0; c < 3; c++) { float v = a[(sy * ENV_W + sx) * 3 + c] * scale; s[c] += (v < 8.0f ? v : 8.0f) * k; }
                ws += k;
            }
            for (c = 0; c < 3; c++) q[c] = nr_half(s[c] / ws);
            q[3] = nr_half(1.0f);
        }
    if (fx->o.texture(fx->o.ctx, NR_FXT_ENV, ENV_W, ENV_H + ENV_H / 4, NR_FXF_RGBA16F, false)) {
        fx->o.upload(fx->o.ctx, NR_FXT_ENV, ENV_W, ENV_H + ENV_H / 4, NR_FXF_RGBA16F, px);
        ok = true;
        NR_INFO("video", "sky panorama: %s (%d x %d)", path, w, h);
    }
done:
    if (!ok) NR_WARN("video", "scene.sky: %s cannot be used (memory)", path);
    free(im); free(a); free(px);
    return ok;
}

static bool load_lut(nr_fx *fx, const char *path)
{
    u8 *d = NULL;
    char err[200] = "";
    long n = nr_read_file_limited(path, &d, 32u * 1024u * 1024u);
    float *t;
    u32 *px;
    int sz = 0, r, g, b, c;
    bool ok = false;
    if (n <= 0) { NR_WARN("video", "scene.lut: cannot read %s", path); free(d); return false; }
    t = nr_cube_read((const char *)d, (size_t)n, &sz, fx->lut_lo, fx->lut_hi, err, sizeof(err));
    free(d);
    if (!t) { NR_WARN("video", "scene.lut: %s: %s", path, err); return false; }
    px = (u32 *)malloc((size_t)sz * (size_t)sz * (size_t)sz * 4);
    if (px) {
        for (b = 0; b < sz; b++) for (g = 0; g < sz; g++) for (r = 0; r < sz; r++) {
            const float *q = t + ((size_t)(b * sz + g) * (size_t)sz + (size_t)r) * 3;
            u32 v = 0xFF000000u;
            for (c = 0; c < 3; c++) { float f = q[c] > 0.0f ? (q[c] < 1.0f ? q[c] : 1.0f) : 0.0f; v |= (u32)(f * 255.0f + 0.5f) << (8 * c); }
            px[(size_t)g * (size_t)(sz * sz) + (size_t)(b * sz + r)] = v;
        }
        if (fx->o.texture(fx->o.ctx, NR_FXT_LUT, sz * sz, sz, NR_FXF_RGBA8, false)) {
            fx->o.upload(fx->o.ctx, NR_FXT_LUT, sz * sz, sz, NR_FXF_RGBA8, px);
            fx->lut_n = sz;
            ok = true;
            NR_INFO("video", "colour table: %s (%d x %d x %d)", path, sz, sz, sz);
        }
    }
    free(px); free(t);
    return ok;
}

/* the parts of the settings that change the programs or the loaded files */
static bool same_build(const nr_scene_settings *a, const nr_scene_settings *b)
{
    int p;
    if (strcmp(a->sky, b->sky) != 0 || strcmp(a->lut, b->lut) != 0) return false;
    for (p = 0; p < NR_FXP_COUNT; p++) {
        char *x, *y;
        bool eq;
        if (wants(a, p) != wants(b, p)) return false;
        if (!wants(a, p)) continue;
        x = nr_fx_source(NR_FXL_GLSL, p, a);
        y = nr_fx_source(NR_FXL_GLSL, p, b);
        eq = x && y && strcmp(x, y) == 0;
        free(x); free(y);
        if (!eq) return false;
    }
    return true;
}

void nr_fx_configure(nr_fx *fx, const nr_gfx_settings *s)
{
    int p, n = 0;
    char err[900];
    if (!fx) return;
    fx->s = *s;
    memset(fx->hist_ok, 0, sizeof(fx->hist_ok));
    fx->sl[0].valid = fx->sl[1].valid = false;
    memset(fx->cs_ok, 0, sizeof(fx->cs_ok));
    fx->probe_done = 0;
    if (fx->o.language == NR_FXL_SM3 && has_rays(&s->scene)) {
        /* the shaders of this API have no integers */
        if (!fx->rt_told) NR_WARN("video", "ray tracing needs Direct3D 10 or later, or OpenGL: turned off");
        fx->rt_told = true;
        fx->s.scene.rt_reflections = fx->s.scene.rt_shadows = fx->s.scene.rt_light = false;
    }
    fx->layer = fx->s.scene.hud_apart = nr_gfx_hud_apart(s);
    fx->up = fx->s.scene.upscale = s->upscaler != GFX_UPSCALER_OFF && s->upscale_out > 0.0f && fx->o.upscale != NULL;
    if (fx->up) fx->s.scene.taa = NR_SC_TAA_OFF;      /* the upscaler does its work */
    s = &fx->s;
    if (!nr_scene_active(&s->scene) && !fx->layer && !fx->up) { fx->ready = fx->built_once = false; return; }      /* built again when they come back */
    if (fx->built_once && same_build(&fx->built, &s->scene) && (!has_rays(&s->scene) || fx->built.rt_dxr == s->scene.rt_dxr)) return;
    fx->built = s->scene;
    fx->built_once = true;
    fx->ready = true;
    fx->dxr = false;
    for (p = 0; p < NR_FXP_COUNT; p++) {
        char *src;
        bool ok;
        fx->prog[p] = false;
        if (!wants(&s->scene, p) && !(p == NR_FXP_DEBUG && fx->debug)) continue;
        err[0] = 0;
        if (fx->o.program_vk) {
            const u32 f = nr_fx_flags(p, &s->scene);
            const bool card = fx->o.rays && s->scene.rt_dxr && traces(&s->scene, p);
            ok = card && fx->o.program_vk(fx->o.ctx, p, true, f, rt_steps(&s->scene), err, sizeof(err));
            if (card && !ok) NR_WARN("video", "scene effects: program '%s' without the ray tracing of the card: %s", k_prog_name[p], err);
            if (ok) fx->dxr = true;
            else { err[0] = 0; ok = fx->o.program_vk(fx->o.ctx, p, false, f, rt_steps(&s->scene), err, sizeof(err)); }
            goto built;
        }
        if (fx->o.program_dxr && s->scene.rt_dxr && traces(&s->scene, p)) {
            src = nr_fx_source(NR_FXL_SM6, p, &s->scene);
            ok = src && fx->o.program_dxr(fx->o.ctx, p, src, err, sizeof(err));
            free(src);
            if (ok) { fx->prog[p] = fx->dxr = true; n++; continue; }
            NR_WARN("video", "scene effects: program '%s' without the ray tracing of the card: %s", k_prog_name[p], err[0] ? err : "out of memory");
            err[0] = 0;
        }
        src = nr_fx_source(fx->o.language, p, &s->scene);
        ok = src && fx->o.program(fx->o.ctx, p, src, err, sizeof(err));
        free(src);
    built:
        if (!ok) {
            NR_WARN("video", "scene effects: program '%s' not available: %s", k_prog_name[p], err[0] ? err : "out of memory");
            if (p == NR_FXP_LIGHT || p == NR_FXP_FINAL || p == NR_FXP_SHOW || p == NR_FXP_EFFECT || p == NR_FXP_COPY || p == NR_FXP_RESOLVE) { fx->ready = false; break; }
            if (p == NR_FXP_HUD || p == NR_FXP_FILL) fx->layer = false;
            if ((p >= NR_FXP_UPC && p <= NR_FXP_UPO) || p == NR_FXP_UPB) fx->up = false;
            continue;
        }
        fx->prog[p] = true;
        n++;
    }
    if (fx->ready && !fx->noise_ok) fx->noise_ok = make_noise(fx);
    if (fx->ready && !fx->noise_ok) fx->ready = false;
    fx->env_ok = fx->ready && s->scene.sky[0] && load_sky(fx, s->scene.sky);
    fx->lut_ok = fx->ready && s->scene.lut[0] && fx->prog[NR_FXP_LUT] && load_lut(fx, s->scene.lut);
    if (!nr_scene_active(&s->scene)) { if (fx->ready) NR_DBG("video", "HUD drawn apart from the picture: %d programs", n); }
    else if (fx->ready) NR_INFO("video", "scene effects ready: %d programs%s", n, !has_rays(&s->scene) ? "" : fx->dxr ? ", rays traced by the card" : ", rays traced by shaders");
    else NR_WARN("video", "scene effects not used");
}

bool nr_fx_active(const nr_fx *fx) { return fx && fx->ready; }

void nr_fx_reset(nr_fx *fx)
{
    if (!fx) return;
    if (fx->epoch != g_epoch) forget(fx);
    fx->sl[0].valid = fx->sl[1].valid = false;
    memset(fx->hist_ok, 0, sizeof(fx->hist_ok));
    memset(fx->rays_ok, 0, sizeof(fx->rays_ok));
    memset(fx->last_ok, 0, sizeof(fx->last_ok));
    fx->sky_seen = false;
    memset(fx->cs_ok, 0, sizeof(fx->cs_ok));
}

/* ------------------------------------------------------------- geometry */

static bool room(nr_fx *fx, int n)
{
    if (fx->n + n > fx->cap) {
        int nc = fx->cap ? fx->cap * 2 : 12288;
        nr_gvtx *a, *b;
        while (nc < fx->n + n) nc *= 2;
        a = (nr_gvtx *)realloc(fx->v, (size_t)nc * sizeof(nr_gvtx));
        if (a) fx->v = a;
        b = (nr_gvtx *)realloc(fx->pv, (size_t)nc * sizeof(nr_gvtx));
        if (b) fx->pv = b;
        if (!a || !b) return false;
        fx->cap = nc;
    }
    return true;
}

static vnormal *normal_slot(nr_fx *fx, const float *p, bool make)
{
    u32 h[3], s, i;
    memcpy(h, p, 12);
    s = (h[0] * 0x8DA6B343u) ^ (h[1] * 0xD8163841u) ^ (h[2] * 0xCB1AB31Fu);
    s ^= s >> 15;
    for (i = 0; i < 16; i++) {
        vnormal *v = &fx->vn[(s + i) & (NORMAL_SLOTS - 1)];
        if (v->stamp != fx->stamp) {
            if (!make) return NULL;
            v->stamp = fx->stamp;
            memcpy(v->key, p, 12);
            v->n[0] = v->n[1] = v->n[2] = 0.0f;
            return v;
        }
        if (memcmp(v->key, p, 12) == 0) return v;
    }
    return NULL;
}

/* normal of a triangle turned to the camera, times twice its area */
static bool face_normal(const nr_rscene *c, float n[3])
{
    float a[3], b[3], m[3];
    int k;
    for (k = 0; k < 3; k++) { a[k] = c->vp[1][k] - c->vp[0][k]; b[k] = c->vp[2][k] - c->vp[0][k]; m[k] = c->vp[0][k] + c->vp[1][k] + c->vp[2][k]; }
    cross3(a, b, n);
    if (dot3(n, n) < 1e-6f) return false;
    if (dot3(n, m) > 0.0f) for (k = 0; k < 3; k++) n[k] = -n[k];
    return true;
}

static bool in_scene(const nr_rlist *l, const nr_rcmd *c)
{
    return l->sc && c->type == R_TRI && (c->flags & RF_PROJECTED) && nr_rlist_scene(l, c)->view < l->nview && c->v[0].fw > 0.0f && c->v[1].fw > 0.0f && c->v[2].fw > 0.0f;
}

/* where a point of the view was in the view of the frame before, for the
 * world (obj < 0) or for an object that moved by itself */
static void make_move(const nr_scene_view *v, const nr_scene_view *p, const nr_scene_obj *o, const nr_scene_obj *q, move *m)
{
    float r[9], d[3], t[3];
    int i, j, k;
    /* r: world now -> world before for the object (identity for the world) */
    for (i = 0; i < 9; i++) r[i] = i % 4 == 0 ? 1.0f : 0.0f;
    if (o) for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { r[i * 3 + j] = 0; for (k = 0; k < 3; k++) r[i * 3 + j] += q->rot[i * 3 + k] * o->rot[j * 3 + k]; }
    /* a = Rp * r * Rv^T */
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            float x[3];
            for (k = 0; k < 3; k++) x[k] = r[k * 3] * v->rot[j * 3] + r[k * 3 + 1] * v->rot[j * 3 + 1] + r[k * 3 + 2] * v->rot[j * 3 + 2];
            m->a[i * 3 + j] = dot3(p->rot + i * 3, x);
        }
    /* b = Rp * (r * (cam - o) + q - camp) */
    if (o) {
        for (k = 0; k < 3; k++) d[k] = (float)(v->cam[k] - o->pos[k]);
        for (k = 0; k < 3; k++) t[k] = dot3(r + k * 3, d) + (float)(q->pos[k] - p->cam[k]);
    } else for (k = 0; k < 3; k++) t[k] = (float)(v->cam[k] - p->cam[k]);
    for (k = 0; k < 3; k++) m->b[k] = dot3(p->rot + k * 3, t);
    m->ok = true;
}

/* another shot: the camera jumped, or looks elsewhere at once */
static bool another_shot(const nr_scene_view *v, const nr_scene_view *p)
{
    double d = 0;
    int i;
    for (i = 0; i < 3; i++) d += (v->cam[i] - p->cam[i]) * (v->cam[i] - p->cam[i]);
    return d > 12.0 * 12.0 || dot3(v->rot + 6, p->rot + 6) < 0.5f;
}

static void moves(const nr_fx *fx, const nr_scene_view *v, int lane, move *world, move *sky, move obj[NR_SCENE_OBJS])
{
    const nr_scene_view *p = &fx->last[lane];
    int i, j;
    memset(world, 0, sizeof(*world));
    memset(sky, 0, sizeof(*sky));
    memset(obj, 0, sizeof(move) * NR_SCENE_OBJS);
    if (!fx->last_ok[lane]) return;      /* also after a jump of the camera (another shot) */
    make_move(v, p, NULL, NULL, world);
    *sky = *world;
    sky->b[0] = sky->b[1] = sky->b[2] = 0.0f;
    for (i = 0; i < v->nobj; i++)
        for (j = 0; j < p->nobj; j++)
            if (p->obj[j].id == v->obj[i].id) {
                double d = 0;
                int k;
                for (k = 0; k < 3; k++) d += (v->obj[i].pos[k] - p->obj[j].pos[k]) * (v->obj[i].pos[k] - p->obj[j].pos[k]);
                if (d < 100.0 && v->obj[i].drawn && p->obj[j].drawn) {
                    /* the matrices the game drew it with (it rounds the place) */
                    const nr_scene_obj *a = &v->obj[i], *b = &p->obj[j];
                    move *m = &obj[i];
                    int r, c;
                    for (r = 0; r < 3; r++) for (c = 0; c < 3; c++) m->a[r * 3 + c] = dot3(b->vrot + r * 3, a->vrot + c * 3);
                    for (r = 0; r < 3; r++) m->b[r] = b->vpos[r] - dot3(m->a + r * 3, a->vpos);
                    m->ok = true;
                } else if (d < 100.0) make_move(v, p, &v->obj[i], &p->obj[j], &obj[i]);
                break;
            }
}

static void set4(float *k, float a, float b, float c, float d) { k[0] = a; k[1] = b; k[2] = c; k[3] = d; }

/* one pass over the view's part of a w x h target */
static void run(nr_fx *fx, int prog, int out, int w, int h, const float uv[4], int n, const int *in)
{
    int rc[4];
    set4(fx->k[0], (float)w, (float)h, 1.0f / (float)w, 1.0f / (float)h);
    rc[0] = (int)floorf(uv[0] * (float)w + 0.01f); rc[1] = (int)floorf(uv[1] * (float)h + 0.01f);
    rc[2] = (int)ceilf(uv[2] * (float)w - 0.01f); rc[3] = (int)ceilf(uv[3] * (float)h - 0.01f);
    if (rc[2] > w) rc[2] = w;
    if (rc[3] > h) rc[3] = h;
    if (rc[0] >= rc[2] || rc[1] >= rc[3]) return;
    fx->o.pass(fx->o.ctx, prog, out, in, n, (const float (*)[4])fx->k, rc);
}

/* z: NR_FXD_DEPTH, NR_FXD_TEST or 0 */
static void flush_scene(nr_fx *fx, int sl, const int sc[4], int z)
{
    if (fx->n) {
        fx->o.prims(fx->o.ctx, NR_FXD_SCENE | z, NR_FXT_GBUF0 + sl, fx->v, fx->n, 0, 0, sc);
        /* what lost in the first picture loses here too: the depth is there */
        fx->o.prims(fx->o.ctx, NR_FXD_SCENE | (z ? NR_FXD_TEST : 0), NR_FXT_PREV0 + sl, fx->pv, fx->n, 0, 0, sc);
    }
    fx->n = 0;
}


static void scene_vertex(const nr_gvtx *t, const float p[3], const float n[3], float id, const move *mv, float baked, nr_gvtx *g, nr_gvtx *h);

#define CHUNK 512u     /* triangles of our own geometry made by one thread at a time */

/* a piece of nr_rlist.x turned into vertices: of the picture (h NULL) or of
 * the scene buffer */
typedef struct {
    nr_fx *fx;
    const nr_rlist *l;
    const slot *sl;
    u32 from, to;
    int sx, sy;
    nr_gvtx *g, *h;
    const move *world, *obj;      /* of the view */
    const float *light;           /* baked light on each object, NULL: none */
} xwork;

static void xpiece(void *ctx, int job)
{
    const xwork *q = (const xwork *)ctx;
    const nr_rlist *l = q->l;
    u32 i = q->from + (u32)job * CHUNK, end = i + CHUNK < q->to ? i + CHUNK : q->to;
    int k, j;
    for (; i < end; i++) {
        const nr_xtri *x = &l->x[i];
        const nr_scene_view *v = &l->view[x->view];
        nr_gvtx t[3], *g = q->g + (i - q->from) * 3, *h = q->h ? q->h + (i - q->from) * 3 : NULL;
        const move *mv = q->world;
        float id = 1.0f + 8.0f * (float)x->mat, light = -1.0f;
        nr_gpu_xtriangle(l, x, &q->fx->s, q->sx, q->sy, q->fx->jx, q->fx->jy, q->h ? t : g);
        if (!q->h) {
            for (k = 0; k < 3; k++) { g[k].x -= (float)(q->sl->x * q->sx); g[k].y -= (float)(q->sl->y * q->sy); }
            continue;
        }
        if (x->obj >= NR_SOBJ_FIRST && x->obj < NR_SOBJ_FIRST + v->nobj) {
            int o = x->obj - NR_SOBJ_FIRST;
            id = v->obj[o].car && !x->mat ? 3.0f : 2.0f;
            if (q->obj[o].ok) mv = &q->obj[o];
            light = q->light ? q->light[o] : 1.0f;
        } else if (x->obj == NR_SOBJ_OTHER) { id = 2.0f; light = 1.0f; }
        for (k = 0; k < 3; k++) {
            const nr_xvtx *p = &x->v[k];
            /* the scene buffer keeps the rise beside the class (scenefx.fx) */
            const float up = clampf(p->rise / UPM, -0.5f, 0.5f) * 0.9f;
            float d[3];
            t[k].x -= (float)(q->sl->x * q->sx); t[k].y -= (float)(q->sl->y * q->sy);
            for (j = 0; j < 3; j++) d[j] = p->p[j] / UPM;
            scene_vertex(&t[k], d, p->n, id + up, mv, light < 0.0f ? p->sky : light, &g[k], &h[k]);
        }
    }
}

static void xmake(xwork *q)
{
    int jobs = (int)((q->to - q->from + CHUNK - 1) / CHUNK);
    nr_pool_run(q->l->pool, jobs, xpiece, q);
}

/* a primitive that has no depth of its own takes the one of the 3D drawn
 * just before it: the console draws from back to front */
static void flat_depth(nr_gvtx *t, int n, float z, float pull)
{
    int k;
    for (k = 0; k < n; k++) { t[k].pad0 = z > NR_GV_NEAR ? z : NR_GV_NEAR; t[k].pad1 = NR_GV_NEAR / pull; }
}

static float mean_z(const nr_rcmd *c) { return (c->v[0].fw + c->v[1].fw + c->v[2].fw) / 3.0f; }

/* one vertex of the scene buffer and of the picture of earlier places */
static void scene_vertex(const nr_gvtx *t, const float p[3], const float n[3], float id, const move *mv, float baked, nr_gvtx *g, nr_gvtx *h)
{
    float q[3] = { 0, 0, 0 };
    int j;
    *g = *t;
    *h = *t;
    g->r = p[2]; g->g = n[0]; g->b = n[1]; g->a = id;
    if (mv->ok) for (j = 0; j < 3; j++) q[j] = dot3(mv->a + j * 3, p) + mv->b[j];
    h->r = q[0]; h->g = q[1]; h->b = q[2]; h->a = baked;
}

static float baked_at(const nr_scene_view *v, const float p[3], const float n[3])
{
    double w[3];
    float f[3], wn[3], b;
    int j;
    to_world(v, p, f);
    to_world(v, n, wn);
    for (j = 0; j < 3; j++) w[j] = v->cam[j] + (double)f[j];
    b = g_probe(g_probe_user, w, wn);
    return b < 0.0f ? 1.0f : 0.02f + 0.98f * b;
}

/* an object takes the light of its place, in steps of 1.5 m */
static float baked_object(const nr_scene_view *v, int o)
{
    static const float up[3] = { 0, 1, 0 };
    double w[3];
    float b;
    int j;
    for (j = 0; j < 3; j++) w[j] = floor(v->obj[o].pos[j] / 1.5) * 1.5 + 0.8;
    b = g_probe(g_probe_user, w, up);
    return b < 0.0f ? 1.0f : 0.02f + 0.98f * b;
}

/* the same for all objects of a view, on its way from the one of the picture
 * before: from place to place it changes in steps */
static void baked_objects(nr_fx *fx, const nr_scene_view *v, float o[NR_SCENE_OBJS])
{
    const int pl = v->player & 1;
    int i, j;
    for (i = 0; i < v->nobj; i++) {
        o[i] = baked_object(v, i);
        for (j = 0; fx->last_ok[pl] && j < NR_SCENE_OBJS; j++) if (fx->lit[pl][j].id == v->obj[i].id + 1u) { o[i] = fx->lit[pl][j].light + (o[i] - fx->lit[pl][j].light) * 0.2f; break; }
    }
    for (i = 0; i < NR_SCENE_OBJS; i++) { fx->lit[pl][i].id = i < v->nobj ? v->obj[i].id + 1u : 0; fx->lit[pl][i].light = i < v->nobj ? o[i] : 1.0f; }
}

/* where a view draws, in pixels of a target S times the display buffer */
static bool clip_rect(const slot *sl, int x1, int y1, int x2, int y2, int sx, int sy, int o[4])
{
    o[0] = (x1 - sl->x) * sx; o[1] = (y1 - sl->y) * sy;
    o[2] = (x2 + 1 - sl->x) * sx; o[3] = (y2 + 1 - sl->y) * sy;
    if (o[0] < 0) o[0] = 0;
    if (o[1] < 0) o[1] = 0;
    if (o[2] > sl->w * sx) o[2] = sl->w * sx;
    if (o[3] > sl->h * sy) o[3] = sl->h * sy;
    return o[0] < o[2] && o[1] < o[3];
}

/* the scene buffer and the positions of the frame before */
static void draw_scene_buffer(nr_fx *fx, const nr_rlist *l, int si)
{
    const slot *sl = &fx->sl[si];
    move world[2], sky[2], (*obj)[NR_SCENE_OBJS];
    int sc[4] = { 0, 0, 0, 0 }, S = fx->s.internal_scale, m, k, z = 0;
    float zero[4] = { 0, 0, 0, 0 }, last_z = 1e6f, olight[2][NR_SCENE_OBJS];
    bool seen3d = false, depth = l->depth && fx->o.depth(fx->o.ctx, NR_FXZ_SCENE, fx->gw, fx->gh);
    const bool bake = g_probe && fx->s.scene.baked_light;
    u32 i;
    obj = (move (*)[NR_SCENE_OBJS])malloc(sizeof(move) * 2 * NR_SCENE_OBJS);
    fx->o.clear(fx->o.ctx, NR_FXT_GBUF0 + si, zero);
    fx->o.clear(fx->o.ctx, NR_FXT_PREV0 + si, zero);
    if (!obj) return;
    for (m = 0; m < l->nview; m++) {
        moves(fx, &l->view[m], fx->lane[m], &world[m], &sky[m], obj[m]);
        if (bake) baked_objects(fx, &l->view[m], olight[m]);
    }
    /* smooth normals: the faces around each vertex */
    fx->stamp++;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        float n[3];
        if (!in_scene(l, c) || l->sc[i].obj == NR_SOBJ_SKY || (depth && l->sc[i].ours) || !face_normal(&l->sc[i], n)) continue;
        for (k = 0; k < 3; k++) {
            vnormal *vn = normal_slot(fx, l->sc[i].vp[k], true);
            if (vn) { vn->n[0] += n[0]; vn->n[1] += n[1]; vn->n[2] += n[2]; }
        }
    }
    fx->n = 0;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        nr_gvtx t[3];
        int s2[4], want;
        bool scene;
        if (c->type != R_TRI) continue;
        scene = in_scene(l, c);
        seen3d = seen3d || scene;
        if (scene && l->sc[i].obj != NR_SOBJ_SKY) last_z = mean_z(c);
        if (depth && scene && l->sc[i].ours) continue;
        if ((c->flags & RF_SEMI) && !(c->flags & RF_TEXTURED)) continue;   /* glass, shadows: the surface behind stays */
        if (!clip_rect(sl, c->clip_x1, c->clip_y1, c->clip_x2, c->clip_y2, S, S, s2)) continue;
        want = !depth || !seen3d || (scene && l->sc[i].obj == NR_SOBJ_SKY) ? 0 : scene ? NR_FXD_DEPTH : NR_FXD_TEST;
        if (fx->n && (want != z || memcmp(s2, sc, sizeof(sc)) != 0)) flush_scene(fx, si, sc, z);
        z = want;
        memcpy(sc, s2, sizeof(sc));
        nr_gpu_triangle(c, &fx->s, S, S, fx->jx, fx->jy, t);
        for (k = 0; k < 3; k++) { t[k].x -= (float)(sl->x * S); t[k].y -= (float)(sl->y * S); if (z) t[k].pad1 = NR_GV_NEAR; }
        if (z == NR_FXD_TEST) flat_depth(t, 3, last_z, 0.97f);
        if (!room(fx, 3)) break;
        if (scene) {
            const nr_rscene *s = &l->sc[i];
            const nr_scene_view *v = &l->view[s->view];
            const move *mv = &world[s->view];
            float n[3] = { 0, 0, -1 }, id = 1.0f, obj_light = 1.0f;
            bool flat = !face_normal(s, n) || !norm3(n), back = s->obj == NR_SOBJ_SKY;
            if (back) {
                id = 4.0f + ((c->flags & RF_TEXTURED) ? 8.0f : 0.0f);
                mv = &sky[s->view];
            } else if (s->obj >= NR_SOBJ_FIRST && s->obj < NR_SOBJ_FIRST + v->nobj) {
                int o = s->obj - NR_SOBJ_FIRST;
                id = v->obj[o].car ? 3.0f : 2.0f;
                if (obj[s->view][o].ok) mv = &obj[s->view][o];
                if (bake) obj_light = olight[s->view][o];
            } else if (s->obj == NR_SOBJ_OTHER || s->obj == NR_SOBJ_EFFECT) id = 2.0f;
            else id = 1.0f + 8.0f * (float)s->mat;
            for (k = 0; k < 3; k++) {
                float d = c->v[k].fw / UPM, p[3], nn[3], baked = obj_light;
                int j;
                p[0] = (c->v[k].fx - v->centre[0]) * d / v->focal[0];
                p[1] = (c->v[k].fy - v->centre[1]) * d / v->focal[1];
                p[2] = d;
                memcpy(nn, n, sizeof(nn));
                if (back) {
                    nn[0] = nn[1] = 0.0f; nn[2] = -1.0f;
                } else if (!flat) {
                    vnormal *vn = normal_slot(fx, s->vp[k], false);
                    float a[3];
                    if (vn) {
                        memcpy(a, vn->n, sizeof(a));
                        if (norm3(a) && dot3(a, n) > (id > 2.5f ? 0.55f : 0.80f)) memcpy(nn, a, sizeof(nn));
                    }
                    if (bake && s->obj == NR_SOBJ_WORLD) {
                        float f[3];
                        for (j = 0; j < 3; j++) f[j] = s->vp[k][j] / UPM;
                        baked = baked_at(v, f, nn);
                    }
                }
                scene_vertex(&t[k], p, nn, id, mv, baked, &fx->v[fx->n + k], &fx->pv[fx->n + k]);
            }
        } else {
            /* 2D: before the 3D it is behind everything, among it a HUD */
            for (k = 0; k < 3; k++) {
                nr_gvtx *g = &fx->v[fx->n + k], *h = &fx->pv[fx->n + k];
                *g = t[k];
                *h = t[k];
                g->r = g->g = g->b = 0.0f; g->a = seen3d ? 5.0f : 0.0f;
                h->r = h->g = h->b = 0.0f; h->a = 1.0f;
            }
        }
        fx->n += 3;
    }
    flush_scene(fx, si, sc, z);
    if (depth) {
        /* our own geometry */
        for (m = 0; m < l->nview; m++) {
            const nr_scene_view *v = &l->view[m];
            xwork q;
            u32 n = l->x_from[m][1] - l->x_from[m][0];
            if (!n || !clip_rect(sl, v->clip[0], v->clip[1], v->clip[2], v->clip[3], S, S, sc) || !room(fx, (int)n * 3)) continue;
            q.fx = fx; q.l = l; q.sl = sl; q.from = l->x_from[m][0]; q.to = l->x_from[m][1]; q.sx = q.sy = S;
            q.g = fx->v; q.h = fx->pv; q.world = &world[m]; q.obj = obj[m]; q.light = bake ? olight[m] : NULL;
            xmake(&q);
            fx->n = (int)n * 3;
            flush_scene(fx, si, sc, NR_FXD_DEPTH);
        }
    }
    if (!fx->env_ok) for (k = 0; k < 3; k++) {
        /* the colours of the game's sky, followed slowly */
        float step = fx->sky_seen ? 0.1f : 1.0f;
        const float *z = l->sky[0][3] > 0.0f ? l->sky[0] : l->sky[1], *h = l->sky[1][3] > 0.0f ? l->sky[1] : l->sky[0];
        if (z[3] <= 0.0f) break;
        /* only the horizon in sight: the sky overhead is darker */
        fx->zenith[k] += (z[k] * (l->sky[0][3] > 0.0f ? 1.0f : 0.6f) - fx->zenith[k]) * step;
        fx->horizon[k] += (h[k] - fx->horizon[k]) * step;
        if (k == 2) fx->sky_seen = true;
    }
    free(obj);
}

/* ------------------------------------------------------------- the 3D with a depth buffer */

static void keep_late(nr_fx *fx, float z, u32 i, u8 pass, bool ours, bool over)
{
    if (fx->nlate == fx->late_cap) {
        int nc = fx->late_cap ? fx->late_cap * 2 : 1024;
        late *p = (late *)realloc(fx->late_list, (size_t)nc * sizeof(late));
        if (!p) return;
        fx->late_list = p; fx->late_cap = nc;
    }
    fx->late_list[fx->nlate].z = z; fx->late_list[fx->nlate].i = i; fx->late_list[fx->nlate].pass = pass; fx->late_list[fx->nlate].over = over; fx->late_list[fx->nlate++].ours = ours;
}

/* a puff of smoke or fire: one distance for all of it */
static bool even_puff(const nr_rlist *l, u32 i)
{
    const nr_rvtx *v = l->cmd[i].v;
    return in_scene(l, &l->cmd[i]) && l->sc[i].obj == NR_SOBJ_EFFECT && fabsf(v[0].fw - v[1].fw) + fabsf(v[0].fw - v[2].fw) < v[0].fw * 0.02f;
}

/* The console draws from back to front, but in steps, and what stands close
 * together in any order. Its effects stay in its order, or black smoke and the
 * fire in it change places from picture to picture. For ours to come between
 * them (the funnel of the tornado in its clouds) they get the falling
 * distances that fit those of the puffs best: neighbours that do not fall are
 * given their mean. Nothing else goes behind the puff before it. */
static void keep_order(nr_fx *fx, const nr_rlist *l)
{
    struct run { double sum; int n; } *r = (struct run *)malloc(sizeof(*r) * (size_t)(fx->nlate + 1));
    int i, k = 0, left = 0;
    float z = -1.0f;
    if (!r) return;
    for (i = 0; i < fx->nlate; i++) {
        if (!fx->late_list[i].over || !even_puff(l, fx->late_list[i].i)) continue;
        r[k].sum = fx->late_list[i].z; r[k++].n = 1;
        while (k > 1 && r[k - 1].sum * r[k - 2].n > r[k - 2].sum * r[k - 1].n) { r[k - 2].sum += r[k - 1].sum; r[k - 2].n += r[k - 1].n; k--; }
    }
    for (i = 0, k = -1; i < fx->nlate; i++) {
        late *q = &fx->late_list[i];
        if (!q->over) continue;
        if (even_puff(l, q->i)) {
            if (!left) left = r[++k].n;
            q->z = z = (float)(r[k].sum / r[k].n);
            left--;
        } else if (z >= 0.0f) q->z = fminf(q->z, z);
    }
    free(r);
}

static int cmp_late(const void *a, const void *b)
{
    const late *p = (const late *)a, *q = (const late *)b;
    if (p->over != q->over) return p->over ? 1 : -1;
    if (p->ours == q->ours && p->i == q->i) return (int)p->pass - (int)q->pass;
    if (p->z != q->z) return p->z > q->z ? -1 : 1;
    if (p->ours != q->ours) return p->ours ? -1 : 1;
    return p->i < q->i ? -1 : 1;
}

typedef struct { int what, pass, mode, sc[4], z; } batch;       /* z: NR_FXZ_* */

static void flush_prims(nr_fx *fx, int out, const batch *b)
{
    if (fx->n) fx->o.prims(fx->o.ctx, b->what, out, fx->v, fx->n, b->pass, b->mode, b->sc);
    fx->n = 0;
}

static void add_prim(nr_fx *fx, int out, batch *b, int what, int pass, int mode, const int sc[4], const nr_gvtx *t, int n)
{
    if (!pass) mode = 0;
    if (fx->n && (b->what != what || b->pass != pass || b->mode != mode || memcmp(b->sc, sc, sizeof(b->sc)) != 0)) flush_prims(fx, out, b);
    b->what = what; b->pass = pass; b->mode = mode;
    memcpy(b->sc, sc, sizeof(b->sc));
    if (!room(fx, n)) return;
    memcpy(fx->v + fx->n, t, sizeof(*t) * (size_t)n);
    fx->n += n;
}

static void use_depth(nr_fx *fx, int out, batch *b, int z)
{
    if (b->z == z) return;
    flush_prims(fx, out, b);
    fx->o.depth(fx->o.ctx, z, 0, 0);
    b->z = z;
}

/* The console has no depth: what it draws later covers what is there. Its
 * effects are made for that: the ring of the shock wave dips under the road,
 * a flame stands in the middle of a car. So they are not compared with the
 * distances of our geometry but with the order the console draws in: its
 * solid triangles, those we replace included, go into a buffer that holds for
 * every pixel which one came last, and an effect shows where none came after
 * it. */
static float order_of(const nr_rlist *l, u32 i, float ahead) { return ((float)(i - l->scene_from) + 1.0f + ahead) / ((float)(l->scene_end - l->scene_from) + 3.0f); }
static void order_depth(nr_gvtx *t, int n, float d)
{
    int k;
    for (k = 0; k < n; k++) { if (t[k].pad0 <= 0.0f) t[k].pad0 = 1.0f; t[k].pad1 = d * t[k].pad0; }
}

static bool draw_order(nr_fx *fx, const nr_rlist *l, const slot *sl, int depth, int out, int W, int H, int sx, int sy)
{
    batch b;
    u32 i;
    if (!fx->o.depth(fx->o.ctx, depth, W, H)) return false;
    memset(&b, 0, sizeof(b));
    b.z = depth;
    fx->n = 0;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        nr_gvtx t[6];
        int sc[4], k, n;
        if (c->type != R_TRI || ((c->flags & RF_SEMI) && !(c->flags & RF_TEXTURED)) || (in_scene(l, c) && l->sc[i].obj == NR_SOBJ_SKY)) continue;
        if (!clip_rect(sl, c->clip_x1, c->clip_y1, c->clip_x2, c->clip_y2, sx, sy, sc)) continue;
        n = nr_gpu_primitive(c, &fx->s, sx, sy, fx->jx, fx->jy, t);
        for (k = 0; k < n; k++) { t[k].x -= (float)(sl->x * sx); t[k].y -= (float)(sl->y * sy); }
        order_depth(t, n, order_of(l, i, 0.0f));
        add_prim(fx, out, &b, NR_FXD_PRIM | NR_FXD_DEPTH, 0, 0, sc, t, n);
    }
    flush_prims(fx, out, &b);
    return true;
}

/* does it stand in the air (one distance everywhere), or lie on something?
 * The shadow of a car is plain and takes light away. */
static bool stands(const nr_rlist *l, u32 i)
{
    const nr_rcmd *c = &l->cmd[i];
    float lo, hi;
    if (!(c->flags & RF_TEXTURED) && c->semi_mode == 2) return false;
    if (!in_scene(l, c) || l->sc[i].obj != NR_SOBJ_WORLD) return true;
    lo = fminf(c->v[0].fw, fminf(c->v[1].fw, c->v[2].fw)); hi = fmaxf(c->v[0].fw, fmaxf(c->v[1].fw, c->v[2].fw));
    return hi < lo * 1.02f;
}

/* The picture of the 3D once more, into NR_FXT_COLOR0 + si: the backdrop as
 * the console draws it, then everything solid with a depth buffer (the
 * console's triangles that nr_rlist.x does not replace, and those of
 * nr_rlist.x), then what is blended, from back to front. */
static void draw_geometry(nr_fx *fx, const nr_rlist *l, int si, int ax, int ay)
{
    const slot *sl = &fx->sl[si];
    const int color = NR_FXT_COLOR0 + si, W = fx->gw * ax, H = fx->gh * ay, sx = fx->s.internal_scale * ax, sy = fx->s.internal_scale * ay;
    int out = color, k, n, sc[4], vi;
    float all[4] = { 0, 0, 1, 1 }, last_z = 1e6f;
    bool seen3d = false;
    batch b;
    nr_gvtx t[6];
    u32 i;
    memset(&b, 0, sizeof(b));
    b.z = NR_FXZ_GEOM;
    fx->nlate = 0; fx->ordered = false;
    if (ax * ay > 1) {
        int in[1];
        if (!fx->o.texture(fx->o.ctx, NR_FXT_GEOM, W, H, NR_FXF_RGBA8, true)) return;
        in[0] = color;
        out = NR_FXT_GEOM;
        run(fx, NR_FXP_COPY, out, W, H, all, 1, in);
    }
    /* shadows and marks of the console, for the ground we raised: only those need its order here */
    for (i = l->scene_from; i < l->scene_end && !fx->ordered; i++) {
        const nr_rcmd *c = &l->cmd[i];
        if ((c->flags & RF_SEMI) && (c->type == R_TRI || c->type == R_LINE) && in_scene(l, c) && l->sc[i].obj != NR_SOBJ_SKY && !l->sc[i].ours && !stands(l, i)) fx->ordered = true;
    }
    /* draws again what the picture shows already */
    fx->ordered = fx->ordered && draw_order(fx, l, sl, NR_FXZ_ORDER, out, W, H, sx, sy);
    if (!fx->o.depth(fx->o.ctx, NR_FXZ_GEOM, W, H)) return;
    fx->n = 0; fx->nlate = 0;
    for (i = l->scene_from; i < l->scene_end; i++) {
        const nr_rcmd *c = &l->cmd[i];
        bool scene, back, semi = (c->flags & RF_SEMI) != 0, only = semi && !(c->flags & RF_TEXTURED);
        if (c->type != R_TRI && c->type != R_LINE) continue;
        scene = in_scene(l, c);
        back = scene && l->sc[i].obj == NR_SOBJ_SKY;
        if (scene && !back) { seen3d = true; last_z = mean_z(c); }
        if (scene && l->sc[i].ours) continue;
        if (seen3d && !back && (semi || !scene)) {
            if (!only && !scene) keep_late(fx, last_z, i, 0, false, true);
            if (semi) keep_late(fx, scene ? mean_z(c) : last_z, i, 1, false, stands(l, i));
            if (only || !scene) continue;
        }
        if (!clip_rect(sl, c->clip_x1, c->clip_y1, c->clip_x2, c->clip_y2, sx, sy, sc)) continue;
        n = nr_gpu_primitive(c, &fx->s, sx, sy, fx->jx, fx->jy, t);
        for (k = 0; k < n; k++) { t[k].x -= (float)(sl->x * sx); t[k].y -= (float)(sl->y * sy); if (scene && !back) t[k].pad1 = NR_GV_NEAR; }
        if (scene && !back) add_prim(fx, out, &b, NR_FXD_PRIM | NR_FXD_DEPTH, 0, 0, sc, t, n);
        else {
            if (!only) add_prim(fx, out, &b, NR_FXD_PRIM, 0, 0, sc, t, n);
            if (semi) add_prim(fx, out, &b, NR_FXD_PRIM, 1, c->semi_mode, sc, t, n);
        }
    }
    flush_prims(fx, out, &b);
    keep_order(fx, l);
    for (vi = 0; vi < l->nview; vi++) {
        const nr_scene_view *v = &l->view[vi];
        xwork q;
        for (i = l->x_from[vi][1]; i < l->x_from[vi][2]; i++) keep_late(fx, (l->x[i].v[0].p[2] + l->x[i].v[1].p[2] + l->x[i].v[2].p[2]) / 3.0f, i, 1, true, l->x[i].obj >= NR_SOBJ_FIRST);
        n = (int)(l->x_from[vi][1] - l->x_from[vi][0]) * 3;
        if (!n || !clip_rect(sl, v->clip[0], v->clip[1], v->clip[2], v->clip[3], sx, sy, sc) || !room(fx, n)) continue;
        memset(&q, 0, sizeof(q));
        q.fx = fx; q.l = l; q.sl = sl; q.from = l->x_from[vi][0]; q.to = l->x_from[vi][1]; q.sx = sx; q.sy = sy; q.g = fx->v;
        xmake(&q);
        fx->o.prims(fx->o.ctx, NR_FXD_PRIM | NR_FXD_DEPTH, out, fx->v, n, 0, 0, sc);
    }
    fx->n = 0;
    if (fx->nlate) qsort(fx->late_list, (size_t)fx->nlate, sizeof(late), cmp_late);
    for (i = 0; i < (u32)fx->nlate; i++) {
        const late *q = &fx->late_list[i];
        int mode, depth = NR_FXZ_GEOM;
        if (q->over) break;      /* sorted last: draw_effects */
        if (q->ours) {
            const nr_xtri *x = &l->x[q->i];
            const nr_scene_view *v = &l->view[x->view];
            if (!clip_rect(sl, v->clip[0], v->clip[1], v->clip[2], v->clip[3], sx, sy, sc)) continue;
            nr_gpu_xtriangle(l, x, &fx->s, sx, sy, fx->jx, fx->jy, t);
            n = 3; mode = l->xt[x->tex].semi_mode;
        } else {
            const nr_rcmd *c = &l->cmd[q->i];
            if (!clip_rect(sl, c->clip_x1, c->clip_y1, c->clip_x2, c->clip_y2, sx, sy, sc)) continue;
            n = nr_gpu_primitive(c, &fx->s, sx, sy, fx->jx, fx->jy, t);
            mode = c->semi_mode;
            /* without the order: what lies on a surface (shadows, marks) is drawn over it */
            if (fx->ordered) { order_depth(t, n, order_of(l, q->i, 0.5f)); depth = NR_FXZ_ORDER; }
            else if (in_scene(l, c)) for (k = 0; k < n; k++) t[k].pad1 = NR_GV_NEAR / 0.98f;
            else flat_depth(t, n, q->z, 0.97f);
        }
        for (k = 0; k < n; k++) { t[k].x -= (float)(sl->x * sx); t[k].y -= (float)(sl->y * sy); }
        use_depth(fx, out, &b, depth);
        add_prim(fx, out, &b, NR_FXD_PRIM | NR_FXD_TEST, q->pass, mode, sc, t, n);
    }
    flush_prims(fx, out, &b);
    if (out != color) {
        int in[1];
        in[0] = out;
        set4(fx->k[33], (float)ax, (float)ay, 1.0f / (float)W, 1.0f / (float)H);
        run(fx, NR_FXP_RESOLVE, color, fx->gw, fx->gh, all, 1, in);
    }
}

/* Effects of the game that stand at a place of their own (smoke, flames, the
 * tornado, the glow of a lamp): how far, and how much nearer than that they
 * may count, so that a puff is not cut by the ground it lies on. false: no
 * place is known, or it belongs to a car (the shock wave, the plate before
 * it): those follow the order of the console. */
static bool own_place(const nr_rlist *l, u32 i, float *z, float *pull)
{
    const nr_rcmd *c = &l->cmd[i];
    const nr_rscene *s = &l->sc[i];
    float mid[3], r = 0.0f;
    int k, j;
    if (!in_scene(l, c) || !(c->flags & RF_PROJECTED_ALL) || (s->obj != NR_SOBJ_EFFECT && s->obj != NR_SOBJ_WORLD)) return false;
    for (j = 0; j < 3; j++) mid[j] = (s->vp[0][j] + s->vp[1][j] + s->vp[2][j]) / 3.0f;
    for (k = 0; k < 3; k++) { float d[3]; for (j = 0; j < 3; j++) d[j] = s->vp[k][j] - mid[j]; r = fmaxf(r, sqrtf(dot3(d, d))); }
    *z = mean_z(c);
    r = fminf(r * 0.5f, 2.0f * UPM);
    *pull = fmaxf(*z - r, NR_GV_NEAR * 2.0f) / *z;
    return true;
}

/* The effects of the game over the lit scene (cur) of one view, as the console
 * mixes them: into NR_FXT_EFFECT, the scene in the console's colours. They are
 * light and smoke already, and drawn with the scene they would get the
 * shadows, the reflections and the haze of what is behind them, so that a lamp
 * post showed through a black cloud. Not a layer like the HUD's: what many
 * black puffs take away more than there is would be missing in the fire drawn
 * over them. false: none there. */
static bool draw_effects(nr_fx *fx, const nr_rlist *l, int si, int vi, const float uv[4], int cur)
{
    const slot *sl = &fx->sl[si];
    const nr_scene_view *view = &l->view[vi];
    const int S = fx->s.internal_scale, W = fx->gw, H = fx->gh, out = NR_FXT_EFFECT;
    const float fog = has_fog(&fx->s.scene) ? 0.011f * (fx->s.scene.weather && fx->s.scene.fog < 0.25f ? 0.25f : fx->s.scene.fog) : 0.0f;
    float z, pull;
    bool first = true;
    batch b;
    int i, k, n, mode, sc[4], in[2];
    nr_gvtx t[6];
    if (!l->depth) return false;
    for (i = 0; i < fx->nlate && !fx->late_list[i].over; i++) { }
    if (i == fx->nlate) return false;
    if (!fx->order_fx) {
        bool need = false;
        for (k = i; k < fx->nlate && !need; k++) need = !fx->late_list[k].ours && !own_place(l, fx->late_list[k].i, &z, &pull);
        if (need && draw_order(fx, l, sl, NR_FXZ_ORDER_FX, out, W, H, S, S)) fx->order_fx = NR_FXZ_ORDER_FX;
    }
    in[0] = cur;
    run(fx, NR_FXP_SHOW, out, W, H, uv, 1, in);
    memset(&b, 0, sizeof(b));
    b.z = -1;
    fx->n = 0;
    for (; i < fx->nlate; i++) {
        const late *q = &fx->late_list[i];
        int depth = NR_FXZ_SCENE;
        if (q->ours) {
            const nr_xtri *x = &l->x[q->i];
            if (x->view != vi || !clip_rect(sl, view->clip[0], view->clip[1], view->clip[2], view->clip[3], S, S, sc)) continue;
            nr_gpu_xtriangle(l, x, &fx->s, S, S, fx->jx, fx->jy, t);
            n = 3; mode = l->xt[x->tex].semi_mode;
        } else {
            const nr_rcmd *c = &l->cmd[q->i];
            if (!clip_rect(sl, c->clip_x1 > view->clip[0] ? c->clip_x1 : view->clip[0], c->clip_y1 > view->clip[1] ? c->clip_y1 : view->clip[1],
                           c->clip_x2 < view->clip[2] ? c->clip_x2 : view->clip[2], c->clip_y2 < view->clip[3] ? c->clip_y2 : view->clip[3], S, S, sc)) continue;
            n = nr_gpu_primitive(c, &fx->s, S, S, fx->jx, fx->jy, t);
            mode = c->semi_mode;
            if (own_place(l, q->i, &z, &pull)) {
                /* what adds or takes light loses it in the haze */
                const float left = q->pass && mode ? expf(-fog * z / UPM) : 1.0f;
                for (k = 0; k < n; k++) { t[k].pad1 = NR_GV_NEAR / pull; t[k].r *= left; t[k].g *= left; t[k].b *= left; }
            } else if (fx->order_fx) { order_depth(t, n, order_of(l, q->i, 0.5f)); depth = fx->order_fx; }
            else flat_depth(t, n, q->z, 0.97f);
        }
        for (k = 0; k < n; k++) { t[k].x -= (float)(sl->x * S); t[k].y -= (float)(sl->y * S); }
        if (first) { fx->o.depth(fx->o.ctx, depth, 0, 0); b.z = depth; first = false; }
        use_depth(fx, out, &b, depth);
        add_prim(fx, out, &b, NR_FXD_PRIM | NR_FXD_TEST, q->pass, mode, sc, t, n);
    }
    flush_prims(fx, out, &b);
    if (fx->prog[NR_FXP_MASK]) {
        in[0] = out; in[1] = cur;
        run(fx, NR_FXP_MASK, NR_FXT_MASK, W, H, uv, 2, in);
        fx->mask = true;
    }
    return true;
}

/* ------------------------------------------------------------- sun */

static bool sun_world(const nr_fx *fx, const nr_scene_view *v, float o[3])
{
    const nr_scene_settings *s = &fx->s.scene;
    float az, el;
    memcpy(o, v->sun, 12);
    if (dot3(o, o) < 0.5f) { o[0] = -0.45f; o[1] = 0.62f; o[2] = 0.64f; norm3(o); }   /* not read yet: a plain afternoon */
    if (s->sun_azimuth < 0.0f && s->sun_elevation < 0.0f) return true;
    az = s->sun_azimuth >= 0.0f ? s->sun_azimuth * PI_F / 180.0f : atan2f(o[0], o[2]);
    el = s->sun_elevation >= 0.0f ? clampf(s->sun_elevation, 2.0f, 90.0f) * PI_F / 180.0f : asinf(clampf(o[1], -1.0f, 1.0f));
    o[0] = sinf(az) * cosf(el); o[1] = sinf(el); o[2] = cosf(az) * cosf(el);
    return true;
}

/* p: place in the cascade (-1..1) and height of each vertex */
static void add_placed(nr_fx *fx, int i, const float *const p[3], const nr_gvtx *tex)
{
    float u[3], w[3], d[3], lo, hi;
    int k;
    for (k = 0; k < 3; k++) { u[k] = p[k][0]; w[k] = p[k][1]; d[k] = p[k][2]; }
    lo = fminf(u[0], fminf(u[1], u[2])); hi = fmaxf(u[0], fmaxf(u[1], u[2]));
    if (lo > 1.0f || hi < -1.0f) return;
    lo = fminf(w[0], fminf(w[1], w[2])); hi = fmaxf(w[0], fmaxf(w[1], w[2]));
    if (lo > 1.0f || hi < -1.0f) return;
    if (!room(fx, 3)) return;
    for (k = 0; k < 3; k++) {
        nr_gvtx *g = &fx->v[fx->n + k];
        if (tex) *g = tex[k]; else memset(g, 0, sizeof(*g));
        g->x = ((float)(i & 1) * 0.5f + (u[k] * 0.5f + 0.5f) * 0.5f) * SHADOW_SIZE;
        g->y = ((float)(i >> 1) * 0.5f + (w[k] * 0.5f + 0.5f) * 0.5f) * SHADOW_SIZE;
        g->pad0 = 1.0f;
        g->r = d[k]; g->g = g->b = 0.0f; g->a = 1.0f;
    }
    fx->n += 3;
}

static void add_caster(nr_fx *fx, const cascade *cs, int i, const float rel[3][3], const nr_gvtx *tex)
{
    float q[3][3];
    const float *p[3];
    int k;
    for (k = 0; k < 3; k++) {
        q[k][0] = dot3(rel[k], cs->x) / cs->r; q[k][1] = dot3(rel[k], cs->y) / cs->r; q[k][2] = dot3(rel[k], cs->l);
        p[k] = q[k];
    }
    add_placed(fx, i, p, tex);
}

/* a mesh of the game in the cascade: solid faces plain, the others cut out by
 * their picture. rot, pos: to the world (NULL: it is there). sink: metres it
 * is lowered away from the sun, where the drawn surface has relief */
static void add_mesh(nr_fx *fx, const cascade *cs, int i, const nr_scene_mesh *m, const float *rot, const double *pos, float sink)
{
    u32 n;
    int k, j;
    if (m->nv > fx->tv_cap) {
        float (*nb)[3] = (float (*)[3])realloc(fx->tv, sizeof(float[3]) * m->nv);
        if (!nb) return;
        fx->tv = nb; fx->tv_cap = m->nv;
    }
    {
        float a[3][3], o[3];       /* rows: mesh -> cascade */
        const float *ax[3];
        ax[0] = cs->x; ax[1] = cs->y; ax[2] = cs->l;
        for (k = 0; k < 3; k++) {
            float s = k < 2 ? 1.0f / cs->r : 1.0f, d[3];
            for (j = 0; j < 3; j++) {
                a[k][j] = (rot ? ax[k][0] * rot[j] + ax[k][1] * rot[3 + j] + ax[k][2] * rot[6 + j] : ax[k][j]) * s;
                d[j] = (float)((pos ? pos[j] : 0.0) - cs->c[j]);
            }
            o[k] = dot3(ax[k], d) * s;
        }
        o[2] -= sink;
        for (n = 0; n < m->nv; n++) for (k = 0; k < 3; k++) fx->tv[n][k] = dot3(a[k], m->v[n]) + o[k];
    }
    for (n = 0; n < m->nf; n++) {
        const nr_scene_face *f = &m->f[n];
        const float *p[3];
        nr_gvtx t[3];
        for (k = 0; k < 3; k++) p[k] = fx->tv[f->v[k]];
        if ((p[0][0] > 1.0f && p[1][0] > 1.0f && p[2][0] > 1.0f) || (p[0][0] < -1.0f && p[1][0] < -1.0f && p[2][0] < -1.0f)) continue;
        if (f->flags & NR_SFACE_SEMI) continue;
        if (!(f->flags & NR_SFACE_CUTOUT)) { add_placed(fx, i, p, NULL); continue; }
        memset(t, 0, sizeof(t));
        for (k = 0; k < 3; k++) {
            t[k].tpx = f->tp_x; t[k].tpy = f->tp_y; t[k].clx = f->clut_x; t[k].cly = f->clut_y;
            t[k].mode = f->mode; t[k].flags = GV_TEXTURED;
            t[k].umin = f->rect[0]; t[k].vmin = f->rect[1]; t[k].umax = f->rect[2]; t[k].vmax = f->rect[3];
            t[k].u = f->uv[k][0]; t[k].v = f->uv[k][1];
        }
        add_placed(fx, i, p, t);
    }
}

/* places cascade i around the view */
static void place_cascade(const nr_scene_view *v, int i, const float sun[3], cascade *cs)
{
    float up[3] = { 0, 1, 0 }, fwd[3], a, b, texel;
    double u, w;
    int k;
    if (fabsf(sun[1]) > 0.98f) { up[1] = 0; up[2] = 1; }
    fwd[0] = v->rot[6]; fwd[1] = 0.0f; fwd[2] = v->rot[8];
    if (!norm3(fwd)) fwd[2] = 1.0f;
    memcpy(cs->l, sun, 12);
    cross3(up, sun, cs->x); norm3(cs->x);
    cross3(sun, cs->x, cs->y); norm3(cs->y);
    cs->r = k_cascade_radius[i];
    for (k = 0; k < 3; k++) cs->c[k] = v->cam[k] + (double)(fwd[k] * cs->r * 0.72f);
    if (v->player_obj >= 0) cs->c[1] = v->obj[v->player_obj].pos[1];
    /* whole texels, so that edges do not crawl while the camera moves */
    texel = cs->r * 2.0f / (SHADOW_SIZE / 2);
    u = cs->c[0] * (double)cs->x[0] + cs->c[1] * (double)cs->x[1] + cs->c[2] * (double)cs->x[2];
    w = cs->c[0] * (double)cs->y[0] + cs->c[1] * (double)cs->y[1] + cs->c[2] * (double)cs->y[2];
    a = (float)(floor(u / (double)texel) * (double)texel - u);
    b = (float)(floor(w / (double)texel) * (double)texel - w);
    for (k = 0; k < 3; k++) cs->c[k] += (double)(cs->x[k] * a + cs->y[k] * b);
}

static void draw_shadows(nr_fx *fx, const nr_rlist *l, int vi, const float sun[3])
{
    const nr_scene_view *v = &l->view[vi];
    int i, k, j;
    u32 n;
    for (i = 0; i < CASCADES; i++) {
        cascade *cs = &fx->cs[i];
        int sc[4];
        nr_gvtx q[6];
        /* the farthest one, which holds only scenery, is drawn again every
         * fourth frame (it reaches well past what is seen until then) */
        bool keep = i == CASCADES - 1 && l->nview == 1 && fx->cs_ok[i] && fx->frame % 4u != 0 && dot3(cs->l, sun) > 0.99999f;
        if (!keep) place_cascade(v, i, sun, cs);
        /* rows: view position -> place in the cascade (-1..1) and height */
        for (k = 0; k < 3; k++) {
            const float *ax = k == 0 ? cs->x : k == 1 ? cs->y : cs->l;
            float *row = fx->k[20 + i * 3 + k], d[3];
            float s = k < 2 ? 1.0f / cs->r : 1.0f;
            to_view(v, ax, row);
            for (j = 0; j < 3; j++) d[j] = (float)(v->cam[j] - cs->c[j]);
            row[3] = dot3(ax, d) * s;
            for (j = 0; j < 3; j++) row[j] *= s;
        }
        fx->k[32][i] = cs->r;
        if (keep) continue;
        sc[0] = (i & 1) * (SHADOW_SIZE / 2); sc[1] = (i >> 1) * (SHADOW_SIZE / 2);
        sc[2] = sc[0] + SHADOW_SIZE / 2; sc[3] = sc[1] + SHADOW_SIZE / 2;
        nr_gpu_quad(q, (float)sc[0], (float)sc[1], (float)sc[2], (float)sc[3], 0, 0, 0, 0);
        for (k = 0; k < 6; k++) { q[k].r = -30000.0f; q[k].g = q[k].b = 0.0f; q[k].a = 1.0f; }
        fx->o.prims(fx->o.ctx, NR_FXD_SCENE, NR_FXT_SHADOW, q, 6, 0, 0, sc);
        fx->n = 0;
        /* what this frame draws (trees, signs, terrain; textures cut out) */
        for (n = l->scene_from; n < l->scene_end; n++) {
            const nr_rcmd *c = &l->cmd[n];
            const nr_rscene *s = l->sc ? &l->sc[n] : NULL;
            nr_gvtx t[3];
            float rel[3][3];
            if (!in_scene(l, c) || s->view != vi || s->obj == NR_SOBJ_SKY || ((c->flags & RF_SEMI) && !(c->flags & RF_TEXTURED))) continue;
            if (l->nplace && s->model) continue;       /* the whole model below */
            if (l->track && s->ours) continue;
            for (k = 0; k < 3; k++) {
                float p[3], w[3];
                for (j = 0; j < 3; j++) p[j] = s->vp[k][j] / UPM;
                to_world(v, p, w);
                for (j = 0; j < 3; j++) rel[k][j] = w[j] + (float)(v->cam[j] - cs->c[j]);
            }
            nr_gpu_triangle(c, &fx->s, 1, 1, 0.0f, 0.0f, t);
            add_caster(fx, cs, i, rel, t);
        }
        /* the console draws only the faces turned to the camera; the shadow
         * needs the whole models, and the track beyond the picture */
        if (i < CASCADES - 1) for (k = 0; k < l->nplace; k++) add_mesh(fx, cs, i, l->place[k].mesh, l->place[k].rot, l->place[k].pos, 0.0f);
        if (l->track) add_mesh(fx, cs, i, l->track, NULL, NULL, fx->s.scene.terrain == NR_SC_TERRAIN_RELIEF ? 0.09f : 0.0f);
        if (fx->n) fx->o.prims(fx->o.ctx, NR_FXD_SHADOW, NR_FXT_SHADOW, fx->v, fx->n, 0, 0, sc);
        fx->n = 0;
        fx->cs_ok[i] = true;
    }
}

static bool tex(nr_fx *fx, int id, int w, int h, int f) { return fx->o.texture(fx->o.ctx, id, w < 1 ? 1 : w, h < 1 ? 1 : h, f, true); }

/* ------------------------------------------------------------- surroundings of the car */

#define PROBE 128                 /* pixels per side of a face (scenefx.fx, "probelib") */
#define PROBE_REACH 180.0f        /* metres */

typedef struct { float p[3], uv[2], c[3]; } pvtx;

/* one triangle in the axes of a face, cut at the near plane */
static void probe_triangle(nr_fx *fx, int face, const pvtx in[3], const nr_gvtx *tex)
{
    const float near_ = 0.25f;
    pvtx o[4];
    int i, k, n = 0;
    float s = PROBE * 0.5f;
    for (k = 0; k < 2; k++) {
        if (in[0].p[k] > in[0].p[2] && in[1].p[k] > in[1].p[2] && in[2].p[k] > in[2].p[2]) return;
        if (in[0].p[k] < -in[0].p[2] && in[1].p[k] < -in[1].p[2] && in[2].p[k] < -in[2].p[2]) return;
    }
    for (i = 0; i < 3; i++) {
        const pvtx *a = &in[i], *b = &in[(i + 1) % 3];
        bool ia = a->p[2] >= near_, ib = b->p[2] >= near_;
        if (ia) o[n++] = *a;
        if (ia != ib) {
            float t = (near_ - a->p[2]) / (b->p[2] - a->p[2]);
            for (k = 0; k < 8; k++) ((float *)&o[n])[k] = ((const float *)a)[k] + (((const float *)b)[k] - ((const float *)a)[k]) * t;
            o[n++].p[2] = near_;
        }
    }
    for (i = 2; i < n; i++) {
        const pvtx *t[3];
        if (!room(fx, 3)) return;
        t[0] = &o[0]; t[1] = &o[i - 1]; t[2] = &o[i];
        for (k = 0; k < 3; k++) {
            nr_gvtx *g = &fx->v[fx->n++];
            *g = *tex;
            g->x = ((float)face * 2.0f + 1.0f + t[k]->p[0] / t[k]->p[2]) * s; g->y = (1.0f + t[k]->p[1] / t[k]->p[2]) * s;
            g->pad0 = t[k]->p[2]; g->pad1 = near_ * 0.5f;
            g->u = t[k]->uv[0]; g->v = t[k]->uv[1];
            g->r = t[k]->c[0]; g->g = t[k]->c[1]; g->b = t[k]->c[2]; g->a = 255.0f;
        }
    }
}

static void probe_mesh(nr_fx *fx, int face, const float ax[3][3], const double at[3], const nr_scene_mesh *m, const nr_scene_place *q)
{
    float o[3], r[3][3], light[3] = { 1, 1, 1 };
    u32 n;
    int k, j;
    for (k = 0; k < 3; k++) {
        o[k] = (float)((q ? q->pos[k] : 0.0) - at[k]);
        if (q) light[k] = q->light[k];
    }
    for (k = 0; k < 3; k++) for (j = 0; j < 3; j++) r[k][j] = q ? ax[k][0] * q->rot[j] + ax[k][1] * q->rot[3 + j] + ax[k][2] * q->rot[6 + j] : ax[k][j];
    for (n = 0; n < m->nf; n++) {
        const nr_scene_face *f = &m->f[n];
        const float *a = m->v[f->v[0]], *b = m->v[f->v[1]], *c = m->v[f->v[2]];
        nr_gvtx tex;
        pvtx t[3];
        if (f->flags & NR_SFACE_SEMI) continue;
        if (!q) {
            /* near enough, and turned to the car */
            float d[3], e1[3], e2[3], nn[3];
            for (k = 0; k < 3; k++) d[k] = a[k] + o[k];
            if (dot3(d, d) > PROBE_REACH * PROBE_REACH) continue;
            for (k = 0; k < 3; k++) { e1[k] = b[k] - a[k]; e2[k] = c[k] - a[k]; }
            cross3(e1, e2, nn);
            if (dot3(nn, d) >= 0.0f) continue;
        }
        for (j = 0; j < 3; j++) {
            const float *v = m->v[f->v[j]];
            for (k = 0; k < 3; k++) { t[j].p[k] = dot3(r[k], v) + dot3(ax[k], o); t[j].c[k] = fminf((float)f->rgb[j][k] * light[k], 255.0f); }
            t[j].uv[0] = f->uv[j][0]; t[j].uv[1] = f->uv[j][1];
        }
        if (t[0].p[2] < 0.25f && t[1].p[2] < 0.25f && t[2].p[2] < 0.25f) continue;
        memset(&tex, 0, sizeof(tex));
        tex.tpx = f->tp_x; tex.tpy = f->tp_y; tex.clx = f->clut_x; tex.cly = f->clut_y; tex.mode = f->mode;
        tex.flags = f->flags & NR_SFACE_PLAIN ? 0.0f : (float)(GV_TEXTURED | GV_FILTER);
        tex.umin = f->rect[0]; tex.vmin = f->rect[1]; tex.umax = f->rect[2]; tex.vmax = f->rect[3];
        probe_triangle(fx, face, (const pvtx *)t, &tex);
    }
}

static void update_probe(nr_fx *fx, const nr_rlist *l, int vi)
{
    /* right, down and forward of each face */
    static const float axes[6][3][3] = {
        { { 0, 0, -1 }, { 0, -1, 0 }, { 1, 0, 0 } }, { { 0, 0, 1 }, { 0, -1, 0 }, { -1, 0, 0 } }, { { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
        { { 1, 0, 0 }, { 0, 0, -1 }, { 0, -1, 0 } }, { { 1, 0, 0 }, { 0, -1, 0 }, { 0, 0, 1 } }, { { -1, 0, 0 }, { 0, -1, 0 }, { 0, 0, -1 } } };
    const nr_scene_view *v = &l->view[vi];
    double at[3];
    float all[4] = { 0, 0, 1, 1 };
    int k, i, n, in[6];
    if (!l->track || !tex(fx, NR_FXT_PROBE, PROBE * 6, PROBE, NR_FXF_RGBA8) || !tex(fx, NR_FXT_PROBE2, PROBE * 6, PROBE + PROBE / 4, NR_FXF_RGBA8)) return;
    for (k = 0; k < 3; k++) at[k] = v->player_obj >= 0 ? v->obj[v->player_obj].pos[k] : v->cam[k];
    at[1] += 0.6;
    if (fx->probe_player != v->player || !fx->last_ok[v->player & 1] || fabs(at[0] - fx->probe_mid[0]) + fabs(at[2] - fx->probe_mid[2]) > 60.0) fx->probe_done = 0;
    fx->probe_player = v->player;
    if (!fx->o.depth(fx->o.ctx, NR_FXZ_PROBE, PROBE * 6, PROBE)) return;
    n = fx->probe_done < 6 ? 6 : 2;
    for (i = 0; i < n; i++) {
        int f = fx->probe_next, sc[4];
        float rect[4];
        fx->probe_next = (fx->probe_next + 1) % 6;
        rect[0] = (float)f / 6.0f; rect[1] = 0; rect[2] = (float)(f + 1) / 6.0f; rect[3] = 1;
        for (k = 0; k < 6; k++) in[k] = NR_FXT_NOISE;
        if (fx->env_ok) in[4] = NR_FXT_ENV;
        set4(fx->k[34], fx->env_ok ? 1.0f : 0.0f, 1.0f, 0, 0);
        run(fx, NR_FXP_PROBESKY, NR_FXT_PROBE, PROBE * 6, PROBE, rect, 6, in);
        fx->n = 0;
        probe_mesh(fx, f, axes[f], at, l->track, NULL);
        for (k = 0; k < l->nplace; k++) {
            /* not the car itself, nor its wheels */
            double d = 0;
            int j;
            for (j = 0; j < 3; j++) d += (l->place[k].pos[j] - at[j]) * (l->place[k].pos[j] - at[j]);
            if (v->player_obj < 0 || (l->place[k].obj != v->player_obj && (l->place[k].obj >= 0 || d > 2.8 * 2.8))) probe_mesh(fx, f, axes[f], at, l->place[k].mesh, &l->place[k]);
        }
        sc[0] = f * PROBE; sc[1] = 0; sc[2] = sc[0] + PROBE; sc[3] = PROBE;
        if (fx->n) fx->o.prims(fx->o.ctx, NR_FXD_PRIM | NR_FXD_DEPTH, NR_FXT_PROBE, fx->v, fx->n, 0, 0, sc);
        fx->n = 0;
        for (k = 0; k < 3; k++) fx->probe_at[f][k] = at[k];
    }
    /* the faces were made at slightly different places: their middle */
    for (k = 0; k < 3; k++) { fx->probe_mid[k] = 0; for (i = 0; i < 6; i++) fx->probe_mid[k] += fx->probe_at[i][k] / 6.0; }
    if (fx->probe_done < 6) for (k = 0; k < 3; k++) fx->probe_mid[k] = at[k];
    fx->probe_done = 6;
    in[0] = NR_FXT_PROBE;
    run(fx, NR_FXP_PROBEBLUR, NR_FXT_PROBE2, PROBE * 6, PROBE + PROBE / 4, all, 1, in);
}

/* ------------------------------------------------------------- rays */

/* the meshes in the textures and the instances in the constants; false: the
 * rays cannot be used in this frame */
static bool setup_rays(nr_fx *fx, const nr_rlist *l, const nr_scene_view *v, int sx, int sy)
{
    int i, k, n = 0, pass;
    float (*c)[4] = fx->k;
    if (!l->track) return false;
    if (!fx->rt.meshes || fx->rt.mesh[0].serial != l->track->serial || fx->rt.meshes > NR_RTG_MESHES - NR_SCENE_MODELS / 2) {
        nr_rtgeo_clear(&fx->rt);
        if (nr_rtgeo_add(&fx->rt, l->track) != 0) return false;
    }
    /* the cars first, then the wheels and the rest while there is room */
    for (pass = 0; pass < 2; pass++) for (i = 0; i < l->nplace && n < NR_FX_INSTANCES; i++) {
        const nr_scene_place *q = &l->place[i];
        int m;
        double d = 0;
        float *o;
        if ((q->obj >= 0) != (pass == 0) || (m = nr_rtgeo_add(&fx->rt, q->mesh)) < 0) continue;
        for (k = 0; k < 3; k++) d += (q->pos[k] - v->cam[k]) * (q->pos[k] - v->cam[k]);
        if (d > 200.0 * 200.0) continue;
        o = c[40 + n * 4];
        for (k = 0; k < 3; k++) {
            /* world -> model: the transposed rotation */
            o[k * 4] = q->rot[k]; o[k * 4 + 1] = q->rot[3 + k]; o[k * 4 + 2] = q->rot[6 + k];
            o[k * 4 + 3] = -(float)(q->pos[0] * (double)q->rot[k] + q->pos[1] * (double)q->rot[3 + k] + q->pos[2] * (double)q->rot[6 + k]);
        }
        set4(o + 12, (float)fx->rt.mesh[m].root, (float)fx->rt.mesh[m].end, q->mesh->radius, (q->light[0] + q->light[1] + q->light[2]) / 3.0f);
        n++;
    }
    if (fx->rt.changed) {
        if (!fx->o.texture(fx->o.ctx, NR_FXT_RTNODE, NR_RTG_WIDTH, fx->rt.node_rows, NR_FXF_RGBA32F, false) ||
            !fx->o.texture(fx->o.ctx, NR_FXT_RTTRI, NR_RTG_WIDTH, fx->rt.tri_rows, NR_FXF_RGBA32F, false)) return false;
        fx->o.upload(fx->o.ctx, NR_FXT_RTNODE, NR_RTG_WIDTH, fx->rt.node_rows, NR_FXF_RGBA32F, fx->rt.node);
        fx->o.upload(fx->o.ctx, NR_FXT_RTTRI, NR_RTG_WIDTH, fx->rt.tri_rows, NR_FXF_RGBA32F, fx->rt.tri);
        fx->rt.changed = false;
        NR_DBG("video", "ray tracing: %d meshes, %u boxes, %u triangles", fx->rt.meshes, fx->rt.nodes, fx->rt.tris);
    }
    set4(c[38], (float)sx, (float)sy, (float)n, (float)fx->rt.mesh[0].end);
    set4(c[39], (float)v->cam[0], (float)v->cam[1], (float)v->cam[2], 0.0f);
    if (fx->dxr && !fx->o.rays(fx->o.ctx, &fx->rt, (const float (*)[4])c, n)) {
        if (!fx->rt_told) NR_WARN("video", "the card could not take the geometry for the rays: none are traced");
        fx->rt_told = true;
        set4(c[38], 0, 0, 0, 0);
        return false;
    }
    return true;
}

/* ------------------------------------------------------------- passes */


static float shake_noise(double t, double seed)
{
    double x = t + seed * 17.31, i = floor(x), f = x - i;
    double a = sin(i * 127.1 + seed * 311.7) * 43758.5453, b = sin((i + 1.0) * 127.1 + seed * 311.7) * 43758.5453;
    a -= floor(a); b -= floor(b);
    f = f * f * (3.0 - 2.0 * f);
    return (float)((a + (b - a) * f) * 2.0 - 1.0);
}

static void proj(float *k, const nr_scene_view *v, const slot *sl, float jx, float jy)
{
    set4(k, (float)sl->w / v->focal[0], ((float)sl->x - 0.5f + jx * -1.0f - v->centre[0]) / v->focal[0],
         (float)sl->h / v->focal[1], ((float)sl->y - 0.5f + jy * -1.0f - v->centre[1]) / v->focal[1]);
}

/* DLSS or FSR 2/3/4: the picture in cur (linear, W x H) made as large as TW x
 * TH, with the frames before. Returns the texture with the result, or cur when
 * it does not work: the next pass enlarges it then. */
static int upscale_view(nr_fx *fx, const nr_rlist *l, int vi, int si, int cur)
{
    const int W = fx->gw, H = fx->gh, ln = fx->lane[vi];
    float (*k)[4] = fx->k;
    float all[4] = { 0, 0, 1, 1 }, uv[4];
    int in[4], x0, y0, x1, y1;
    nr_fx_up u;
    bool whole;
    u64 gone;
    memcpy(uv, k[3], sizeof(uv));
    x0 = (int)floorf(uv[0] * (float)W + 0.01f); y0 = (int)floorf(uv[1] * (float)H + 0.01f);
    x1 = (int)ceilf(uv[2] * (float)W - 0.01f); y1 = (int)ceilf(uv[3] * (float)H - 0.01f);
    whole = x0 <= 0 && y0 <= 0 && x1 >= W && y1 >= H;
    memset(&u, 0, sizeof(u));
    u.view = ln;
    u.in_w = x1 - x0; u.in_h = y1 - y0;
    u.out_w = (int)((uv[2] - uv[0]) * (float)fx->tw + 0.5f); u.out_h = (int)((uv[3] - uv[1]) * (float)fx->th + 0.5f);
    if (u.in_w < 32 || u.in_h < 32) return cur;
    u.color = whole ? cur : NR_FXT_UPC0 + ln; u.depth = NR_FXT_UPZ0 + ln; u.motion = NR_FXT_UPM0 + ln; u.out = NR_FXT_UPO0 + ln; u.mask = NR_FXT_UPB0 + ln;
    if ((!whole && !tex(fx, u.color, u.in_w, u.in_h, NR_FXF_RGBA16F)) || !tex(fx, u.depth, u.in_w, u.in_h, NR_FXF_R32F) ||
        !tex(fx, u.motion, u.in_w, u.in_h, NR_FXF_RGBA16F) || !tex(fx, u.mask, u.in_w, u.in_h, NR_FXF_RGBA16F) || !tex(fx, u.out, u.out_w, u.out_h, NR_FXF_RGBA16F) ||
        (!whole && !tex(fx, NR_FXT_HIST0, fx->tw, fx->th, NR_FXF_RGBA16F))) return cur;
    in[0] = cur; in[1] = NR_FXT_GBUF0 + si; in[2] = NR_FXT_NOISE; in[3] = NR_FXT_PREV0 + si;
    u.near_z = 0.1f;
    set4(k[33], u.near_z, 0, 0, 0);
    if (!whole) run(fx, NR_FXP_UPC, u.color, u.in_w, u.in_h, all, 1, in);
    run(fx, NR_FXP_UPZ, u.depth, u.in_w, u.in_h, all, 2, in);
    run(fx, NR_FXP_UPM, u.motion, u.in_w, u.in_h, all, 4, in);
    if (fx->mask) { in[0] = NR_FXT_MASK; run(fx, NR_FXP_UPB, u.mask, u.in_w, u.in_h, all, 1, in); }
    else { static const float none[4] = { 0, 0, 0, 0 }; fx->o.clear(fx->o.ctx, u.mask, none); }
    u.jitter[0] = fx->jx * (float)fx->s.internal_scale; u.jitter[1] = fx->jy * (float)fx->s.internal_scale;
    u.fov_y = 2.0f * atanf(k[2][2] * (uv[3] - uv[1]) * 0.5f);
    gone = l->display.frame - fx->shown[ln];
    u.ms = (float)(gone < 1 ? 1 : gone > 12 ? 12 : gone) * 16.683f;
    u.reset = !fx->hist_ok[ln] || !fx->last_ok[ln] || gone > 12;
    if (!fx->o.upscale(fx->o.ctx, &u)) { fx->up = false; return cur; }
    fx->hist_ok[ln] = true;
    if (whole) return u.out;
    in[0] = u.out;
    run(fx, NR_FXP_UPO, NR_FXT_HIST0, fx->tw, fx->th, uv, 1, in);
    return NR_FXT_HIST0;
}

/* the chain of one player's view; the result goes to NR_FXT_OUT0 + si */
static bool run_view(nr_fx *fx, const nr_rlist *l, int si, int vi, int sx, int sy)
{
    const nr_scene_settings *s = &fx->s.scene;
    const nr_scene_view *v = &l->view[vi], *pv = &fx->last[fx->lane[vi]];
    const slot *sl = &fx->sl[si];
    const int W = fx->gw, H = fx->gh, HW = (W + 1) / 2, HH = (H + 1) / 2, TW = fx->tw, TH = fx->th;
    const int color = NR_FXT_COLOR0 + si, gbuf = NR_FXT_GBUF0 + si, prev = NR_FXT_PREV0 + si, out = NR_FXT_OUT0 + si;
    static const float lum[3] = { 0.2126f, 0.7152f, 0.0722f }, grey[3] = { 0.94f, 0.98f, 1.04f };
    float uv[4], sun[3], sv[3], w[3], bright, day;
    float (*k)[4] = fx->k;
    int cur, ldr, i, pl = v->player & 1;
    const int ln = fx->lane[vi];
    const bool mirror = ln > 1;
    bool front, rays;
    /* how far from the drawn surface the game's own may be */
    const float lift = s->terrain == NR_SC_TERRAIN_RELIEF ? 0.35f : s->terrain ? 0.15f : 0.04f;
    memset(k, 0, sizeof(fx->k));
    uv[0] = clampf((float)(v->clip[0] - sl->x) / (float)sl->w, 0, 1); uv[1] = clampf((float)(v->clip[1] - sl->y) / (float)sl->h, 0, 1);
    uv[2] = clampf((float)(v->clip[2] + 1 - sl->x) / (float)sl->w, 0, 1); uv[3] = clampf((float)(v->clip[3] + 1 - sl->y) / (float)sl->h, 0, 1);
    if (uv[0] >= uv[2] || uv[1] >= uv[3]) return false;
    sun_world(fx, v, sun);
    to_view(v, sun, sv);
    set4(k[1], (float)W, (float)H, 1.0f / (float)W, 1.0f / (float)H);
    proj(k[2], v, sl, fx->jx, fx->jy);
    memcpy(k[3], uv, 16);
    set4(k[4], sv[0], sv[1], sv[2], 1.0f);
    w[0] = 0; w[1] = 1; w[2] = 0;
    to_view(v, w, k[5]);
    k[5][3] = v->player_obj >= 0 ? (float)(v->cam[1] - v->obj[v->player_obj].pos[1]) + 0.73f : 2.0f;
    for (i = 0; i < 3; i++) {
        float ax[3] = { 0, 0, 0 };
        ax[i] = 1.0f;
        to_view(v, ax, k[6 + i]);
        k[6 + i][3] = (float)(v->cam[i] - floor(v->cam[i] / WORLD_WRAP) * WORLD_WRAP);
    }
    set4(k[9], (float)(fx->t - floor(fx->t / 3600.0) * 3600.0), (float)(fx->frame & 63u), fx->jx / (float)sl->w, fx->jy / (float)sl->h);
    bright = clampf((fx->horizon[0] * 0.2126f + fx->horizon[1] * 0.7152f + fx->horizon[2] * 0.0722f) * 2.2f, 0.12f, 1.0f);
    /* no sun to look into at night: its rays, haze and reflections in the lens
     * would wash the dark picture out */
    day = clampf(((fx->horizon[0] * 0.2126f + fx->horizon[1] * 0.7152f + fx->horizon[2] * 0.0722f) - 0.03f) * 9.0f, 0.12f, 1.0f);
    set4(k[10], 1.0f * bright, 0.93f * bright, 0.82f * bright, s->weather ? 0.6f : 3.0f);
    {
        /* the sky of rain and snow is grey */
        float z[3], h[3], g = s->weather ? 0.35f + 0.55f * s->weather_amount : 0.0f;
        float lz = dot3(fx->zenith, lum), lh = dot3(fx->horizon, lum);
        for (i = 0; i < 3; i++) {
            z[i] = fx->zenith[i] + (grey[i] * (lz * 0.8f + 0.05f) - fx->zenith[i]) * g;
            h[i] = fx->horizon[i] + (grey[i] * lh * 0.8f - fx->horizon[i]) * g;
        }
        set4(k[11], z[0], z[1], z[2], s->clouds);
        set4(k[12], h[0], h[1], h[2], s->weather && s->fog < 0.25f ? 0.25f : s->fog);
    }
    set4(k[13], s->ao_strength, s->ao_strength, s->shadow_strength * (s->weather ? 0.45f : 1.0f), 0.0f);
    set4(k[14], 0.0f, s->weather_amount, s->weather == NR_SC_WX_RAIN ? 0.4f + 0.6f * s->weather_amount : 0.0f, s->weather == NR_SC_WX_SNOW ? 0.25f + 0.75f * s->weather_amount : 0.0f);
    set4(k[15], 0.055f, 0.0f, s->heat_haze, v->speed);
    set4(k[16], s->bloom, s->lens_flare, s->lens_dirt, 1.0f);
    set4(k[17], s->chromatic, s->vignette, s->grain, 0.0f);
    set4(k[18], 0.0f, s->motion_blur, s->depth_of_field, 6.5f);
    if (v->player_obj >= 0) {
        float d[3], q[3];
        for (i = 0; i < 3; i++) d[i] = (float)(v->obj[v->player_obj].pos[i] - v->cam[i]);
        to_view(v, d, q);
        if (q[2] > 1.0f) k[18][3] = q[2] + 0.5f;
    }
    front = sv[2] > 0.05f;
    set4(k[19], front ? (sv[0] / sv[2] - k[2][1]) / k[2][0] : -9.0f, front ? (sv[1] / sv[2] - k[2][3]) / k[2][2] : -9.0f, 0.0f,
         ((uv[2] - uv[0]) * (float)sl->w * v->focal[1]) / ((uv[3] - uv[1]) * (float)sl->h * v->focal[0]) * (uv[3] - uv[1]) / (uv[2] - uv[0]));
    if (front) {
        /* fades when the sun is far outside the picture */
        float ex = fmaxf(fmaxf(uv[0] - k[19][0], k[19][0] - uv[2]), 0.0f), ey = fmaxf(fmaxf(uv[1] - k[19][1], k[19][1] - uv[3]), 0.0f);
        k[19][2] = clampf(1.0f - (ex + ey) * 2.0f, 0.0f, 1.0f) * clampf((sv[2] - 0.05f) * 6.0f, 0.0f, 1.0f) * (s->weather ? 0.25f : 1.0f) * day;
    }
    {
        /* the frame before was drawn in the other display buffer */
        nr_scene_view b = fx->last_ok[ln] ? *pv : *v;
        for (i = 0; i < 2; i++) b.centre[i] += (float)(v->clip[i] - b.clip[i]);
        proj(k[36], &b, sl, 0.0f, 0.0f);
    }

    /* ---- light */
    if (fx->prog[NR_FXP_PROBESKY] && fx->prog[NR_FXP_PROBEBLUR]) {
        update_probe(fx, l, vi);
        if (fx->probe_done) set4(k[37], (float)(fx->probe_mid[0] - v->cam[0]), (float)(fx->probe_mid[1] - v->cam[1]), (float)(fx->probe_mid[2] - v->cam[2]), 1.0f);
    }
    rays = has_rays(s) && setup_rays(fx, l, v, sx, sy);
    if ((fx->prog[NR_FXP_AO] || fx->prog[NR_FXP_RTLIGHT]) && fx->prog[NR_FXP_BLUR]) {
        int in[2] = { color, gbuf }, wide = 1;
        if (fx->prog[NR_FXP_RTLIGHT]) {
            if (rays) {
                int ri[8] = { NR_FXT_NOISE, 0, NR_FXT_RTNODE, NR_FXT_RTTRI, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_VRAM, NR_FXT_NOISE };
                ri[1] = gbuf;
                set4(k[33], s->rt_quality == NR_SC_RT_LOW ? 1.0f : s->rt_quality == NR_SC_RT_MEDIUM ? 2.0f : 5.0f, lift, s->rt_quality == NR_SC_RT_LOW ? 8.0f : 18.0f, fx->debug == 11 ? 1.0f : 0.0f);
                run(fx, NR_FXP_RTLIGHT, NR_FXT_AO, HW, HH, uv, 8, ri);
                wide = fx->debug == 11 ? 0 : 2;
            } else { float open[4] = { 0, 0, 0, 1 }; fx->o.clear(fx->o.ctx, NR_FXT_AO, open); }
        } else {
            set4(k[33], 0.7f, 5.0f, 0, 0);
            run(fx, NR_FXP_AO, NR_FXT_AO, HW, HH, uv, 2, in);
        }
        for (i = 0; i < wide; i++) {
            float step = i ? 2.2f : 1.0f;
            in[0] = NR_FXT_AO;
            set4(k[33], step / (float)HW, 0, 0, 0);
            run(fx, NR_FXP_BLUR, NR_FXT_AO2, HW, HH, uv, 2, in);
            in[0] = NR_FXT_AO2;
            set4(k[33], 0, step / (float)HH, 0, 0);
            run(fx, NR_FXP_BLUR, NR_FXT_AO, HW, HH, uv, 2, in);
        }
    }
    if (fx->prog[NR_FXP_RTSUN]) {
        if (rays) {
            int ri[8] = { NR_FXT_NOISE, 0, NR_FXT_RTNODE, NR_FXT_RTTRI, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_VRAM, NR_FXT_NOISE }, in[2];
            ri[1] = in[1] = gbuf;
            set4(k[33], s->rt_quality == NR_SC_RT_LOW ? 1.0f : s->rt_quality == NR_SC_RT_MEDIUM ? 2.0f : 4.0f, 0.06f, 0, 0);      /* it starts on the flat ground: no need of `lift` */
            run(fx, NR_FXP_RTSUN, NR_FXT_RTSUN, W, H, uv, 8, ri);
            if (fx->prog[NR_FXP_BLUR]) {
                float step = s->rt_quality == NR_SC_RT_HIGH ? 0.5f : 0.8f;
                in[0] = NR_FXT_RTSUN;
                set4(k[33], step / (float)W, 0, 0, 0);
                run(fx, NR_FXP_BLUR, NR_FXT_RTSUN2, W, H, uv, 2, in);
                in[0] = NR_FXT_RTSUN2;
                set4(k[33], 0, step / (float)H, 0, 0);
                run(fx, NR_FXP_BLUR, NR_FXT_RTSUN, W, H, uv, 2, in);
            }
        } else { float one[4] = { 1, 1, 1, 1 }; fx->o.clear(fx->o.ctx, NR_FXT_RTSUN, one); }
    }
    if (l->nview > 1 || fx->cs_lane != ln) memset(fx->cs_ok, 0, sizeof(fx->cs_ok));
    fx->cs_lane = ln;
    if (has_shadows(s)) {
        u64 t0 = nr_time_ns();
        draw_shadows(fx, l, vi, sun);
        fx->ns_shadows += nr_time_ns() - t0;
    }
    {
        int in[6] = { color, gbuf, NR_FXT_AO, NR_FXT_SHADOW, prev, NR_FXT_NOISE };
        if (!s->ao && !s->rt_light) in[2] = NR_FXT_NOISE;
        if (s->rt_shadows) in[3] = NR_FXT_RTSUN;
        else if (!has_shadows(s)) in[3] = NR_FXT_NOISE;
        run(fx, NR_FXP_LIGHT, NR_FXT_HDR0, W, H, uv, 6, in);
        cur = NR_FXT_HDR0;
    }
    if (fx->prog[NR_FXP_SSR]) {
        int in[8] = { cur, gbuf, NR_FXT_NOISE, NR_FXT_NOISE, fx->env_ok ? NR_FXT_ENV : NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_NOISE };
        if (s->rt_reflections && rays) { in[2] = NR_FXT_RTNODE; in[3] = NR_FXT_RTTRI; in[6] = NR_FXT_VRAM; }
        if (s->probes && fx->probe_done) in[7] = NR_FXT_PROBE2;
        set4(k[33], 0, lift, s->rt_quality == NR_SC_RT_LOW ? 80.0f : 300.0f, 0);
        set4(k[34], fx->env_ok ? 1.0f : 0.0f, 1.0f, 0, 0);
        run(fx, NR_FXP_SSR, NR_FXT_HDR1, W, H, uv, 8, in);
        cur = NR_FXT_HDR1;
    }
    if (fx->prog[NR_FXP_AIR]) {
        int in[6] = { cur, gbuf, NR_FXT_FOG, fx->prog[NR_FXP_RAYS] ? NR_FXT_RAYS0 + ln * 2 + fx->rays[ln] : NR_FXT_NOISE, fx->env_ok ? NR_FXT_ENV : NR_FXT_NOISE, NR_FXT_NOISE }, o = cur == NR_FXT_HDR0 ? NR_FXT_HDR1 : NR_FXT_HDR0;
        if (fx->prog[NR_FXP_FOG]) {
            int fi[6] = { NR_FXT_NOISE, gbuf, NR_FXT_NOISE, has_shadows(s) ? NR_FXT_SHADOW : NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_NOISE };
            set4(k[33], day, 0, 0, 0);
            run(fx, NR_FXP_FOG, NR_FXT_FOG, HW, HH, uv, 6, fi);
        }
        if (fx->prog[NR_FXP_RAYS]) {
            int ri[2] = { NR_FXT_RAYS0 + ln * 2 + fx->rays[ln], gbuf };
            if (k[19][2] > 0.0f) {
                set4(k[33], fx->rays_ok[ln] ? 1.0f : 0.0f, fx->rays_at[ln][0] - k[19][0], fx->rays_at[ln][1] - k[19][1], 0);
                fx->rays[ln] ^= 1;
                in[3] = NR_FXT_RAYS0 + ln * 2 + fx->rays[ln];
                run(fx, NR_FXP_RAYS, in[3], HW, HH, uv, 2, ri);
                fx->rays_at[ln][0] = k[19][0]; fx->rays_at[ln][1] = k[19][1];
            }
            fx->rays_ok[ln] = k[19][2] > 0.0f;
        }
        set4(k[34], fx->env_ok ? 1.0f : 0.0f, 1.0f, 0, 0);
        run(fx, NR_FXP_AIR, o, W, H, uv, 6, in);
        cur = o;
    }
    fx->mask = false;
    if (draw_effects(fx, l, si, vi, uv, cur)) {
        const bool eye = fx->prog[NR_FXP_EXPO] && fx->expo_ok[pl];
        int in[3] = { cur, NR_FXT_EFFECT, eye ? NR_FXT_EXPO0 + pl * 2 + fx->expo[pl] : NR_FXT_NOISE }, o = cur == NR_FXT_HDR0 ? NR_FXT_HDR1 : NR_FXT_HDR0;
        set4(k[33], eye ? 1.0f : 0.0f, 0, 0, 0);
        run(fx, NR_FXP_EFFECT, o, W, H, uv, 3, in);
        cur = o;
    }
    /* ---- time */
    if (fx->up) cur = upscale_view(fx, l, vi, si, cur);
    else if (fx->prog[NR_FXP_TAA]) {
        /* the mirror lies inside the player's view: it goes into the same pair of pictures, the same way round */
        if (mirror) fx->hist[ln] = fx->hist[pl] ^ 1;
        int o = NR_FXT_HIST0 + (fx->hist[ln] ^ 1), in[5] = { cur, gbuf, NR_FXT_HIST0 + fx->hist[ln], prev, fx->mask ? NR_FXT_MASK : NR_FXT_NOISE };
        float up2 = (float)TW / (float)W;
        set4(k[33], fx->hist_ok[ln] && fx->last_ok[ln] ? 1.0f : 0.0f, up2, up2 > 1.5f ? 0.8f : 1.0f, up2 > 1.5f ? 1.1f : 2.6f);
        set4(k[34], fx->mask ? 1.0f : 0.0f, 0, 0, 0);
        run(fx, NR_FXP_TAA, o, TW, TH, uv, 5, in);
        cur = o;
        fx->hist[ln] ^= 1;
        fx->hist_ok[ln] = true;
    }
    if (fx->prog[NR_FXP_MBLUR] && fx->last_ok[ln]) {
        int in[4] = { cur, gbuf, fx->mask ? NR_FXT_MASK : NR_FXT_NOISE, prev };
        set4(k[33], fx->mask ? 1.0f : 0.0f, 0, 0, 0);
        run(fx, NR_FXP_MBLUR, NR_FXT_POST0, TW, TH, uv, 4, in);
        cur = NR_FXT_POST0;
    }
    if (fx->prog[NR_FXP_DOF]) {
        int in[3] = { cur, gbuf, fx->mask ? NR_FXT_MASK : NR_FXT_NOISE }, o = cur == NR_FXT_POST0 ? NR_FXT_POST1 : NR_FXT_POST0;
        set4(k[33], fx->mask ? 1.0f : 0.0f, 0, 0, 0);
        run(fx, NR_FXP_DOF, o, TW, TH, uv, 3, in);
        cur = o;
    }
    /* ---- lens */
    if (fx->prog[NR_FXP_EXPO] && !mirror) {
        float all[4] = { 0, 0, 1, 1 };
        int in[4] = { cur, NR_FXT_EXPO0 + pl * 2 + fx->expo[pl], gbuf, fx->mask ? NR_FXT_MASK : NR_FXT_NOISE };
        set4(k[33], fx->expo_ok[pl] ? 1.0f : 0.0f, fx->mask ? 1.0f : 0.0f, 0, 0);
        fx->expo[pl] ^= 1;
        run(fx, NR_FXP_EXPO, NR_FXT_EXPO0 + pl * 2 + fx->expo[pl], 1, 1, all, 4, in);
        fx->expo_ok[pl] = true;
    }
    if (fx->prog[NR_FXP_BRIGHT] && fx->prog[NR_FXP_DOWN] && fx->prog[NR_FXP_UP]) {
        int w0 = TW, h0 = TH, dw[6], dh[6], in[2] = { cur, gbuf };
        for (i = 0; i < 6; i++) { w0 = w0 > 2 ? (w0 + 1) / 2 : 1; h0 = h0 > 2 ? (h0 + 1) / 2 : 1; dw[i] = w0; dh[i] = h0; }
        set4(k[33], 1.0f / (float)TW, 1.0f / (float)TH, 0.72f, 0);
        run(fx, NR_FXP_BRIGHT, NR_FXT_DOWN0, dw[0], dh[0], uv, 2, in);
        for (i = 1; i < 6; i++) {
            in[0] = NR_FXT_DOWN0 + i - 1;
            set4(k[33], 0.5f / (float)dw[i - 1], 0.5f / (float)dh[i - 1], 0, 0);
            run(fx, NR_FXP_DOWN, NR_FXT_DOWN0 + i, dw[i], dh[i], uv, 1, in);
        }
        for (i = 4; i >= 0; i--) {
            in[0] = i == 4 ? NR_FXT_DOWN5 : NR_FXT_UP0 + i + 1;
            in[1] = NR_FXT_DOWN0 + i;
            set4(k[33], 1.0f / (float)dw[i + 1], 1.0f / (float)dh[i + 1], 0.85f, 0);
            run(fx, NR_FXP_UP, NR_FXT_UP0 + i, dw[i], dh[i], uv, 2, in);
        }
    }
    {
        bool smaa = s->smaa && fx->prog[NR_FXP_SMAA1] && fx->prog[NR_FXP_SMAA2] && fx->prog[NR_FXP_SMAA3];
        int in[6] = { cur, gbuf, NR_FXT_UP0, NR_FXT_EXPO0 + pl * 2 + fx->expo[pl], NR_FXT_NOISE, NR_FXT_NOISE };
        if (!has_bloom(s)) in[2] = NR_FXT_NOISE;
        if (!has_eye(s)) in[3] = NR_FXT_NOISE;
        if (s->camera_shake > 0.0f) {
            /* the road felt through the camera, and a jolt when the car hits something */
            float a = s->camera_shake * (0.0016f * clampf(v->speed / 60.0f, 0.0f, 1.3f) + fx->shake_hit * 0.010f);
            k[34][2] = a * shake_noise(fx->t * 17.0, 1.0 + pl);
            k[34][3] = a * shake_noise(fx->t * 21.0, 5.0 + pl);
        }
        set4(k[35], (float)TW, (float)TH, 0, 0);
        ldr = smaa || fx->lut_ok || fx->debug ? NR_FXT_LDR0 : out;
        run(fx, NR_FXP_FINAL, ldr, TW, TH, uv, 6, in);
        if (smaa) {
            int a[2] = { ldr, 0 }, b[1] = { NR_FXT_EDGE }, c[2] = { ldr, NR_FXT_AREA }, o = fx->lut_ok ? NR_FXT_LDR1 : out;
            run(fx, NR_FXP_SMAA1, NR_FXT_EDGE, TW, TH, uv, 1, a);
            run(fx, NR_FXP_SMAA2, NR_FXT_AREA, TW, TH, uv, 1, b);
            run(fx, NR_FXP_SMAA3, o, TW, TH, uv, 2, c);
            ldr = o;
        }
        if (fx->lut_ok) {
            int li[5] = { ldr, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_LUT };
            set4(k[33], (float)fx->lut_n, s->lut_strength, 0, 0);
            set4(k[34], fx->lut_lo[0], fx->lut_lo[1], fx->lut_lo[2], 0);
            set4(k[35], fx->lut_hi[0], fx->lut_hi[1], fx->lut_hi[2], 0);
            run(fx, NR_FXP_LUT, out, TW, TH, uv, 5, li);
        }
        if (fx->debug && fx->prog[NR_FXP_DEBUG]) {
            int di[8] = { ldr, gbuf, s->ao || s->rt_light ? NR_FXT_AO : NR_FXT_NOISE, has_shadows(s) ? NR_FXT_SHADOW : NR_FXT_NOISE, prev,
                          s->rt_shadows ? NR_FXT_RTSUN : NR_FXT_NOISE, NR_FXT_NOISE, s->probes && fx->probe_done ? NR_FXT_PROBE2 : NR_FXT_NOISE };
            set4(k[33], (float)fx->debug, 0, 0, 0);
            run(fx, NR_FXP_DEBUG, out, TW, TH, uv, 8, di);
        }
    }
    return true;
}

/* all textures of the settings; false when one cannot be made */
static bool make_textures(nr_fx *fx, int si, bool depth, bool mirrors)
{
    const nr_scene_settings *s = &fx->s.scene;
    const int W = fx->gw, H = fx->gh, HW = (W + 1) / 2, HH = (H + 1) / 2, TW = fx->tw, TH = fx->th;
    int i, w = TW, h = TH;
    bool ok = tex(fx, NR_FXT_COLOR0 + si, W, H, NR_FXF_RGBA8) && tex(fx, NR_FXT_GBUF0 + si, W, H, NR_FXF_RGBA16F) &&
              tex(fx, NR_FXT_PREV0 + si, W, H, NR_FXF_RGBA32F) && tex(fx, NR_FXT_OUT0 + si, TW, TH, NR_FXF_RGBA8) && tex(fx, NR_FXT_HDR0, W, H, NR_FXF_RGBA16F);
    if (ok && fx->prog[NR_FXP_MASK]) ok = tex(fx, NR_FXT_MASK, W, H, NR_FXF_RGBA16F);
    if (ok && depth) ok = tex(fx, NR_FXT_EFFECT, W, H, NR_FXF_RGBA8);
    if (ok && (has_mirror(s) || has_air(s) || depth)) ok = tex(fx, NR_FXT_HDR1, W, H, NR_FXF_RGBA16F);
    if (ok && s->rt_shadows) ok = tex(fx, NR_FXT_RTSUN, W, H, NR_FXF_RGBA16F) && tex(fx, NR_FXT_RTSUN2, W, H, NR_FXF_RGBA16F);
    if (ok && (s->ao || s->rt_light)) ok = tex(fx, NR_FXT_AO, HW, HH, NR_FXF_RGBA16F) && tex(fx, NR_FXT_AO2, HW, HH, NR_FXF_RGBA16F);
    if (ok && has_shadows(s)) ok = tex(fx, NR_FXT_SHADOW, SHADOW_SIZE, SHADOW_SIZE, NR_FXF_RGBA16F);
    if (ok && has_air(s)) ok = tex(fx, NR_FXT_FOG, HW, HH, NR_FXF_RGBA16F);
    if (ok && s->god_rays) for (i = 0; i < (mirrors ? 2 * LANES : 4) && ok; i++) ok = tex(fx, NR_FXT_RAYS0 + i, HW, HH, NR_FXF_RGBA16F);
    if (ok && s->taa) ok = tex(fx, NR_FXT_HIST0, TW, TH, NR_FXF_RGBA16F) && tex(fx, NR_FXT_HIST1, TW, TH, NR_FXF_RGBA16F);
    if (ok && (s->motion_blur > 0.0f || s->depth_of_field > 0.0f)) ok = tex(fx, NR_FXT_POST0, TW, TH, NR_FXF_RGBA16F) && tex(fx, NR_FXT_POST1, TW, TH, NR_FXF_RGBA16F);
    if (ok && (s->smaa || fx->lut_ok || fx->debug)) ok = tex(fx, NR_FXT_LDR0, TW, TH, NR_FXF_RGBA8) && tex(fx, NR_FXT_LDR1, TW, TH, NR_FXF_RGBA8);
    if (ok && s->smaa) ok = tex(fx, NR_FXT_EDGE, TW, TH, NR_FXF_RGBA8) && tex(fx, NR_FXT_AREA, TW, TH, NR_FXF_RGBA8);
    if (ok && has_eye(s)) for (i = 0; i < 4 && ok; i++) ok = tex(fx, NR_FXT_EXPO0 + i, 1, 1, NR_FXF_RGBA16F);
    if (ok && has_bloom(s))
        for (i = 0; i < 6 && ok; i++) {
            w = w > 2 ? (w + 1) / 2 : 1; h = h > 2 ? (h + 1) / 2 : 1;
            ok = tex(fx, NR_FXT_DOWN0 + i, w, h, NR_FXF_RGBA16F) && (i == 5 || tex(fx, NR_FXT_UP0 + i, w, h, NR_FXF_RGBA16F));
        }
    return ok;
}

/* ------------------------------------------------------------- frames */

/* The layer of the HUD of one display buffer, fine enough for the size the
 * picture is shown at. all: emptied; else only what the 3D of this frame
 * covers (n times uv), for the HUD of the other player's half is there already. */
static bool hud_layer(nr_fx *fx, int si, bool all, const float *uv, int n)
{
    static const float empty[4] = { 0, 0, 0, 1 };
    const slot *sl = &fx->sl[si];
    int s = fx->s.internal_scale < 1 ? 1 : fx->s.internal_scale, k, a, b, in[1] = { NR_FXT_NOISE };
    a = sl->w > 0 ? (fx->out_w + sl->w - 1) / sl->w : 1;
    b = sl->h > 0 ? (fx->out_h + sl->h - 1) / sl->h : 1;
    if (b > a) a = b;
    if (a > 8) a = 8;
    if (a > s) s = a;
    if (fx->hud_s[si] != s) all = true;
    if (!tex(fx, NR_FXT_HUD0 + si, sl->w * s, sl->h * s, NR_FXF_RGBA16F)) return false;
    fx->hud_s[si] = s;
    if (all) { fx->o.clear(fx->o.ctx, NR_FXT_HUD0 + si, empty); return true; }
    memcpy(fx->k[33], empty, sizeof(empty));
    for (k = 0; k < n; k++) run(fx, NR_FXP_FILL, NR_FXT_HUD0 + si, sl->w * s, sl->h * s, uv + k * 4, 1, in);
    return true;
}

/* the part of the display buffer that VRAM pixels x1..x2, y1..y2 are */
static void part_of(const slot *sl, int x1, int y1, int x2, int y2, float uv[4])
{
    uv[0] = clampf((float)(x1 - sl->x) / (float)sl->w, 0, 1); uv[1] = clampf((float)(y1 - sl->y) / (float)sl->h, 0, 1);
    uv[2] = clampf((float)(x2 + 1 - sl->x) / (float)sl->w, 0, 1); uv[3] = clampf((float)(y2 + 1 - sl->y) / (float)sl->h, 0, 1);
}

/* console primitives [from, to) that touch the display buffer, drawn over
 * its finished picture, or into the layer that goes over it */
static void draw_over(nr_fx *fx, const nr_rlist *l, u32 from, u32 to, int si, nr_gpu_replay_state *st)
{
    const slot *sl = &fx->sl[si];
    nr_gfx_settings s = fx->s;
    const int S = fx->layer ? fx->hud_s[si] : sl->tw / (sl->w > 0 ? sl->w : 1), out = (fx->layer ? NR_FXT_HUD0 : NR_FXT_OUT0) + si;
    u32 i;
    (void)st;
    s.dithering = false;      /* its pattern belongs to the console's pixels */
    fx->n = 0;
    for (i = from; i < to; i++) {
        const nr_rcmd *c = &l->cmd[i];
        nr_gvtx t[6];
        int sc[4], n, k, pass;
        if (c->type != R_TRI && c->type != R_LINE) continue;
        if (c->clip_x2 < sl->x || c->clip_x1 >= sl->x + sl->w || c->clip_y2 < sl->y || c->clip_y1 >= sl->y + sl->h) continue;
        n = nr_gpu_primitive(c, &s, S, S, 0.0f, 0.0f, t);
        for (k = 0; k < n; k++) { t[k].x -= (float)(sl->x * S); t[k].y -= (float)(sl->y * S); }
        sc[0] = (c->clip_x1 - sl->x) * S; sc[1] = (c->clip_y1 - sl->y) * S;
        sc[2] = (c->clip_x2 + 1 - sl->x) * S; sc[3] = (c->clip_y2 + 1 - sl->y) * S;
        if (sc[0] < 0) sc[0] = 0;
        if (sc[1] < 0) sc[1] = 0;
        if (sc[2] > sl->w * S) sc[2] = sl->w * S;
        if (sc[3] > sl->h * S) sc[3] = sl->h * S;
        if (sc[0] >= sc[2] || sc[1] >= sc[3]) continue;
        for (pass = 0; pass < 2; pass++) {
            if (pass == 1 && !(c->flags & RF_SEMI)) break;
            if (pass == 0 && (c->flags & RF_SEMI) && !(c->flags & RF_TEXTURED)) continue;
            fx->o.prims(fx->o.ctx, fx->layer ? NR_FXD_LAYER : NR_FXD_PRIM, out, t, n, pass, c->semi_mode, sc);
        }
    }
}

static bool hits(const slot *sl, int x, int y, int w, int h) { return x < sl->x + sl->w && x + w > sl->x && y < sl->y + sl->h && y + h > sl->y; }

/* a list without a scene: 2D over a finished picture, or something else that
 * replaces it */
static void follow(nr_fx *fx, const nr_rlist *l, nr_gpu_replay_state *st)
{
    int k;
    u32 i;
    for (k = 0; k < 2; k++) {
        slot *sl = &fx->sl[k];
        bool drawn = false;
        if (!sl->valid) continue;
        for (i = 0; i < l->n && sl->valid; i++) {
            const nr_rcmd *c = &l->cmd[i];
            /* the game ends a list with a copy of two pixels onto themselves */
            if (c->type == R_COPY && c->sx == c->x && c->sy == c->y) continue;
            if (c->type == R_FILL || c->type == R_UPLOAD || c->type == R_COPY) { if (hits(sl, c->x, c->y, c->w, c->h)) sl->valid = false; }
            else if (c->clip_x2 >= sl->x && c->clip_x1 < sl->x + sl->w && c->clip_y2 >= sl->y && c->clip_y1 < sl->y + sl->h) {
                drawn = true;
                if (c->flags & RF_PROJECTED_ALL) sl->valid = false;      /* 3D without a camera: a menu */
            }
        }
        if (l->display.pillarbox) sl->valid = false;
        if (sl->valid && drawn) draw_over(fx, l, 0, l->n, k, st);
    }
}

/* the layer of the HUD for the views of a frame */
static bool view_layer(nr_fx *fx, const nr_rlist *l, int si, bool top)
{
    float uv[8];
    int k;
    for (k = 0; k < l->nview && k < 2; k++) part_of(&fx->sl[si], l->view[k].clip[0], l->view[k].clip[1], l->view[k].clip[2], l->view[k].clip[3], uv + k * 4);
    return hud_layer(fx, si, top, uv, k);
}

static float halton(u32 i, u32 b)
{
    float f = 1.0f, r = 0.0f;
    while (i) { f /= (float)b; r += f * (float)(i % b); i /= b; }
    return r;
}

/* The display buffer a frame whose 3D begins at x0, y0 goes to: with two
 * players each half of the picture comes in a frame of its own. *top: nothing
 * of the picture there has to stay. */
static int take_slot(nr_fx *fx, const nr_rlist *l, int x0, int y0, bool *whole)
{
    int k, si;
    slot *sl;
    bool top;
    if (!(fx->org[0].ok && fx->org[0].x == (int)l->display.disp_x && fx->org[0].y == (int)l->display.disp_y)) {
        fx->org[1] = fx->org[0];
        fx->org[0].x = (int)l->display.disp_x; fx->org[0].y = (int)l->display.disp_y; fx->org[0].ok = true;
    }
    top = true;
    for (k = 0; k < 2; k++) {
        int dw = l->display.width > 0 ? l->display.width : 320, dh = l->display.height > 0 ? l->display.height : 240;
        if (!fx->org[k].ok || x0 < fx->org[k].x || x0 >= fx->org[k].x + dw || y0 < fx->org[k].y || y0 >= fx->org[k].y + dh) continue;
        top = x0 == fx->org[k].x && y0 == fx->org[k].y;
        x0 = fx->org[k].x; y0 = fx->org[k].y;
        break;
    }
    /* the buffer's own slot, or the one used longer ago */
    si = fx->sl[0].x == x0 && fx->sl[0].y == y0 && fx->sl[0].used ? 0 : fx->sl[1].x == x0 && fx->sl[1].y == y0 && fx->sl[1].used ? 1 : fx->sl[0].used <= fx->sl[1].used ? 0 : 1;
    sl = &fx->sl[si];
    sl->x = x0; sl->y = y0;
    sl->w = l->display.width > 0 ? l->display.width : 320; sl->h = l->display.height > 0 ? l->display.height : 240;
    if (sl->x + sl->w > 1024) sl->w = 1024 - sl->x;
    if (sl->y + sl->h > 512) sl->h = 512 - sl->y;
    sl->used = ++fx->count;
    *whole = top || !sl->valid;      /* false: the other half of the picture is already there */
    sl->valid = false;
    return si;
}

/* The lane of a view. The mirror is a small window in the player's picture (112
 * of 320 pixels wide), in a frame of its own like the halves of two players,
 * which are as wide as the screen. */
static int lane_of(const nr_rlist *l, const nr_scene_view *v)
{
    const int w = l->display.width > 0 ? l->display.width : 320;
    return (v->player & 1) + (2 * (v->clip[2] + 1 - v->clip[0]) < w ? 2 : 0);
}

/* A race without scene effects whose HUD has to stay apart: the picture of
 * the 3D is taken before the HUD is drawn over it. */
static void split_frame(nr_fx *fx, const nr_rlist *l, nr_gpu_replay_state *st, int sx, int sy, const nr_gpu_ops *ops)
{
    const int S = fx->s.internal_scale < 1 ? 1 : fx->s.internal_scale;
    bool top;
    int si = take_slot(fx, l, l->area[0], l->area[1], &top), in[1];
    slot *sl = &fx->sl[si];
    float uv[4], all[4] = { 0, 0, 1, 1 };
    fx->gw = fx->tw = sl->tw = sl->w * S; fx->gh = fx->th = sl->th = sl->h * S;
    nr_gpu_replay_part(st, l, 0, l->hud_from, &fx->s, sx, sy, ops);
    part_of(sl, l->area[0], l->area[1], l->area[2], l->area[3], uv);
    in[0] = NR_FXT_COLOR0 + si;
    if (tex(fx, in[0], fx->gw, fx->gh, NR_FXF_RGBA8) && tex(fx, NR_FXT_OUT0 + si, fx->gw, fx->gh, NR_FXF_RGBA8) && hud_layer(fx, si, top, uv, 1)) {
        fx->o.grab(fx->o.ctx, in[0], sl->x, sl->y, sl->w, sl->h);
        run(fx, NR_FXP_COPY, NR_FXT_OUT0 + si, fx->gw, fx->gh, top ? all : uv, 1, in);
        sl->valid = true;
        draw_over(fx, l, l->hud_from, l->n, si, st);
    }
    fx->o.resume(fx->o.ctx);
    nr_gpu_replay_part(st, l, l->hud_from, l->n, &fx->s, sx, sy, ops);
}

void nr_fx_execute(nr_fx *fx, const nr_rlist *l, nr_gpu_replay_state *st, int sx, int sy, const nr_gpu_ops *ops)
{
    const nr_scene_settings *s = &fx->s.scene;
    int S = fx->s.internal_scale < 1 ? 1 : fx->s.internal_scale, si, k, x0, y0, up;
    slot *sl;
    bool ok = false, top, mirrors = false;
    u64 t0;
    if (!l->nview || !needs_3d(s)) {
        if (fx->layer && l->split) { split_frame(fx, l, st, sx, sy, ops); return; }
        nr_gpu_replay(st, l, &fx->s, sx, sy, ops);
        follow(fx, l, st);
        return;
    }
    x0 = l->view[0].clip[0]; y0 = l->view[0].clip[1];
    for (k = 1; k < l->nview; k++) { if (l->view[k].clip[0] < x0) x0 = l->view[k].clip[0]; if (l->view[k].clip[1] < y0) y0 = l->view[k].clip[1]; }
    si = take_slot(fx, l, x0, y0, &top);
    sl = &fx->sl[si];
    mirrors = lane_of(l, &l->view[0]) > 1;
    if (!mirrors) {                       /* the mirror belongs to the picture that was counted */
        fx->frame++;
        fx->t += 1.0 / 30.0;
        if (l->view[0].player_obj >= 0) {
            /* a sudden loss of speed is a hit */
            float dv = fx->last_speed - l->view[0].speed;
            if (dv > 2.5f) fx->shake_hit = clampf(fx->shake_hit + dv * 0.12f, 0.0f, 1.0f);
            fx->last_speed = l->view[0].speed;
        }
        fx->shake_hit *= 0.86f;
    }
    fx->gw = sl->w * S; fx->gh = sl->h * S;
    up = s->taa == NR_SC_TAA_TSR && fx->gw <= 2048 ? 2 : 1;
    fx->tw = fx->gw * up; fx->th = fx->gh * up;
    if (fx->up) { fx->tw = (int)((float)sl->w * fx->s.upscale_out + 0.5f); fx->th = (int)((float)sl->h * fx->s.upscale_out + 0.5f); }
    sl->tw = fx->tw; sl->th = fx->th;
    if (fx->tw != fx->last_w || fx->th != fx->last_h) { memset(fx->hist_ok, 0, sizeof(fx->hist_ok)); fx->last_w = fx->tw; fx->last_h = fx->th; }
    /* nothing of the shot before is of use in another one: not the pictures
     * the upscaler and TAA add up, not the exposure the eye had there */
    for (k = 0; k < l->nview; k++) {
        const int ln = fx->lane[k] = lane_of(l, &l->view[k]);
        mirrors |= ln > 1;
        /* a mirror opened again shows nothing of the last time */
        if (fx->last_ok[ln] && ((ln > 1 && l->display.frame - fx->shown[ln] > 12) || another_shot(&l->view[k], &fx->last[ln]))) {
            fx->last_ok[ln] = fx->hist_ok[ln] = fx->rays_ok[ln] = false;
            if (ln < 2) fx->expo_ok[ln] = false;
        }
    }
    fx->jx = fx->jy = 0.0f;
    if (fx->prog[NR_FXP_TAA] || fx->up) {
        /* each camera goes through the whole series: with one list per half
         * of the screen, or for the mirror, they would get every other shift each */
        const float r = fx->up ? fx->s.upscale_out / (float)S : (float)up;
        const u32 len = fx->up ? (u32)(8.0f * r * r + 0.99f) : up > 1 ? 16u : 8u;
        u32 n = ++fx->seq[fx->lane[0]] % len + 1u;
        fx->jx = (halton(n, 2) - 0.5f) / (float)S;
        fx->jy = (halton(n, 3) - 0.5f) / (float)S;
    }
    st->jx = fx->jx; st->jy = fx->jy;
    nr_gpu_replay_part(st, l, 0, l->scene_end, &fx->s, sx, sy, ops);
    st->jx = st->jy = 0.0f;
    t0 = nr_time_ns();
    if (make_textures(fx, si, l->depth, mirrors) && (!fx->layer || view_layer(fx, l, si, top))) {
        fx->o.grab(fx->o.ctx, NR_FXT_COLOR0 + si, sl->x, sl->y, sl->w, sl->h);
        fx->order_fx = 0;
        if (l->depth) {
            draw_geometry(fx, l, si, sx / S > 0 ? sx / S : 1, sy / S > 0 ? sy / S : 1);
            if (fx->ordered && sx <= S && sy <= S) fx->order_fx = NR_FXZ_ORDER;      /* of the same size: no need to draw it again */
        }
        draw_scene_buffer(fx, l, si);
        if (top) {
            /* parts of the buffer no camera covers */
            float all[4] = { 0, 0, 1, 1 };
            int in[1] = { NR_FXT_COLOR0 + si };
            run(fx, NR_FXP_COPY, NR_FXT_OUT0 + si, fx->tw, fx->th, all, 1, in);
        }
        /* the mirrors last: they lie over the picture of the player */
        for (k = 0; k < l->nview; k++) if (fx->lane[k] < 2) ok = run_view(fx, l, si, k, sx, sy) || ok;
        for (k = 0; k < l->nview; k++) if (fx->lane[k] > 1) ok = run_view(fx, l, si, k, sx, sy) || ok;
        if (ok) {
            for (k = 0; k < l->nview; k++) { const int ln = fx->lane[k]; fx->last[ln] = l->view[k]; fx->last_ok[ln] = true; fx->shown[ln] = l->display.frame; }
            sl->valid = true;
            draw_over(fx, l, l->scene_end, l->n, si, st);
        }
    } else if (!fx->warned) {
        fx->warned = 1;
        NR_WARN("video", "scene effects not drawn: no memory for %d x %d pictures", fx->tw, fx->th);
    }
    fx->ns += nr_time_ns() - t0;
    fx->drawn++;
    fx->o.resume(fx->o.ctx);
    nr_gpu_replay_part(st, l, l->scene_end, l->n, &fx->s, sx, sy, ops);
}

static int slot_of(const nr_fx *fx, const nr_rdisplay *d)
{
    int k;
    if (!nr_fx_active(fx) || !d || !d->enabled || d->rgb24) return -1;
    for (k = 0; k < 2; k++) if (fx->sl[k].valid && (int)d->disp_x == fx->sl[k].x && (int)d->disp_y == fx->sl[k].y) return k;
    return -1;
}

bool nr_fx_hud(nr_fx *fx, const nr_rdisplay *d, int w, int h)
{
    int k = slot_of(fx, d);
    if (k < 0 || !fx->layer) return false;
    fx->out_w = w; fx->out_h = h;      /* the next layers are as fine as this */
    return w > 0 && h > 0 && fx->hud_s[k] > 0;
}

int nr_fx_mix(nr_fx *fx, const nr_rdisplay *d, int w, int h)
{
    int k = slot_of(fx, d), in[2] = { NR_FXT_SCALED, 0 };
    float all[4] = { 0, 0, 1, 1 };
    if (k < 0 || !tex(fx, NR_FXT_MIX, w, h, NR_FXF_RGBA8)) return -1;
    in[1] = NR_FXT_HUD0 + k;
    run(fx, NR_FXP_HUD, NR_FXT_MIX, w, h, all, 2, in);
    return NR_FXT_MIX;
}

int nr_fx_picture(nr_fx *fx, const nr_rdisplay *d, int *w, int *h)
{
    int k, S;
    if (!nr_fx_active(fx) || !d || !d->enabled || d->rgb24) return -1;
    S = fx->s.internal_scale < 1 ? 1 : fx->s.internal_scale;
    for (k = 0; k < 2; k++) {
        const slot *sl = &fx->sl[k];
        if (!sl->valid || (int)d->disp_x != sl->x || (int)d->disp_y != sl->y) continue;
        *w = sl->tw; *h = sl->th;
        return NR_FXT_OUT0 + k;
    }
    if (fx->lut_ok) {
        /* menus and movies: only the colour table */
        float all[4] = { 0, 0, 1, 1 };
        int in[5] = { NR_FXT_LDR0, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_NOISE, NR_FXT_LUT }, dw = d->width > 0 ? d->width : 320, dh = d->height > 0 ? d->height : 240;
        if (!tex(fx, NR_FXT_LDR0, dw * S, dh * S, NR_FXF_RGBA8) || !tex(fx, NR_FXT_LDR1, dw * S, dh * S, NR_FXF_RGBA8)) return -1;
        fx->o.grab(fx->o.ctx, NR_FXT_LDR0, (int)d->disp_x, (int)d->disp_y, dw, dh);
        set4(fx->k[33], (float)fx->lut_n, fx->s.scene.lut_strength, 0, 0);
        set4(fx->k[34], fx->lut_lo[0], fx->lut_lo[1], fx->lut_lo[2], 0);
        set4(fx->k[35], fx->lut_hi[0], fx->lut_hi[1], fx->lut_hi[2], 0);
        run(fx, NR_FXP_LUT, NR_FXT_LDR1, dw * S, dh * S, all, 5, in);
        *w = dw * S; *h = dh * S;
        return NR_FXT_LDR1;
    }
    return -1;
}
