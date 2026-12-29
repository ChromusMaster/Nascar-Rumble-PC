/* Steam Audio backend for spatial.c (see steamaudio.h). Uses Valve's Steam
 * Audio C API (Apache-2.0): per placed voice a direct-sound effect
 * (occlusion and air absorption simulated on the track mesh) and a binaural
 * (HRTF) or panning effect; with full ray tracing, a listener-centred
 * reflection simulation whose impulse response is convolved with the placed
 * voices and decoded from first-order ambisonics. The library is loaded at
 * run time; the SDK is never part of this repository. */
#include "steamaudio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NR_STEAMAUDIO

bool nr_steam_available(void) { return false; }

nr_steam *nr_steam_create(int rate, int block, int channels, bool binaural, int raytrace, char *why, size_t n)
{
    (void)rate; (void)block; (void)channels; (void)binaural; (void)raytrace;
    if (why) snprintf(why, n, "this build has no Steam Audio support (NR_STEAMAUDIO)");
    return NULL;
}
void nr_steam_destroy(nr_steam *s) { (void)s; }
void nr_steam_set_mesh(nr_steam *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat) { (void)s; (void)v; (void)nv; (void)tri; (void)ntri; (void)mat; }
void nr_steam_update(nr_steam *s, const nr_spatial_listener *l, int side, const nr_spatial_source src[24]) { (void)s; (void)l; (void)side; (void)src; }
void nr_steam_block(nr_steam *s, const float *const mono[24], float *out) { (void)s; (void)mono; (void)out; }

#else

#include <phonon.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

/* the functions used, loaded by name */
#define NR_IPL_FUNCS(X) \
    X(IPLerror, iplContextCreate, (IPLContextSettings *, IPLContext *)) \
    X(void, iplContextRelease, (IPLContext *)) \
    X(IPLerror, iplHRTFCreate, (IPLContext, IPLAudioSettings *, IPLHRTFSettings *, IPLHRTF *)) \
    X(void, iplHRTFRelease, (IPLHRTF *)) \
    X(IPLerror, iplAudioBufferAllocate, (IPLContext, IPLint32, IPLint32, IPLAudioBuffer *)) \
    X(void, iplAudioBufferFree, (IPLContext, IPLAudioBuffer *)) \
    X(IPLerror, iplBinauralEffectCreate, (IPLContext, IPLAudioSettings *, IPLBinauralEffectSettings *, IPLBinauralEffect *)) \
    X(void, iplBinauralEffectRelease, (IPLBinauralEffect *)) \
    X(IPLAudioEffectState, iplBinauralEffectApply, (IPLBinauralEffect, IPLBinauralEffectParams *, IPLAudioBuffer *, IPLAudioBuffer *)) \
    X(IPLerror, iplPanningEffectCreate, (IPLContext, IPLAudioSettings *, IPLPanningEffectSettings *, IPLPanningEffect *)) \
    X(void, iplPanningEffectRelease, (IPLPanningEffect *)) \
    X(IPLAudioEffectState, iplPanningEffectApply, (IPLPanningEffect, IPLPanningEffectParams *, IPLAudioBuffer *, IPLAudioBuffer *)) \
    X(IPLerror, iplDirectEffectCreate, (IPLContext, IPLAudioSettings *, IPLDirectEffectSettings *, IPLDirectEffect *)) \
    X(void, iplDirectEffectRelease, (IPLDirectEffect *)) \
    X(IPLAudioEffectState, iplDirectEffectApply, (IPLDirectEffect, IPLDirectEffectParams *, IPLAudioBuffer *, IPLAudioBuffer *)) \
    X(IPLerror, iplSceneCreate, (IPLContext, IPLSceneSettings *, IPLScene *)) \
    X(void, iplSceneRelease, (IPLScene *)) \
    X(void, iplSceneCommit, (IPLScene)) \
    X(IPLerror, iplStaticMeshCreate, (IPLScene, IPLStaticMeshSettings *, IPLStaticMesh *)) \
    X(void, iplStaticMeshRelease, (IPLStaticMesh *)) \
    X(void, iplStaticMeshAdd, (IPLStaticMesh, IPLScene)) \
    X(IPLerror, iplSimulatorCreate, (IPLContext, IPLSimulationSettings *, IPLSimulator *)) \
    X(void, iplSimulatorRelease, (IPLSimulator *)) \
    X(void, iplSimulatorSetScene, (IPLSimulator, IPLScene)) \
    X(void, iplSimulatorSetSharedInputs, (IPLSimulator, IPLSimulationFlags, IPLSimulationSharedInputs *)) \
    X(void, iplSimulatorCommit, (IPLSimulator)) \
    X(void, iplSimulatorRunDirect, (IPLSimulator)) \
    X(void, iplSimulatorRunReflections, (IPLSimulator)) \
    X(IPLerror, iplSourceCreate, (IPLSimulator, IPLSourceSettings *, IPLSource *)) \
    X(void, iplSourceRelease, (IPLSource *)) \
    X(void, iplSourceAdd, (IPLSource, IPLSimulator)) \
    X(void, iplSourceRemove, (IPLSource, IPLSimulator)) \
    X(void, iplSourceSetInputs, (IPLSource, IPLSimulationFlags, IPLSimulationInputs *)) \
    X(void, iplSourceGetOutputs, (IPLSource, IPLSimulationFlags, IPLSimulationOutputs *)) \
    X(IPLerror, iplReflectionEffectCreate, (IPLContext, IPLAudioSettings *, IPLReflectionEffectSettings *, IPLReflectionEffect *)) \
    X(void, iplReflectionEffectRelease, (IPLReflectionEffect *)) \
    X(IPLAudioEffectState, iplReflectionEffectApply, (IPLReflectionEffect, IPLReflectionEffectParams *, IPLAudioBuffer *, IPLAudioBuffer *, IPLReflectionMixer)) \
    X(IPLerror, iplAmbisonicsDecodeEffectCreate, (IPLContext, IPLAudioSettings *, IPLAmbisonicsDecodeEffectSettings *, IPLAmbisonicsDecodeEffect *)) \
    X(void, iplAmbisonicsDecodeEffectRelease, (IPLAmbisonicsDecodeEffect *)) \
    X(IPLAudioEffectState, iplAmbisonicsDecodeEffectApply, (IPLAmbisonicsDecodeEffect, IPLAmbisonicsDecodeEffectParams *, IPLAudioBuffer *, IPLAudioBuffer *))

#define NR_IPL_TYPEDEF(ret, name, args) typedef ret (IPLCALL *t_##name) args;
NR_IPL_FUNCS(NR_IPL_TYPEDEF)
#define NR_IPL_MEMBER(ret, name, args) t_##name name;
typedef struct { NR_IPL_FUNCS(NR_IPL_MEMBER) } ipl_api;

static ipl_api A;
static void *g_lib;

static void *lib_sym(void *lib, const char *name)
{
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

static bool load_api(char *why, size_t n)
{
    void *lib;
    if (g_lib) return true;
#ifdef _WIN32
    lib = (void *)LoadLibraryA("phonon.dll");
#else
    lib = dlopen("libphonon.so", RTLD_NOW);
#endif
    if (!lib) { snprintf(why, n, "phonon library not found next to the program"); return false; }
#define NR_IPL_LOAD(ret, name, args) \
    A.name = (t_##name)lib_sym(lib, #name); \
    if (!A.name) { snprintf(why, n, "phonon library without %s", #name); return false; }
    NR_IPL_FUNCS(NR_IPL_LOAD)
    g_lib = lib;
    return true;
}

bool nr_steam_available(void)
{
    char why[160];
    return load_api(why, sizeof(why));
}

#define NCH_MAX 8

struct nr_steam {
    IPLContext ctx;
    IPLHRTF hrtf;
    IPLAudioSettings as;
    int block, nch, raytrace;
    bool binaural;
    IPLScene scene;
    IPLStaticMesh mesh;
    IPLSimulator sim;
    IPLAudioBuffer in1, mid1, outn, amb, sum1, dec;
    struct {
        IPLSource src;
        IPLDirectEffect direct;
        IPLBinauralEffect bin;
        IPLPanningEffect pan;
        IPLDirectEffectParams params;
        IPLVector3 dir;
        bool placed, have_params;
        float pos[3];
    } v[24];
    IPLSource rsrc;
    IPLReflectionEffect refl;
    IPLAmbisonicsDecodeEffect decode;
    IPLReflectionEffectParams rparams;
    bool rvalid, lvalid;
    IPLCoordinateSpace3 lis;
    nr_spatial_listener l;
    u32 frame;
};

/* the game is left-handed (x right, y up, z ahead); Steam Audio is right-handed */
static IPLVector3 vec(const float p[3]) { IPLVector3 r; r.x = p[0]; r.y = p[1]; r.z = -p[2]; return r; }

static IPLSpeakerLayout layout(int nch)
{
    IPLSpeakerLayout l;
    memset(&l, 0, sizeof(l));
    l.type = nch == 8 ? IPL_SPEAKERLAYOUTTYPE_SURROUND_7_1 : nch == 6 ? IPL_SPEAKERLAYOUTTYPE_SURROUND_5_1 : IPL_SPEAKERLAYOUTTYPE_STEREO;
    return l;
}

nr_steam *nr_steam_create(int rate, int block, int channels, bool binaural, int raytrace, char *why, size_t n)
{
    nr_steam *s;
    IPLContextSettings cs;
    IPLHRTFSettings hs;
    IPLSimulationSettings ss;
    int i;
    if (!load_api(why, n)) return NULL;
    s = (nr_steam *)calloc(1, sizeof(*s));
    if (!s) { snprintf(why, n, "out of memory"); return NULL; }
    s->block = block;
    s->nch = binaural ? 2 : channels;
    s->binaural = binaural;
    s->raytrace = raytrace;
    s->as.samplingRate = rate;
    s->as.frameSize = block;
    memset(&cs, 0, sizeof(cs));
    cs.version = STEAMAUDIO_VERSION;
    cs.simdLevel = IPL_SIMDLEVEL_AVX2;
    if (A.iplContextCreate(&cs, &s->ctx) != IPL_STATUS_SUCCESS) { free(s); snprintf(why, n, "Steam Audio context failed"); return NULL; }
    memset(&hs, 0, sizeof(hs));
    hs.type = IPL_HRTFTYPE_DEFAULT;
    hs.volume = 1.0f;
    hs.normType = IPL_HRTFNORMTYPE_NONE;
    if (A.iplHRTFCreate(s->ctx, &s->as, &hs, &s->hrtf) != IPL_STATUS_SUCCESS) { nr_steam_destroy(s); snprintf(why, n, "Steam Audio HRTF failed"); return NULL; }
    A.iplAudioBufferAllocate(s->ctx, 1, block, &s->in1);
    A.iplAudioBufferAllocate(s->ctx, 1, block, &s->mid1);
    A.iplAudioBufferAllocate(s->ctx, 1, block, &s->sum1);
    A.iplAudioBufferAllocate(s->ctx, s->nch, block, &s->outn);
    A.iplAudioBufferAllocate(s->ctx, s->nch, block, &s->dec);
    A.iplAudioBufferAllocate(s->ctx, 4, block, &s->amb);
    memset(&ss, 0, sizeof(ss));
    ss.flags = (IPLSimulationFlags)(IPL_SIMULATIONFLAGS_DIRECT | (raytrace == NR_RT_FULL ? IPL_SIMULATIONFLAGS_REFLECTIONS : 0));
    ss.sceneType = IPL_SCENETYPE_DEFAULT;
    ss.reflectionType = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
    ss.maxNumOcclusionSamples = 16;
    ss.maxNumRays = 4096;
    ss.numDiffuseSamples = 32;
    ss.maxDuration = 1.5f;
    ss.maxOrder = 1;
    ss.maxNumSources = 25;
    ss.numThreads = 2;
    ss.samplingRate = rate;
    ss.frameSize = block;
    if (A.iplSimulatorCreate(s->ctx, &ss, &s->sim) != IPL_STATUS_SUCCESS) { nr_steam_destroy(s); snprintf(why, n, "Steam Audio simulator failed"); return NULL; }
    for (i = 0; i < 24; i++) {
        IPLSourceSettings src;
        IPLDirectEffectSettings ds;
        src.flags = IPL_SIMULATIONFLAGS_DIRECT;
        A.iplSourceCreate(s->sim, &src, &s->v[i].src);
        A.iplSourceAdd(s->v[i].src, s->sim);
        ds.numChannels = 1;
        A.iplDirectEffectCreate(s->ctx, &s->as, &ds, &s->v[i].direct);
        if (binaural) {
            IPLBinauralEffectSettings bs;
            bs.hrtf = s->hrtf;
            A.iplBinauralEffectCreate(s->ctx, &s->as, &bs, &s->v[i].bin);
        } else {
            IPLPanningEffectSettings ps;
            ps.speakerLayout = layout(s->nch);
            A.iplPanningEffectCreate(s->ctx, &s->as, &ps, &s->v[i].pan);
        }
    }
    if (raytrace == NR_RT_FULL) {
        IPLSourceSettings src;
        IPLReflectionEffectSettings rs;
        IPLAmbisonicsDecodeEffectSettings ad;
        src.flags = IPL_SIMULATIONFLAGS_REFLECTIONS;
        A.iplSourceCreate(s->sim, &src, &s->rsrc);
        A.iplSourceAdd(s->rsrc, s->sim);
        rs.type = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
        rs.irSize = (IPLint32)(1.5f * (float)rate);
        rs.numChannels = 4;
        A.iplReflectionEffectCreate(s->ctx, &s->as, &rs, &s->refl);
        memset(&ad, 0, sizeof(ad));
        ad.speakerLayout = layout(s->nch);
        ad.hrtf = s->hrtf;
        ad.maxOrder = 1;
        A.iplAmbisonicsDecodeEffectCreate(s->ctx, &s->as, &ad, &s->decode);
    }
    A.iplSimulatorCommit(s->sim);
    return s;
}

void nr_steam_destroy(nr_steam *s)
{
    int i;
    if (!s) return;
    for (i = 0; i < 24; i++) {
        if (s->v[i].src) { A.iplSourceRemove(s->v[i].src, s->sim); A.iplSourceRelease(&s->v[i].src); }
        if (s->v[i].direct) A.iplDirectEffectRelease(&s->v[i].direct);
        if (s->v[i].bin) A.iplBinauralEffectRelease(&s->v[i].bin);
        if (s->v[i].pan) A.iplPanningEffectRelease(&s->v[i].pan);
    }
    if (s->rsrc) { A.iplSourceRemove(s->rsrc, s->sim); A.iplSourceRelease(&s->rsrc); }
    if (s->refl) A.iplReflectionEffectRelease(&s->refl);
    if (s->decode) A.iplAmbisonicsDecodeEffectRelease(&s->decode);
    if (s->mesh) A.iplStaticMeshRelease(&s->mesh);
    if (s->scene) A.iplSceneRelease(&s->scene);
    if (s->sim) A.iplSimulatorRelease(&s->sim);
    if (s->ctx) {
        A.iplAudioBufferFree(s->ctx, &s->in1);
        A.iplAudioBufferFree(s->ctx, &s->mid1);
        A.iplAudioBufferFree(s->ctx, &s->sum1);
        A.iplAudioBufferFree(s->ctx, &s->outn);
        A.iplAudioBufferFree(s->ctx, &s->dec);
        A.iplAudioBufferFree(s->ctx, &s->amb);
    }
    if (s->hrtf) A.iplHRTFRelease(&s->hrtf);
    if (s->ctx) A.iplContextRelease(&s->ctx);
    free(s);
}

void nr_steam_set_mesh(nr_steam *s, const float (*v)[3], u32 nv, const u32 (*tri)[3], u32 ntri, const u8 *mat)
{
    IPLSceneSettings sc;
    IPLStaticMeshSettings ms;
    IPLMaterial mats[NR_MAT_COUNT];
    IPLVector3 *pv;
    IPLTriangle *pt;
    IPLint32 *mi;
    u32 i;
    if (!s) return;
    if (s->mesh) A.iplStaticMeshRelease(&s->mesh);
    if (s->scene) A.iplSceneRelease(&s->scene);
    s->mesh = NULL;
    s->scene = NULL;
    if (!v || !tri || !ntri || s->raytrace == NR_RT_OFF) { A.iplSimulatorCommit(s->sim); return; }
    memset(&sc, 0, sizeof(sc));
    sc.type = IPL_SCENETYPE_DEFAULT;
    if (A.iplSceneCreate(s->ctx, &sc, &s->scene) != IPL_STATUS_SUCCESS) { s->scene = NULL; return; }
    pv = (IPLVector3 *)malloc(sizeof(*pv) * nv);
    pt = (IPLTriangle *)malloc(sizeof(*pt) * ntri);
    mi = (IPLint32 *)calloc(ntri, sizeof(*mi));
    if (!pv || !pt || !mi) { free(pv); free(pt); free(mi); return; }
    if (mat) for (i = 0; i < ntri; i++) mi[i] = mat[i] < NR_MAT_COUNT ? (IPLint32)mat[i] : 0;
    for (i = 0; i < nv; i++) pv[i] = vec(v[i]);
    /* mirrored coordinates: reverse the winding to keep the normals */
    for (i = 0; i < ntri; i++) { pt[i].indices[0] = (IPLint32)tri[i][0]; pt[i].indices[1] = (IPLint32)tri[i][2]; pt[i].indices[2] = (IPLint32)tri[i][1]; }
    /* the materials of the own engine (spatial.h); vegetation scatters more
     * and lets more through */
    for (i = 0; i < NR_MAT_COUNT; i++) {
        memcpy(mats[i].absorption, nr_spatial_absorption[i], sizeof(mats[i].absorption));
        mats[i].scattering = i == NR_MAT_VEGETATION ? 0.40f : i == NR_MAT_SOIL ? 0.20f : 0.05f;
        mats[i].transmission[0] = i == NR_MAT_VEGETATION ? 0.30f : 0.10f;
        mats[i].transmission[1] = i == NR_MAT_VEGETATION ? 0.20f : 0.05f;
        mats[i].transmission[2] = i == NR_MAT_VEGETATION ? 0.10f : 0.03f;
    }
    memset(&ms, 0, sizeof(ms));
    ms.numVertices = (IPLint32)nv;
    ms.numTriangles = (IPLint32)ntri;
    ms.numMaterials = NR_MAT_COUNT;
    ms.vertices = pv;
    ms.triangles = pt;
    ms.materialIndices = mi;
    ms.materials = mats;
    if (A.iplStaticMeshCreate(s->scene, &ms, &s->mesh) == IPL_STATUS_SUCCESS) {
        A.iplStaticMeshAdd(s->mesh, s->scene);
        A.iplSceneCommit(s->scene);
        A.iplSimulatorSetScene(s->sim, s->scene);
    }
    A.iplSimulatorCommit(s->sim);
    free(pv); free(pt); free(mi);
}

void nr_steam_update(nr_steam *s, const nr_spatial_listener *l, int side, const nr_spatial_source src[24])
{
    IPLSimulationSharedInputs sh;
    int i;
    if (!s) return;
    s->lvalid = l && l->valid;
    if (!s->lvalid) { for (i = 0; i < 24; i++) s->v[i].placed = false; return; }
    s->l = *l;
    s->lis.origin = vec(l->pos);
    s->lis.right = vec(l->right);
    s->lis.up = vec(l->up);
    s->lis.ahead = vec(l->fwd);
    memset(&sh, 0, sizeof(sh));
    sh.listener = s->lis;
    sh.numRays = 2048;
    sh.numBounces = 4;
    sh.duration = 1.5f;
    sh.order = 1;
    sh.irradianceMinDistance = 1.0f;
    A.iplSimulatorSetSharedInputs(s->sim, (IPLSimulationFlags)(IPL_SIMULATIONFLAGS_DIRECT | (s->raytrace == NR_RT_FULL ? IPL_SIMULATIONFLAGS_REFLECTIONS : 0)), &sh);
    for (i = 0; i < 24; i++) {
        IPLSimulationInputs in;
        float d[3], x, y, z, len;
        int k;
        s->v[i].placed = src[i].placed;
        if (!src[i].placed) continue;
        memcpy(s->v[i].pos, src[i].pos, sizeof(s->v[i].pos));
        memset(&in, 0, sizeof(in));
        in.flags = IPL_SIMULATIONFLAGS_DIRECT;
        in.directFlags = (IPLDirectSimulationFlags)(IPL_DIRECTSIMULATIONFLAGS_AIRABSORPTION | (s->scene ? IPL_DIRECTSIMULATIONFLAGS_OCCLUSION : 0));
        in.source.origin = vec(src[i].pos);
        in.source.right.x = 1; in.source.up.y = 1; in.source.ahead.z = -1;
        in.occlusionType = IPL_OCCLUSIONTYPE_VOLUMETRIC;
        in.occlusionRadius = 1.0f;
        in.numOcclusionSamples = 8;
        A.iplSourceSetInputs(s->v[i].src, IPL_SIMULATIONFLAGS_DIRECT, &in);
        /* direction in the listener's frame (x right, y up, -z ahead) */
        for (k = 0; k < 3; k++) d[k] = src[i].pos[k] - l->pos[k];
        x = d[0] * l->right[0] + d[1] * l->right[1] + d[2] * l->right[2];
        y = d[0] * l->up[0] + d[1] * l->up[1] + d[2] * l->up[2];
        z = d[0] * l->fwd[0] + d[1] * l->fwd[1] + d[2] * l->fwd[2];
        len = sqrtf(x * x + y * y + z * z);
        if (side && len >= 1e-4f) {
            x = 0.5f * (x / len + (float)side); y /= len; z /= len;
            len = sqrtf(x * x + y * y + z * z);
        }
        if (len < 1e-4f) { x = 0; y = 0; z = 1; len = 1; }
        s->v[i].dir.x = x / len; s->v[i].dir.y = y / len; s->v[i].dir.z = -z / len;
    }
    if (s->raytrace == NR_RT_FULL && s->rsrc) {
        IPLSimulationInputs in;
        memset(&in, 0, sizeof(in));
        in.flags = IPL_SIMULATIONFLAGS_REFLECTIONS;
        in.source = s->lis;            /* listener-centred reverb */
        in.reverbScale[0] = in.reverbScale[1] = in.reverbScale[2] = 1.0f;
        A.iplSourceSetInputs(s->rsrc, IPL_SIMULATIONFLAGS_REFLECTIONS, &in);
    }
    A.iplSimulatorCommit(s->sim);
    A.iplSimulatorRunDirect(s->sim);
    for (i = 0; i < 24; i++) {
        IPLSimulationOutputs out;
        if (!s->v[i].placed) continue;
        memset(&out, 0, sizeof(out));
        A.iplSourceGetOutputs(s->v[i].src, IPL_SIMULATIONFLAGS_DIRECT, &out);
        s->v[i].params = out.direct;
        s->v[i].params.flags = (IPLDirectEffectFlags)(IPL_DIRECTEFFECTFLAGS_APPLYAIRABSORPTION | (s->scene ? IPL_DIRECTEFFECTFLAGS_APPLYOCCLUSION : 0));
        s->v[i].have_params = true;
    }
    /* reflections are costly: every fourth video frame */
    if (s->raytrace == NR_RT_FULL && s->rsrc && s->scene && (s->frame++ & 3) == 0) {
        IPLSimulationOutputs out;
        A.iplSimulatorRunReflections(s->sim);
        memset(&out, 0, sizeof(out));
        A.iplSourceGetOutputs(s->rsrc, IPL_SIMULATIONFLAGS_REFLECTIONS, &out);
        s->rparams = out.reflections;
        s->rparams.type = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION;
        s->rparams.numChannels = 4;
        s->rparams.irSize = (IPLint32)(1.5f * (float)s->as.samplingRate);
        s->rvalid = true;
    }
}

void nr_steam_block(nr_steam *s, const float *const mono[24], float *out)
{
    int i, k, c;
    bool any = false;
    if (!s || !s->lvalid) return;
    memset(s->sum1.data[0], 0, sizeof(float) * (size_t)s->block);
    for (i = 0; i < 24; i++) {
        if (!s->v[i].placed || !s->v[i].have_params) continue;
        memcpy(s->in1.data[0], mono[i], sizeof(float) * (size_t)s->block);
        for (k = 0; k < s->block; k++) s->sum1.data[0][k] += mono[i][k];
        A.iplDirectEffectApply(s->v[i].direct, &s->v[i].params, &s->in1, &s->mid1);
        if (s->binaural) {
            IPLBinauralEffectParams bp;
            memset(&bp, 0, sizeof(bp));
            bp.direction = s->v[i].dir;
            bp.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
            bp.spatialBlend = 1.0f;
            bp.hrtf = s->hrtf;
            A.iplBinauralEffectApply(s->v[i].bin, &bp, &s->mid1, &s->outn);
        } else {
            IPLPanningEffectParams pp;
            pp.direction = s->v[i].dir;
            A.iplPanningEffectApply(s->v[i].pan, &pp, &s->mid1, &s->outn);
        }
        for (k = 0; k < s->block; k++)
            for (c = 0; c < s->nch; c++) out[k * s->nch + c] += s->outn.data[c][k];
        any = true;
    }
    if (any && s->rvalid && s->refl && s->decode) {
        IPLAmbisonicsDecodeEffectParams dp;
        A.iplReflectionEffectApply(s->refl, &s->rparams, &s->sum1, &s->amb, NULL);
        memset(&dp, 0, sizeof(dp));
        dp.order = 1;
        dp.hrtf = s->hrtf;
        dp.orientation = s->lis;
        dp.binaural = s->binaural ? IPL_TRUE : IPL_FALSE;
        A.iplAmbisonicsDecodeEffectApply(s->decode, &dp, &s->amb, &s->dec);
        for (k = 0; k < s->block; k++)
            for (c = 0; c < s->nch; c++) out[k * s->nch + c] += s->dec.data[c][k] * 0.5f;
    }
}

#endif
