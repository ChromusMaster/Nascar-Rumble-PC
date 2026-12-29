/* GPU identification for the upscalers (see gpucaps.h). Pure functions. */
#include "gpucaps.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char *find_ci(const char *h, const char *n)
{
    size_t ln = strlen(n);
    for (; *h; h++) {
        size_t i;
        for (i = 0; i < ln && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)n[i]); i++) {}
        if (i == ln) return h;
    }
    return NULL;
}

/* a whole word of the name */
static const char *find_word(const char *h, const char *w)
{
    const char *p = h;
    size_t lw = strlen(w);
    while ((p = find_ci(p, w)) != NULL) {
        if ((p == h || !isalnum((unsigned char)p[-1])) && !isalnum((unsigned char)p[lw])) return p;
        p++;
    }
    return NULL;
}

static void rtx(nr_gpu_caps *c, int series, const char *arch) { c->rtx_series = series; c->rtx_arch = arch; }

static void detect_nvidia(const char *name, nr_gpu_caps *c)
{
    const char *r = find_word(name, "rtx"), *p;
    if (!r) return;                                                   /* GTX, MX, Quadro P/T, Tesla... */
    if (find_word(name, "blackwell")) { rtx(c, 50, "Blackwell"); return; }
    if (find_word(name, "ada")) { rtx(c, 40, "Ada Lovelace"); return; }
    if (find_word(name, "quadro") || find_word(name, "titan")) { rtx(c, 20, "Turing"); return; }
    p = r + 3;
    while (*p == ' ' || *p == '-') p++;
    if ((*p == 'A' || *p == 'a') && isdigit((unsigned char)p[1])) { rtx(c, 30, "Ampere"); return; }   /* RTX A2000.. */
    if (find_word(p, "pro")) { rtx(c, 50, "Blackwell"); return; }                                   /* RTX PRO 6000 */
    if (isdigit((unsigned char)*p)) {
        int n = atoi(p), s = n / 100;
        if (n >= 1000 && n <= 9999 && s >= 20) {
            if (s >= 50) rtx(c, 50, s == 50 ? "Blackwell" : "newer than Blackwell");
            else if (s >= 40) rtx(c, 40, "Ada Lovelace");
            else if (s >= 30) rtx(c, 30, "Ampere");
            else rtx(c, 20, n == 2050 ? "Ampere" : "Turing");          /* RTX 2050 is an Ampere chip */
        }
    }
}

static void detect_amd(const char *name, nr_gpu_caps *c)
{
    const char *p = find_word(name, "rx");
    /* Radeon RX 9060 / 9070 (XT, GRE): RDNA 4; RX 7000: RDNA 3; RX 6000: RDNA 2.
     * RX 5000 is RDNA 1, which FSR 4 does not run on */
    if (p) {
        p += 2;
        while (*p == ' ') p++;
        if (*p >= '6' && *p <= '9' && *p != '8' && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) {
            c->rdna = *p == '9' ? 4 : *p == '7' ? 3 : 2;
            return;
        }
    }
    /* the graphics of the Ryzen AI 300 and 400 (RDNA 3.5) */
    if (find_word(name, "880m") || find_word(name, "890m") || find_word(name, "8040s") || find_word(name, "8050s") || find_word(name, "8060s")) { c->rdna = 3; return; }
    /* Radeon AI PRO R9700 and similar RDNA 4 workstation cards */
    p = find_ci(name, "ai pro r9");
    if (p) c->rdna = 4;
}

void nr_gpu_detect(u32 vendor_id, const char *name, nr_gpu_caps *c)
{
    memset(c, 0, sizeof(*c));
    c->vendor_id = vendor_id;
    c->rtx_arch = "";
    if (!name) return;
    if (!vendor_id) {
        if (find_ci(name, "nvidia") || find_ci(name, "geforce") || find_ci(name, "quadro") || find_ci(name, "titan")) vendor_id = NR_PCI_VENDOR_NVIDIA;
        else if (find_ci(name, "radeon") || find_word(name, "amd")) vendor_id = NR_PCI_VENDOR_AMD;
        c->vendor_id = vendor_id;
    }
    if (vendor_id == NR_PCI_VENDOR_NVIDIA) detect_nvidia(name, c);
    else if (vendor_id == NR_PCI_VENDOR_AMD) detect_amd(name, c);
}
