/* HLSL sources of the Direct3D backends, compiled at run time with
 * D3DCompile (d3dcompiler_47.dll). k_hlsl_sm4 is used by Direct3D 10, 11 and
 * 12 (vs_4_0/ps_4_0, or 5_0 on 12); k_hlsl_sm3 by Direct3D 9 (vs_3_0/ps_3_0).
 *
 * The primitive shader reproduces src/render/swr.c (the software renderer):
 * palette lookups read the high-resolution VRAM at the top-left sample of
 * each console pixel; 15-bit mode quantises like the console (with its 4x4
 * dither when the game asks for it); semi-transparency is done by fixed
 * function blending in a second pass that only keeps semi-transparent texels.
 * The present shader ports src/render/postfx.c and gfx.c (scaling filters,
 * effects, tone mapping, colour adjustments) with the same formulas. */
#ifndef NR_D3D_SHADERS_H
#define NR_D3D_SHADERS_H

#define NR_HLSL_COMMON_DECL \
"cbuffer CB : register(b0) {\n" \
"  float4 g_target;   /* target w, h, half-pixel offset, - */\n" \
"  float4 g_vram;     /* vram w, h, sx, sy */\n" \
"  float4 g_pass;     /* pass, true_color, dither, anisotropic taps */\n" \
"  float4 g_quad;     /* dst origin xy (hires px), src origin xy */\n" \
"  float4 g_color;    /* fill colour */\n" \
"  float4 g_psize;    /* present: src w, h, dst w, h */\n" \
"  float4 g_pfx;      /* native_h, fx, strength, tonemap */\n" \
"  float4 g_pgrade;   /* brightness, contrast, saturation, gamma */\n" \
"  float4 g_pmisc;    /* frame, scaling, dst x, dst y */\n" \
"  float4 g_resolve;  /* display origin x, y (hires), ax, ay */\n" \
"};\n"

static const char k_hlsl_sm4[] =
NR_HLSL_COMMON_DECL
"Texture2D<float4> t0 : register(t0);\n"
"Texture2D<float4> t1 : register(t1);   /* texture replacement atlas (render/texrep.h) */\n"
"struct VSIn { float2 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; float4 tp : TEXCOORD1;\n"
"              float4 fl : TEXCOORD2; float4 rc : TEXCOORD3; float4 tw : TEXCOORD4; };\n"
"struct PSIn { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
"              nointerpolation float4 tp : TEXCOORD1; nointerpolation float4 fl : TEXCOORD2;\n"
"              nointerpolation float4 rc : TEXCOORD3; nointerpolation float4 tw : TEXCOORD4; };\n"
"PSIn vs_main(VSIn i) {\n"
"  PSIn o;\n"
"  float w = i.fl.z > 0.0 ? i.fl.z : 1.0;\n"
"  o.pos = float4((i.pos.x / g_target.x * 2.0 - 1.0) * w, (1.0 - i.pos.y / g_target.y * 2.0) * w, i.fl.w, w);\n"
"  o.col = i.col; o.uv = i.uv; o.tp = i.tp; o.fl = i.fl; o.rc = i.rc; o.tw = i.tw;\n"
"  return o;\n"
"}\n"
"float4 vram_at(int2 p) {\n"
"  p = int2(p.x & 1023, p.y & 511);\n"
"  return t0.Load(int3(p.x * (int)g_vram.z, p.y * (int)g_vram.w, 0));\n"
"}\n"
"uint to15(float4 c) {\n"
"  uint3 v = ((uint3)(c.rgb * 255.0 + 0.5)) >> 3;\n"
"  return v.r | (v.g << 5) | (v.b << 10) | (c.a > 0.5 ? 0x8000u : 0u);\n"
"}\n"
"bool texel(PSIn i, int2 uv, out float4 c) {\n"
"  uint u = ((uint)uv.x) & 255u, v = ((uint)uv.y) & 255u;\n"
"  uint mx = (uint)i.tw.x, my = (uint)i.tw.y, ox = (uint)i.tw.z, oy = (uint)i.tw.w;\n"
"  int mode = (int)i.fl.x;\n"
"  int2 tp = (int2)i.tp.xy, cl = (int2)i.tp.zw;\n"
"  u = (u & ~mx) | (ox & mx); v = (v & ~my) | (oy & my);\n"
"  if (mode == 0) { uint w = to15(vram_at(tp + int2(u >> 2, v))); c = vram_at(cl + int2((w >> ((u & 3u) * 4u)) & 15u, 0)); }\n"
"  else if (mode == 1) { uint w = to15(vram_at(tp + int2(u >> 1, v))); c = vram_at(cl + int2((w >> ((u & 1u) * 8u)) & 255u, 0)); }\n"
"  else c = vram_at(tp + int2(u, v));\n"
"  return to15(c) != 0u;\n"
"}\n"
"bool bilinear(PSIn i, float2 uv, bool sprite, out float4 c) {\n"
"  float2 f = sprite ? uv - 0.5 : uv; int2 b = (int2)floor(f); float2 t = f - (float2)b;\n"
"  float3 acc = 0; float ws = 0; float4 nearest = 0; bool hn = false; int k;\n"
"  [unroll] for (k = 0; k < 4; k++) {\n"
"    int2 o = int2(k & 1, k >> 1); int2 s = clamp(b + o, (int2)i.rc.xy, (int2)i.rc.zw); float4 tx;\n"
"    float w = ((k & 1) ? t.x : 1.0 - t.x) * ((k >> 1) ? t.y : 1.0 - t.y);\n"
"    if (texel(i, s, tx)) { acc += w * tx.rgb; ws += w;\n"
"      if (!hn || (o.x == (t.x >= 0.5 ? 1 : 0) && o.y == (t.y >= 0.5 ? 1 : 0))) { nearest = tx; hn = true; } }\n"
"  }\n"
"  c = float4(acc / max(ws, 1e-6), nearest.a);\n"
"  return ws >= 0.5;\n"
"}\n"
/* replaced texture: atlas rectangle in tw, page rectangle in rc; alpha 0 is
 * transparent, below 1 semi-transparent (STP) */
"bool repl(PSIn i, float2 uv, bool sprite, out float4 c) {\n"
"  float2 f = saturate((uv + (sprite ? 0.0 : 0.5) - i.rc.xy) / i.rc.zw);\n"
"  float2 p = i.tw.xy + f * i.tw.zw - 0.5; int2 b = (int2)floor(p); float2 t = p - (float2)b;\n"
"  int2 lo = (int2)i.tw.xy, hi = (int2)(i.tw.xy + i.tw.zw) - 1; float3 acc = 0; float ws = 0; float4 nearest = 0; int k;\n"
"  [unroll] for (k = 0; k < 4; k++) {\n"
"    int2 o = int2(k & 1, k >> 1); float4 s = t1.Load(int3(clamp(b + o, lo, hi), 0));\n"
"    float w = ((k & 1) ? t.x : 1.0 - t.x) * ((k >> 1) ? t.y : 1.0 - t.y);\n"
"    if (s.a > 0.002) { acc += w * s.rgb; ws += w; }\n"
"    if (o.x == (t.x >= 0.5 ? 1 : 0) && o.y == (t.y >= 0.5 ? 1 : 0)) nearest = s; }\n"
"  c = float4(acc / max(ws, 1e-6), nearest.a < 0.99 ? 1.0 : 0.0);\n"
"  return nearest.a > 0.002 && ws > 0.0;\n"
"}\n"
/* anisotropic filtering (g_pass.w = most taps): bilinear taps one texel apart
 * along the longer axis of the pixel's footprint in the texture */
"bool aniso(PSIn i, float2 dx, float2 dy, out float4 c) {\n"
"  bool rep = (int)i.fl.x == 3; float lx = length(dx), ly = length(dy), sc = rep ? max(i.tw.z / i.rc.z, i.tw.w / i.rc.w) : 1.0;\n"
"  float2 ax = lx > ly ? dx : dy; float n = clamp(ceil(max(lx, ly) * sc), 1.0, g_pass.w), ws = 0, stp = 0; float3 acc = 0; int k;\n"
"  [loop] for (k = 0; k < (int)n; k++) { float4 s; float2 u = i.uv + ax * ((k + 0.5) / n - 0.5); bool ok;\n"
"    if (rep) ok = repl(i, u, false, s); else ok = bilinear(i, u, false, s);\n"
"    if (ok) { acc += s.rgb; ws += 1.0; stp += s.a > 0.5 ? 1.0 : 0.0; } }\n"
"  c = float4(acc / max(ws, 1.0), stp > ws * 0.5 ? 1.0 : 0.0); return ws >= n * 0.5; }\n"
"static const float k_dither[16] = { -4, 0, -3, 1, 2, -2, 3, -1, -3, 1, -4, 0, 3, -1, 2, -2 };\n"
"float4 ps_prim(PSIn i) : SV_Target {\n"
"  uint fl = (uint)i.fl.y;\n"
"  bool textured = (fl & 1u) != 0, raw = (fl & 2u) != 0, semi = (fl & 4u) != 0, dith = (fl & 8u) != 0;\n"
"  bool sprite = (fl & 16u) != 0, filt = (fl & 32u) != 0, setm = (fl & 64u) != 0;\n"
"  if ((fl & 128u) != 0 && t0.Load(int3((int2)floor(i.pos.xy), 0)).a > 0.5) discard;   /* mask bit check */\n"
"  float3 c; float stp = 0; float2 duvx = ddx(i.uv), duvy = ddy(i.uv);\n"
"  if (textured) {\n"
"    float4 t;\n"
"    if (filt && !sprite && g_pass.w > 1.5) { if (!aniso(i, duvx, duvy, t)) discard; }\n"
"    else if ((int)i.fl.x == 3) { if (!repl(i, i.uv, sprite, t)) discard; }\n"
"    else if (filt) { if (!bilinear(i, i.uv, sprite, t)) discard; }\n"
"    else { if (!texel(i, clamp((int2)floor(i.uv + (sprite ? 0.0 : 0.5)), (int2)i.rc.xy, (int2)i.rc.zw), t)) discard; }\n"
"    stp = t.a > 0.5 ? 1.0 : 0.0;\n"
"    if (g_pass.y > 0.5) c = raw ? t.rgb : t.rgb * i.col.rgb / 128.0;\n"
"    else { float3 t8 = floor(floor(t.rgb * 255.0 + 0.5) / 8.0) * 8.0; c = raw ? t8 : floor(t8 * i.col.rgb / 128.0); }\n"
"  } else c = g_pass.y > 0.5 ? i.col.rgb / 255.0 : floor(i.col.rgb);\n"
"  bool semipx = semi && (!textured || stp > 0.5);\n"
"  if (g_pass.x < 0.5 && semipx) discard;\n"
"  if (g_pass.x > 0.5 && !semipx) discard;\n"
"  if (g_pass.y < 0.5) {\n"
"    if (dith && g_pass.z > 0.5) { int2 n = (int2)floor(i.pos.xy / g_vram.zw); c += k_dither[(n.y & 3) * 4 + (n.x & 3)]; }\n"
"    c = floor(clamp(c, 0.0, 255.0) / 8.0); c = (c * 8.0 + floor(c / 4.0)) / 255.0;\n"
"  }\n"
"  return float4(saturate(c), (stp > 0.5 || setm) ? 1.0 : 0.0);\n"
"}\n"
/* upload: RT pixel <- upload texture at the console pixel under it */
"float4 ps_upload(PSIn i) : SV_Target { int2 n = (int2)floor(i.pos.xy / g_vram.zw); return t0.Load(int3(n, 0)); }\n"
/* copy: RT pixel <- read texture, offset in high-resolution pixels */
/* copy: g_color.x = mask bit check, g_color.y = mask bit set */
"float4 ps_copy(PSIn i) : SV_Target { int2 d = (int2)floor(i.pos.xy), s = d - (int2)g_quad.xy + (int2)g_quad.zw;\n"
"  if (g_color.x > 0.5 && t0.Load(int3(d, 0)).a > 0.5) discard;\n"
"  float4 c = t0.Load(int3(s, 0)); if (g_color.y > 0.5) c.a = 1.0; return c; }\n"
"float4 ps_fill(PSIn i) : SV_Target { return g_color; }\n"
/* resolve: box filter of the supersampled display area */
"float4 ps_resolve(PSIn i) : SV_Target {\n"
"  int2 o = (int2)floor(i.pos.xy); int ax = (int)g_resolve.z, ay = (int)g_resolve.w; float3 s = 0; int x, y;\n"
"  for (y = 0; y < ay; y++) for (x = 0; x < ax; x++) {\n"
"    int2 p = (int2)g_resolve.xy + int2(o.x * ax + x, o.y * ay + y);\n"
"    p = int2(p.x % (int)g_vram.x, p.y % (int)g_vram.y);\n"
"    s += t0.Load(int3(p, 0)).rgb; }\n"
"  return float4(s / (ax * ay), 1.0);\n"
"}\n"
/* present: scaling filters + effects + grading (same as postfx.c / gfx.c) */
"float3 fetch(int2 p) { p = clamp(p, int2(0, 0), (int2)g_psize.xy - 1); return t0.Load(int3(p, 0)).rgb; }\n"
"float3 bil(float2 t) { float2 f = t - 0.5; int2 b = (int2)floor(f); float2 a = f - (float2)b;\n"
"  return lerp(lerp(fetch(b), fetch(b + int2(1, 0)), a.x), lerp(fetch(b + int2(0, 1)), fetch(b + int2(1, 1)), a.x), a.y); }\n"
"float3 sample_src(float2 uv) {\n"
"  float2 t = uv * g_psize.xy; int sc = (int)g_pmisc.y;\n"
"  if (sc <= 1) return fetch((int2)floor(t));\n"
"  if (sc == 3) { float2 k = max(floor(g_psize.zw / g_psize.xy), 1.0); float2 fl = floor(t); float2 s = t - fl - 0.5;\n"
"    float2 r = 0.5 - 0.5 / k; s = (s - clamp(s, -r, r)) * k + 0.5; return bil(fl + s); }\n"
"  return bil(t);\n"
"}\n"
"float hashn(uint x, uint y, uint f) { uint h = x * 374761393u + y * 668265263u + f * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (float)(h & 0xFFFFu) / 65535.0 - 0.5; }\n"
"float3 s2l(float3 c) { c = saturate(c); return lerp(pow((c + 0.055) / 1.055, 2.4), c / 12.92, step(c, 0.04045)); }\n"
"float3 l2s(float3 c) { c = saturate(c); return lerp(1.055 * pow(c, 1.0 / 2.4) - 0.055, c * 12.92, step(c, 0.0031308)); }\n"
"float tcurve(float t, float x) { if (t < 1.5) return x / (1.0 + x); if (t < 2.5) return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);\n"
"  return (x * (0.15 * x + 0.05) + 0.004) / (x * (0.15 * x + 0.5) + 0.06) - 0.02 / 0.3; }\n"
"float3 fitg(float3 l, float y) { float m = max(l.r, max(l.g, l.b)); y = saturate(y); if (m > 1.0 && m - y > 0.000001) l = l + (y - l) * ((m - 1.0) / (m - y)); return saturate(l); }\n"
"float3 tonemap(float3 c, float t) { if (t < 0.5) return c; float3 l = s2l(c); float y = dot(l, float3(0.2126, 0.7152, 0.0722)); if (y <= 0.0) return float3(0.0, 0.0, 0.0);\n"
"  float e = t < 1.5 ? 1.0 : (t < 2.5 ? 1.2 : 2.0); float yo = tcurve(t, y * e) / tcurve(t, e); return l2s(l * min(yo / y, 1.0 / max(max(l.r, l.g), max(l.b, 0.000001)))); }\n"
"float3 grade_fx(float3 c, float k) { float3 l = s2l(c); float y0 = dot(l, float3(0.2126, 0.7152, 0.0722)); l *= float3(1.0 + 0.05 * k, 1.0, 1.0 - 0.06 * k);\n"
"  float y1 = dot(l, float3(0.2126, 0.7152, 0.0722)); if (y1 > 0.0) l *= y0 / y1; float mx = max(l.r, max(l.g, l.b)); float mn = min(l.r, min(l.g, l.b));\n"
"  float v = 1.0 + 0.15 * k * (1.0 - (mx > 0.0 ? (mx - mn) / mx : 0.0)); l = y0 + (l - y0) * v; return l2s(fitg(l, y0)); }\n"
/* tone mapping and colour adjustments (nr_gfx_grade_pixel); before AMD FSR
 * 1.0 they run on EASU's input (ffx_ld), see src/render/ffx.h */
"float3 grade(float3 c) { c = tonemap(saturate(c), g_pfx.w);\n"
"  c = saturate(c + g_pgrade.x * 0.5); c = saturate((c - 0.5) * g_pgrade.y + 0.5);\n"
"  { float l = dot(c, float3(0.299, 0.587, 0.114)); c = saturate(l + (c - l) * g_pgrade.z); }\n"
"  if (g_pgrade.w != 1.0) c = pow(c, 1.0 / g_pgrade.w); return c; }\n"
"float4 ps_present(PSIn i) : SV_Target {\n"
"  float2 px = floor(i.pos.xy) - g_pmisc.zw; float2 uv = (px + 0.5) / g_psize.zw;\n"
"  int fx = (int)g_pfx.y; float k = g_pfx.z; float3 c;\n"
"  if (fx == 1) { float2 cc = uv - 0.5; float rr = dot(cc, cc); uv = 0.5 + cc * (1.0 + 0.08 * k * rr);\n"
"    if (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1) return float4(0, 0, 0, 1); }\n"
"  c = sample_src(uv);\n"
"  if (fx == 6) { float2 t = uv * g_psize.xy; int2 b = (int2)floor(t);\n"
"    float3 a = fetch(b + int2(-1, 0)) + fetch(b + int2(1, 0)) + fetch(b + int2(0, -1)) + fetch(b + int2(0, 1)); c = c + 0.6 * k * (c - a * 0.25); }\n"
"  if (fx == 1 || fx == 2) { float ln = uv.y * g_pfx.x; float f = ln - floor(ln);\n"
"    c *= 1.0 - (fx == 1 ? 0.45 : 0.35) * k * (0.5 - 0.5 * cos(f * 6.2831853 + 3.1415927));\n"
"    if (fx == 1) { int m = ((int)px.x) % 3; float3 msk = float3(m == 0 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, m == 1 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, m == 2 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k);\n"
"      c *= msk * (1.0 + 0.12 * k); } }\n"
"  if (fx == 4) c = grade_fx(c, k);\n"
"  if (fx == 5) c += hashn((uint)px.x, (uint)px.y, (uint)g_pmisc.x) * 0.12 * k;\n"
"  if (fx == 7) { c = grade_fx(c, k); c += hashn((uint)px.x, (uint)px.y, (uint)g_pmisc.x) * 0.06 * k; }\n"
"  if (fx == 3 || fx == 1 || fx == 7) { float2 d = uv - 0.5; c *= 1.0 - (fx == 3 ? 0.75 : 0.45) * k * dot(d, d) * 2.0; }\n"
"  return float4(grade(c), 1.0);\n"
"}\n"
/* FXAA (src/render/fxaa.c, the same steps and constants): the picture is t0
 * of g_psize.xy texels, written 1:1 */
"float3 fx_tx(int2 p) { p = clamp(p, int2(0, 0), (int2)g_psize.xy - 1); return t0.Load(int3(p, 0)).rgb; }\n"
"float fx_l(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
"float3 fx_bl(float2 q) { float2 f = q - 0.5; int2 b = (int2)floor(f); float2 t = f - (float2)b;\n"
"  return lerp(lerp(fx_tx(b), fx_tx(b + int2(1, 0)), t.x), lerp(fx_tx(b + int2(0, 1)), fx_tx(b + int2(1, 1)), t.x), t.y); }\n"
"static const float fx_k[10] = { 1, 1, 1, 1, 1, 1.5, 2, 2, 4, 8 };\n"
"float4 ps_fxaa(PSIn i) : SV_Target {\n"
"  int2 p = (int2)floor(i.pos.xy - g_pmisc.zw); float3 cm = fx_tx(p);\n"
"  float m = fx_l(cm), n = fx_l(fx_tx(p + int2(0, -1))), s = fx_l(fx_tx(p + int2(0, 1)));\n"
"  float w = fx_l(fx_tx(p + int2(-1, 0))), e = fx_l(fx_tx(p + int2(1, 0)));\n"
"  float mx = max(max(max(m, n), max(s, w)), e), mn = min(min(min(m, n), min(s, w)), e), range = mx - mn;\n"
"  if (range < max(1.0 / 24.0, mx * 0.125)) return float4(cm, 1.0);\n"
"  float nw = fx_l(fx_tx(p + int2(-1, -1))), ne = fx_l(fx_tx(p + int2(1, -1)));\n"
"  float sw = fx_l(fx_tx(p + int2(-1, 1))), se = fx_l(fx_tx(p + int2(1, 1)));\n"
"  float avg = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0, sub = min(abs(avg - m) / range, 1.0);\n"
"  sub = (-2.0 * sub + 3.0) * sub * sub; sub = sub * sub * 0.75;\n"
"  float eh = abs(-2.0 * w + nw + sw) + 2.0 * abs(-2.0 * m + n + s) + abs(-2.0 * e + ne + se);\n"
"  float ev = abs(-2.0 * n + nw + ne) + 2.0 * abs(-2.0 * m + w + e) + abs(-2.0 * s + sw + se);\n"
"  bool horz = eh >= ev; float l1 = horz ? n : w, l2 = horz ? s : e, g1 = l1 - m, g2 = l2 - m;\n"
"  bool steep = abs(g1) >= abs(g2); float grad = 0.25 * max(abs(g1), abs(g2)), stp = steep ? -1.0 : 1.0, loc = 0.5 * ((steep ? l1 : l2) + m);\n"
"  float2 c = (float2)p + 0.5, q = c; if (horz) q.y += stp * 0.5; else q.x += stp * 0.5;\n"
"  float2 d = horz ? float2(1, 0) : float2(0, 1), p1 = q - d, p2 = q + d;\n"
"  float e1 = fx_l(fx_bl(p1)) - loc, e2 = fx_l(fx_bl(p2)) - loc; bool d1 = abs(e1) >= grad, d2 = abs(e2) >= grad;\n"
"  [loop] for (int k = 1; k < 10 && !(d1 && d2); k++) {\n"
"    if (!d1) { p1 -= d * fx_k[k]; e1 = fx_l(fx_bl(p1)) - loc; d1 = abs(e1) >= grad; }\n"
"    if (!d2) { p2 += d * fx_k[k]; e2 = fx_l(fx_bl(p2)) - loc; d2 = abs(e2) >= grad; } }\n"
"  float dist1 = horz ? c.x - p1.x : c.y - p1.y, dist2 = horz ? p2.x - c.x : p2.y - c.y;\n"
"  float off = 0.5 - min(dist1, dist2) / (dist1 + dist2); if (((dist1 < dist2 ? e1 : e2) < 0.0) == (m < loc)) off = 0.0;\n"
"  off = max(off, sub); float2 r = c; if (horz) r.y += off * stp; else r.x += off * stp;\n"
"  return float4(fx_bl(r), 1.0); }\n"
"float4 ps_overlay(PSIn i) : SV_Target { return t0.Load(int3((int2)floor(i.uv), 0)); }\n";

/* scene buffer and shadow maps (render/scenefx.h): the vertex colour as it
 * is, without the transparent and semi-transparent texels */
static const char k_hlsl_scene[] =
"float4 ps_scene(PSIn i) : SV_Target {\n"
"  uint fl = (uint)i.fl.y;\n"
"  if ((fl & 1u) != 0) { float4 t; bool sprite = (fl & 16u) != 0, ok;\n"
"    if ((int)i.fl.x == 3) ok = repl(i, i.uv, sprite, t); else if ((fl & 32u) != 0) ok = bilinear(i, i.uv, sprite, t);\n"
"    else ok = texel(i, clamp((int2)floor(i.uv + (sprite ? 0.0 : 0.5)), (int2)i.rc.xy, (int2)i.rc.zw), t);\n"
"    if (!ok || ((fl & 4u) != 0 && t.a > 0.5)) discard; }\n"
"  return i.col; }\n";

/* MSAA: the multisampled VRAM target averaged into the read copy, one
 * console-VRAM region at a time (NR_MS = samples, defined before
 * k_hlsl_sm4 when the program is built). Bound at t2. */
static const char k_hlsl_msresolve[] =
"Texture2DMS<float4, NR_MS> tms : register(t2);\n"
"float4 ps_msresolve(PSIn i) : SV_Target { int2 p = (int2)floor(i.pos.xy); float4 s = 0; int k;\n"
"  [unroll] for (k = 0; k < NR_MS; k++) s += tms.Load(p, k); return s / NR_MS; }\n";

/* ------------------------------------------------------------------ SM3 */
/* Direct3D 9: no integer ops nor Load(); texels are read with tex2Dlod at
 * texel centres through point samplers and bit fields are extracted with
 * exact float arithmetic (all values < 2^24). Shader Model 3 has no
 * nointerpolation either: the per-primitive attributes (texture page and
 * palette, mode and flags, UV clamp, texture window) are interpolated like
 * the others, with perspective when PGXP gives the vertices different w, so
 * ps_prim rounds them back to the whole numbers every vertex carries before
 * any bit is extracted. */
static const char k_hlsl_sm3[] =
"float4 g_target : register(c0);\n"
"float4 g_vram : register(c1);\n"
"float4 g_pass : register(c2);\n"
"float4 g_quad : register(c3);\n"
"float4 g_color : register(c4);\n"
"float4 g_psize : register(c5);\n"
"float4 g_pfx : register(c6);\n"
"float4 g_pgrade : register(c7);\n"
"float4 g_pmisc : register(c8);\n"
"float4 g_resolve : register(c9);\n"
"float4 g_tsize : register(c10);   /* size of the bound texture */\n"
"sampler2D s0 : register(s0);\n"
"sampler2D s1 : register(s1);   /* texture replacement atlas, 4096x4096 (render/texrep.h) */\n"
"struct VSIn { float2 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; float4 tp : TEXCOORD1;\n"
"              float4 fl : TEXCOORD2; float4 rc : TEXCOORD3; float4 tw : TEXCOORD4; };\n"
"struct VSOut { float4 pos : POSITION; float4 col : TEXCOORD5; float2 uv : TEXCOORD0; float4 tp : TEXCOORD1;\n"
"              float4 fl : TEXCOORD2; float4 rc : TEXCOORD3; float4 tw : TEXCOORD4; };\n"
"struct PSIn { float2 vpos : VPOS; float4 col : TEXCOORD5; float2 uv : TEXCOORD0; float4 tp : TEXCOORD1;\n"
"              float4 fl : TEXCOORD2; float4 rc : TEXCOORD3; float4 tw : TEXCOORD4; };\n"
"VSOut vs_main(VSIn i) {\n"
"  VSOut o;\n"
"  float2 p = i.pos - g_target.z;\n"
"  float w = i.fl.z > 0.0 ? i.fl.z : 1.0;\n"
"  o.pos = float4((p.x / g_target.x * 2.0 - 1.0) * w, (1.0 - p.y / g_target.y * 2.0) * w, i.fl.w, w);\n"
"  o.col = i.col; o.uv = i.uv; o.tp = i.tp; o.fl = i.fl; o.rc = i.rc; o.tw = i.tw;\n"
"  return o;\n"
"}\n"
"float4 tload(float2 p) { return tex2Dlod(s0, float4((p + 0.5) / g_tsize.xy, 0, 0)); }\n"
"float fmodp(float a, float b) { return a - b * floor(a / b); }\n"
"float4 vram_at(float2 p) { p = float2(fmodp(p.x, 1024.0), fmodp(p.y, 512.0)); return tload(p * g_vram.zw); }\n"
"float to15(float4 c) { float3 v = floor(floor(c.rgb * 255.0 + 0.5) / 8.0); return v.r + v.g * 32.0 + v.b * 1024.0 + (c.a > 0.5 ? 32768.0 : 0.0); }\n"
"float bitsf(float w, float shift, float count) { return fmodp(floor(w / exp2(shift)), exp2(count)); }\n"
"float wnd(float a, float m, float o) {\n"
"  /* (a & ~m) | (o & m) for 8-bit values, m and o multiples of 8 */\n"
"  float r = 0; float bit = 1; int k;\n"
"  [loop] for (k = 0; k < 8; k++) { float ab = fmodp(floor(a / bit), 2.0), mb = fmodp(floor(m / bit), 2.0), ob = fmodp(floor(o / bit), 2.0);\n"
"    r += bit * (mb > 0.5 ? ob : ab); bit *= 2.0; }\n"
"  return r;\n"
"}\n"
"bool texel(PSIn i, float2 uv, out float4 c) {\n"
"  float u = fmodp(uv.x, 256.0), v = fmodp(uv.y, 256.0);\n"
"  if (i.tw.x > 0.5) u = wnd(u, i.tw.x, i.tw.z);\n"
"  if (i.tw.y > 0.5) v = wnd(v, i.tw.y, i.tw.w);\n"
"  if (i.fl.x < 0.5) { float w = to15(vram_at(i.tp.xy + float2(floor(u / 4.0), v))); c = vram_at(i.tp.zw + float2(bitsf(w, fmodp(u, 4.0) * 4.0, 4.0), 0)); }\n"
"  else if (i.fl.x < 1.5) { float w = to15(vram_at(i.tp.xy + float2(floor(u / 2.0), v))); c = vram_at(i.tp.zw + float2(bitsf(w, fmodp(u, 2.0) * 8.0, 8.0), 0)); }\n"
"  else c = vram_at(i.tp.xy + float2(u, v));\n"
"  return to15(c) != 0.0;\n"
"}\n"
"bool bilinear(PSIn i, float2 uv, bool sprite, out float4 c) {\n"
"  float2 f = sprite ? uv - 0.5 : uv; float2 b = floor(f); float2 t = f - b;\n"
"  float3 acc = 0; float ws = 0; float4 nearest = 0; float hn = 0;\n"
"  [loop] for (int k = 0; k < 4; k++) {\n"
"    float2 o = float2(fmod((float)k, 2.0), floor(k / 2.0)); float2 s = clamp(b + o, i.rc.xy, i.rc.zw); float4 tx;\n"
"    float w = (o.x > 0.5 ? t.x : 1.0 - t.x) * (o.y > 0.5 ? t.y : 1.0 - t.y);\n"
"    if (texel(i, s, tx)) { acc += w * tx.rgb; ws += w;\n"
"      if (hn < 0.5 || (o.x == (t.x >= 0.5 ? 1.0 : 0.0) && o.y == (t.y >= 0.5 ? 1.0 : 0.0))) { nearest = tx; hn = 1; } }\n"
"  }\n"
"  c = float4(acc / max(ws, 1e-6), nearest.a);\n"
"  return ws >= 0.5;\n"
"}\n"
"float4 aload(float2 p) { return tex2Dlod(s1, float4((p + 0.5) / 4096.0, 0, 0)); }\n"
"bool repl(PSIn i, float2 uv, bool sprite, out float4 c) {\n"
"  float2 f = saturate((uv + (sprite ? 0.0 : 0.5) - i.rc.xy) / i.rc.zw);\n"
"  float2 p = i.tw.xy + f * i.tw.zw - 0.5; float2 b = floor(p); float2 t = p - b;\n"
"  float2 lo = i.tw.xy, hi = i.tw.xy + i.tw.zw - 1.0;\n"
"  float4 s00 = aload(clamp(b, lo, hi)), s10 = aload(clamp(b + float2(1, 0), lo, hi));\n"
"  float4 s01 = aload(clamp(b + float2(0, 1), lo, hi)), s11 = aload(clamp(b + float2(1, 1), lo, hi));\n"
"  float4 w = float4((1.0 - t.x) * (1.0 - t.y), t.x * (1.0 - t.y), (1.0 - t.x) * t.y, t.x * t.y);\n"
"  w *= float4(s00.a > 0.002, s10.a > 0.002, s01.a > 0.002, s11.a > 0.002);\n"
"  float ws = w.x + w.y + w.z + w.w;\n"
"  float4 nearest = t.y < 0.5 ? (t.x < 0.5 ? s00 : s10) : (t.x < 0.5 ? s01 : s11);\n"
"  c = float4((s00.rgb * w.x + s10.rgb * w.y + s01.rgb * w.z + s11.rgb * w.w) / max(ws, 1e-6), nearest.a < 0.99 ? 1.0 : 0.0);\n"
"  return nearest.a > 0.002 && ws > 0.0;\n"
"}\n"
"bool aniso(PSIn i, float2 dx, float2 dy, out float4 c) {\n"
"  bool rep = i.fl.x > 2.5; float lx = length(dx), ly = length(dy), sc = rep ? max(i.tw.z / i.rc.z, i.tw.w / i.rc.w) : 1.0;\n"
"  float2 ax = lx > ly ? dx : dy; float n = clamp(ceil(max(lx, ly) * sc), 1.0, g_pass.w), ws = 0, stp = 0; float3 acc = 0;\n"
"  [loop] for (int k = 0; k < 16; k++) { if (k < n) { float4 s; float2 u = i.uv + ax * ((k + 0.5) / n - 0.5); bool ok;\n"
"    if (rep) ok = repl(i, u, false, s); else ok = bilinear(i, u, false, s);\n"
"    if (ok) { acc += s.rgb; ws += 1.0; stp += s.a > 0.5 ? 1.0 : 0.0; } } }\n"
"  c = float4(acc / max(ws, 1.0), stp > ws * 0.5 ? 1.0 : 0.0); return ws >= n * 0.5; }\n"
"float dither_at(float2 n) { float x = fmodp(n.x, 4.0), y = fmodp(n.y, 4.0);\n"
"  float4 r0 = float4(-4, 0, -3, 1), r1 = float4(2, -2, 3, -1), r2 = float4(-3, 1, -4, 0), r3 = float4(3, -1, 2, -2);\n"
"  float4 r = y < 0.5 ? r0 : y < 1.5 ? r1 : y < 2.5 ? r2 : r3;\n"
"  return x < 0.5 ? r.x : x < 1.5 ? r.y : x < 2.5 ? r.z : r.w; }\n"
"float flag(float f, float b) { return fmodp(floor(f / b), 2.0); }\n"
"float4 ps_prim(PSIn i) : COLOR0 {\n"
"  float2 duvx = ddx(i.uv), duvy = ddy(i.uv);\n"
"  i.tp = floor(i.tp + 0.5); i.fl.xy = floor(i.fl.xy + 0.5); i.rc = floor(i.rc + 0.5); i.tw = floor(i.tw + 0.5);\n"
"  float fl = i.fl.y;\n"
"  bool textured = flag(fl, 1) > 0.5, raw = flag(fl, 2) > 0.5, semi = flag(fl, 4) > 0.5, dith = flag(fl, 8) > 0.5;\n"
"  bool sprite = flag(fl, 16) > 0.5, filt = flag(fl, 32) > 0.5, setm = flag(fl, 64) > 0.5;\n"
"  if (flag(fl, 128) > 0.5 && tload(floor(i.vpos)).a > 0.5) discard;   /* mask bit check */\n"
"  float3 c; float stp = 0;\n"
"  if (textured) {\n"
"    float4 t; bool ok;\n"
"    if (filt && !sprite && g_pass.w > 1.5) ok = aniso(i, duvx, duvy, t);\n"
"    else if (i.fl.x > 2.5) ok = repl(i, i.uv, sprite, t);\n"
"    else if (filt) ok = bilinear(i, i.uv, sprite, t); else ok = texel(i, clamp(floor(i.uv + (sprite ? 0.0 : 0.5)), i.rc.xy, i.rc.zw), t);\n"
"    if (!ok) discard;\n"
"    stp = t.a > 0.5 ? 1.0 : 0.0;\n"
"    if (g_pass.y > 0.5) c = raw ? t.rgb : t.rgb * i.col.rgb / 128.0;\n"
"    else { float3 t8 = floor(floor(t.rgb * 255.0 + 0.5) / 8.0) * 8.0; c = raw ? t8 : floor(t8 * i.col.rgb / 128.0); }\n"
"  } else c = g_pass.y > 0.5 ? i.col.rgb / 255.0 : floor(i.col.rgb);\n"
"  bool semipx = semi && (!textured || stp > 0.5);\n"
"  if (g_pass.x < 0.5 && semipx) discard;\n"
"  if (g_pass.x > 0.5 && !semipx) discard;\n"
"  if (g_pass.y < 0.5) {\n"
"    if (dith && g_pass.z > 0.5) c += dither_at(floor(i.vpos / g_vram.zw));\n"
"    c = floor(clamp(c, 0.0, 255.0) / 8.0); c = (c * 8.0 + floor(c / 4.0)) / 255.0;\n"
"  }\n"
"  return float4(saturate(c), (stp > 0.5 || setm) ? 1.0 : 0.0);\n"
"}\n"
"float4 ps_upload(PSIn i) : COLOR0 { return tload(floor(i.vpos / g_vram.zw)); }\n"
"float4 ps_copy(PSIn i) : COLOR0 {\n"
"  if (g_color.x > 0.5 && tload(floor(i.vpos)).a > 0.5) discard;\n"
"  float4 c = tload(floor(i.vpos) - g_quad.xy + g_quad.zw); if (g_color.y > 0.5) c.a = 1.0; return c; }\n"
"float4 ps_fill(PSIn i) : COLOR0 { return g_color; }\n"
"float4 ps_resolve(PSIn i) : COLOR0 {\n"
"  float2 o = floor(i.vpos); float3 s = 0;\n"
"  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {\n"
"    if (x < g_resolve.z && y < g_resolve.w) {\n"
"      float2 p = g_resolve.xy + float2(o.x * g_resolve.z + x, o.y * g_resolve.w + y);\n"
"      p = float2(fmodp(p.x, g_vram.x), fmodp(p.y, g_vram.y)); s += tload(p).rgb; } }\n"
"  return float4(s / (g_resolve.z * g_resolve.w), 1.0);\n"
"}\n"
"float3 fetch(float2 p) { p = clamp(p, 0.0, g_psize.xy - 1.0); return tload(p).rgb; }\n"
"float3 bil(float2 t) { float2 f = t - 0.5; float2 b = floor(f); float2 a = f - b;\n"
"  return lerp(lerp(fetch(b), fetch(b + float2(1, 0)), a.x), lerp(fetch(b + float2(0, 1)), fetch(b + float2(1, 1)), a.x), a.y); }\n"
"float3 sample_src(float2 uv) {\n"
"  float2 t = uv * g_psize.xy; float sc = g_pmisc.y;\n"
"  if (sc < 1.5) return fetch(floor(t));\n"
"  if (sc > 2.5) { float2 k = max(floor(g_psize.zw / g_psize.xy), 1.0); float2 fl = floor(t); float2 s = t - fl - 0.5;\n"
"    float2 r = 0.5 - 0.5 / k; s = (s - clamp(s, -r, r)) * k + 0.5; return bil(fl + s); }\n"
"  return bil(t);\n"
"}\n"
"float hashn(float2 p, float f) { return frac(sin(dot(p + f * 0.1234, float2(12.9898, 78.233))) * 43758.5453) - 0.5; }\n"
"float3 s2l(float3 c) { c = saturate(c); return lerp(pow((c + 0.055) / 1.055, 2.4), c / 12.92, step(c, 0.04045)); }\n"
"float3 l2s(float3 c) { c = saturate(c); return lerp(1.055 * pow(c, 1.0 / 2.4) - 0.055, c * 12.92, step(c, 0.0031308)); }\n"
"float tcurve(float t, float x) { if (t < 1.5) return x / (1.0 + x); if (t < 2.5) return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);\n"
"  return (x * (0.15 * x + 0.05) + 0.004) / (x * (0.15 * x + 0.5) + 0.06) - 0.02 / 0.3; }\n"
"float3 fitg(float3 l, float y) { float m = max(l.r, max(l.g, l.b)); y = saturate(y); if (m > 1.0 && m - y > 0.000001) l = l + (y - l) * ((m - 1.0) / (m - y)); return saturate(l); }\n"
"float3 tonemap(float3 c, float t) { if (t < 0.5) return c; float3 l = s2l(c); float y = dot(l, float3(0.2126, 0.7152, 0.0722)); if (y <= 0.0) return float3(0.0, 0.0, 0.0);\n"
"  float e = t < 1.5 ? 1.0 : (t < 2.5 ? 1.2 : 2.0); float yo = tcurve(t, y * e) / tcurve(t, e); return l2s(l * min(yo / y, 1.0 / max(max(l.r, l.g), max(l.b, 0.000001)))); }\n"
"float3 grade_fx(float3 c, float k) { float3 l = s2l(c); float y0 = dot(l, float3(0.2126, 0.7152, 0.0722)); l *= float3(1.0 + 0.05 * k, 1.0, 1.0 - 0.06 * k);\n"
"  float y1 = dot(l, float3(0.2126, 0.7152, 0.0722)); if (y1 > 0.0) l *= y0 / y1; float mx = max(l.r, max(l.g, l.b)); float mn = min(l.r, min(l.g, l.b));\n"
"  float v = 1.0 + 0.15 * k * (1.0 - (mx > 0.0 ? (mx - mn) / mx : 0.0)); l = y0 + (l - y0) * v; return l2s(fitg(l, y0)); }\n"
"float4 ps_present(PSIn i) : COLOR0 {\n"
"  float2 px = floor(i.vpos) - g_pmisc.zw; float2 uv = (px + 0.5) / g_psize.zw;\n"
"  float fx = g_pfx.y; float k = g_pfx.z; float3 c;\n"
"  if (fx == 1) { float2 cc = uv - 0.5; float rr = dot(cc, cc); uv = 0.5 + cc * (1.0 + 0.08 * k * rr);\n"
"    if (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1) return float4(0, 0, 0, 1); }\n"
"  c = sample_src(uv);\n"
"  if (fx == 6) { float2 b = floor(uv * g_psize.xy);\n"
"    float3 a = fetch(b + float2(-1, 0)) + fetch(b + float2(1, 0)) + fetch(b + float2(0, -1)) + fetch(b + float2(0, 1)); c = c + 0.6 * k * (c - a * 0.25); }\n"
"  if (fx == 1 || fx == 2) { float ln = uv.y * g_pfx.x; float f = ln - floor(ln);\n"
"    c *= 1.0 - (fx == 1 ? 0.45 : 0.35) * k * (0.5 - 0.5 * cos(f * 6.2831853 + 3.1415927));\n"
"    if (fx == 1) { float m = fmodp(px.x, 3.0); float3 msk = float3(m < 0.5 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, (m > 0.5 && m < 1.5) ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, m > 1.5 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k);\n"
"      c *= msk * (1.0 + 0.12 * k); } }\n"
"  if (fx == 4) c = grade_fx(c, k);\n"
"  if (fx == 5) c += hashn(px, g_pmisc.x) * 0.12 * k;\n"
"  if (fx == 7) { c = grade_fx(c, k); c += hashn(px, g_pmisc.x) * 0.06 * k; }\n"
"  if (fx == 3 || fx == 1 || fx == 7) { float2 d = uv - 0.5; c *= 1.0 - (fx == 3 ? 0.75 : 0.45) * k * dot(d, d) * 2.0; }\n"
"  c = saturate(c);\n"
"  c = tonemap(c, g_pfx.w);\n"
"  c = saturate(c + g_pgrade.x * 0.5);\n"
"  c = saturate((c - 0.5) * g_pgrade.y + 0.5);\n"
"  { float l = dot(c, float3(0.299, 0.587, 0.114)); c = saturate(l + (c - l) * g_pgrade.z); }\n"
"  if (g_pgrade.w != 1.0) c = pow(c, 1.0 / g_pgrade.w);\n"
"  return float4(c, 1.0);\n"
"}\n"
/* FXAA (src/render/fxaa.c): Shader Model 3 version, float coordinates */
"float3 fx_tx(float2 p) { p = clamp(p, 0.0, g_psize.xy - 1.0); return tload(p).rgb; }\n"
"float fx_l(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
"float3 fx_bl(float2 q) { float2 f = q - 0.5; float2 b = floor(f); float2 t = f - b;\n"
"  return lerp(lerp(fx_tx(b), fx_tx(b + float2(1, 0)), t.x), lerp(fx_tx(b + float2(0, 1)), fx_tx(b + float2(1, 1)), t.x), t.y); }\n"
"float fx_step(int k) { return k < 5 ? 1.0 : k == 5 ? 1.5 : k < 8 ? 2.0 : k == 8 ? 4.0 : 8.0; }\n"
"float4 ps_fxaa(PSIn i) : COLOR0 {\n"
"  float2 p = floor(i.vpos - g_pmisc.zw); float3 cm = fx_tx(p);\n"
"  float m = fx_l(cm), n = fx_l(fx_tx(p + float2(0, -1))), s = fx_l(fx_tx(p + float2(0, 1)));\n"
"  float w = fx_l(fx_tx(p + float2(-1, 0))), e = fx_l(fx_tx(p + float2(1, 0)));\n"
"  float mx = max(max(max(m, n), max(s, w)), e), mn = min(min(min(m, n), min(s, w)), e), range = mx - mn;\n"
"  if (range < max(1.0 / 24.0, mx * 0.125)) return float4(cm, 1.0);\n"
"  float nw = fx_l(fx_tx(p + float2(-1, -1))), ne = fx_l(fx_tx(p + float2(1, -1)));\n"
"  float sw = fx_l(fx_tx(p + float2(-1, 1))), se = fx_l(fx_tx(p + float2(1, 1)));\n"
"  float avg = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0, sub = min(abs(avg - m) / range, 1.0);\n"
"  sub = (-2.0 * sub + 3.0) * sub * sub; sub = sub * sub * 0.75;\n"
"  float eh = abs(-2.0 * w + nw + sw) + 2.0 * abs(-2.0 * m + n + s) + abs(-2.0 * e + ne + se);\n"
"  float ev = abs(-2.0 * n + nw + ne) + 2.0 * abs(-2.0 * m + w + e) + abs(-2.0 * s + sw + se);\n"
"  bool horz = eh >= ev; float l1 = horz ? n : w, l2 = horz ? s : e, g1 = l1 - m, g2 = l2 - m;\n"
"  bool steep = abs(g1) >= abs(g2); float grad = 0.25 * max(abs(g1), abs(g2)), stp = steep ? -1.0 : 1.0, loc = 0.5 * ((steep ? l1 : l2) + m);\n"
"  float2 c = p + 0.5, q = c; if (horz) q.y += stp * 0.5; else q.x += stp * 0.5;\n"
"  float2 d = horz ? float2(1, 0) : float2(0, 1), p1 = q - d, p2 = q + d;\n"
"  float e1 = fx_l(fx_bl(p1)) - loc, e2 = fx_l(fx_bl(p2)) - loc; bool d1 = abs(e1) >= grad, d2 = abs(e2) >= grad;\n"
"  [loop] for (int k = 1; k < 10; k++) { if (d1 && d2) break;\n"
"    if (!d1) { p1 -= d * fx_step(k); e1 = fx_l(fx_bl(p1)) - loc; d1 = abs(e1) >= grad; }\n"
"    if (!d2) { p2 += d * fx_step(k); e2 = fx_l(fx_bl(p2)) - loc; d2 = abs(e2) >= grad; } }\n"
"  float dist1 = horz ? c.x - p1.x : c.y - p1.y, dist2 = horz ? p2.x - c.x : p2.y - c.y;\n"
"  float off = 0.5 - min(dist1, dist2) / (dist1 + dist2); if (((dist1 < dist2 ? e1 : e2) < 0.0) == (m < loc)) off = 0.0;\n"
"  off = max(off, sub); float2 r = c; if (horz) r.y += off * stp; else r.x += off * stp;\n"
"  return float4(fx_bl(r), 1.0); }\n"
"float4 ps_overlay(PSIn i) : COLOR0 { return tload(floor(i.uv)); }\n";

static const char k_hlsl_sm3_scene[] =
"float4 ps_scene(PSIn i) : COLOR0 {\n"
"  i.tp = floor(i.tp + 0.5); i.fl.xy = floor(i.fl.xy + 0.5); i.rc = floor(i.rc + 0.5); i.tw = floor(i.tw + 0.5);\n"
"  float fl = i.fl.y;\n"
"  if (flag(fl, 1) > 0.5) { float4 t; bool sprite = flag(fl, 16) > 0.5, ok;\n"
"    if (i.fl.x > 2.5) ok = repl(i, i.uv, sprite, t); else if (flag(fl, 32) > 0.5) ok = bilinear(i, i.uv, sprite, t);\n"
"    else ok = texel(i, clamp(floor(i.uv + (sprite ? 0.0 : 0.5)), i.rc.xy, i.rc.zw), t);\n"
"    if (!ok || (flag(fl, 4) > 0.5 && t.a > 0.5)) discard; }\n"
"  return i.col; }\n";

/* ------------------------------------------------------- AMD FidelityFX */
/* CAS and FSR 1.0 (see src/render/ffx.h). The AMD headers are embedded at
 * build time; a program is k_hlsl_sm4 + k_hlsl_ffx_defs + ffx_a.h + glue +
 * ffx_cas.h or ffx_fsr1.h + main, compiled with the other shaders' profile.
 * Constants of these passes: g_psize = input w, h, output w, h; g_pmisc.zw =
 * output origin in the target; g_color.x = sharpness (CAS 0..1, RCAS stops);
 * g_color.y = 1: EASU grades its input (grade(), tone mapping and colour
 * adjustments before the upscaling, as AMD asks).
 * The constant setup of AMD (CasSetup, FsrEasuCon, FsrRcasCon) runs in the
 * shader from those values. */
static const char k_hlsl_ffx_defs[] = "#define A_GPU 1\n#define A_HLSL 1\n";
/* CAS is designed for linear data: the gamma 2.0 approximation that AMD
 * recommends for 8-bit UNORM pictures (square on load, square root on store) */
static const char k_hlsl_cas_glue[] =
"AF3 CasLoad(ASU2 p) { p = clamp(p, int2(0, 0), (int2)g_psize.xy - 1); return t0.Load(int3(p, 0)).rgb; }\n"
"void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) { r *= r; g *= g; b *= b; }\n";
/* Noise floor (ours, around AMD's passes): no sharpening where the 3x3
 * neighbourhood spans less than about one 15-bit step (the console's 4x4
 * dither, flat gradients), full sharpening from about three steps (edges).
 * Without it CAS and RCAS turned the dither into a checkerboard of dots. */
#define NR_HLSL_NOISE_FLOOR(LOAD) \
"float nr_floor_k(int2 p) { float lo = 1.0, hi = 0.0; int y, x;\n" \
"  [unroll] for (y = -1; y <= 1; y++) [unroll] for (x = -1; x <= 1; x++) {\n" \
"    float l = dot(" LOAD "(p + int2(x, y)), float3(0.299, 0.587, 0.114)); lo = min(lo, l); hi = max(hi, l); }\n" \
"  return smoothstep(10.0 / 255.0, 28.0 / 255.0, hi - lo); }\n"
static const char k_hlsl_cas_main[] =
NR_HLSL_NOISE_FLOOR("CasLoad")
"float4 ps_cas(PSIn i) : SV_Target { AU4 c0, c1; CasSetup(c0, c1, g_color.x, g_psize.x, g_psize.y, g_psize.z, g_psize.w);\n"
"  int2 p = (int2)floor(i.pos.xy - g_pmisc.zw); AF3 c; CasFilter(c.r, c.g, c.b, AU2(p), c0, c1, true);\n"
"  return float4(lerp(CasLoad(p), sqrt(c), nr_floor_k(p)), 1.0); }\n";
/* FSR 1.0: EASU reads groups of 2x2 texels (gather4 order: (0,1) (1,1) (1,0)
 * (0,0)); Shader Model 4.0 has no Gather, so the four texels are loaded one by
 * one, with the same clamp to the picture edge as a clamped sampler */
static const char k_hlsl_fsr_glue[] =
"float3 ffx_ld(int2 p) { p = clamp(p, int2(0, 0), (int2)g_psize.xy - 1); float3 c = t0.Load(int3(p, 0)).rgb; return g_color.y > 0.5 ? grade(c) : c; }\n"
"float4 ffx_gather(float2 p, int c) { int2 b = (int2)floor(p * g_psize.xy - 0.5);\n"
"  float3 ta = ffx_ld(b + int2(0, 1)), tb = ffx_ld(b + int2(1, 1)), tc = ffx_ld(b + int2(1, 0)), td = ffx_ld(b);\n"
"  return float4(ta[c], tb[c], tc[c], td[c]); }\n"
"#define FSR_EASU_F 1\n"
"#define FSR_RCAS_F 1\n"
"#define FSR_RCAS_DENOISE 1\n"
"AF4 FsrEasuRF(AF2 p) { return ffx_gather(p, 0); }\n"
"AF4 FsrEasuGF(AF2 p) { return ffx_gather(p, 1); }\n"
"AF4 FsrEasuBF(AF2 p) { return ffx_gather(p, 2); }\n"
"AF4 FsrRcasLoadF(ASU2 p) { return float4(ffx_ld(p), 1.0); }\n"
"void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}\n";
static const char k_hlsl_fsr_main[] =
NR_HLSL_NOISE_FLOOR("ffx_ld")
"float4 ps_easu(PSIn i) : SV_Target { AU4 c0, c1, c2, c3;\n"
"  FsrEasuCon(c0, c1, c2, c3, g_psize.x, g_psize.y, g_psize.x, g_psize.y, g_psize.z, g_psize.w);\n"
"  AF3 c; FsrEasuF(c, AU2(floor(i.pos.xy - g_pmisc.zw)), c0, c1, c2, c3); return float4(c, 1.0); }\n"
"float4 ps_rcas(PSIn i) : SV_Target { AU4 c0; FsrRcasCon(c0, g_color.x);\n"
"  int2 p = (int2)floor(i.pos.xy - g_pmisc.zw); AF3 c; FsrRcasF(c.r, c.g, c.b, AU2(p), c0);\n"
"  return float4(lerp(ffx_ld(p), c, nr_floor_k(p)), 1.0); }\n";
/* Direct3D 9 (CAS only): Shader Model 3 has no integer operations nor bit
 * casts, so ffx_a.h is replaced by these float-only definitions of the names
 * ffx_cas.h uses (its constants stay plain floats) and CAS takes its exact
 * path (CAS_GO_SLOWER, no bit-trick approximations). Program: k_hlsl_sm3 +
 * k_hlsl_sm3_cas_glue + ffx_cas.h + k_hlsl_sm3_cas_main. */
static const char k_hlsl_sm3_cas_glue[] =
"#define A_GPU 1\n"
"#define CAS_GO_SLOWER 1\n"
"#define A_STATIC\n"
"#define AP1 bool\n"
"#define AF1 float\n"
"#define AF2 float2\n"
"#define AF3 float3\n"
"#define AU1 float\n"
"#define AU2 float2\n"
"#define AU4 float4\n"
"#define ASU2 float2\n"
"#define outAU4 out float4\n"
"#define varAF2(x) float2 x\n"
"#define initAF2(x, y) float2(x, y)\n"
"#define AF1_(a) ((float)(a))\n"
"#define AF1_AU1(x) (x)\n"
"#define AF2_AU2(x) (x)\n"
"#define AU1_AF1(x) (x)\n"
"#define AU1_AH2_AF2(x) 0.0\n"
"float ARcpF1(float x) { return 1.0 / x; }\n"
"float ALerpF1(float x, float y, float a) { return lerp(x, y, a); }\n"
"float ASatF1(float x) { return saturate(x); }\n"
"float AMin3F1(float x, float y, float z) { return min(x, min(y, z)); }\n"
"float AMax3F1(float x, float y, float z) { return max(x, max(y, z)); }\n"
"float3 CasLoad(float2 p) { p = clamp(p, 0.0, g_psize.xy - 1.0); return tload(p).rgb; }\n"
"void CasInput(inout float r, inout float g, inout float b) { r *= r; g *= g; b *= b; }\n";
static const char k_hlsl_sm3_cas_main[] =
"float nr_floor_k(float2 p) { float lo = 1.0, hi = 0.0;\n"
"  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {\n"
"    float l = dot(CasLoad(p + float2(x, y)), float3(0.299, 0.587, 0.114)); lo = min(lo, l); hi = max(hi, l); }\n"
"  return smoothstep(10.0 / 255.0, 28.0 / 255.0, hi - lo); }\n"
"float4 ps_cas(PSIn i) : COLOR0 { float4 c0, c1; CasSetup(c0, c1, g_color.x, g_psize.x, g_psize.y, g_psize.z, g_psize.w);\n"
"  float2 p = floor(i.vpos - g_pmisc.zw); float3 c; CasFilter(c.r, c.g, c.b, p, c0, c1, true);\n"
"  return float4(lerp(CasLoad(p), sqrt(c), nr_floor_k(p)), 1.0); }\n";

#endif
