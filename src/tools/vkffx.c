/* Build tool: writes the GLSL of AMD's passes (FSR 1.0, CAS) for the Vulkan
 * renderer into the folder given, for glslangValidator. AMD's code is not part
 * of the repository, so these programs cannot be kept compiled in spirv.h
 * like the others (platform/vulkan/vk_glsl.h). */
#include "platform/vulkan/vk_glsl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    static const char *const name[] = { "cas", "easu", "rcas" };
    int k, bad = 0;
    if (argc != 2) { fprintf(stderr, "usage: nr_vkffx folder\n"); return 2; }
    for (k = 0; k < 3; k++) {
        char path[1100], *t = nr_vk_source(NR_VKS_CAS + k);
        if (!t) continue;      /* this build has only one of the two */
        snprintf(path, sizeof(path), "%s/%s.frag", argv[1], name[k]);
        if (!nr_write_file(path, t, strlen(t))) { fprintf(stderr, "cannot write %s\n", path); bad = 1; }
        free(t);
    }
    return bad;
}
