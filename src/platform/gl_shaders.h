/* GLSL 3.30 sources of the OpenGL backend: a line-by-line port of the
 * Shader Model 4 HLSL in win32/d3d_shaders.h (same formulas, same results).
 *
 * Coordinate convention: off-screen targets (high-resolution VRAM, read
 * copy, internal picture) are addressed top-down exactly like the Direct3D
 * backends, i.e. texel row y is console/target row y. Only the window
 * framebuffer is bottom-up; when drawing to it (U[0].w = 1) the vertex shader
 * flips Y and fragpos() returns top-down pixel coordinates. */
#ifndef NR_GL_SHADERS_H
#define NR_GL_SHADERS_H

static const char k_glsl_vs[] =
"#version 330 core\n"
"uniform vec4 U[11];\n"
"layout(location = 0) in vec2 a_pos;\n"
"layout(location = 1) in vec4 a_col;\n"
"layout(location = 2) in vec2 a_uv;\n"
"layout(location = 3) in vec4 a_tp;\n"
"layout(location = 4) in vec4 a_fl;\n"
"layout(location = 5) in vec4 a_rc;\n"
"layout(location = 6) in vec4 a_tw;\n"
"out vec4 v_col; out vec2 v_uv;\n"
"flat out vec4 v_tp; flat out vec4 v_fl; flat out vec4 v_rc; flat out vec4 v_tw;\n"
"void main() {\n"
"  float w = a_fl.z > 0.0 ? a_fl.z : 1.0;\n"
"  float ny = U[0].w > 0.5 ? (1.0 - a_pos.y / U[0].y * 2.0) : (a_pos.y / U[0].y * 2.0 - 1.0);\n"
"  gl_Position = vec4((a_pos.x / U[0].x * 2.0 - 1.0) * w, ny * w, 0.0, w);\n"
"  v_col = a_col; v_uv = a_uv; v_tp = a_tp; v_fl = a_fl; v_rc = a_rc; v_tw = a_tw;\n"
"}\n";

/* common fragment part; each program appends its own main() */
static const char k_glsl_fs_common[] =
"#version 330 core\n"
"uniform vec4 U[11];\n"
"#define g_target U[0]\n"
"#define g_vram U[1]\n"
"#define g_pass U[2]\n"
"#define g_quad U[3]\n"
"#define g_color U[4]\n"
"#define g_psize U[5]\n"
"#define g_pfx U[6]\n"
"#define g_pgrade U[7]\n"
"#define g_pmisc U[8]\n"
"#define g_resolve U[9]\n"
"uniform sampler2D t0;\n"
"uniform sampler2D t1;   /* texture replacement atlas (render/texrep.h) */\n"
"in vec4 v_col; in vec2 v_uv;\n"
"flat in vec4 v_tp; flat in vec4 v_fl; flat in vec4 v_rc; flat in vec4 v_tw;\n"
"out vec4 o_col;\n"
"vec2 fragpos() { return vec2(gl_FragCoord.x, g_target.w > 0.5 ? g_target.y - gl_FragCoord.y : gl_FragCoord.y); }\n"
"vec4 vram_at(ivec2 p) {\n"
"  p = ivec2(p.x & 1023, p.y & 511);\n"
"  return texelFetch(t0, ivec2(p.x * int(g_vram.z), p.y * int(g_vram.w)), 0);\n"
"}\n"
"uint to15(vec4 c) {\n"
"  uvec3 v = uvec3(c.rgb * 255.0 + 0.5) >> 3u;\n"
"  return v.r | (v.g << 5u) | (v.b << 10u) | (c.a > 0.5 ? 0x8000u : 0u);\n"
"}\n"
"bool texel(ivec2 uv, out vec4 c) {\n"
"  uint u = uint(uv.x) & 255u, v = uint(uv.y) & 255u;\n"
"  uint mx = uint(v_tw.x), my = uint(v_tw.y), ox = uint(v_tw.z), oy = uint(v_tw.w);\n"
"  int mode = int(v_fl.x);\n"
"  ivec2 tp = ivec2(v_tp.xy), cl = ivec2(v_tp.zw);\n"
"  u = (u & ~mx) | (ox & mx); v = (v & ~my) | (oy & my);\n"
"  if (mode == 0) { uint w = to15(vram_at(tp + ivec2(int(u >> 2u), int(v)))); c = vram_at(cl + ivec2(int((w >> ((u & 3u) * 4u)) & 15u), 0)); }\n"
"  else if (mode == 1) { uint w = to15(vram_at(tp + ivec2(int(u >> 1u), int(v)))); c = vram_at(cl + ivec2(int((w >> ((u & 1u) * 8u)) & 255u), 0)); }\n"
"  else c = vram_at(tp + ivec2(int(u), int(v)));\n"
"  return to15(c) != 0u;\n"
"}\n"
"bool bilinear(vec2 uv, bool sprite, out vec4 c) {\n"
"  vec2 f = sprite ? uv - 0.5 : uv; ivec2 b = ivec2(floor(f)); vec2 t = f - vec2(b);\n"
"  vec3 acc = vec3(0.0); float ws = 0.0; vec4 nearest = vec4(0.0); bool hn = false;\n"
"  for (int k = 0; k < 4; k++) {\n"
"    ivec2 o = ivec2(k & 1, k >> 1); ivec2 s = clamp(b + o, ivec2(v_rc.xy), ivec2(v_rc.zw)); vec4 tx;\n"
"    float w = ((k & 1) != 0 ? t.x : 1.0 - t.x) * ((k >> 1) != 0 ? t.y : 1.0 - t.y);\n"
"    if (texel(s, tx)) { acc += w * tx.rgb; ws += w;\n"
"      if (!hn || (o.x == (t.x >= 0.5 ? 1 : 0) && o.y == (t.y >= 0.5 ? 1 : 0))) { nearest = tx; hn = true; } }\n"
"  }\n"
"  c = vec4(acc / max(ws, 1e-6), nearest.a);\n"
"  return ws >= 0.5;\n"
"}\n"
"bool repl(vec2 uv, bool sprite, out vec4 c) {\n"
"  vec2 f = clamp((uv + (sprite ? 0.0 : 0.5) - v_rc.xy) / v_rc.zw, 0.0, 1.0);\n"
"  vec2 p = v_tw.xy + f * v_tw.zw - 0.5; ivec2 b = ivec2(floor(p)); vec2 t = p - vec2(b);\n"
"  ivec2 lo = ivec2(v_tw.xy), hi = ivec2(v_tw.xy + v_tw.zw) - 1; vec3 acc = vec3(0.0); float ws = 0.0; vec4 nearest = vec4(0.0);\n"
"  for (int k = 0; k < 4; k++) {\n"
"    ivec2 o = ivec2(k & 1, k >> 1); vec4 s = texelFetch(t1, clamp(b + o, lo, hi), 0);\n"
"    float w = ((k & 1) != 0 ? t.x : 1.0 - t.x) * ((k >> 1) != 0 ? t.y : 1.0 - t.y);\n"
"    if (s.a > 0.002) { acc += w * s.rgb; ws += w; }\n"
"    if (o.x == (t.x >= 0.5 ? 1 : 0) && o.y == (t.y >= 0.5 ? 1 : 0)) nearest = s; }\n"
"  c = vec4(acc / max(ws, 1e-6), nearest.a < 0.99 ? 1.0 : 0.0);\n"
"  return nearest.a > 0.002 && ws > 0.0;\n"
"}\n"
"const float k_dither[16] = float[16](-4.0, 0.0, -3.0, 1.0, 2.0, -2.0, 3.0, -1.0, -3.0, 1.0, -4.0, 0.0, 3.0, -1.0, 2.0, -2.0);\n"
"vec4 ps_prim() {\n"
"  uint fl = uint(v_fl.y);\n"
"  bool textured = (fl & 1u) != 0u, raw = (fl & 2u) != 0u, semi = (fl & 4u) != 0u, dith = (fl & 8u) != 0u;\n"
"  bool sprite = (fl & 16u) != 0u, filt = (fl & 32u) != 0u, setm = (fl & 64u) != 0u;\n"
"  if ((fl & 128u) != 0u && texelFetch(t0, ivec2(floor(fragpos())), 0).a > 0.5) discard;   /* mask bit check */\n"
"  vec3 c; float stp = 0.0;\n"
"  if (textured) {\n"
"    vec4 t;\n"
"    if (int(v_fl.x) == 3) { if (!repl(v_uv, sprite, t)) discard; }\n"
"    else if (filt) { if (!bilinear(v_uv, sprite, t)) discard; }\n"
"    else { if (!texel(clamp(ivec2(floor(v_uv + (sprite ? 0.0 : 0.5))), ivec2(v_rc.xy), ivec2(v_rc.zw)), t)) discard; }\n"
"    stp = t.a > 0.5 ? 1.0 : 0.0;\n"
"    if (g_pass.y > 0.5) c = raw ? t.rgb : t.rgb * v_col.rgb / 128.0;\n"
"    else { vec3 t8 = floor(floor(t.rgb * 255.0 + 0.5) / 8.0) * 8.0; c = raw ? t8 : floor(t8 * v_col.rgb / 128.0); }\n"
"  } else c = g_pass.y > 0.5 ? v_col.rgb / 255.0 : floor(v_col.rgb);\n"
"  bool semipx = semi && (!textured || stp > 0.5);\n"
"  if (g_pass.x < 0.5 && semipx) discard;\n"
"  if (g_pass.x > 0.5 && !semipx) discard;\n"
"  if (g_pass.y < 0.5) {\n"
"    if (dith && g_pass.z > 0.5) { ivec2 n = ivec2(floor(fragpos() / g_vram.zw)); c += k_dither[(n.y & 3) * 4 + (n.x & 3)]; }\n"
"    c = floor(clamp(c, 0.0, 255.0) / 8.0); c = (c * 8.0 + floor(c / 4.0)) / 255.0;\n"
"  }\n"
"  return vec4(clamp(c, 0.0, 1.0), (stp > 0.5 || setm) ? 1.0 : 0.0);\n"
"}\n"
"vec4 ps_upload() { ivec2 n = ivec2(floor(fragpos() / g_vram.zw)); return texelFetch(t0, n, 0); }\n"
/* copy: g_color.x = mask bit check, g_color.y = mask bit set */
"vec4 ps_copy() { ivec2 d = ivec2(floor(fragpos())), s = d - ivec2(g_quad.xy) + ivec2(g_quad.zw);\n"
"  if (g_color.x > 0.5 && texelFetch(t0, d, 0).a > 0.5) discard;\n"
"  vec4 c = texelFetch(t0, s, 0); if (g_color.y > 0.5) c.a = 1.0; return c; }\n"
"vec4 ps_fill() { return g_color; }\n"
"vec4 ps_resolve() {\n"
"  ivec2 o = ivec2(floor(fragpos())); int ax = int(g_resolve.z), ay = int(g_resolve.w); vec3 s = vec3(0.0);\n"
"  for (int y = 0; y < ay; y++) for (int x = 0; x < ax; x++) {\n"
"    ivec2 p = ivec2(g_resolve.xy) + ivec2(o.x * ax + x, o.y * ay + y);\n"
"    p = ivec2(p.x % int(g_vram.x), p.y % int(g_vram.y));\n"
"    s += texelFetch(t0, p, 0).rgb; }\n"
"  return vec4(s / float(ax * ay), 1.0);\n"
"}\n"
"vec3 fetchp(ivec2 p) { p = clamp(p, ivec2(0, 0), ivec2(g_psize.xy) - 1); return texelFetch(t0, p, 0).rgb; }\n"
"vec3 bil(vec2 t) { vec2 f = t - 0.5; ivec2 b = ivec2(floor(f)); vec2 a = f - vec2(b);\n"
"  return mix(mix(fetchp(b), fetchp(b + ivec2(1, 0)), a.x), mix(fetchp(b + ivec2(0, 1)), fetchp(b + ivec2(1, 1)), a.x), a.y); }\n"
"vec3 sample_src(vec2 uv) {\n"
"  vec2 t = uv * g_psize.xy; int sc = int(g_pmisc.y);\n"
"  if (sc <= 1) return fetchp(ivec2(floor(t)));\n"
"  if (sc == 3) { vec2 k = max(floor(g_psize.zw / g_psize.xy), 1.0); vec2 fl = floor(t); vec2 s = t - fl - 0.5;\n"
"    vec2 r = 0.5 - 0.5 / k; s = (s - clamp(s, -r, r)) * k + 0.5; return bil(fl + s); }\n"
"  return bil(t);\n"
"}\n"
"float hashn(uint x, uint y, uint f) { uint h = x * 374761393u + y * 668265263u + f * 2246822519u; h = (h ^ (h >> 13u)) * 1274126177u; h ^= h >> 16u; return float(h & 0xFFFFu) / 65535.0 - 0.5; }\n"
"vec3 s2l(vec3 c) { c = clamp(c, 0.0, 1.0); return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, step(c, vec3(0.04045))); }\n"
"vec3 l2s(vec3 c) { c = clamp(c, 0.0, 1.0); return mix(1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, c * 12.92, step(c, vec3(0.0031308))); }\n"
"float tcurve(float t, float x) { if (t < 1.5) return x / (1.0 + x); if (t < 2.5) return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);\n"
"  return (x * (0.15 * x + 0.05) + 0.004) / (x * (0.15 * x + 0.5) + 0.06) - 0.02 / 0.3; }\n"
"vec3 fitg(vec3 l, float y) { float m = max(l.r, max(l.g, l.b)); y = clamp(y, 0.0, 1.0); if (m > 1.0 && m - y > 0.000001) l = l + (y - l) * ((m - 1.0) / (m - y)); return clamp(l, 0.0, 1.0); }\n"
"vec3 tonemap(vec3 c, float t) { if (t < 0.5) return c; vec3 l = s2l(c); float y = dot(l, vec3(0.2126, 0.7152, 0.0722)); if (y <= 0.0) return vec3(0.0, 0.0, 0.0);\n"
"  float e = t < 1.5 ? 1.0 : (t < 2.5 ? 1.2 : 2.0); float yo = tcurve(t, y * e) / tcurve(t, e); return l2s(l * min(yo / y, 1.0 / max(max(l.r, l.g), max(l.b, 0.000001)))); }\n"
"vec3 grade_fx(vec3 c, float k) { vec3 l = s2l(c); float y0 = dot(l, vec3(0.2126, 0.7152, 0.0722)); l *= vec3(1.0 + 0.05 * k, 1.0, 1.0 - 0.06 * k);\n"
"  float y1 = dot(l, vec3(0.2126, 0.7152, 0.0722)); if (y1 > 0.0) l *= y0 / y1; float mx = max(l.r, max(l.g, l.b)); float mn = min(l.r, min(l.g, l.b));\n"
"  float v = 1.0 + 0.15 * k * (1.0 - (mx > 0.0 ? (mx - mn) / mx : 0.0)); l = y0 + (l - y0) * v; return l2s(fitg(l, y0)); }\n"
"vec3 grade(vec3 c) { c = tonemap(clamp(c, 0.0, 1.0), g_pfx.w);\n"
"  c = clamp(c + g_pgrade.x * 0.5, 0.0, 1.0); c = clamp((c - 0.5) * g_pgrade.y + 0.5, 0.0, 1.0);\n"
"  { float l = dot(c, vec3(0.299, 0.587, 0.114)); c = clamp(l + (c - l) * g_pgrade.z, 0.0, 1.0); }\n"
"  if (g_pgrade.w != 1.0) c = pow(c, vec3(1.0 / g_pgrade.w)); return c; }\n"
"vec4 ps_present() {\n"
"  vec2 px = floor(fragpos()) - g_pmisc.zw; vec2 uv = (px + 0.5) / g_psize.zw;\n"
"  int fx = int(g_pfx.y); float k = g_pfx.z; vec3 c;\n"
"  if (fx == 1) { vec2 cc = uv - 0.5; float rr = dot(cc, cc); uv = 0.5 + cc * (1.0 + 0.08 * k * rr);\n"
"    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return vec4(0.0, 0.0, 0.0, 1.0); }\n"
"  c = sample_src(uv);\n"
"  if (fx == 6) { vec2 t = uv * g_psize.xy; ivec2 b = ivec2(floor(t));\n"
"    vec3 a = fetchp(b + ivec2(-1, 0)) + fetchp(b + ivec2(1, 0)) + fetchp(b + ivec2(0, -1)) + fetchp(b + ivec2(0, 1)); c = c + 0.6 * k * (c - a * 0.25); }\n"
"  if (fx == 1 || fx == 2) { float ln = uv.y * g_pfx.x; float f = ln - floor(ln);\n"
"    c *= 1.0 - (fx == 1 ? 0.45 : 0.35) * k * (0.5 - 0.5 * cos(f * 6.2831853 + 3.1415927));\n"
"    if (fx == 1) { int m = int(px.x) % 3; vec3 msk = vec3(m == 0 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, m == 1 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k, m == 2 ? 1.0 + 0.15 * k : 1.0 - 0.10 * k);\n"
"      c *= msk * (1.0 + 0.12 * k); } }\n"
"  if (fx == 4) c = grade_fx(c, k);\n"
"  if (fx == 5) c += hashn(uint(px.x), uint(px.y), uint(g_pmisc.x)) * 0.12 * k;\n"
"  if (fx == 7) { c = grade_fx(c, k); c += hashn(uint(px.x), uint(px.y), uint(g_pmisc.x)) * 0.06 * k; }\n"
"  if (fx == 3 || fx == 1 || fx == 7) { vec2 d = uv - 0.5; c *= 1.0 - (fx == 3 ? 0.75 : 0.45) * k * dot(d, d) * 2.0; }\n"
"  return vec4(grade(c), 1.0);\n"
"}\n"
"vec4 ps_overlay() { return texelFetch(t0, ivec2(floor(v_uv)), 0); }\n";

/* AMD FidelityFX CAS and FSR 1.0 (see src/render/ffx.h and the HLSL versions
 * in win32/d3d_shaders.h, same constants). A program is a #version header +
 * k_glsl_fs_common without its own #version line + k_glsl_ffx_defs + ffx_a.h
 * + glue + ffx_cas.h or ffx_fsr1.h + main. The GLSL helpers of ffx_a.h need
 * GLSL 4.20, or GL_ARB_gpu_shader5 and GL_ARB_shading_language_packing on
 * older contexts; without them the pass is not offered. */
static const char k_glsl_ffx_v420[] = "#version 420 core\n";
static const char k_glsl_ffx_v330[] =
"#version 330 core\n"
"#extension GL_ARB_gpu_shader5 : enable\n"
"#extension GL_ARB_shading_language_packing : enable\n";
#define NR_GLSL_VERSION_LINE "#version 330 core\n"
static const char k_glsl_ffx_defs[] = "#define A_GPU 1\n#define A_GLSL 1\n";
static const char k_glsl_cas_glue[] =
"AF3 CasLoad(ASU2 p) { p = clamp(p, ivec2(0, 0), ivec2(g_psize.xy) - 1); return texelFetch(t0, p, 0).rgb; }\n"
"void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) { r *= r; g *= g; b *= b; }\n";
/* noise floor around CAS and RCAS: see NR_HLSL_NOISE_FLOOR in d3d_shaders.h */
#define NR_GLSL_NOISE_FLOOR(LOAD) \
"float nr_floor_k(ivec2 p) { float lo = 1.0, hi = 0.0;\n" \
"  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {\n" \
"    float l = dot(" LOAD "(p + ivec2(x, y)), vec3(0.299, 0.587, 0.114)); lo = min(lo, l); hi = max(hi, l); }\n" \
"  return smoothstep(10.0 / 255.0, 28.0 / 255.0, hi - lo); }\n"
static const char k_glsl_cas_main[] =
NR_GLSL_NOISE_FLOOR("CasLoad")
"vec4 ps_cas() { AU4 c0, c1; CasSetup(c0, c1, g_color.x, g_psize.x, g_psize.y, g_psize.z, g_psize.w);\n"
"  ivec2 p = ivec2(floor(fragpos() - g_pmisc.zw)); AF3 c; CasFilter(c.r, c.g, c.b, AU2(p), c0, c1, true);\n"
"  return vec4(mix(CasLoad(p), sqrt(c), nr_floor_k(p)), 1.0); }\n"
"void main() { o_col = ps_cas(); }\n";
static const char k_glsl_fsr_glue[] =
"vec3 ffx_ld(ivec2 p) { p = clamp(p, ivec2(0, 0), ivec2(g_psize.xy) - 1); vec3 c = texelFetch(t0, p, 0).rgb; return g_color.y > 0.5 ? grade(c) : c; }\n"
"vec4 ffx_gather(vec2 p, int c) { ivec2 b = ivec2(floor(p * g_psize.xy - 0.5));\n"
"  vec3 ta = ffx_ld(b + ivec2(0, 1)), tb = ffx_ld(b + ivec2(1, 1)), tc = ffx_ld(b + ivec2(1, 0)), td = ffx_ld(b);\n"
"  return vec4(ta[c], tb[c], tc[c], td[c]); }\n"
"#define FSR_EASU_F 1\n"
"#define FSR_RCAS_F 1\n"
"#define FSR_RCAS_DENOISE 1\n"
"AF4 FsrEasuRF(AF2 p) { return ffx_gather(p, 0); }\n"
"AF4 FsrEasuGF(AF2 p) { return ffx_gather(p, 1); }\n"
"AF4 FsrEasuBF(AF2 p) { return ffx_gather(p, 2); }\n"
"AF4 FsrRcasLoadF(ASU2 p) { return vec4(ffx_ld(p), 1.0); }\n"
"void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}\n";
static const char k_glsl_easu_main[] =
"vec4 ps_easu() { AU4 c0, c1, c2, c3;\n"
"  FsrEasuCon(c0, c1, c2, c3, g_psize.x, g_psize.y, g_psize.x, g_psize.y, g_psize.z, g_psize.w);\n"
"  AF3 c; FsrEasuF(c, AU2(floor(fragpos() - g_pmisc.zw)), c0, c1, c2, c3); return vec4(c, 1.0); }\n"
"void main() { o_col = ps_easu(); }\n";
static const char k_glsl_rcas_main[] =
NR_GLSL_NOISE_FLOOR("ffx_ld")
"vec4 ps_rcas() { AU4 c0; FsrRcasCon(c0, g_color.x);\n"
"  ivec2 p = ivec2(floor(fragpos() - g_pmisc.zw)); AF3 c; FsrRcasF(c.r, c.g, c.b, AU2(p), c0);\n"
"  return vec4(mix(ffx_ld(p), c, nr_floor_k(p)), 1.0); }\n"
"void main() { o_col = ps_rcas(); }\n";

#endif
