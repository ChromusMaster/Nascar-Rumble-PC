// Shaders of the scene effects (scenefx.c), written once for every GPU
// renderer: the prologue of each API (scenefx.c, k_pro_*) maps the HLSL names
// used here to GLSL 3.30, Shader Model 4/5 or Shader Model 3. Rules that keep
// it portable: float arithmetic only, floats written with a point, textures
// read with TEX (filtered, uv) or PNT (one texel; uv, size), V3(x) for a
// vector of equal parts, no array indexed by a variable, entry point fx_main
// that gets the pixel centre in the target.
// For Vulkan the programs are compiled beforehand (scripts/gen_spirv.py), one
// for every choice of options: each "#ifdef F_..." inside a function becomes
// "if (F_...) {" there (scenefx.c, vk_source), so what it holds must also be
// right as a block of its own: nothing declared in it is used after it.
//
// scripts/gen_scenefx.py turns this file into scenefx_src.h (run it after a
// change). "//@ name" starts a program or a shared part.
//
// Units: metres. View space: x right, y down, z forward (the game's). The
// scene buffer (T1 in most programs) holds depth, normal x, y and
// class + 8 * surface: 0 nothing (2D), 1 world, 2 other object, 3 car,
// 4 backdrop, 5 HUD drawn among the 3D. What the last one is away from a
// whole number, over 0.9, is how far the ground is drawn above the flat one
// that throws the shadows, along the normal (nr_xvtx.rise, up to 0.5 m).

//@ lib
#define OUTS K[0]
#define GSIZE K[1]
#define PROJ K[2]
#define RECT K[3]
#define SUNV K[4]
#define UPV K[5]
#define CAMX K[6]
#define CAMY K[7]
#define CAMZ K[8]
#define TIME K[9]
#define SUNC K[10]
#define ZENITH K[11]
#define HORIZON K[12]
#define PA K[13]
#define PB K[14]
#define PC K[15]
#define PD K[16]
#define PE K[17]
#define PF K[18]
#define SUNUV K[19]
#define X0 K[33]
#define X1 K[34]
#define X2 K[35]
float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float3 s2l(float3 c) { c = saturate(c); return lerp(pow((c + V3(0.055)) / 1.055, V3(2.4)), c / 12.92, step(c, V3(0.04045))); }
float3 l2s(float3 c) { c = saturate(c); return lerp(1.055 * pow(c, V3(1.0 / 2.4)) - V3(0.055), c * 12.92, step(c, V3(0.0031308))); }
float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float modp(float a, float b) { return a - b * floor(a / b); }
float cls(float4 g) { return modp(floor(g.w + 0.5), 8.0); }
float surf(float4 g) { return modp(floor((g.w + 0.5) / 8.0), 8.0); }
float rise(float4 g) { return (g.w - floor(g.w + 0.5)) / 0.9; }
float3 nrm(float4 g) { return float3(g.y, g.z, -sqrt(saturate(1.0 - g.y * g.y - g.z * g.z))); }
float3 vpos(float2 uv, float z) { return float3((uv.x * PROJ.x + PROJ.y) * z, (uv.y * PROJ.z + PROJ.w) * z, z); }
float2 vuv(float3 p) { return float2((p.x / p.z - PROJ.y) / PROJ.x, (p.y / p.z - PROJ.w) / PROJ.z); }
float3 wdir(float3 d) { return float3(dot(CAMX.xyz, d), dot(CAMY.xyz, d), dot(CAMZ.xyz, d)); }
float3 wpos(float3 p) { return wdir(p) + float3(CAMX.w, CAMY.w, CAMZ.w); }
float inrect(float2 uv) { return uv.x > RECT.x && uv.x < RECT.z && uv.y > RECT.y && uv.y < RECT.w ? 1.0 : 0.0; }
float2 torect(float2 uv) { return clamp(uv, RECT.xy + GSIZE.zw * 0.5, RECT.zw - GSIZE.zw * 0.5); }

//@ noise
// tiling value noise in T5: four independent channels, one cell per unit,
// period 255
float4 nz(float2 p) { return TEX(T5, (p - 255.0 * floor(p / 255.0) + 0.5) / 256.0); }
float fbm(float2 p) { float s = 0.0, a = 0.5; for (int i = 0; i < 4; i++) { s += a * nz(p).x; p = p * 2.03 + float2(0.31, 0.17); a *= 0.5; } return s / 0.9375; }
// noise in space, from the three planes weighted by the normal (triplanar)
float tri(float3 w, float3 n, float s) { float3 a = abs(n); a = a / (a.x + a.y + a.z + 0.0001);
  return nz(w.zy * s).x * a.x + nz(w.xz * s).y * a.y + nz(w.xy * s).z * a.z; }

//@ env
// light of the sky in a world direction: the panorama (T4) or the colours of
// the game's sky dome
float3 env(float3 d, float blur) {
  if (X1.x > 0.5) {
    float2 uv = float2(atan2(d.x, d.z) * 0.15915494 + 0.5, acos(clamp(d.y, -1.0, 1.0)) * 0.31830989);
    // the lower strip of the texture is a small blurred copy
    uv = blur > 0.5 ? float2(uv.x * 0.246 + 0.002, 0.8 + clamp(uv.y, 0.02, 0.98) * 0.2) : float2(uv.x, clamp(uv.y, 0.002, 0.998) * 0.8);
    return TEX(T4, uv).rgb * X1.y;
  }
  float k = saturate(d.y * 2.2);
  return lerp(HORIZON.rgb, ZENITH.rgb, k * (2.0 - k)) * (d.y < 0.0 ? 0.55 : 1.0);
}

//@ probelib
// the surroundings of the car (T7): six faces of 128 pixels side by side
// (x+, x-, y+, y-, z+, z-), below each a blurred one of 32
float4 probe_at(float3 d, float blur) {
  float3 a = abs(d); float f; float2 q;
  if (a.x >= a.y && a.x >= a.z) { f = d.x > 0.0 ? 0.0 : 1.0; q = float2(d.x > 0.0 ? -d.z : d.z, -d.y) / a.x; }
  else if (a.y >= a.z) { f = d.y > 0.0 ? 2.0 : 3.0; q = float2(d.x, d.y > 0.0 ? d.z : -d.z) / a.y; }
  else { f = d.z > 0.0 ? 4.0 : 5.0; q = float2(d.z > 0.0 ? d.x : -d.x, -d.y) / a.z; }
  q = q * 0.5 + 0.5;
  if (blur > 0.5) { q = clamp(q * 32.0, 0.5, 31.5); return TEX(T7, float2((f * 128.0 + q.x) / 768.0, (128.0 + q.y) / 160.0)); }
  q = clamp(q * 128.0, 0.5, 127.5); return TEX(T7, float2((f * 128.0 + q.x) / 768.0, q.y / 160.0)); }
// what is seen from p (relative to the camera, world axes) towards r: things
// are taken to be 30 m around the place the picture was made at (K[37])
float3 surroundings(float3 p, float3 r, float blur) {
  float3 o = p - K[37].xyz; float b = dot(o, r), c = dot(o, o) - 900.0; float t = c < 0.0 ? -b + sqrt(b * b - c) : 0.0;
  return s2l(probe_at(o + r * t, blur).rgb); }

//@ rtlib
// Rays through the game's meshes (rtgeo.h): T2 boxes, T3 triangles, T6 VRAM.
// Shaders with integers only (not Shader Model 3).
// K[38]: samples per VRAM pixel, instances, end of the track's boxes.
// K[39]: camera in the world. K[40 + 4 i]: instance i: rows world -> model,
// then root, end, radius, light.
GLOBAL float rt_t = 0.0; GLOBAL int rt_i = -1; GLOBAL float2 rt_b = float2(0.0, 0.0); GLOBAL float rt_light = 1.0;
GLOBAL float3 rt_flat = float3(0.0, 0.0, 0.0); // added to the origin for the track alone: from the drawn ground to the flat one
float4 bx(int i) { return FETCH(T2, i & 2047, i >> 11); }
float4 tx(int i) { return FETCH(T3, i & 2047, i >> 11); }
float4 vr(int x, int y) { return FETCH(T6, (x & 1023) * int(K[38].x), (y & 511) * int(K[38].y)); }
int v15(int x, int y) { float4 c = floor(vr(x, y) * 255.0 + 0.5); return (int(c.r) >> 3) | ((int(c.g) >> 3) << 5) | ((int(c.b) >> 3) << 10) | (c.a > 127.0 ? 32768 : 0); }
// texel of triangle i at uv; alpha 0: transparent
float4 picture(int i, float2 uv) {
  float4 p = tx(i * 6 + 3), q = tx(i * 6 + 4), m = tx(i * 6 + 5); int mode = int(m.w) & 3;
  if (int(m.w) >= 8) return float4(1.0, 1.0, 1.0, 1.0);
  float2 k = clamp(floor(uv + 0.5), q.xy, q.zw); int u = int(k.x), v = int(k.y), x = int(p.x), y = int(p.y) + v; float4 c;
  if (mode == 0) { int w = v15(x + (u >> 2), y); c = vr(int(p.z) + ((w >> ((u & 3) * 4)) & 15), int(p.w)); }
  else if (mode == 1) { int w = v15(x + (u >> 1), y); c = vr(int(p.z) + ((w >> ((u & 1) * 8)) & 255), int(p.w)); }
  else c = vr(x + u, y);
  return float4(c.rgb, dot(c, V4(1.0)) > 0.0 ? 1.0 : 0.0); }
float2 uv_of(int i, float2 b) { float3 w = float3(tx(i * 6).w, tx(i * 6 + 1).w, tx(i * 6 + 2).w), v = floor(w / 256.0), u = w - v * 256.0; float3 k = float3(1.0 - b.x - b.y, b.x, b.y); return float2(dot(u, k), dot(v, k)); }
// nearest thing on the ray (any: the first one found is enough); rt_i < 0: none
#ifdef DXR
// by the card itself (Direct3D 12, Shader Model 6.5): AS holds the track (mask
// 1, instance 0) and the instances of K[40...] (mask 2, from 1). The number of
// an instance is the first of its triangles. K[38].w 0: nothing there.
RaytracingAccelerationStructure AS : register(t8);
void ask(float3 o, float3 d, float tmin, uint mask, bool any) {
  RayDesc r; r.Origin = o; r.Direction = d; r.TMin = tmin; r.TMax = rt_t; RayQuery<RAY_FLAG_NONE> q;
  q.TraceRayInline(AS, any ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE, mask, r);
  while (q.Proceed()) { int i = int(q.CandidateInstanceID() + q.CandidatePrimitiveIndex()); if (picture(i, uv_of(i, q.CandidateTriangleBarycentrics())).a > 0.5) q.CommitNonOpaqueTriangleHit(); }
  if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { int k = int(q.CommittedInstanceIndex());
    rt_t = q.CommittedRayT(); rt_i = int(q.CommittedInstanceID() + q.CommittedPrimitiveIndex()); rt_b = q.CommittedTriangleBarycentrics(); rt_light = k > 0 ? K[39 + k * 4].w : 1.0; } }
void trace(float3 o, float3 d, float tmin, float tmax, float tself, bool any) {
  rt_t = tmax; rt_i = -1; if (K[38].w < 0.5) return; ask(o, d, tself, 2u, any); if (!(any && rt_i >= 0)) ask(o + rt_flat, d, tmin, 1u, any); }
#elif defined(RQ)
// the same with Vulkan's ray queries
layout(set = 2, binding = 0) uniform accelerationStructureEXT AS;
void ask(float3 o, float3 d, float tmin, uint mask, bool any) {
  rayQueryEXT q; rayQueryInitializeEXT(q, AS, any ? gl_RayFlagsTerminateOnFirstHitEXT : gl_RayFlagsNoneEXT, mask, o, tmin, d, rt_t);
  while (rayQueryProceedEXT(q)) { if (rayQueryGetIntersectionTypeEXT(q, false) == gl_RayQueryCandidateIntersectionTriangleEXT) {
    int i = rayQueryGetIntersectionInstanceCustomIndexEXT(q, false) + rayQueryGetIntersectionPrimitiveIndexEXT(q, false); if (picture(i, uv_of(i, rayQueryGetIntersectionBarycentricsEXT(q, false))).a > 0.5) rayQueryConfirmIntersectionEXT(q); } }
  if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionTriangleEXT) { int k = rayQueryGetIntersectionInstanceIdEXT(q, true);
    rt_t = rayQueryGetIntersectionTEXT(q, true); rt_i = rayQueryGetIntersectionInstanceCustomIndexEXT(q, true) + rayQueryGetIntersectionPrimitiveIndexEXT(q, true); rt_b = rayQueryGetIntersectionBarycentricsEXT(q, true); rt_light = k > 0 ? K[39 + k * 4].w : 1.0; } }
void trace(float3 o, float3 d, float tmin, float tmax, float tself, bool any) {
  rt_t = tmax; rt_i = -1; if (K[38].w < 0.5) return; ask(o, d, tself, 2u, any); if (!(any && rt_i >= 0)) ask(o + rt_flat, d, tmin, 1u, any); }
#else
void walk(float3 o, float3 d, float tmin, int root, int end, float light) {
  float3 inv = 1.0 / float3(abs(d.x) < 0.0000001 ? 0.0000001 : d.x, abs(d.y) < 0.0000001 ? 0.0000001 : d.y, abs(d.z) < 0.0000001 ? 0.0000001 : d.z); int i = root;
  LOOP for (int n = 0; n < RT_STEPS; n++) { if (i >= end) break;
    float4 a = bx(i * 2), b = bx(i * 2 + 1); float3 t0 = (a.xyz - o) * inv, t1 = (b.xyz - o) * inv, mn = min(t0, t1), mx = max(t0, t1);
    if (max(max(mn.x, mn.y), max(mn.z, tmin)) > min(min(mx.x, mx.y), min(mx.z, rt_t))) i = int(a.w);
    else { if (b.w >= 0.0) { int f = int(b.w) >> 3, c = int(b.w) & 7;
        LOOP for (int j = 0; j < c; j++) { int k = f + j; float3 v = tx(k * 6).xyz, e1 = tx(k * 6 + 1).xyz, e2 = tx(k * 6 + 2).xyz, p = cross(d, e2); float det = dot(e1, p);
          if (abs(det) > 0.000000000001) { det = 1.0 / det; float3 s = o - v, q = cross(s, e1); float u = dot(s, p) * det, w = dot(d, q) * det, r = dot(e2, q) * det;
            if (u >= 0.0 && w >= 0.0 && u + w <= 1.0 && r > tmin && r < rt_t) {
              int fl = int(tx(k * 6 + 5).w) >> 2; bool solid = true; if ((fl & 1) != 0) solid = picture(k, uv_of(k, float2(u, w))).a > 0.5;
              if (solid) { rt_t = r; rt_i = k; rt_b = float2(u, w); rt_light = light; } } } }
        i = int(a.w); } else i = i + 1; } } }
void trace(float3 o, float3 d, float tmin, float tmax, float tself, bool any) {
  rt_t = tmax; rt_i = -1;
  LOOP for (int k = 0; k < 22; k++) { if (float(k) >= K[38].z || (any && rt_i >= 0)) break;
    float4 r0 = K[40 + k * 4], r1 = K[41 + k * 4], r2 = K[42 + k * 4], m = K[43 + k * 4];
    float3 lo = float3(dot(r0.xyz, o) + r0.w, dot(r1.xyz, o) + r1.w, dot(r2.xyz, o) + r2.w), ld = float3(dot(r0.xyz, d), dot(r1.xyz, d), dot(r2.xyz, d));
    float b = dot(lo, ld), c = dot(lo, lo) - m.z * m.z;
    if (c < 0.0 || (b < 0.0 && b * b > c)) walk(lo, ld, tself, int(m.x), int(m.y), m.w); }
  if (!(any && rt_i >= 0)) walk(o + rt_flat, d, tmin, 0, int(K[38].w), 1.0); }
#endif
// colour of what was hit, linear
float3 hit_colour() { float4 m = tx(rt_i * 6 + 5); return s2l(saturate(picture(rt_i, uv_of(rt_i, rt_b)).rgb * m.rgb * rt_light)); }

//@ dxrvs
// corners of a pass, for the programs with DXR: a pipeline cannot mix shaders
// of the old and the new compiler. Same places as vs_main of d3d_shaders.h
cbuffer CB : register(b0) { float4 g_target; };
float4 vs_fx(float2 pos : POSITION, float4 fl : TEXCOORD2) : SV_Position {
  float w = fl.z > 0.0 ? fl.z : 1.0; return float4((pos.x / g_target.x * 2.0 - 1.0) * w, (1.0 - pos.y / g_target.y * 2.0) * w, fl.w, w); }

//@ rtsun
// the sun seen from each surface, through the game's geometry: x = share of
// it. T1 scene, T2 boxes, T3 triangles, T5 noise, T6 VRAM. X0.x: rays
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float c = cls(g); if (g.x <= 0.0 || c < 0.5 || c > 3.5) return V4(1.0);
  float3 n = nrm(g); if (dot(n, SUNV.xyz) <= 0.0) return V4(1.0);
  float3 p = vpos(uv, g.x), o = wdir(p + n * (0.02 + 0.0025 * p.z)) + K[39].xyz, s = wdir(SUNV.xyz), t = normalize(cross(s, abs(s.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0))), b = cross(s, t);
  float lit = 0.0, rot = ign(floor(px) + 5.588238 * floor(TIME.y)) * 6.2831853; int rays = int(X0.x); rt_flat = wdir(n * -rise(g));
  LOOP for (int i = 0; i < rays; i++) { float a = rot + float(i) * 2.3999632, r = sqrt((float(i) + frac(rot * 7.13)) / float(rays)) * 0.010;
    trace(o, normalize(s + t * cos(a) * r + b * sin(a) * r), c > 2.5 ? 0.05 : X0.y, 400.0, c > 2.5 ? 0.10 : 0.02, true); lit += rt_i < 0 ? 1.0 : 0.0; }
  return V4(lit / float(rays));
}

//@ rtlight
// what the surroundings hide (alpha) and the light they send (rgb), like
// "ao" but with rays: also from what is not on screen. Half resolution.
// T1 scene, T2 boxes, T3 triangles, T5 noise, T6 VRAM. X0: rays, start, reach
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float c = cls(g);
  if (X0.w > 0.5) { trace(K[39].xyz, normalize(wdir(vpos(uv, 1.0))), 0.1, 500.0, 0.1, false); return float4(rt_i < 0 ? float3(0.2, 0.3, 0.6) : hit_colour(), 1.0); }
  if (g.x <= 0.0 || c < 0.5 || c > 3.5) return float4(0.0, 0.0, 0.0, 1.0);
  float3 n = nrm(g), p = vpos(uv, g.x), o = wdir(p + n * (0.03 + 0.003 * p.z)) + K[39].xyz, w = wdir(n), t = normalize(cross(w, abs(w.y) < 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0))), b = cross(w, t);
  float3 gi = V3(0.0); float open = 0.0; int rays = int(X0.x); float2 q = float2(ign(floor(px) + 5.588238 * floor(TIME.y)), ign(floor(px.yx) + float2(17.0, 71.0) + 3.137 * floor(TIME.y)));
  LOOP for (int i = 0; i < rays; i++) { float2 h = frac(q + float(i) * float2(0.7548777, 0.5698403)); float a = h.x * 6.2831853, r = sqrt(h.y);
    trace(o, normalize(t * cos(a) * r + b * sin(a) * r + w * sqrt(1.0 - h.y)), c > 2.5 ? 0.05 : X0.y, X0.z, c > 2.5 ? 0.12 : 0.03, false);
    if (rt_i < 0) open += 1.0; else { float k = rt_t / X0.z; open += k * k; gi += hit_colour() * (1.0 - k); } }
  return float4(gi / float(rays) * 0.75, open / float(rays));
}

//@ probesky
// the sky behind the surroundings. T4 panorama
float4 fx_main(float2 px) {
  float f = floor(px.x / 128.0); float2 q = float2(px.x - f * 128.0, px.y) / 64.0 - 1.0; float3 d = float3(-q.x, -q.y, -1.0);
  if (f < 0.5) d = float3(1.0, -q.y, -q.x); else if (f < 1.5) d = float3(-1.0, -q.y, q.x); else if (f < 2.5) d = float3(q.x, 1.0, q.y); else if (f < 3.5) d = float3(q.x, -1.0, -q.y); else if (f < 4.5) d = float3(q.x, -q.y, 1.0);
  return float4(l2s(env(normalize(d), 0.0)), 1.0);
}

//@ probeblur
// the finished surroundings, and a blurred copy below them. T0 the faces
float4 fx_main(float2 px) {
  float4 s = float4(1.0 / 768.0, 1.0 / 128.0, 0.0, 0.0);
  if (px.y < 128.0) return TEX(T0, px * s.xy);
  float f = floor(px.x / 128.0); float2 q = float2(px.x - f * 128.0, px.y - 128.0) * 4.0; float3 c = V3(0.0); if (q.x > 130.0) return V4(0.0);
  LOOP for (int y = 0; y < 6; y++) { LOOP for (int x = 0; x < 6; x++) { float2 u = clamp(q + (float2(float(x), float(y)) - 2.5) * 7.0, 1.0, 127.0); c += s2l(TEX(T0, float2(f * 128.0 + u.x, u.y) * s.xy).rgb); } }
  return float4(l2s(c / 36.0), 1.0);
}

//@ shadowlib
// sun shadow maps: four cascades in a 2x2 atlas (T3), the height towards the
// sun of the nearest surface. K[20..31]: rows of the view-to-map matrices.
#define SM_SIZE 2048.0
float sm_at(float2 t) { return PNT(T3, t, V4(SM_SIZE)).x; }
float sm_cmp(float2 t, float2 lo, float2 hi, float d) { return sm_at(clamp(t, lo, hi)) > d ? 0.0 : 1.0; }
float sm_bil(float2 t, float2 lo, float2 hi, float d) {
  float2 f = t * SM_SIZE - 0.5, b = floor(f); f = f - b; b = (b + 0.5) / SM_SIZE; float s = 1.0 / SM_SIZE;
  return lerp(lerp(sm_cmp(b, lo, hi, d), sm_cmp(b + float2(s, 0.0), lo, hi, d), f.x),
              lerp(sm_cmp(b + float2(0.0, s), lo, hi, d), sm_cmp(b + float2(s, s), lo, hi, d), f.x), f.y); }
// place in the atlas (xy), height (z) and cascade radius (w); w = 0: outside
float4 sm_place(float3 p, out float2 lo) {
  float4 q = float4(p, 1.0); float3 a; float r;
  a = float3(dot(K[20], q), dot(K[21], q), dot(K[22], q)); r = K[32].x; lo = float2(0.0, 0.0);
  if (max(abs(a.x), abs(a.y)) > 0.95) { a = float3(dot(K[23], q), dot(K[24], q), dot(K[25], q)); r = K[32].y; lo = float2(0.5, 0.0); }
  if (max(abs(a.x), abs(a.y)) > 0.95) { a = float3(dot(K[26], q), dot(K[27], q), dot(K[28], q)); r = K[32].z; lo = float2(0.0, 0.5); }
  if (max(abs(a.x), abs(a.y)) > 0.95) { a = float3(dot(K[29], q), dot(K[30], q), dot(K[31], q)); r = K[32].w; lo = float2(0.5, 0.5); }
  if (max(abs(a.x), abs(a.y)) > 0.98) r = 0.0;
  return float4(lo + (a.xy * 0.5 + 0.5) * 0.5, a.z, r);
}

//@ ao
// ambient occlusion around the point (alpha) and, with SSGI, the light its
// surroundings send to it (rgb). Half resolution. T0 picture, T1 scene.
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float c = cls(g);
  if (g.x <= 0.0 || c < 0.5 || c > 3.5) return float4(0.0, 0.0, 0.0, 1.0);
  float3 n = nrm(g), p = vpos(uv, g.x); float rot = ign(floor(px)) * 6.2831853;
  p += n * (0.004 + 0.0015 * p.z);
  float2 k = float2(1.0 / (p.z * PROJ.x), 1.0 / (p.z * PROJ.z));
  float occ = 0.0, wsum = 0.0; float2 r0 = min(X0.x * k, float2(0.12, 0.16));
  LOOP for (int i = 0; i < 12; i++) {
    float a = rot + float(i) * 2.3999632, r = sqrt((float(i) + 0.5) / 12.0); float2 u = uv + float2(cos(a), sin(a)) * r * r0;
    float4 h = PNT(T1, torect(u), GSIZE); float hc = cls(h);
    if (h.x > 0.0 && hc > 0.5 && hc < 3.5) {
      float3 d = vpos(torect(u), h.x) - p; float dd = dot(d, d);
      occ += saturate((dot(n, d) - 0.03 * X0.x) / sqrt(dd + 0.0001)) * saturate(1.0 - dd / (X0.x * X0.x)); }
    wsum += 1.0;
  }
  float ao = saturate(1.0 - occ / wsum * 2.6); float3 gi = V3(0.0);
#ifdef F_GI
  float2 r1 = min(X0.y * k, float2(0.3, 0.4));
  LOOP for (int j = 0; j < 16; j++) {
    float a = rot + 1.7 + float(j) * 2.3999632, r = (float(j) + 0.5) / 16.0; float2 u = uv + float2(cos(a), sin(a)) * r * r1;
    float4 h = PNT(T1, torect(u), GSIZE); float hc = cls(h);
    if (h.x > 0.0 && hc > 0.5 && hc < 3.5) {
      float3 d = vpos(torect(u), h.x) - p; float dd = dot(d, d) + 0.01; d = d / sqrt(dd);
      gi += s2l(TEX(T0, torect(u)).rgb) * (saturate(dot(n, d)) * saturate(dot(nrm(h), -d) + 0.15) * r / (1.0 + dd * 0.35)); }
  }
  gi = gi * (2.2 / 16.0) * 3.0;
#endif
  return float4(gi, ao);
}

//@ blur
// depth-aware blur of the above. T0 the values, T1 scene. X0.xy: step (uv)
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float4 s = TEX(T0, uv); float w = 1.0; float3 n = nrm(g);
  if (g.x <= 0.0) return s;
  LOOP for (int i = 0; i < 8; i++) {
    float o = float(i) - 3.5; o = o + (o < 0.0 ? -0.5 : 0.5); float2 u = torect(uv + X0.xy * o); float4 h = PNT(T1, u, GSIZE);
    float k = exp(-o * o * 0.09) * saturate(1.0 - abs(h.x - g.x) / (0.05 + 0.03 * g.x)) * saturate(dot(n, nrm(h)) * 2.0 - 1.0);
    if (cls(h) > 3.5 || h.x <= 0.0) k = 0.0;
    s += TEX(T0, u) * k; w += k;
  }
  return s / w;
}

//@ light
// light on the surfaces: occlusion, bounce, sun shadows, highlights, relief,
// rain and snow on the ground. T0 picture, T1 scene, T2 occlusion/bounce,
// T3 shadow maps, T4 previous positions (alpha: baked sky visibility), T5
// noise. The result is linear light; alpha is what the surface reflects.
#ifdef F_SHADOW
float sun_shadow(float3 p, float3 n, float2 px) {
  float2 lo; float4 m = sm_place(p + n * (0.03 + 0.003 * p.z), lo); if (m.w <= 0.0) return 1.0;
  float texel = m.w * 4.0 / SM_SIZE; m = sm_place(p + n * (0.03 + 0.002 * p.z + texel * 1.5), lo); if (m.w <= 0.0) return 1.0;
  float d = m.z + 0.03 + texel * 1.2; float2 a = lo + V2(1.5 / SM_SIZE), b = lo + V2(0.5 - 1.5 / SM_SIZE);
#ifdef F_HARD
  return sm_bil(m.xy, a, b, d);
#else
  float rot = ign(floor(px) + 5.588238 * floor(TIME.y)) * 6.2831853, rad = 1.6 / SM_SIZE;
#ifdef F_PCSS
  float sum = 0.0, cnt = 0.0, sr = 0.45 / (m.w * 4.0);
  LOOP for (int i = 0; i < 12; i++) { float t = rot + float(i) * 2.3999632, r = sqrt((float(i) + 0.5) / 12.0);
    float h = sm_at(clamp(m.xy + float2(cos(t), sin(t)) * r * sr, a, b)); if (h > d) { sum += h; cnt += 1.0; } }
  if (cnt < 0.5) return 1.0;
  rad = clamp((sum / cnt - d) * 0.09 / (m.w * 4.0), 1.2 / SM_SIZE, sr);
#endif
  float lit = 0.0;
  LOOP for (int j = 0; j < 16; j++) { float t = rot + float(j) * 2.3999632, r = sqrt((float(j) + 0.5) / 16.0);
    lit += sm_cmp(m.xy + float2(cos(t), sin(t)) * r * rad, a, b, d); }
  return lit / 16.0;
#endif
}
#endif
#ifdef F_CONTACT
float contact(float3 p, float3 n, float2 px) {
  float len = 0.25 + 0.02 * p.z, t0 = ign(floor(px) + 5.588238 * floor(TIME.y)), s = 0.0; float3 q = p + n * (0.01 + 0.002 * p.z);
  LOOP for (int i = 0; i < 10; i++) {
    float3 r = q + SUNV.xyz * len * (float(i) + t0) * 0.1; if (r.z > 0.2) { float2 u = vuv(r); float4 h = PNT(T1, u, GSIZE); float c = cls(h);
      if (inrect(u) > 0.5 && c > 0.5 && c < 3.5 && h.x > 0.0 && r.z - h.x > 0.01 + 0.002 * p.z && r.z - h.x < 0.35) s = 1.0; } }
  return 1.0 - s;
}
#endif
#ifdef F_MAT
float ggx(float3 n, float3 v, float3 l, float rough, float f0) {
  float3 h = normalize(v + l); float a = rough * rough, a2 = a * a, nh = saturate(dot(n, h)), nl = saturate(dot(n, l)), nv = saturate(dot(n, v)) + 0.001;
  float dd = nh * nh * (a2 - 1.0) + 1.0, k = (rough + 1.0) * (rough + 1.0) * 0.125;
  float f = f0 + (1.0 - f0) * pow(1.0 - saturate(dot(v, h)), 5.0);
  return a2 / (3.1415927 * dd * dd) * f * nl / (4.0 * (nv * (1.0 - k) + k) * (nl * (1.0 - k) + k)); }
#endif
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float3 src = PNT(T0, uv, OUTS).rgb; float4 g = PNT(T1, uv, GSIZE); float c = cls(g), m = surf(g); float3 col = s2l(src);
  if (c > 3.5 && c < 4.5) {
    // a crack between two polygons (the game's own seams): the backdrop shows
    // in one pixel between two of the same surface. It gets their light
    float2 e = float2(GSIZE.z, 0.0), f = float2(0.0, GSIZE.w); float4 a = PNT(T1, uv - e, GSIZE), b = PNT(T1, uv + e, GSIZE); if (cls(a) > 2.5 || cls(b) > 2.5) { a = PNT(T1, uv - f, GSIZE); b = PNT(T1, uv + f, GSIZE); }
    if (cls(a) > 0.5 && cls(a) < 2.5 && cls(b) > 0.5 && cls(b) < 2.5 && abs(a.x - b.x) < 0.02 * a.x + 0.1) { g = a; c = cls(g); m = surf(g); } }
  if (g.x <= 0.0 || c < 0.5 || c > 3.5) return float4(col, 0.0);
  float3 n = nrm(g), p = vpos(uv, g.x), w = wpos(p), v = -normalize(p), wn = wdir(n); float up = dot(n, UPV.xyz), refl = 0.0;
  float3 bent = n; float far_k = saturate(1.0 - p.z / 60.0);
#ifdef F_MAT
  if (c < 2.5) {
    // relief: the brightness of the texture as height, tilting the normal
    float2 e = GSIZE.zw * max(1.0, GSIZE.x / 640.0); float l0 = luma(src);
    float dx = luma(TEX(T0, torect(uv + float2(e.x, 0.0))).rgb) - luma(TEX(T0, torect(uv - float2(e.x, 0.0))).rgb);
    float dy = luma(TEX(T0, torect(uv + float2(0.0, e.y))).rgb) - luma(TEX(T0, torect(uv - float2(0.0, e.y))).rgb);
    float3 t = float3(dx, dy, 0.0); t = t - n * dot(t, n); bent = normalize(n - t * 2.2 * far_k * saturate(1.0 - abs(dx) - abs(dy)));
    // detail finer than the texture, near the camera, in all three planes
    float near_k = saturate(1.0 - p.z / 14.0);
    if (near_k > 0.0) col *= 1.0 + (tri(w, wn, 12.0) + tri(w, wn, 45.0) - 1.0) * 0.30 * near_k * near_k;
  }
#endif
  float3 amb = V3(1.0); float4 a = V4(0.0);
#ifdef F_AO
  a = TEX(T2, uv); amb *= lerp(1.0, a.a, PA.x);
#endif
#ifdef F_BAKED
  float bk = PNT(T4, uv, GSIZE).a; if (bk > 0.0) amb *= lerp(1.0, saturate(0.25 + (bk - 0.02) * 1.15), 0.75);
#endif
  float ndl = dot(n, SUNV.xyz), sh = 1.0;
#ifdef F_SHADOW
  if (ndl > 0.0) sh = sun_shadow(p - n * rise(g), n, px);
#endif
#ifdef F_RTSUN
  if (ndl > 0.0) sh = PNT(T3, uv, GSIZE).x;
#endif
#ifdef F_CONTACT
  if (ndl > 0.02 && p.z < 40.0) sh = min(sh, contact(p, n, px));
#endif
  // the game's textures and vertex colours already hold the light of the
  // sun: a shadow takes its share away, more where the sun falls straight
  float share = PA.z * smoothstep(0.0, 0.35, ndl) * SUNV.w;
  float3 light = lerp(V3(1.0 + 0.14 * share), float3(0.36, 0.39, 0.48), (1.0 - sh) * share);
#ifdef F_MAT
  if (SUNV.w > 0.5 && c < 2.5) light *= clamp(1.0 + (dot(bent, SUNV.xyz) - ndl) * 1.4 * sh, 0.55, 1.5);
#endif
  float3 lit = col * amb * light;
#ifdef F_GI
  lit += (col * 0.85 + V3(0.02)) * a.rgb * PA.y;
#endif
  float wet = 0.0;
#ifdef F_RAIN
  if (c < 2.5) { float pud = smoothstep(0.44, 0.58, fbm(w.xz * 0.25)); wet = PB.z * smoothstep(0.75, 0.95, up) * (0.45 + 0.55 * pud);
    lit *= lerp(V3(1.0), float3(0.55, 0.57, 0.60), wet * 0.85); refl = wet * lerp(0.35, 1.0, pud); }
  else { wet = PB.z * 0.5; }
#endif
#ifdef F_SNOW
  { float nn = tri(w, wn, 0.5) * 0.6 + tri(w, wn, 5.0) * 0.4; float cover = PB.w * (c > 2.5 ? 0.30 : 1.0);
    float sn = smoothstep(0.72 - cover * 0.52, 0.98 - cover * 0.55, up * 0.72 + nn * 0.38); if (m > 2.5 && m < 3.5) sn = max(sn, smoothstep(0.55, 0.75, nn) * cover);
    float road = m > 0.5 && m < 1.5 && up > 0.9 ? 0.45 : 1.0; float3 white = float3(0.74, 0.80, 0.88) * amb * light * (0.55 + 0.45 * saturate(luma(col) * 3.0 + 0.35));
    lit = lerp(lit, white, saturate(sn * road)); }
#endif
#ifdef F_MAT
  { float rough = c > 2.5 ? 0.32 : 0.62, f0 = 0.04;
    if (c < 2.5) { if (m > 1.5) rough = 0.78; if (m > 2.5) rough = 0.70; if (m > 3.5) { rough = 0.16; f0 = 0.03; } }
    rough = lerp(rough, 0.14, wet);
    float3 sp = SUNC.rgb * (ggx(bent, v, SUNV.xyz, rough, f0) * SUNC.w * sh * SUNV.w * lerp(0.45, 1.0, saturate(luma(col) * 4.0)));
    // clear coat: a second, smooth layer over the paint
    if (c > 2.5) sp += SUNC.rgb * (ggx(n, v, SUNV.xyz, 0.13, 0.05) * SUNC.w * 0.5 * sh * SUNV.w);
    // light through leaves when the sun is behind them
    if (m > 2.5 && m < 3.5 && c < 2.5) lit += col * SUNC.rgb * pow(saturate(dot(v, -SUNV.xyz)), 4.0) * 0.55 * sh * SUNV.w;
    lit += min(sp, V3(2.5));
  }
#endif
#ifdef F_SSR
  { float fr = pow(1.0 - saturate(dot(n, v)), 5.0); float top = max(max(col.r, col.g), col.b), dull = 1.0 - (top - min(min(col.r, col.g), col.b)) / max(top, 0.001);
    // glass is dark, without a colour of its own and leans up; dark paint is not glass
    if (c > 2.5) refl = REFL_CAR + REFL_GLASS * saturate(1.0 - luma(col) * 5.0) * smoothstep(0.35, 0.65, dull) * smoothstep(0.05, 0.35, up) + REFL_RIM * fr; else if (m > 3.5 && up > 0.8) refl = max(refl, 0.10 + 0.9 * fr); else refl = refl * (0.10 + 0.9 * fr); }
#else
  refl = 0.0;
#endif
  return float4(lit, refl);
}

//@ ssr
// reflections traced through the scene buffer, with the light of the sky
// where nothing is hit. T0 lit picture (alpha: share), T1 scene, T4 panorama,
// T5 noise
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 s = PNT(T0, uv, OUTS); if (s.a < 0.004) return float4(s.rgb, 1.0);
  float4 g = PNT(T1, uv, GSIZE); float3 p = vpos(uv, g.x), n = nrm(g); float c = cls(g);
  if (c < 2.5) { float3 w = wpos(p); float2 q = w.xz * 4.0 + TIME.xx * float2(1.3, 0.9); float k = PB.z > 0.0 ? 0.035 : 0.02;
    n = normalize(n + (nz(q).x - 0.5) * k * CAMX.xyz + (nz(q + float2(37.0, 71.0)).y - 0.5) * k * CAMZ.xyz); }
  float3 r = reflect(normalize(p), n); float3 hit = V3(0.0); float ok = 0.0;
  float t = 0.05 + 0.01 * p.z, st = 0.10 + 0.012 * p.z, last = 0.0; float jit = ign(floor(px) + 5.588238 * floor(TIME.y)); p += n * (0.01 + 0.002 * p.z);
  t += st * jit;
  // no break and no loop inside: Shader Model 3 cards get those wrong
  float found = 0.0, a = 0.0, b = 0.0, far_ = 0.0;
  LOOP for (int i = 0; i < 30; i++) { if (found < 0.5) {
    float3 q = p + r * t; float2 u = vuv(q);
    if (q.z < 0.3 || q.z > 500.0 || inrect(u) < 0.5) found = 2.0;
    else { float4 h = PNT(T1, u, GSIZE); float hc = cls(h), dz = q.z - h.x;
      if (h.x > 0.0 && hc > 0.5 && hc < 3.5 && dz > 0.0 && dz < 0.25 + st * 1.6) { found = 1.0; a = last; b = t; far_ = float(i); }
      last = t; t += st; st *= 1.13; } } }
  if (found > 0.5 && found < 1.5) {
    LOOP for (int j = 0; j < 5; j++) { float mid = (a + b) * 0.5; float3 qm = p + r * mid; if (qm.z > PNT(T1, vuv(qm), GSIZE).x) b = mid; else a = mid; }
    float2 uh = vuv(p + r * b), ed = min(uh - RECT.xy, RECT.zw - uh) / (RECT.zw - RECT.xy);
    ok = saturate(min(ed.x, ed.y) * 12.0) * saturate(1.5 - far_ / 24.0); hit = PNT(T0, uh, OUTS).rgb; }
  float3 wr = wdir(r); float vis = saturate(dot(r, UPV.xyz) * 1.5 + 0.55);
  float3 sky = env(wr, c > 2.5 ? 0.0 : 1.0);
#ifdef F_PROBE
  sky = K[37].w > 0.5 ? surroundings(wdir(p), wr, c > 2.5 ? 0.0 : 1.0) : sky * vis; vis = 1.0;
#endif
#ifdef F_RT
  if (ok < 0.98) { trace(wdir(p + n * 0.02) + K[39].xyz, wr, c > 2.5 ? 0.05 : X0.y, X0.z, c > 2.5 ? 0.25 : 0.03, false);
    if (rt_i >= 0) { float3 k = hit_colour(); sky = lerp(k, HORIZON.rgb, saturate(rt_t * HORIZON.w * 0.004)); vis = 1.0; } else { sky = env(wr, c > 2.5 ? 0.0 : 1.0); vis = 1.0; } }
#endif
  float3 col = lerp(sky * vis, hit, ok);
  return float4(lerp(s.rgb, col, saturate(s.a)), 1.0);
}

//@ fog
// air between the camera and the scene, half resolution: light scattered
// towards the eye (rgb) and what is left of the scene (alpha). Marched
// through the shadow maps with F_SHAFTS. T1 scene, T3 shadow maps, T5 noise.
// X0.x how much of a sun there is (little at night)
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float c = cls(g); float z = g.x;
  if (c < 0.5 || c > 4.5) return float4(0.0, 0.0, 0.0, 1.0);
  float3 dir = vpos(uv, 1.0); float k = length(dir); dir = dir / k; float len = c > 3.5 ? 260.0 : min(z * k, 420.0); float3 wd = wdir(dir);
  float mu = dot(dir, SUNV.xyz) * SUNV.w, gg = 0.62, ph = (1.0 - gg * gg) / pow(abs(1.0 + gg * gg - 2.0 * gg * mu), 1.5) * 0.25;
  float3 sun = SUNC.rgb * ph * SUNV.w * X0.x, sky = lerp(HORIZON.rgb, ZENITH.rgb, 0.25);
  float dens = HORIZON.w * 0.011; float jit = ign(floor(px) + 5.588238 * floor(TIME.y)); float3 acc = V3(0.0); float tr = 1.0, t0 = 0.0;
  LOOP for (int i = 0; i < 18; i++) {
    float t1 = len * pow((float(i) + 1.0) / 18.0, 1.8), dt = t1 - t0, t = t0 + dt * jit; float3 q = dir * t; float h = UPV.w + wd.y * t;
    float d = dens * exp(-max(h, 0.0) * PC.x);
#ifdef F_NOISE
    float3 w = wpos(q); d *= 0.55 + 0.9 * nz(w.xz * 0.05 + TIME.xx * 0.12).x;
#endif
    float s = 1.0;
#ifdef F_SHAFTS
    { float2 lo; float4 m = sm_place(q, lo); if (m.w > 0.0) s = sm_cmp(m.xy, lo, lo + V2(0.5), m.z + 0.2); }
#endif
    float a = exp(-d * dt); acc += (sky * 0.75 + sun * (s * 2.4)) * (tr * (1.0 - a)); tr *= a; t0 = t1;
  }
  return float4(acc, tr);
}

//@ rays
// rays around the sun: how much sky is seen along the way to it. T1 scene,
// T0 those of the picture before (X0.x: there are some), which moved with the
// sun by X0.yz: a post or a car in front of the sun for one picture must not
// switch the light of the whole picture off and on
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw, d = (SUNUV.xy - uv) / 40.0; float s = 0.0, w = 1.0, sum = 0.0; float2 u = uv + d * ign(floor(px));
  LOOP for (int i = 0; i < 40; i++) { float c = cls(PNT(T1, clamp(u, RECT.xy, RECT.zw), GSIZE)); float2 e = (u - SUNUV.xy) * float2(SUNUV.w, 1.0);
    s += (inrect(u) > 0.5 ? (c > 3.5 && c < 4.5 ? 1.0 : 0.0) : 0.6) * w * exp(-dot(e, e) * 14.0); sum += w; w *= 0.965; u += d; }
  s = s / sum; if (X0.x > 0.5) { float2 h = uv + X0.yz; if (inrect(h) > 0.5) s = lerp(TEX(T0, torect(h)).x, s, 0.22); }
  return V4(s);
}

//@ air
// sky, clouds, fog, rays and falling rain or snow over the lit scene.
// T0 lit picture, T1 scene, T2 fog, T3 rays, T4 panorama, T5 noise
#ifdef F_CLOUDS
float cloud(float3 q) { float s = fbm(q.xz * 0.0013 + TIME.xx * 0.012 + float2(q.y * 0.0004, 0.0)); s = s + (nz(q.xz * 0.013 + q.yy * 0.009).y - 0.5) * 0.10;
  float h = saturate((q.y - 900.0) / 700.0); return saturate((s - (0.66 - ZENITH.w * 0.26)) * 7.0) * saturate(h * 6.0) * saturate((1.0 - h) * 2.5); }
#endif
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float3 col = PNT(T0, uv, OUTS).rgb; float4 g = PNT(T1, uv, GSIZE); float c = cls(g), dome = c > 3.5 && c < 4.5 && surf(g) < 0.5 ? 1.0 : 0.0;
  if (c < 0.5 || c > 4.5) return float4(col, 1.0);
  float3 dir = normalize(vpos(uv, 1.0)), wd = wdir(dir); float dist = c > 3.5 ? 1000.0 : g.x;
#ifdef F_SKY
  if (dome > 0.5) col = env(wd, 0.0);
#endif
#ifdef F_CLOUDS
  if (dome > 0.5 && wd.y > 0.015) {
    float t0 = 900.0 / wd.y, dt = 700.0 / wd.y / 10.0, tr = 1.0; float3 acc = V3(0.0), sw = wdir(SUNV.xyz); float jit = ign(floor(px) + 5.588238 * floor(TIME.y));
    float mu = saturate(dot(dir, SUNV.xyz) * SUNV.w), sil = 0.65 + 1.6 * pow(mu, 12.0);
    LOOP for (int i = 0; i < 10; i++) { float3 q = wd * (t0 + dt * (float(i) + jit)); float d = cloud(q);
      if (d > 0.01) { float s = exp(-cloud(q + sw * 130.0) * 2.4); float a = 1.0 - exp(-d * 0.75); acc += (SUNC.rgb * s * sil * 0.80 + lerp(ZENITH.rgb, HORIZON.rgb, 0.8) * 0.45) * a * tr; tr *= 1.0 - a; } }
    float fade = smoothstep(0.015, 0.16, wd.y); col = lerp(col, acc + col * tr, fade); }
#endif
#ifdef F_GREY
  // an overcast sky
  if (dome > 0.5) { float l = luma(col); col = lerp(col, float3(0.90, 0.95, 1.0) * (l * 0.95 + 0.10), 0.35 + 0.55 * PB.y); }
#endif
#ifdef F_FOG
  { float4 f = TEX(T2, uv); if (dome > 0.5) { float k = 1.0 - saturate(wd.y * 3.0) * 0.8; f = lerp(float4(0.0, 0.0, 0.0, 1.0), f, k); } col = col * f.a + f.rgb; }
#endif
#ifdef F_RAYS
  col += SUNC.rgb * (TEX(T3, uv).x * SUNUV.z * PD.w * 0.55);
#endif
#ifdef F_RAIN
  { float ang = atan2(wd.x, wd.z) * 0.15915494, slope = wd.y / max(sqrt(wd.x * wd.x + wd.z * wd.z), 0.05); float a = 0.0;
    LOOP for (int i = 0; i < 4; i++) { float r = 1.6 * pow(2.1, float(i)); if (r < dist) {
      float2 q = float2(ang * floor(r * 6.2831853 / 0.09), slope * r * 0.42 + TIME.x * 3.6 + float(i) * 0.37); q.x += q.y * 0.35; float col_i = floor(q.x); float4 h = nz(float2(col_i, float(i) * 31.0 + 7.0));
      float y = frac(q.y * (0.55 + h.y * 0.5) + h.z * 7.0), x = abs(frac(q.x) - 0.5); a += smoothstep(0.32, 0.05, x) * smoothstep(0.0, 0.05, y) * smoothstep(0.30, 0.05, y) * step(1.0 - PB.y * 0.75, h.x * 0.9 + 0.32) * (0.20 / (1.0 + float(i) * 0.35)); } }
    col = lerp(col, lerp(HORIZON.rgb, V3(0.75), 0.4), saturate(a)); }
#endif
#ifdef F_SNOW
  { float ang = atan2(wd.x, wd.z), slope = wd.y / max(sqrt(wd.x * wd.x + wd.z * wd.z), 0.05); float a = 0.0;
    LOOP for (int i = 0; i < 6; i++) { float r = 0.9 * pow(1.75, float(i)); if (r < dist) {
      float cell = 0.22 + 0.05 * float(i), turn = floor(r * 6.2831853 / cell); float2 q = float2(ang * 0.15915494 * turn, (slope * r + TIME.x * (1.0 + 0.12 * float(i))) / cell); q.x += sin(TIME.x * 0.7 + q.y * 0.35) * 0.35;
      float2 id = floor(q), f = frac(q) - 0.5; float4 h = nz(id + float(i) * float2(37.0, 83.0)); f -= (h.xy - 0.5) * 0.7;
      float rad = 0.035 + 0.05 * h.z; a += smoothstep(rad * 1.7, rad * 0.4, length(f)) * step(1.0 - PB.y * 0.7, h.w * 0.85 + 0.30) * 0.85; } }
    col = lerp(col, V3(0.86), saturate(a)); }
#endif
  return float4(col, 1.0);
}

//@ taa
// temporal anti-aliasing: the frames before, moved to where their surfaces
// are now, averaged with this one. The target may be larger than the picture
// (TSR): each frame is drawn shifted by a fraction of a pixel, so its samples
// fill the finer grid. T0 picture, T1 scene, T2 history, T3 previous positions
float3 ycc(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0.0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 rgb_(float3 c) { float t = c.x - c.z; return float3(t + c.y, c.x + c.z, t - c.y); }
float3 comp(float3 c) { return c / (1.0 + luma(c)); }
float3 expd(float3 c) { return c / max(1.0 - luma(c), 0.02); }
// the history through a sharp (Catmull-Rom) filter: it is moved every frame
// and a plain bilinear one would blur it a little more each time
float3 hist(float2 u) {
  float2 q = u * OUTS.xy, c = floor(q - 0.5) + 0.5, f = q - c, w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
  float2 w12 = w1 + w2, p0 = (c - 1.0) * OUTS.zw, p3 = (c + 2.0) * OUTS.zw, p12 = (c + w2 / w12) * OUTS.zw;
  float3 r = TEX(T2, float2(p12.x, p0.y)).rgb * (w12.x * w0.y) + TEX(T2, float2(p0.x, p12.y)).rgb * (w0.x * w12.y) + TEX(T2, p12).rgb * (w12.x * w12.y)
    + TEX(T2, float2(p3.x, p12.y)).rgb * (w3.x * w12.y) + TEX(T2, float2(p12.x, p3.y)).rgb * (w12.x * w3.y);
  return max(r / (w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y), V3(0.0)); }
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw, us = uv + TIME.zw; float2 ip = floor(us * GSIZE.xy); float3 m1 = V3(0.0), m2 = V3(0.0), cur = V3(0.0); float ws = 0.0, near_z = 1e9; float2 near_u = uv;
  LOOP for (int i = 0; i < 9; i++) {
    float2 o = float2(modp(float(i), 3.0) - 1.0, floor(float(i) / 3.0) - 1.0); float2 q = clamp(ip + o, V2(0.0), GSIZE.xy - 1.0), u = (q + 0.5) * GSIZE.zw;
    float3 s = ycc(comp(PNT(T0, u, GSIZE).rgb)); m1 += s; m2 += s * s; float2 d = (u - us) * GSIZE.xy * X0.y; float w = exp(-dot(d, d) * X0.w); cur += s * w; ws += w;
    float4 g = PNT(T1, u, GSIZE); if (g.x > 0.0 && g.x < near_z && cls(g) < 4.5) { near_z = g.x; near_u = u; } }
  cur = cur / max(ws, 0.0001); m1 = m1 / 9.0; m2 = sqrt(max(m2 / 9.0 - m1 * m1, V3(0.0)));
  float4 g = PNT(T1, near_u, GSIZE); float c = cls(g); float4 pv = PNT(T3, near_u, GSIZE); float3 now = expd(rgb_(cur));
  if (X0.x < 0.5 || c < 0.5 || c > 4.5 || pv.z <= 0.0) return float4(now, 1.0);
  float2 pu = float2((pv.x / pv.z - K[36].y) / K[36].x, (pv.y / pv.z - K[36].w) / K[36].z); float2 hu = uv + (pu - near_u + TIME.zw);
  if (inrect(hu) < 0.5) return float4(now, 1.0);
  float3 h = ycc(comp(hist(hu))); float2 mv = (hu - uv) * GSIZE.xy; float sp = saturate(length(mv) * 0.05);
  float gam = lerp(1.35, 0.9, sp); float3 lo = m1 - m2 * gam, hi = m1 + m2 * gam; lo = min(lo, cur); hi = max(hi, cur);
  h = clamp(h, lo, hi); float conf = saturate(ws * X0.z); float a = lerp(0.09, 0.22, sp) * lerp(0.35, 1.0, conf); if (X1.x > 0.5) a = lerp(a, 1.0, TEX(T4, uv).x * 0.85);
  return float4(max(expd(rgb_(lerp(h, cur, a))), V3(0.0)), 1.0);
}

//@ mblur
// motion blur along the way each surface moved since the frame before.
// T0 picture, T1 scene, T3 previous positions, T2 the effects (X0.x: there
// are some): those stay sharp and do not run into what moves behind them, or
// the shield and the glow of the tyres look like flames
float still(float2 u) { return X0.x > 0.5 ? TEX(T2, u).x : 0.0; }
float2 vel(float2 u) { float4 pv = PNT(T3, u, GSIZE); if (pv.z <= 0.0) return V2(0.0);
  return u - float2((pv.x / pv.z - K[36].y) / K[36].x, (pv.y / pv.z - K[36].w) / K[36].z); }
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float3 col = TEX(T0, uv).rgb; float4 g = PNT(T1, uv, GSIZE); float c = cls(g); if (c < 0.5 || c > 4.5) return float4(col, 1.0);
  float2 v = vel(uv) * (PF.y * (1.0 - still(uv))); float l = length(v * float2(SUNUV.w, 1.0)); if (l > 0.055) v *= 0.055 / l; if (l * OUTS.y < 0.7) return float4(col, 1.0);
  float j = ign(floor(px) + 5.588238 * floor(TIME.y)) - 0.5, w = 1.0;
  LOOP for (int i = 0; i < 10; i++) { float t = (float(i) + 0.5 + j) / 10.0 - 0.5; float2 u = uv + v * t; if (inrect(u) > 0.5) { float4 h = PNT(T1, u, GSIZE); float hc = cls(h);
    // a nearer surface that stays sharp (the player's car) does not smear
    float k = hc > 4.5 ? 0.0 : (h.x < g.x - 0.6 && length(vel(u) * PF.y) < l * 0.35 && hc < 3.5 ? 0.0 : 1.0); k *= 1.0 - still(u); col += TEX(T0, u).rgb * k; w += k; } }
  return float4(col / w, 1.0);
}

//@ dof
// depth of field with a round bokeh. T0 picture, T1 scene, T2 the effects of
// the game (X0.x: there are some): they are not as far as what is behind them
float coc(float4 g) { float c = cls(g); if (c < 0.5 || c > 4.5 || (c > 2.5 && c < 3.5 && g.x < PF.w + 3.0)) return 0.0; float z = c > 3.5 ? 1000.0 : g.x; float k = abs(1.0 / max(z, 0.5) - 1.0 / PF.w) * PF.w; return saturate((k - 0.25) * 0.85) * (z < PF.w ? 0.7 : 1.0) * PF.z * 0.011; }
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float r = coc(g); if (X0.x > 0.5) r *= 1.0 - TEX(T2, uv).x; float3 col = TEX(T0, uv).rgb; float rot = ign(floor(px)) * 6.2831853; float w = 1.0; float3 s = col; float mx = PF.z * 0.011;
  if (cls(g) < 0.5 || cls(g) > 4.5) return float4(col, 1.0);
  LOOP for (int i = 0; i < 26; i++) { float a = rot + float(i) * 2.3999632, d = sqrt((float(i) + 0.5) / 26.0) * mx; float2 u = torect(uv + float2(cos(a) / SUNUV.w, sin(a)) * d);
    float4 h = PNT(T1, u, GSIZE); float hr = coc(h); if (h.x > g.x + 0.5 || cls(h) > 3.5) hr = min(hr, r); if (cls(h) > 4.5 || cls(h) < 0.5) hr = -1.0;
    float k = saturate((hr - d) * OUTS.y * 0.5 + 0.5); float3 q = TEX(T0, u).rgb; k *= 1.0 + 2.0 * saturate(luma(q) - 0.7); s += q * k; w += k; }
  return float4(s / w, 1.0);
}

//@ bright
// what is brighter than the paper white of the scene. T0 picture, T1 scene
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw, e = X0.xy; float3 s = V3(0.0); float w = 0.0;
  for (int i = 0; i < 4; i++) { float2 o = float2(modp(float(i), 2.0) - 0.5, floor(float(i) * 0.5) - 0.5) * e * 2.0; float2 u = uv + o; float c = cls(PNT(T1, u, GSIZE)); float3 q = TEX(T0, u).rgb;
    float l = max(q.r, max(q.g, q.b)), k = (c < 0.5 || c > 4.5) ? 0.0 : saturate((l - X0.z) / (1.05 - X0.z)); if (c > 3.5) k *= 0.35; float a = 1.0 / (1.0 + l); s += q * k * a; w += a; }
  return float4(s / w, 1.0);
}

//@ down
float4 fx_main(float2 px) { float2 uv = px * OUTS.zw, e = X0.xy; return (TEX(T0, uv + float2(-e.x, -e.y)) + TEX(T0, uv + float2(e.x, -e.y)) + TEX(T0, uv + float2(-e.x, e.y)) + TEX(T0, uv + e)) * 0.25; }

//@ up
// T0 the coarser level, T1 this one
float4 fx_main(float2 px) { float2 uv = px * OUTS.zw, e = X0.xy; float4 s = TEX(T0, uv) * 4.0;
  s += (TEX(T0, uv + float2(e.x, 0.0)) + TEX(T0, uv - float2(e.x, 0.0)) + TEX(T0, uv + float2(0.0, e.y)) + TEX(T0, uv - float2(0.0, e.y))) * 2.0;
  s += TEX(T0, uv + e) + TEX(T0, uv - e) + TEX(T0, uv + float2(e.x, -e.y)) + TEX(T0, uv + float2(-e.x, e.y)); return s / 16.0 * X0.z + TEX(T1, uv); }

//@ expo
// brightness of the scene (log average), approached over time like an eye
// adapts, and how much of the sun's disc is in sight, softened over time
// too (y). T0 picture, T1 the values before, T2 scene, T3 the effects (X0.y:
// there are some), which do not count: a flash would leave it dark behind
float4 fx_main(float2 px) {
  float s = 0.0, w = 0.0, sv = 0.0;
  LOOP for (int j = 0; j < 8; j++) { float a = float(j) * 0.7853982; float2 u = SUNUV.xy + float2(cos(a) / SUNUV.w, sin(a)) * 0.008; float c = cls(PNT(T2, u, GSIZE)); if (inrect(u) > 0.5 && c > 3.5 && c < 4.5) sv += 0.125; }
  LOOP for (int i = 0; i < 64; i++) { float2 u = RECT.xy + (RECT.zw - RECT.xy) * (float2(modp(float(i), 8.0), floor(float(i) / 8.0)) + 0.5) / 8.0; float c = cls(PNT(T2, u, GSIZE));
    if (c > 0.5 && c < 4.5) { float k = X0.y > 0.5 ? max(1.0 - TEX(T3, u).x, 0.02) : 1.0; s += log(0.002 + luma(TEX(T0, u).rgb)) * k; w += k; } }
  float l = w > 0.0 ? exp(s / w) : 0.18, p = TEX(T1, V2(0.5)).x, q = TEX(T1, V2(0.5)).y; if (X0.x < 0.5 || p <= 0.0) { p = l; q = sv; } float k = l > p ? 0.10 : 0.035; return float4(lerp(p, l, k), lerp(q, sv, 0.25), 0.0, 1.0);
}

//@ final
// lens and film: distortion of hot air, colour fringes, bloom, flare, dirt,
// exposure, shoulder, vignette, grain. T0 picture, T1 scene, T2 bloom,
// T3 exposure, T5 noise
// how much of the sun's disc is not hidden by the scene
float sunvis() { return TEX(T3, V2(0.5)).y; }
float3 pic(float2 u) { return max(TEX(T0, torect(u)).rgb, V3(0.0)); }
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float4 g0 = PNT(T1, uv, GSIZE); if (cls(g0) < 0.5 || cls(g0) > 4.5) return float4(l2s(PNT(T0, uv, X2).rgb), 1.0);
  float2 cc = (uv - (RECT.xy + RECT.zw) * 0.5) / (RECT.zw - RECT.xy); float2 u = uv;
#ifdef F_SHAKE
  u = lerp(RECT.xy + RECT.zw, 2.0 * uv, 0.988) * 0.5 + X1.zw;
#endif
#ifdef F_HAZE
  { float4 g = PNT(T1, u, GSIZE); float z = cls(g) > 3.5 ? 400.0 : g.x; float3 d = wdir(normalize(vpos(u, 1.0))); float band = saturate(1.0 - abs(d.y + 0.01) * 14.0) * saturate((z - 25.0) / 60.0);
    float2 q = float2(u.x * 70.0, u.y * 190.0 - TIME.x * 9.0); u += (nz(q).xy - 0.5) * float2(0.0035, 0.0060) * band * PC.z; }
#endif
  float3 col = pic(u);
#ifdef F_CHROMA
  { float2 d = cc * dot(cc, cc) * 0.030 * PE.x; col.r = pic(u + d).r; col.b = pic(u - d).b; }
#endif
  float3 bl = V3(0.0);
#ifdef F_BLOOM
  bl = TEX(T2, u).rgb; col += bl * PD.x * 0.55;
#endif
#ifdef F_FLARE
  { float2 mid = (RECT.xy + RECT.zw) * 0.5; float3 f = V3(0.0); float vis = SUNUV.z * sunvis();
    // reflections between the lenses: discs along the line from the sun
    // through the middle of the picture
    LOOP for (int i = 0; i < 6; i++) { float k = float(i), at = 0.35 + 0.42 * k + 0.13 * sin(k * 5.0), size = 0.025 + 0.022 * modp(k * 2.0, 5.0); float2 q = (u - lerp(SUNUV.xy, mid, at)) * float2(SUNUV.w, 1.0); float d = length(q) / size;
      f += lerp(float3(0.45, 0.75, 1.0), float3(1.0, 0.60, 0.35), frac(k * 0.37)) * (smoothstep(1.0, 0.9, d) * (0.10 + 0.12 * d * d)) * vis; }
    // the sun itself: a glow and streaks when it is not hidden
    float2 s = (u - SUNUV.xy) * float2(SUNUV.w, 1.0); float d = length(s); float an = atan2(s.y, s.x);
    f += SUNC.rgb * vis * (exp(-d * 9.0) * 0.8 + 0.05 / (d * 9.0 + 0.12) * (0.6 + 0.4 * sin(an * 9.0)) * exp(-d * 4.0));
    col += f * PD.y * 0.6; }
#endif
#ifdef F_DIRT
  { float2 q = cc * float2(SUNUV.w, 1.0); float d = smoothstep(0.48, 0.66, fbm(q * 5.0 + 9.0)) * 0.7 + smoothstep(0.72, 0.92, nz(q * 11.0 + 40.0).y) * 0.8 + smoothstep(0.80, 0.97, nz(q * 34.0).z) * 0.6; col += (bl * 1.6 + SUNC.rgb * SUNUV.z * sunvis() * 0.10 * exp(-length((u - SUNUV.xy) * 2.0))) * d * PD.z * 1.4; }
#endif
#ifdef F_EXPO
  { float l = TEX(T3, V2(0.5)).x; col *= clamp(0.17 / max(l, 0.02), 0.55, 1.9); }
#endif
  // the added light rolls off above 80 % instead of clipping
  { float m = max(col.r, max(col.g, col.b)); if (m > 0.8) { float t = 0.8 + 0.2 * (1.0 - exp(-(m - 0.8) / 0.2)); col = lerp(col * (t / m), V3(t), saturate((m - 1.0) * 0.25)); } }
  col *= 1.0 - PE.y * 0.95 * dot(cc, cc) * 1.6;
  col = l2s(col);
#ifdef F_GRAIN
  { float n = nz(floor(px) + floor(frac(float2(TIME.y * 0.6180339, TIME.y * 0.7548776)) * 255.0)).w - 0.5; col += V3(n * 0.16 * PE.z * (1.0 - 0.6 * luma(col))); }
#endif
  // half a step of noise hides the 8-bit bands of the new gradients
  col += V3((ign(floor(px)) - 0.5) / 255.0);
  return float4(saturate(col), 1.0);
}

//@ lut
// colour table: X0.x entries per side, laid out as a strip of slices in T4
float4 fx_main(float2 px) {
  float3 c = PNT(T0, px * OUTS.zw, OUTS).rgb; float n = X0.x; float3 q = saturate((c - X1.xyz) / max(X2.xyz - X1.xyz, V3(0.0001))) * (n - 1.0); float b = floor(q.b), f = q.b - b; float2 u = float2(q.r + 0.5, (q.g + 0.5) / n);
  float3 a0 = TEX(T4, float2((u.x + b * n) / (n * n), u.y)).rgb, a1 = TEX(T4, float2((u.x + min(b + 1.0, n - 1.0) * n) / (n * n), u.y)).rgb;
  return float4(lerp(c, lerp(a0, a1, f), X0.y), 1.0);
}

//@ smaa1
// morphological anti-aliasing, own implementation of the steps published by
// Jimenez et al. (SMAA). 1: edges to the left (r) and above (g). T0 picture
float lm(float2 u) { return dot(PNT(T0, u, OUTS).rgb, float3(0.299, 0.587, 0.114)); }
float4 fx_main(float2 px) {
  float2 u = px * OUTS.zw, e = OUTS.zw; float c = lm(u), l = lm(u - float2(e.x, 0.0)), t = lm(u - float2(0.0, e.y)); float2 d = abs(V2(c) - float2(l, t)), r = step(V2(0.075), d); if (r.x + r.y < 0.5) return V4(0.0);
  float rr = lm(u + float2(e.x, 0.0)), b = lm(u + float2(0.0, e.y)), ll = lm(u - float2(2.0 * e.x, 0.0)), tt = lm(u - float2(0.0, 2.0 * e.y));
  float mx = max(max(d.x, d.y), max(max(abs(c - rr), abs(c - b)), max(abs(l - ll), abs(t - tt)))); r *= step(V2(mx * 0.5), d); return float4(r, 0.0, 0.0);
}

//@ smaa2
// 2: length of each edge and how its ends turn give the area to blend.
// T0 edges. rg: across the edge above (this pixel, the one above), ba: across
// the edge to the left (this pixel, the one to the left)
float eg(float2 p, float2 k) { return dot(TEX(T0, p * OUTS.zw).rg, k); }
// area below (x) and above (y) the line through the ends' heights
float2 area(float d1, float d2, float a, float b) {
  float n = d1 + d2 + 1.0; float2 r = V2(0.0); float h0, h1;
  if (a * b > 0.25) { float m = n * 0.5; float x0 = d1, x1 = d1 + 1.0; h0 = a * 0.5 * max(1.0 - x0 / m, 0.0) + b * 0.5 * max(1.0 - (n - x0) / m, 0.0); h1 = a * 0.5 * max(1.0 - x1 / m, 0.0) + b * 0.5 * max(1.0 - (n - x1) / m, 0.0); }
  else if (abs(a) > 0.25 && abs(b) > 0.25) { h0 = lerp(a * 0.5, b * 0.5, d1 / n); h1 = lerp(a * 0.5, b * 0.5, (d1 + 1.0) / n); }
  else if (abs(a) > 0.25) { float m = n * 0.5; h0 = a * 0.5 * max(1.0 - d1 / m, 0.0); h1 = a * 0.5 * max(1.0 - (d1 + 1.0) / m, 0.0); }
  else if (abs(b) > 0.25) { float m = n * 0.5; h0 = b * 0.5 * max(1.0 - (n - d1) / m, 0.0); h1 = b * 0.5 * max(1.0 - (n - d1 - 1.0) / m, 0.0); }
  else { h0 = 0.0; h1 = 0.0; }
  if (h0 * h1 < 0.0) { float t = h0 / (h0 - h1); float a0 = h0 * t * 0.5, a1 = h1 * (1.0 - t) * 0.5; r = float2(max(a0, 0.0) + max(a1, 0.0), max(-a0, 0.0) + max(-a1, 0.0)); }
  else { float s = (h0 + h1) * 0.5; r = float2(max(s, 0.0), max(-s, 0.0)); }
  return r; }
float2 walk(float2 p, float2 d, float2 along, float2 cross_) { float s = 0.0; float go = 1.0;
  LOOP for (int i = 0; i < 16; i++) { if (go > 0.5) { float2 q = p + d * (s + 1.0); if (eg(q, along) < 0.5) go = 0.0; else s += 1.0; } }
  return float2(s, go); }
float4 fx_main(float2 px) {
  float2 e = TEX(T0, px * OUTS.zw).rg; float4 r = V4(0.0); float2 kx = float2(1.0, 0.0), ky = float2(0.0, 1.0);
  if (e.g > 0.5) { float d1 = walk(px, -kx, ky, kx).x, d2 = walk(px, kx, ky, kx).x; float2 p1 = px - kx * d1, p2 = px + kx * (d2 + 1.0);
    // an end turns down when the pixel below the edge has a side edge there, up when the one above has
    float a = eg(p1, kx) - eg(p1 - ky, kx), b = eg(p2, kx) - eg(p2 - ky, kx); r.xy = area(d1, d2, a, b); }
  if (e.r > 0.5) { float d1 = walk(px, -ky, kx, ky).x, d2 = walk(px, ky, kx, ky).x; float2 p1 = px - ky * d1, p2 = px + ky * (d2 + 1.0);
    float a = eg(p1, ky) - eg(p1 - kx, ky), b = eg(p2, ky) - eg(p2 - kx, ky); r.zw = area(d1, d2, a, b); }
  return r;
}

//@ smaa3
// 3: each pixel takes its share of the neighbours. T0 picture, T1 areas
float4 fx_main(float2 px) {
  float2 u = px * OUTS.zw, e = OUTS.zw; float4 w = PNT(T1, u, OUTS); float d = PNT(T1, u + float2(0.0, e.y), OUTS).g, r = PNT(T1, u + float2(e.x, 0.0), OUTS).a; float top = w.x, left = w.z; float3 c = PNT(T0, u, OUTS).rgb; float s = top + d + left + r; if (s < 0.001) return float4(c, 1.0);
  if (max(top, d) > max(left, r)) { left = 0.0; r = 0.0; } else { top = 0.0; d = 0.0; }
  float3 o = c * (1.0 - top - d - left - r) + PNT(T0, u - float2(0.0, e.y), OUTS).rgb * top + PNT(T0, u + float2(0.0, e.y), OUTS).rgb * d + PNT(T0, u - float2(e.x, 0.0), OUTS).rgb * left + PNT(T0, u + float2(e.x, 0.0), OUTS).rgb * r; return float4(o, 1.0);
}

//@ resolve
// mean of the samples of a supersampled picture. T0, X0.xy: samples per pixel
float4 fx_main(float2 px) {
  float3 s = V3(0.0); float2 b = floor(px) * X0.xy;
  LOOP for (int y = 0; y < 4; y++) { LOOP for (int x = 0; x < 4; x++) {
    if (float(x) < X0.x && float(y) < X0.y) s += PNT(T0, (b + float2(float(x), float(y)) + 0.5) * X0.zw, float4(1.0 / X0.z, 1.0 / X0.w, X0.z, X0.w)).rgb; } }
  return float4(s / (X0.x * X0.y), 1.0);
}

//@ copy
float4 fx_main(float2 px) { return float4(PNT(T0, px * OUTS.zw, OUTS).rgb, 1.0); }

//@ hud
// the HUD (T1: colour to add, share of the picture that stays) over the
// enlarged picture (T0)
float4 fx_main(float2 px) { float2 uv = px * OUTS.zw; float4 h = TEX(T1, uv); return float4(saturate(PNT(T0, uv, OUTS).rgb * h.a + h.rgb), 1.0); }

//@ fill
float4 fx_main(float2 px) { return X0; }

//@ upc
// for the temporal upscalers: one player's part of the picture, of its depth
// (1 at X0.x metres, 0 far away) and of its motion (pixels, towards the frame
// before, without the shift of this one)
float2 part(float2 px) { return lerp(RECT.xy, RECT.zw, px * OUTS.zw); }
float4 fx_main(float2 px) { return float4(max(PNT(T0, part(px), GSIZE).rgb, V3(0.0)), 1.0); }

//@ upz
float4 fx_main(float2 px) { float4 g = PNT(T1, lerp(RECT.xy, RECT.zw, px * OUTS.zw), GSIZE); float c = cls(g); return V4(g.x > 0.0 && c > 0.5 && c < 3.5 ? saturate(X0.x / g.x) : 0.0); }

//@ upm
float4 fx_main(float2 px) {
  float2 uv = lerp(RECT.xy, RECT.zw, px * OUTS.zw), m = V2(0.0); float c = cls(PNT(T1, uv, GSIZE)); float4 pv = PNT(T3, uv, GSIZE);
  if (c > 0.5 && c < 4.5 && pv.z > 0.0) m = (float2((pv.x / pv.z - K[36].y) / K[36].x, (pv.y / pv.z - K[36].w) / K[36].z) - uv + TIME.zw) * GSIZE.xy;
  return float4(m, 0.0, 1.0);
}

//@ upo
// the result of one player back into the whole picture
float4 fx_main(float2 px) { return float4(TEX(T0, (px * OUTS.zw - RECT.xy) / (RECT.zw - RECT.xy)).rgb, 1.0); }

//@ mask
// where the effects of the game (flames, smoke, the shield) are: what they
// changed. T0 the 3D with them (console's colours), T1 without
float4 fx_main(float2 px) { float2 uv = px * OUTS.zw; float3 d = abs(PNT(T0, uv, OUTS).rgb - l2s(PNT(T1, uv, OUTS).rgb)); return V4(saturate((max(d.r, max(d.g, d.b)) - 0.02) * 5.0)); }

//@ show
// the lit scene (T0) in the console's colours, for its effects
float4 fx_main(float2 px) { return float4(l2s(PNT(T0, px * OUTS.zw, OUTS).rgb), 1.0); }

//@ effect
// the effects (T1: show with them) back into the lit scene (T0); it keeps its
// fine steps where they changed nothing, and what is brighter than white. The
// light they add is not brightened again by the eye (T2: exposure, X0.x: there
// is one), or fire and shields fade to white at night
float4 fx_main(float2 px) {
  float2 uv = px * OUTS.zw; float3 c = PNT(T0, uv, OUTS).rgb, e = PNT(T1, uv, OUTS).rgb, d = abs(e - l2s(c));
  float3 r = lerp(c, s2l(e) + max(c - V3(1.0), V3(0.0)) * e, saturate(max(d.r, max(d.g, d.b)) * 255.0 - 1.0));
  float k = X0.x > 0.5 ? 1.0 / clamp(0.17 / max(TEX(T2, V2(0.5)).x, 0.02), 1.0, 1.9) : 1.0;
  return float4(r - max(r - c, V3(0.0)) * (1.0 - k), 1.0);
}

//@ upb
// the same for the temporal upscalers, one player's part. T0 mask
float4 fx_main(float2 px) { return V4(PNT(T0, lerp(RECT.xy, RECT.zw, px * OUTS.zw), GSIZE).x * 0.85); }

//@ debug
// NR_SCENE_DEBUG: 1 depth, 2 normal, 3 class, 4 shadow map, 5 occlusion, 6 motion, 7 baked light,
// 8 surroundings, 9 ray-traced sun, 10 bounced light, 11 the view by rays (with rt_light)
float4 fx_main(float2 px) { float2 uv = px * OUTS.zw; float4 g = PNT(T1, uv, GSIZE); float m = X0.x; float3 c = V3(0.0);
  if (m < 1.5) c = V3(g.x > 0.0 ? 1.0 / (1.0 + g.x * 0.05) : 0.0); else if (m < 2.5) c = nrm(g) * 0.5 + 0.5; else if (m < 3.5) { float k = cls(g), s = surf(g); c = float3(modp(k, 2.0), modp(floor(k * 0.5), 2.0), k > 3.5 ? 1.0 : 0.0) * 0.6 + V3(s * 0.08); }
  else if (m < 4.5) c = V3(TEX(T3, uv).x * 0.02 + 0.5); else if (m < 5.5) c = TEX(T2, uv).aaa; else if (m < 6.5) { float4 pv = PNT(T4, uv, GSIZE); if (pv.z > 0.0) { float2 pu = float2((pv.x / pv.z - K[36].y) / K[36].x, (pv.y / pv.z - K[36].w) / K[36].z); c = float3(abs(uv - pu) * 20.0, 0.0); } } else if (m > 10.5) c = l2s(TEX(T2, uv).rgb); else if (m > 9.5) c = l2s(TEX(T2, uv).rgb * 2.0); else if (m > 8.5) c = PNT(T5, uv, GSIZE).xxx; else if (m > 7.5) c = TEX(T7, uv).rgb; else c = V3(PNT(T4, uv, GSIZE).a);
  return float4(c, 1.0); }
