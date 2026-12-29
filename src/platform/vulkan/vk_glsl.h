/* The shaders of the Vulkan renderer as GLSL text: those of the OpenGL
 * renderer (gl_shaders.h) with Vulkan's places for what they read, and the
 * scene effects (render/scenefx.h).
 *
 * Vulkan takes SPIR-V only and has no compiler of its own, so they are
 * compiled beforehand by scripts/gen_spirv.py into spirv.h; whoever plays or
 * builds needs no compiler. The test "scene" fails while spirv.h is not of
 * the current sources. AMD's passes cannot be kept here (their code is not
 * part of the engine): the build compiles them where it has the code and
 * glslangValidator (tools/vkffx.c). */
#ifndef NR_VK_GLSL_H
#define NR_VK_GLSL_H

#include "../../render/scenefx.h"

enum {
    NR_VKS_VS, NR_VKS_PRIM, NR_VKS_UPLOAD, NR_VKS_COPY, NR_VKS_FILL, NR_VKS_RESOLVE, NR_VKS_PRESENT, NR_VKS_OVERLAY, NR_VKS_FXAA, NR_VKS_SCENE,
    NR_VKS_FX,                                  /* NR_FXP_COUNT programs */
    NR_VKS_RAYS = NR_VKS_FX + NR_FXP_COUNT,     /* rtsun, rtlight and ssr with rays by the card */
    NR_VKS_COUNT = NR_VKS_RAYS + 3,
    NR_VKS_CAS = NR_VKS_COUNT, NR_VKS_EASU, NR_VKS_RCAS, NR_VKS_ALL
};

/* the form of effect `prog` with rays by the card, or -1 */
int nr_vks_rays(int prog);
/* complete source of program `which`, malloc'd; NULL: not in this build (AMD's) */
char *nr_vk_source(int which);

#endif
