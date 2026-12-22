/* nr_step_check RAM.bin [trials]
 * RAM.bin: a 2 MB RAM image taken during the race with the user's own disc
 * (nrengine_headless --ram-at N). Local only: never commit it. */
#include "step_check.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    u8 *ram = NULL;
    long n;
    int rc;
    unsigned trials = 64;
    if (argc < 2) {
        fprintf(stderr, "usage: nr_step_check RAM.bin [trials]\n");
        return 2;
    }
    if (argc > 2) trials = (unsigned)atoi(argv[2]);
    n = nr_read_file(argv[1], &ram);
    if (n != PSX_RAM_SIZE) {
        fprintf(stderr, "%s: expected a %d-byte RAM image\n", argv[1], PSX_RAM_SIZE);
        free(ram);
        return 2;
    }
    rc = nr_step_check(ram, trials ? trials : 64, stdout);
    free(ram);
    return rc == 0 ? 0 : 1;
}
