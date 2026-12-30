/* OpenGL 3.3 (core profile) video backend - Windows, Linux and other SDL2
 * platforms.
 *
 * Same pipeline as the Direct3D backends (see win32/vb_d3d11.c): the render
 * command list is rasterised into a high-resolution VRAM render target
 * (internal resolution x supersampling) with the GLSL port of the HLSL
 * shaders, the displayed area is resolved with a box filter (the
 * anti-aliasing step) and presented with the scaling filters, effects and
 * colour grading; AMD FSR 1.0 or CAS run around the present pass when the
 * build includes them (render/ffx.h). GL entry points are resolved through
 * SDL_GL_GetProcAddress, so no GL loader library is needed. */
#include "../nr_sdl.h"
#ifdef NR_SDL3
#include <SDL3/SDL_opengl.h>
#else
#include <SDL_opengl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../video.h"
#include "../../render/gpu_replay.h"
#include "../../render/cas.h"
#include "../../render/ffx.h"
#include "../../render/fsr1.h"
#include "../../render/scenefx.h"
#include "../../render/texrep.h"
#include "../gl_shaders.h"

#ifndef GL_MAJOR_VERSION
#define GL_MAJOR_VERSION 0x821B
#define GL_MINOR_VERSION 0x821C
#endif
#ifndef GL_MAX
#define GL_MAX 0x8008
#endif
#ifndef GL_DEPTH_COMPONENT32F
#define GL_DEPTH_COMPONENT32F 0x8CAC
#endif

/* GL 2.0+ entry points (GL 1.1 ones come from the system GL header/library
 * on every platform, but are also resolved here for uniformity). */
#define NR_GL_FUNCS(X) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLDELETESHADERPROC, DeleteShader) \
    X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLLINKPROGRAMPROC, LinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) X(PFNGLUSEPROGRAMPROC, UseProgram) \
    X(PFNGLDELETEPROGRAMPROC, DeleteProgram) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLUNIFORM4FVPROC, Uniform4fv) \
    X(PFNGLUNIFORM1IPROC, Uniform1i) X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) \
    X(PFNGLBUFFERDATAPROC, BufferData) X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
    X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate) X(PFNGLBLENDEQUATIONSEPARATEPROC, BlendEquationSeparate) \
    X(PFNGLBLENDCOLORPROC, BlendColor) X(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
    X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
    X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) \
    X(PFNGLGENQUERIESPROC, GenQueries) X(PFNGLDELETEQUERIESPROC, DeleteQueries) X(PFNGLBEGINQUERYPROC, BeginQuery) X(PFNGLENDQUERYPROC, EndQuery) \
    X(PFNGLGETQUERYOBJECTIVPROC, GetQueryObjectiv) X(PFNGLGETQUERYOBJECTUI64VPROC, GetQueryObjectui64v)

typedef void(APIENTRY *pfn_glGenTextures)(GLsizei, GLuint *);
typedef void(APIENTRY *pfn_glDeleteTextures)(GLsizei, const GLuint *);
typedef void(APIENTRY *pfn_glBindTexture)(GLenum, GLuint);
typedef void(APIENTRY *pfn_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void(APIENTRY *pfn_glTexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
typedef void(APIENTRY *pfn_glTexParameteri)(GLenum, GLenum, GLint);
typedef void(APIENTRY *pfn_glPixelStorei)(GLenum, GLint);
typedef void(APIENTRY *pfn_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRY *pfn_glScissor)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRY *pfn_glEnable)(GLenum);
typedef void(APIENTRY *pfn_glDisable)(GLenum);
typedef void(APIENTRY *pfn_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY *pfn_glClear)(GLbitfield);
typedef void(APIENTRY *pfn_glDrawArrays)(GLenum, GLint, GLsizei);
typedef void(APIENTRY *pfn_glReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
typedef void(APIENTRY *pfn_glGetIntegerv)(GLenum, GLint *);
typedef const GLubyte *(APIENTRY *pfn_glGetString)(GLenum);
typedef GLenum(APIENTRY *pfn_glGetError)(void);
typedef void(APIENTRY *pfn_glFinish)(void);
typedef void(APIENTRY *pfn_glDepthFunc)(GLenum);
typedef void(APIENTRY *pfn_glDepthMask)(GLboolean);
typedef void(APIENTRY *pfn_glClearDepth)(GLclampd);

#define NR_GL11_FUNCS(X) \
    X(pfn_glGenTextures, GenTextures) X(pfn_glDeleteTextures, DeleteTextures) X(pfn_glBindTexture, BindTexture) \
    X(pfn_glTexImage2D, TexImage2D) X(pfn_glTexSubImage2D, TexSubImage2D) X(pfn_glTexParameteri, TexParameteri) \
    X(pfn_glPixelStorei, PixelStorei) X(pfn_glViewport, Viewport) X(pfn_glScissor, Scissor) X(pfn_glEnable, Enable) \
    X(pfn_glDisable, Disable) X(pfn_glClearColor, ClearColor) X(pfn_glClear, Clear) X(pfn_glDrawArrays, DrawArrays) \
    X(pfn_glReadPixels, ReadPixels) X(pfn_glGetIntegerv, GetIntegerv) X(pfn_glGetString, GetString) \
    X(pfn_glGetError, GetError) X(pfn_glFinish, Finish) \
    X(pfn_glDepthFunc, DepthFunc) X(pfn_glDepthMask, DepthMask) X(pfn_glClearDepth, ClearDepth)

typedef struct {
#define DECL(T, N) T N;
    NR_GL_FUNCS(DECL)
    NR_GL11_FUNCS(DECL)
#undef DECL
} glfn;

typedef struct {
    GLuint tex, fbo;
    GLuint rbo;                   /* multisampled colour (MSAA VRAM), instead of tex */
    int w, h, samples, fmt;       /* fmt: NR_FXF_* */
} gtex;

#define TIMERS 32

/* GP_CAS.. are the AMD passes, built only when their setting is on */
enum { GP_PRIM, GP_UPLOAD, GP_COPY, GP_FILL, GP_RESOLVE, GP_PRESENT, GP_OVERLAY, GP_FXAA, GP_BASE, GP_CAS = GP_BASE, GP_EASU, GP_RCAS, GP_SCENE, GP_COUNT };

typedef struct {
    SDL_Window *win;
    SDL_GLContext ctx;
    glfn gl;
    GLuint prog[GP_COUNT];
    GLint uloc[GP_COUNT], tloc[GP_COUNT];
    GLuint vao, vbo;
    gtex vram, vread, internal, upload, picture, overlay;
    gtex ffx_a, ffx_b;            /* output-size targets of the AMD passes */
    GLuint scaled;                /* the picture nr_fx_mix reads */
    gtex aa;                      /* the picture after FXAA (internal size) */
    gtex atlas;                   /* texture replacements (render/texrep.h), unit 1 */
    int atlas_n;                  /* pictures uploaded to it */
    int sx, sy, S, ax, ay;
    int ms;                       /* MSAA samples of the VRAM target (1 = off) */
    int win_w, win_h;
    GLuint query[TIMERS];         /* GL_TIME_ELAPSED, a ring (nr_vbackend.measure) */
    unsigned qnext, qdone;
    bool measure, qopen;
    bool offscreen;               /* a hidden window has no pixels of its own: the picture goes to `screen` */
    gtex screen;
    int max_tex;
    bool glsl420;                 /* the context accepts #version 420 */
    bool cas_tried, fsr_tried;    /* AMD programs built once, when first enabled */
    nr_gfx_settings s;
    nr_gcb cbd;
    int cur_prog;
    nr_gpu_replay_state rp;
    nr_gpu_ops ops;
    /* scene effects (render/scenefx.h) */
    nr_fx *fx;
    gtex fxt[NR_FXT_COUNT];
    GLuint fxp[NR_FXP_COUNT];
    GLint fxu[NR_FXP_COUNT], fxk[NR_FXP_COUNT];   /* U and K */
    struct { GLuint rbo; int w, h; } fxz[NR_FXZ_COUNT];
    int fxz_now;
    bool fxz_empty[NR_FXZ_COUNT];               /* clear it before the next draw that uses it */
    bool timing;                  /* NR_GPU_TIME: waits for the card to measure it */
    u64 gpu_ns, gpu_frames;
} glb;

#define GL (d->gl)

/* ------------------------------------------------------------ resources */

static void t_free(glb *d, gtex *t)
{
    if (t->fbo) GL.DeleteFramebuffers(1, &t->fbo);
    if (t->tex) GL.DeleteTextures(1, &t->tex);
    if (t->rbo) GL.DeleteRenderbuffers(1, &t->rbo);
    memset(t, 0, sizeof(*t));
}

/* multisampled render target (MSAA VRAM): a renderbuffer in an FBO; it is
 * read through blits into a single-sample target, which resolve it */
static bool t_make_ms(glb *d, gtex *t, int w, int h, int samples)
{
    if (t->rbo && t->w == w && t->h == h && t->samples == samples) return true;
    t_free(d, t);
    GL.GetError();
    GL.GenRenderbuffers(1, &t->rbo);
    GL.BindRenderbuffer(GL_RENDERBUFFER, t->rbo);
    GL.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    GL.BindRenderbuffer(GL_RENDERBUFFER, 0);
    if (GL.GetError() != GL_NO_ERROR) { t_free(d, t); return false; }
    GL.GenFramebuffers(1, &t->fbo);
    GL.BindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    GL.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->rbo);
    if (GL.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        GL.BindFramebuffer(GL_FRAMEBUFFER, 0);
        t_free(d, t);
        return false;
    }
    GL.ClearColor(0, 0, 0, 0);
    GL.Disable(GL_SCISSOR_TEST);
    GL.Clear(GL_COLOR_BUFFER_BIT);
    GL.BindFramebuffer(GL_FRAMEBUFFER, 0);
    t->w = w; t->h = h; t->samples = samples;
    return true;
}

/* texture with an FBO when it is a render target; the ones of the scene
 * effects are filtered, the others read texel by texel */
static bool t_make_fmt(glb *d, gtex *t, int w, int h, bool target, int fmt, bool linear)
{
    static const GLint inner[3] = { GL_RGBA8, GL_RGBA16F, GL_RGBA32F };
    static const GLenum type[3] = { GL_UNSIGNED_BYTE, GL_HALF_FLOAT, GL_FLOAT };
    if (t->tex && !t->rbo && t->w == w && t->h == h && t->fmt == fmt && (!target || t->fbo)) return true;
    t_free(d, t);
    GL.GetError();
    GL.GenTextures(1, &t->tex);
    GL.BindTexture(GL_TEXTURE_2D, t->tex);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    GL.TexImage2D(GL_TEXTURE_2D, 0, inner[fmt], w, h, 0, GL_RGBA, type[fmt], NULL);
    if (GL.GetError() != GL_NO_ERROR) { t_free(d, t); return false; }
    if (target) {
        GL.GenFramebuffers(1, &t->fbo);
        GL.BindFramebuffer(GL_FRAMEBUFFER, t->fbo);
        GL.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
        if (GL.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            GL.BindFramebuffer(GL_FRAMEBUFFER, 0);
            t_free(d, t);
            return false;
        }
        GL.ClearColor(0, 0, 0, 0);
        GL.Disable(GL_SCISSOR_TEST);
        GL.Clear(GL_COLOR_BUFFER_BIT);
        GL.BindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    t->w = w; t->h = h; t->fmt = fmt;
    return true;
}

static bool t_make(glb *d, gtex *t, int w, int h, bool target) { return t_make_fmt(d, t, w, h, target, NR_FXF_RGBA8, false); }

/* ------------------------------------------------------------ drawing */

/* off-screen targets are addressed top-down (see gl_shaders.h) */
static void set_target(glb *d, const gtex *t)
{
    if (t) {
        GL.BindFramebuffer(GL_FRAMEBUFFER, t->fbo);
        GL.Viewport(0, 0, t->w, t->h);
        d->cbd.target[0] = (float)t->w; d->cbd.target[1] = (float)t->h; d->cbd.target[3] = 0;
    } else {
        GL.BindFramebuffer(GL_FRAMEBUFFER, d->offscreen ? d->screen.fbo : 0);
        GL.Viewport(0, 0, d->win_w, d->win_h);
        d->cbd.target[0] = (float)d->win_w; d->cbd.target[1] = (float)d->win_h; d->cbd.target[3] = 1;
    }
    d->cbd.target[2] = 0;
}

static void scissor(glb *d, int x0, int y0, int x1, int y1)
{
    GL.Enable(GL_SCISSOR_TEST);
    if (d->cbd.target[3] > 0.5f) GL.Scissor(x0, d->win_h - y1, x1 - x0, y1 - y0);   /* window: bottom-up */
    else GL.Scissor(x0, y0, x1 - x0, y1 - y0);
}

static void use(glb *d, int prog, GLuint tex)
{
    if (d->cur_prog != prog) { GL.UseProgram(d->prog[prog]); d->cur_prog = prog; }
    GL.Uniform4fv(d->uloc[prog], 11, (const GLfloat *)&d->cbd);
    GL.ActiveTexture(GL_TEXTURE0);
    GL.BindTexture(GL_TEXTURE_2D, tex);
}

/* blend: -1 none, 0..3 console semi-transparency modes, 4 alpha (overlay),
 * 5 the largest value (shadow maps) */
static void blend(glb *d, int mode)
{
    if (mode < 0) { GL.Disable(GL_BLEND); return; }
    GL.Enable(GL_BLEND);
    switch (mode) {
    case 0: /* B/2 + F/2 */
        GL.BlendColor(0.5f, 0.5f, 0.5f, 0.5f);
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_CONSTANT_COLOR, GL_CONSTANT_COLOR, GL_ONE, GL_ZERO);
        break;
    case 1: /* B + F */
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ZERO);
        break;
    case 2: /* B - F */
        GL.BlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ZERO);
        break;
    case 3: /* B + F/4 */
        GL.BlendColor(0.25f, 0.25f, 0.25f, 0.25f);
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE, GL_ONE, GL_ZERO);
        break;
    /* the layer of the HUD (NR_FXD_LAYER): the same, and alpha is what is left
     * of the picture under it */
    case 10:
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_ONE, GL_ZERO, GL_ZERO, GL_ZERO);
        break;
    case 11:
        GL.BlendColor(0.5f, 0.5f, 0.5f, 0.5f);
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_CONSTANT_COLOR, GL_CONSTANT_COLOR, GL_ZERO, GL_CONSTANT_ALPHA);
        break;
    case 12:
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        break;
    case 13:
        GL.BlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
        break;
    case 14:
        GL.BlendColor(0.25f, 0.25f, 0.25f, 0.25f);
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE, GL_ZERO, GL_ONE);
        break;
    case 5:
        GL.BlendEquationSeparate(GL_MAX, GL_MAX);
        GL.BlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE);
        break;
    default: /* overlay */
        GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        GL.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
        break;
    }
}

static void draw_verts(glb *d, const nr_gvtx *v, int n)
{
    GL.BindBuffer(GL_ARRAY_BUFFER, d->vbo);
    GL.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * sizeof(nr_gvtx)), v, GL_STREAM_DRAW);
    GL.DrawArrays(GL_TRIANGLES, 0, n);
}

static void quad_draw(glb *d, int prog, GLuint tex, int x0, int y0, int x1, int y1)
{
    nr_gvtx q[6];
    use(d, prog, tex);
    blend(d, -1);
    scissor(d, x0, y0, x1, y1);
    nr_gpu_quad(q, (float)x0, (float)y0, (float)x1, (float)y1, 0, 0, 0, 0);
    draw_verts(d, q, 6);
}

/* ------------------------------------------------------------ replay ops */

static void op_draw(void *ctx, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    glb *d = (glb *)ctx;
    d->cbd.pass[0] = (float)pass;
    use(d, GP_PRIM, d->vread.tex);
    blend(d, pass ? (mode & 3) : -1);
    scissor(d, sc[0], sc[1], sc[2], sc[3]);
    draw_verts(d, v, n);
}

static void op_upload(void *ctx, int x, int y, int w, int h, const u32 *rgba)
{
    glb *d = (glb *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    GL.BindTexture(GL_TEXTURE_2D, d->upload.tex);
    GL.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, w);
    GL.TexSubImage2D(GL_TEXTURE_2D, 0, x, y, cw, ch, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    quad_draw(d, GP_UPLOAD, d->upload.tex, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy);
}

static void op_fill(void *ctx, int x, int y, int w, int h, const float col[4])
{
    glb *d = (glb *)ctx;
    int cw = x + w > 1024 ? 1024 - x : w, ch = y + h > 512 ? 512 - y : h;
    if (cw <= 0 || ch <= 0) return;
    memcpy(d->cbd.color, col, sizeof(d->cbd.color));
    quad_draw(d, GP_FILL, 0, x * d->sx, y * d->sy, (x + cw) * d->sx, (y + ch) * d->sy);
}

static void op_copy(void *ctx, int sx, int sy, int dx, int dy, int w, int h, int mask)
{
    glb *d = (glb *)ctx;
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
    quad_draw(d, GP_COPY, d->vread.tex, dx * d->sx, dy * d->sy, (dx + cw) * d->sx, (dy + ch) * d->sy);
}

static void op_refresh(void *ctx, int x0, int y0, int x1, int y1)
{
    glb *d = (glb *)ctx;
    GL.Disable(GL_SCISSOR_TEST);      /* blits honour the scissor test */
    GL.BindFramebuffer(GL_READ_FRAMEBUFFER, d->vram.fbo);
    GL.BindFramebuffer(GL_DRAW_FRAMEBUFFER, d->vread.fbo);
    GL.BlitFramebuffer(x0 * d->sx, y0 * d->sy, x1 * d->sx, y1 * d->sy, x0 * d->sx, y0 * d->sy, x1 * d->sx, y1 * d->sy,
                       GL_COLOR_BUFFER_BIT, GL_NEAREST);
    GL.BindFramebuffer(GL_FRAMEBUFFER, d->vram.fbo);
}

/* ------------------------------------------------------------ setup */

static GLuint compile(glb *d, GLenum type, const char *a, const char *b, char *err, size_t n)
{
    const char *src[2] = { a, b ? b : "" };
    GLuint s = GL.CreateShader(type);
    GLint ok = 0;
    GL.ShaderSource(s, 2, src, NULL);
    GL.CompileShader(s);
    GL.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[600] = "";
        GL.GetShaderInfoLog(s, sizeof(log), NULL, log);
        snprintf(err, n, "GLSL compile error: %s", log);
        GL.DeleteShader(s);
        return 0;
    }
    return s;
}

/* links k_glsl_vs with the fragment source fsrc into prog[idx] */
static bool link_program(glb *d, int idx, const char *fsrc, const char *entry, char *err, size_t n)
{
    GLuint vs, fs, p;
    GLint ok = 0;
    fs = compile(d, GL_FRAGMENT_SHADER, fsrc, NULL, err, n);
    if (!fs) return false;
    vs = compile(d, GL_VERTEX_SHADER, k_glsl_vs, NULL, err, n);
    if (!vs) { GL.DeleteShader(fs); return false; }
    p = GL.CreateProgram();
    GL.AttachShader(p, vs);
    GL.AttachShader(p, fs);
    GL.LinkProgram(p);
    GL.DeleteShader(vs);
    GL.DeleteShader(fs);
    GL.GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[600] = "";
        GL.GetProgramInfoLog(p, sizeof(log), NULL, log);
        snprintf(err, n, "GLSL link error (%s): %s", entry, log);
        GL.DeleteProgram(p);
        return false;
    }
    d->prog[idx] = p;
    d->uloc[idx] = GL.GetUniformLocation(p, "U");
    d->tloc[idx] = GL.GetUniformLocation(p, "t0");
    GL.UseProgram(p);
    if (d->tloc[idx] >= 0) GL.Uniform1i(d->tloc[idx], 0);
    {
        GLint l1 = GL.GetUniformLocation(p, "t1");
        if (l1 >= 0) GL.Uniform1i(l1, 1);
    }
    d->cur_prog = -1;   /* use() binds again */
    return true;
}

static bool make_program(glb *d, int idx, const char *entry, char *err, size_t n)
{
    char tail[96];
    const char *parts[2];
    char *full;
    bool ok;
    snprintf(tail, sizeof(tail), "void main() { o_col = %s(); }\n", entry);
    parts[0] = k_glsl_fs_common; parts[1] = tail;
    full = nr_ffx_join(parts, 2);
    if (!full) { snprintf(err, n, "out of memory"); return false; }
    ok = link_program(d, idx, full, entry, err, n);
    free(full);
    return ok;
}

/* AMD pass: k_glsl_fs_common under the FFX #version header, the AMD headers
 * a and h around the glue, then the entry (see gl_shaders.h) */
static bool make_ffx_program(glb *d, int idx, const char *glue, nr_ffx_src a, nr_ffx_src h, const char *main_src, const char *name,
                             char *err, size_t n)
{
    const size_t vl = sizeof(NR_GLSL_VERSION_LINE) - 1;
    const char *parts[7];
    char *src;
    bool ok;
    if (strncmp(k_glsl_fs_common, NR_GLSL_VERSION_LINE, vl) != 0) { snprintf(err, n, "unexpected GLSL header"); return false; }
    parts[0] = d->glsl420 ? k_glsl_ffx_v420 : k_glsl_ffx_v330;
    parts[1] = k_glsl_fs_common + vl;
    parts[2] = k_glsl_ffx_defs;
    parts[3] = nr_ffx_source(a);
    parts[4] = glue;
    parts[5] = nr_ffx_source(h);
    parts[6] = main_src;
    src = nr_ffx_join(parts, 7);
    if (!src) { snprintf(err, n, "the AMD code is not in this build"); return false; }
    ok = link_program(d, idx, src, name, err, n);
    free(src);
    return ok;
}

static void drop_program(glb *d, int idx)
{
    if (d->prog[idx]) GL.DeleteProgram(d->prog[idx]);
    d->prog[idx] = 0;
    d->cur_prog = -1;
}

/* builds the AMD programs the settings need (once; a failure is logged and
 * the frame falls back to the scaling filter / no sharpening) */
static void ffx_prepare(glb *d, const nr_gfx_settings *s)
{
    char err[700];
    if (s->cas && nr_cas_backend_available() && !d->cas_tried) {
        d->cas_tried = true;
        if (make_ffx_program(d, GP_CAS, k_glsl_cas_glue, NR_FFX_CAS_A, NR_FFX_CAS_H, k_glsl_cas_main, "ps_cas", err, sizeof(err)))
            NR_INFO("video", "AMD FidelityFX CAS ready (OpenGL, GLSL %s)", d->glsl420 ? "4.20" : "3.30 + extensions");
        else
            NR_WARN("video", "CAS not used: %s", err);
    }
    if (s->fsr1 && nr_fsr1_backend_available() && !d->fsr_tried) {
        d->fsr_tried = true;
        if (make_ffx_program(d, GP_EASU, k_glsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_glsl_easu_main, "ps_easu", err, sizeof(err)) &&
            make_ffx_program(d, GP_RCAS, k_glsl_fsr_glue, NR_FFX_FSR_A, NR_FFX_FSR1_H, k_glsl_rcas_main, "ps_rcas", err, sizeof(err))) {
            NR_INFO("video", "AMD FSR 1.0 ready (OpenGL, GLSL %s)", d->glsl420 ? "4.20" : "3.30 + extensions");
        } else {
            drop_program(d, GP_EASU);
            drop_program(d, GP_RCAS);
            NR_WARN("video", "FSR 1.0 not used (the scaling filter is used instead): %s", err);
        }
    }
}

/* the native rectangle x, y of the VRAM, ow x oh pixels at the internal
 * resolution, into t: supersampling averaged; MSAA resolved first */
static void resolve_area(glb *d, const gtex *t, int x, int y, int ow, int oh)
{
    GLuint from = d->vram.tex;
    if (d->ms > 1) {
        int x1 = x + ow / d->S, y1 = y + oh / d->S;
        op_refresh(d, x, y, x1 > 1024 ? 1024 : x1, y1 > 512 ? 512 : y1);
        from = d->vread.tex;
    }
    set_target(d, t);
    d->cbd.resolve[0] = (float)(x * d->sx);
    d->cbd.resolve[1] = (float)(y * d->sy);
    d->cbd.resolve[2] = (float)d->ax; d->cbd.resolve[3] = (float)d->ay;
    quad_draw(d, GP_RESOLVE, from, 0, 0, ow, oh);
}

/* ------------------------------------------------------------ scene effects */

static bool fx_program(void *ctx, int id, const char *src, char *err, size_t n)
{
    static const char *const samplers[NR_FX_INPUTS] = { "T0", "T1", "T2", "T3", "T4", "T5", "T6", "T7" };
    glb *d = (glb *)ctx;
    int i;
    if (d->fxp[id]) { GL.DeleteProgram(d->fxp[id]); d->fxp[id] = 0; }
    if (!d->prog[GP_SCENE]) {
        const char *parts[2];
        char *full;
        bool ok;
        parts[0] = k_glsl_fs_common; parts[1] = k_glsl_scene;
        full = nr_ffx_join(parts, 2);
        ok = full && link_program(d, GP_SCENE, full, "ps_scene", err, n);
        free(full);
        if (!ok) return false;
    }
    {
        /* linked in the slot of the scene program, then moved to its own */
        GLuint keep = d->prog[GP_SCENE];
        GLint u = d->uloc[GP_SCENE], t = d->tloc[GP_SCENE];
        bool ok = link_program(d, GP_SCENE, src, "scene effect", err, n);
        if (ok) { d->fxp[id] = d->prog[GP_SCENE]; d->fxu[id] = d->uloc[GP_SCENE]; }
        d->prog[GP_SCENE] = keep; d->uloc[GP_SCENE] = u; d->tloc[GP_SCENE] = t;
        if (!ok) return false;
    }
    GL.UseProgram(d->fxp[id]);
    d->fxk[id] = GL.GetUniformLocation(d->fxp[id], "K");
    for (i = 0; i < NR_FX_INPUTS; i++) {
        GLint l = GL.GetUniformLocation(d->fxp[id], samplers[i]);
        if (l >= 0) GL.Uniform1i(l, i);
    }
    d->cur_prog = -1;
    return true;
}

static bool fx_texture(void *ctx, int id, int w, int h, int fmt, bool target)
{
    return t_make_fmt((glb *)ctx, &((glb *)ctx)->fxt[id], w, h, target, fmt, true);
}

static void fx_upload(void *ctx, int id, int w, int h, int fmt, const void *px)
{
    static const GLenum type[3] = { GL_UNSIGNED_BYTE, GL_HALF_FLOAT, GL_FLOAT };
    glb *d = (glb *)ctx;
    GL.BindTexture(GL_TEXTURE_2D, d->fxt[id].tex);
    GL.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    GL.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, type[fmt], px);
}

static void fx_clear(void *ctx, int id, const float rgba[4])
{
    glb *d = (glb *)ctx;
    GL.BindFramebuffer(GL_FRAMEBUFFER, d->fxt[id].fbo);
    GL.Disable(GL_SCISSOR_TEST);
    GL.ClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
    GL.Clear(GL_COLOR_BUFFER_BIT);
}

static void fx_pass(void *ctx, int prog, int out, const int *in, int nin, const float (*k)[4], const int r[4])
{
    glb *d = (glb *)ctx;
    nr_gvtx q[6];
    int i;
    set_target(d, &d->fxt[out]);
    GL.UseProgram(d->fxp[prog]);
    d->cur_prog = -1;
    GL.Uniform4fv(d->fxu[prog], 11, (const GLfloat *)&d->cbd);
    if (d->fxk[prog] >= 0) GL.Uniform4fv(d->fxk[prog], NR_FX_CONSTS, (const GLfloat *)k);
    for (i = 0; i < NR_FX_INPUTS; i++) {
        GL.ActiveTexture((GLenum)(GL_TEXTURE0 + i));
        GL.BindTexture(GL_TEXTURE_2D, i >= nin ? 0 : in[i] == NR_FXT_VRAM ? d->vread.tex : in[i] == NR_FXT_SCALED ? d->scaled : d->fxt[in[i]].tex);
    }
    blend(d, -1);
    scissor(d, r[0], r[1], r[2], r[3]);
    nr_gpu_quad(q, (float)r[0], (float)r[1], (float)r[2], (float)r[3], 0, 0, 0, 0);
    draw_verts(d, q, 6);
    /* unit 1 is the replacement atlas again */
    GL.ActiveTexture(GL_TEXTURE1);
    GL.BindTexture(GL_TEXTURE_2D, d->atlas.tex);
    GL.ActiveTexture(GL_TEXTURE0);
}

static void fx_grab(void *ctx, int id, int x, int y, int w, int h)
{
    glb *d = (glb *)ctx;
    resolve_area(d, &d->fxt[id], x, y, w * d->S, h * d->S);
}

static void fx_resume(void *ctx) { set_target((glb *)ctx, &((glb *)ctx)->vram); }

static void fx_prims(void *ctx, int what, int out, const nr_gvtx *v, int n, int pass, int mode, const int sc[4])
{
    glb *d = (glb *)ctx;
    const int z = what & (NR_FXD_DEPTH | NR_FXD_TEST), kind = what & NR_FXD_KIND;
    set_target(d, &d->fxt[out]);
    if (z) {
        GL.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, d->fxz[d->fxz_now].rbo);
        GL.DepthMask(GL_TRUE);
        if (d->fxz_empty[d->fxz_now]) { GL.Disable(GL_SCISSOR_TEST); GL.ClearDepth(0.0); GL.Clear(GL_DEPTH_BUFFER_BIT); d->fxz_empty[d->fxz_now] = false; }
        GL.Enable(GL_DEPTH_TEST);
        GL.DepthFunc(GL_GEQUAL);
        GL.DepthMask(z & NR_FXD_DEPTH ? GL_TRUE : GL_FALSE);
    }
    d->cbd.pass[0] = (float)pass;
    use(d, kind == NR_FXD_PRIM || kind == NR_FXD_LAYER ? GP_PRIM : GP_SCENE, d->vread.tex);
    if (kind == NR_FXD_LAYER) blend(d, 10 + (pass ? 1 + (mode & 3) : 0));
    else blend(d, kind == NR_FXD_PRIM && pass ? (mode & 3) : kind == NR_FXD_SHADOW ? 5 : -1);
    scissor(d, sc[0], sc[1], sc[2], sc[3]);
    draw_verts(d, v, n);
    if (z) {
        GL.Disable(GL_DEPTH_TEST);
        GL.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    }
}

static bool fx_depth(void *ctx, int id, int w, int h)
{
    glb *d = (glb *)ctx;
    if (w <= 0) { d->fxz_now = id; return true; }      /* the one of before, with what it holds */
    if (!d->fxz[id].rbo || d->fxz[id].w != w || d->fxz[id].h != h) {
        if (d->fxz[id].rbo) GL.DeleteRenderbuffers(1, &d->fxz[id].rbo);
        d->fxz[id].rbo = 0;
        GL.GetError();
        GL.GenRenderbuffers(1, &d->fxz[id].rbo);
        GL.BindRenderbuffer(GL_RENDERBUFFER, d->fxz[id].rbo);
        /* The order needs steps of 1/10000 only. In 32 bits, NVIDIA's driver
         * (621.47) refused triangles that pass the test when this buffer was
         * used again after another one: the shadow under the car was missing
         * in single pictures. */
        GL.RenderbufferStorageMultisample(GL_RENDERBUFFER, 0, id == NR_FXZ_ORDER || id == NR_FXZ_ORDER_FX ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT32F, w, h);
        GL.BindRenderbuffer(GL_RENDERBUFFER, 0);
        if (GL.GetError() != GL_NO_ERROR) { GL.DeleteRenderbuffers(1, &d->fxz[id].rbo); d->fxz[id].rbo = 0; return false; }
        d->fxz[id].w = w; d->fxz[id].h = h;
    }
    d->fxz_now = id;
    d->fxz_empty[id] = true;
    return true;
}

static void fx_start(glb *d)
{
    nr_fx_ops o;
    memset(&o, 0, sizeof(o));
    o.ctx = d; o.language = NR_FXL_GLSL;
    o.program = fx_program; o.texture = fx_texture; o.upload = fx_upload; o.clear = fx_clear; o.pass = fx_pass; o.grab = fx_grab;
    o.resume = fx_resume; o.prims = fx_prims; o.depth = fx_depth;
    d->fx = nr_fx_new(&o);
}

static bool gl_configure(nr_vbackend *b, const nr_gfx_settings *s);

static bool gl_init(nr_vbackend *b, void *window, const nr_gfx_settings *s, char *err, size_t n)
{
    nr_gfx_settings fit;
    glb *d;
    int i;
    static const char *const entries[GP_BASE] = { "ps_prim", "ps_upload", "ps_copy", "ps_fill", "ps_resolve", "ps_present", "ps_overlay", "ps_fxaa" };
    if (!window) { snprintf(err, n, "no window"); return false; }
    d = (glb *)calloc(1, sizeof(glb));
    if (!d) return false;
    b->impl = d;
    d->win = (SDL_Window *)window;
    d->cur_prog = -1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    d->ctx = SDL_GL_CreateContext(d->win);
    if (!d->ctx) { snprintf(err, n, "OpenGL 3.3 core context: %s", SDL_GetError()); return false; }
    SDL_GL_MakeCurrent(d->win, d->ctx);
#define LOAD(T, N) d->gl.N = (T)SDL_GL_GetProcAddress("gl" #N); if (!d->gl.N) { snprintf(err, n, "missing OpenGL function gl%s", #N); return false; }
    NR_GL_FUNCS(LOAD)
    NR_GL11_FUNCS(LOAD)
#undef LOAD
    {
        GLint major = 0, minor = 0;
        GL.GetIntegerv(GL_MAJOR_VERSION, &major);
        GL.GetIntegerv(GL_MINOR_VERSION, &minor);
        d->glsl420 = major > 4 || (major == 4 && minor >= 2);
    }
    for (i = 0; i < GP_BASE; i++) if (!make_program(d, i, entries[i], err, n)) return false;
    GL.GenVertexArrays(1, &d->vao);
    GL.BindVertexArray(d->vao);
    GL.GenBuffers(1, &d->vbo);
    GL.BindBuffer(GL_ARRAY_BUFFER, d->vbo);
    {
        static const int comps[7] = { 2, 4, 2, 4, 4, 4, 4 }, offs[7] = { 0, 8, 24, 32, 48, 64, 80 };
        for (i = 0; i < 7; i++) {
            GL.EnableVertexAttribArray((GLuint)i);
            GL.VertexAttribPointer((GLuint)i, comps[i], GL_FLOAT, GL_FALSE, sizeof(nr_gvtx), (const void *)(size_t)offs[i]);
        }
    }
    GL.GetIntegerv(GL_MAX_TEXTURE_SIZE, &d->max_tex);
    {
        int mx = d->max_tex / 1024, my = d->max_tex / 512;
        b->max_vram_scale = mx < my ? mx : my;
        if (b->max_vram_scale > 16) b->max_vram_scale = 16;
        if (b->max_vram_scale < 1) { snprintf(err, n, "GL_MAX_TEXTURE_SIZE %d too small", d->max_tex); return false; }
    }
    if (!t_make(d, &d->upload, 1024, 512, false)) { snprintf(err, n, "upload texture"); return false; }
    snprintf(b->description, sizeof(b->description), "OpenGL %s, %s", (const char *)GL.GetString(GL_VERSION),
             (const char *)GL.GetString(GL_RENDERER));
    nr_gpu_replay_init(&d->rp);
    d->timing = getenv("NR_GPU_TIME") != NULL;
    fx_start(d);
    d->ops.ctx = d;
    d->ops.draw = op_draw; d->ops.upload = op_upload; d->ops.fill = op_fill; d->ops.copy = op_copy; d->ops.refresh = op_refresh;
    nr_sdl_gl_size(d->win, &d->win_w, &d->win_h);
    d->offscreen = b->offscreen;
    d->measure = b->measure;
    if (d->measure) GL.GenQueries(TIMERS, d->query);
    if (!gl_configure(b, nr_gfx_fit(s, b->max_vram_scale, &fit))) { snprintf(err, n, "initial settings not supported (texture size limit %d)", d->max_tex); return false; }
    return true;
}

static bool gl_configure(nr_vbackend *b, const nr_gfx_settings *s)
{
    glb *d = (glb *)b->impl;
    int S = s->internal_scale < 1 ? 1 : s->internal_scale, ax, ay;
    nr_gfx_aa_grid(s->antialias, &ax, &ay);
    if (S * ax > b->max_vram_scale || S * ay > b->max_vram_scale) return false;
    {
        /* MSAA: up to what the context offers; the blits of op_refresh
         * resolve it */
        int ms = s->msaa == 2 || s->msaa == 4 || s->msaa == 8 ? s->msaa : 1;
        GLint maxs = 1;
        GL.GetIntegerv(GL_MAX_SAMPLES, &maxs);
        while (ms > maxs) ms /= 2;
        if (ms > 1 && (!t_make_ms(d, &d->vram, 1024 * S * ax, 512 * S * ay, ms) || !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, true))) {
            NR_WARN("video", "MSAA %dx not used: no memory for the multisampled VRAM", ms);
            t_free(d, &d->vram); t_free(d, &d->vread);
            ms = 1;
        }
        if (ms == 1 && (!t_make(d, &d->vram, 1024 * S * ax, 512 * S * ay, true) || !t_make(d, &d->vread, 1024 * S * ax, 512 * S * ay, true))) {
            t_free(d, &d->vram); t_free(d, &d->vread);
            return false;
        }
        if (ms != d->ms && ms > 1) NR_INFO("video", "MSAA %dx (OpenGL)", ms);
        d->ms = ms;
    }
    d->S = S; d->ax = ax; d->ay = ay; d->sx = S * ax; d->sy = S * ay;
    d->s = *s;
    d->cbd.vram[0] = (float)d->vram.w; d->cbd.vram[1] = (float)d->vram.h;
    d->cbd.vram[2] = (float)d->sx; d->cbd.vram[3] = (float)d->sy;
    d->cbd.pass[1] = s->true_color ? 1.0f : 0.0f;
    d->cbd.pass[2] = s->dithering ? 1.0f : 0.0f;
    d->cbd.pass[3] = s->texture_filter > 0 ? (float)s->anisotropy : 1.0f;
    SDL_GL_SetSwapInterval(s->vsync ? 1 : 0);
    ffx_prepare(d, s);
    nr_fx_configure(d->fx, s);
    return true;
}

static void gl_sync(nr_vbackend *b, const u16 *vram)
{
    glb *d = (glb *)b->impl;
    set_target(d, &d->vram);
    nr_gpu_sync(&d->rp, vram, &d->ops);
    nr_fx_reset(d->fx);
}

/* new texture replacements go to the atlas (texture unit 1) */
static void atlas_update(glb *d)
{
    int n = nr_texrep_placed();
    if (n <= d->atlas_n) return;
    if (!d->atlas.tex && !t_make(d, &d->atlas, NR_TEXREP_ATLAS, NR_TEXREP_ATLAS, false)) { d->atlas_n = n; return; }
    GL.BindTexture(GL_TEXTURE_2D, d->atlas.tex);
    GL.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    for (; d->atlas_n < n; d->atlas_n++) {
        nr_texrep_image im;
        if (nr_texrep_image_get(d->atlas_n + 1, &im)) GL.TexSubImage2D(GL_TEXTURE_2D, 0, im.ax, im.ay, im.w, im.h, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba);
    }
    GL.ActiveTexture(GL_TEXTURE1);
    GL.BindTexture(GL_TEXTURE_2D, d->atlas.tex);
    GL.ActiveTexture(GL_TEXTURE0);
}

/* how long the card works between the two, known some frames later */
static void timer_begin(nr_vbackend *b, glb *d)
{
    if (!d->measure) return;
    while (d->qdone != d->qnext) {
        GLint ready = 0;
        GLuint64 ns = 0;
        GL.GetQueryObjectiv(d->query[d->qdone % TIMERS], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) break;
        GL.GetQueryObjectui64v(d->query[d->qdone++ % TIMERS], GL_QUERY_RESULT, &ns);
        b->gpu_worked += (double)ns / 1e9;
    }
    d->qopen = d->qnext - d->qdone < TIMERS;
    if (d->qopen) GL.BeginQuery(GL_TIME_ELAPSED, d->query[d->qnext++ % TIMERS]);
}

static void timer_end(glb *d)
{
    if (d->qopen) GL.EndQuery(GL_TIME_ELAPSED);
    d->qopen = false;
}

static void gl_execute(nr_vbackend *b, const nr_rlist *l)
{
    u64 t0 = 0;
    glb *d = (glb *)b->impl;
    timer_begin(b, d);
    atlas_update(d);
    set_target(d, &d->vram);
    if (d->timing && l->nview) { GL.Finish(); t0 = nr_time_ns(); }
    if (nr_fx_active(d->fx)) nr_fx_execute(d->fx, l, &d->rp, d->sx, d->sy, &d->ops);
    else nr_gpu_replay(&d->rp, l, &d->s, d->sx, d->sy, &d->ops);
    if (t0) { GL.Finish(); d->gpu_ns += nr_time_ns() - t0; d->gpu_frames++; }
    timer_end(d);
}

static bool upload_rgba(glb *d, gtex *t, const u32 *px, int w, int h)
{
    if (!t_make(d, t, w, h, false)) return false;
    GL.BindTexture(GL_TEXTURE_2D, t->tex);
    GL.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    GL.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return true;
}

static void capture(nr_vbackend *b, glb *d)
{
    int w = d->win_w, h = d->win_h, y;
    u32 *px = (u32 *)realloc(b->cap_px, (size_t)w * h * 4), *row;
    if (!px) return;
    b->cap_px = px;
    GL.BindFramebuffer(GL_READ_FRAMEBUFFER, d->offscreen ? d->screen.fbo : 0);
    GL.PixelStorei(GL_PACK_ALIGNMENT, 4);
    GL.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    row = (u32 *)malloc((size_t)w * 4);
    if (row) {
        for (y = 0; y < h / 2; y++) {          /* bottom-up -> top-down */
            memcpy(row, px + (size_t)y * w, (size_t)w * 4);
            memcpy(px + (size_t)y * w, px + (size_t)(h - 1 - y) * w, (size_t)w * 4);
            memcpy(px + (size_t)(h - 1 - y) * w, row, (size_t)w * 4);
        }
        free(row);
    }
    for (y = 0; y < w * h; y++) px[y] |= 0xFF000000u;
    b->cap_w = w; b->cap_h = h;
}

/* one AMD pass (EASU or RCAS) from a sw x sh picture into dst */
static void ffx_pass(glb *d, int prog, GLuint src, int sw, int sh, gtex *dst, float sharpness, bool grade)
{
    set_target(d, dst);
    d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)dst->w; d->cbd.psize[3] = (float)dst->h;
    d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
    d->cbd.color[0] = sharpness;
    d->cbd.color[1] = grade ? 1.0f : 0.0f;
    quad_draw(d, prog, src, 0, 0, dst->w, dst->h);
}

/* tone mapping and colour adjustments of the settings, or none */
static void grade_cb(glb *d, bool on)
{
    d->cbd.pfx[3] = on ? (float)d->s.tonemap : 0.0f;
    d->cbd.pgrade[0] = on ? d->s.brightness : 0.0f; d->cbd.pgrade[1] = on ? d->s.contrast : 1.0f;
    d->cbd.pgrade[2] = on ? d->s.saturation : 1.0f; d->cbd.pgrade[3] = on ? d->s.gamma : 1.0f;
}

static void gl_present(nr_vbackend *b, const nr_vpresent *p)
{
    glb *d = (glb *)b->impl;
    GLuint src = 0;
    int sw = 0, sh = 0, x, y, w, h;
    nr_sdl_gl_size(d->win, &d->win_w, &d->win_h);
    if (d->offscreen && !t_make(d, &d->screen, d->win_w, d->win_h, true)) return;
    timer_begin(b, d);
    if (p->use_hires && p->display && !p->display->rgb24) {
        int ow = (p->display->width > 0 ? p->display->width : 320) * d->S, oh = (p->display->height > 0 ? p->display->height : 240) * d->S;
        int id = nr_fx_picture(d->fx, p->display, &sw, &sh);   /* with the scene effects */
        if (id >= 0) src = d->fxt[id].tex;
        else if (p->display->enabled && t_make(d, &d->internal, ow, oh, true)) {
            resolve_area(d, &d->internal, (int)p->display->disp_x, (int)p->display->disp_y, ow, oh);
            src = d->internal.tex; sw = ow; sh = oh;
        }
    } else if (p->picture && p->pic_w > 0 && p->pic_h > 0) {
        if (upload_rgba(d, &d->picture, p->picture, p->pic_w, p->pic_h)) { src = d->picture.tex; sw = p->pic_w; sh = p->pic_h; }
    }
    if (src && d->s.fxaa && t_make(d, &d->aa, sw, sh, true)) {
        /* FXAA at the internal resolution, before everything else */
        set_target(d, &d->aa);
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)sw; d->cbd.psize[3] = (float)sh;
        d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
        quad_draw(d, GP_FXAA, src, 0, 0, sw, sh);
        src = d->aa.tex;
    }
    if (src) {
        nr_ffx_plan fx;
        int scaling = (int)d->s.scaling, native_h = p->native_h > 0 ? p->native_h : sh;
        bool effects = d->s.post_fx != GFX_FX_OFF, hud, grade, big = false;
        nr_video_frame_rect(&d->s, p, d->win_w, d->win_h, sw, sh, &x, &y, &w, &h);
        fx = nr_ffx_plan_frame(&d->s, d->prog[GP_EASU] && d->prog[GP_RCAS], d->prog[GP_CAS] != 0, sw, sh, w, h);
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
        if (fx.fsr1 && t_make(d, &d->ffx_a, w, h, true) && t_make(d, &d->ffx_b, w, h, true)) {
            /* EASU grades its input and enlarges to the output size; present
             * then maps 1:1 and adds the effects only */
            ffx_pass(d, GP_EASU, src, sw, sh, &d->ffx_a, 0.0f, grade);
            ffx_pass(d, GP_RCAS, d->ffx_a.tex, w, h, &d->ffx_b, d->s.fsr1_sharpness, false);
            src = d->ffx_b.tex; sw = w; sh = h; scaling = GFX_SCALE_NEAREST;
            big = true;
            grade_cb(d, false);
        }
        if (fx.cas && (!t_make(d, &d->ffx_a, w, h, true) || ((effects || hud) && !t_make(d, &d->ffx_b, w, h, true)))) fx.cas = false;
        if (hud && !big && !fx.cas) big = !t_make(d, &d->ffx_a, w, h, true);
        d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
        d->cbd.pmisc[1] = (float)scaling;
        if (fx.cas || (hud && !big)) {
            /* scaling, tone mapping and colour off screen, then CAS; the
             * effects are applied to CAS's result */
            set_target(d, &d->ffx_a);
            d->cbd.pfx[1] = (float)GFX_FX_OFF;
            d->cbd.pmisc[2] = 0; d->cbd.pmisc[3] = 0;
            quad_draw(d, GP_PRESENT, src, 0, 0, w, h);
            d->cbd.psize[0] = (float)w; d->cbd.psize[1] = (float)h;
            d->cbd.color[0] = d->s.cas_sharpness;
            if (!fx.cas) { src = d->ffx_a.tex; sw = w; sh = h; d->cbd.pmisc[1] = (float)GFX_SCALE_NEAREST; }
            else if (effects || hud) {
                set_target(d, &d->ffx_b);
                quad_draw(d, GP_CAS, d->ffx_a.tex, 0, 0, w, h);
                src = d->ffx_b.tex; sw = w; sh = h;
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
            if (id >= 0) { src = d->fxt[id].tex; sw = w; sh = h; d->cbd.pmisc[1] = (float)GFX_SCALE_NEAREST; }
            d->cbd.pfx[1] = (float)d->s.post_fx;
            grade_cb(d, true);
        }
        set_target(d, NULL);
        GL.Disable(GL_SCISSOR_TEST);
        GL.ClearColor(0, 0, 0, 1);
        GL.Clear(GL_COLOR_BUFFER_BIT);
        if (fx.cas) {
            d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
            quad_draw(d, GP_CAS, d->ffx_a.tex, x, y, x + w, y + h);
        } else {
            d->cbd.psize[0] = (float)sw; d->cbd.psize[1] = (float)sh; d->cbd.psize[2] = (float)w; d->cbd.psize[3] = (float)h;
            d->cbd.pmisc[2] = (float)x; d->cbd.pmisc[3] = (float)y;
            quad_draw(d, GP_PRESENT, src, x, y, x + w, y + h);
        }
    } else {
        set_target(d, NULL);
        GL.Disable(GL_SCISSOR_TEST);
        GL.ClearColor(0, 0, 0, 1);
        GL.Clear(GL_COLOR_BUFFER_BIT);
    }
    if (p->overlay && p->overlay->px && upload_rgba(d, &d->overlay, p->overlay->px, p->overlay->w, p->overlay->h)) {
        nr_gvtx q[6];
        use(d, GP_OVERLAY, d->overlay.tex);
        blend(d, 4);
        scissor(d, 0, 0, d->win_w, d->win_h);
        nr_gpu_quad(q, 0, 0, (float)d->win_w, (float)d->win_h, 0, 0, (float)p->overlay->w, (float)p->overlay->h);
        draw_verts(d, q, 6);
        blend(d, -1);
    }
    timer_end(d);
    if (b->capture_next) { b->capture_next = false; capture(b, d); }
    if (d->offscreen) GL.Finish();
    else SDL_GL_SwapWindow(d->win);
}

static void gl_shutdown(nr_vbackend *b)
{
    glb *d = (glb *)b->impl;
    int i;
    if (!d) return;
    if (d->gpu_frames) NR_INFO("video", "drawing with the wait for the graphics card: %.2f ms per 3D frame", (double)d->gpu_ns / 1e6 / (double)d->gpu_frames);
    nr_fx_free(d->fx);
    if (d->ctx) {
        if (d->gl.DeleteFramebuffers) {
            for (i = 0; i < NR_FXT_COUNT; i++) t_free(d, &d->fxt[i]);
        for (i = 0; i < NR_FXZ_COUNT; i++) if (d->fxz[i].rbo) GL.DeleteRenderbuffers(1, &d->fxz[i].rbo);
            for (i = 0; i < NR_FXP_COUNT; i++) if (d->fxp[i]) GL.DeleteProgram(d->fxp[i]);
            t_free(d, &d->vram); t_free(d, &d->vread); t_free(d, &d->internal);
            t_free(d, &d->upload); t_free(d, &d->picture); t_free(d, &d->overlay);
            t_free(d, &d->ffx_a); t_free(d, &d->ffx_b); t_free(d, &d->aa); t_free(d, &d->atlas); t_free(d, &d->screen);
            for (i = 0; i < GP_COUNT; i++) if (d->prog[i]) GL.DeleteProgram(d->prog[i]);
            if (d->measure) GL.DeleteQueries(TIMERS, d->query);
            if (d->vbo) GL.DeleteBuffers(1, &d->vbo);
            if (d->vao) GL.DeleteVertexArrays(1, &d->vao);
        }
        SDL_GL_DestroyContext(d->ctx);
    }
    nr_gpu_replay_free(&d->rp);
    free(d);
    free(b->cap_px);
    b->cap_px = NULL;
    b->impl = NULL;
}

bool nr_vb_opengl_create(nr_vbackend *b)
{
    memset(b, 0, sizeof(*b));
    b->name = "opengl";
    b->gpu_hires = true;
    b->needs_gl_window = true;
    b->max_vram_scale = 16;
    b->init = gl_init;
    b->configure = gl_configure;
    b->sync = gl_sync;
    b->execute = gl_execute;
    b->present = gl_present;
    b->shutdown = gl_shutdown;
    return true;
}
