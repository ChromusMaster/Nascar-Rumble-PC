/* Settings of the scene effects (see scene_settings.h). */
#include "scene_settings.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { K_BOOL, K_ENUM, K_UNIT, K_ANGLE, K_TEXT } kind;
typedef struct {
    const char *key;
    kind k;
    size_t at;
    const char *names[5];
} field;

#define AT(m) offsetof(nr_scene_settings, m)
static const field k_f[] = {
    { "depth_buffer", K_BOOL, AT(depth_buffer), { NULL } },
    { "models", K_ENUM, AT(models), { "original", "smooth" } },
    { "terrain", K_ENUM, AT(terrain), { "original", "smooth", "relief" } },
    { "draw_distance", K_UNIT, AT(draw_distance), { NULL } },
    { "grass", K_UNIT, AT(grass), { NULL } },
    { "decals", K_ENUM, AT(decals), { "off", "marks", "full" } },
    { "ao", K_ENUM, AT(ao), { "off", "ssao", "ssgi" } },
    { "ao_strength", K_UNIT, AT(ao_strength), { NULL } },
    { "shadows", K_ENUM, AT(shadows), { "off", "hard", "soft", "pcss" } },
    { "shadow_strength", K_UNIT, AT(shadow_strength), { NULL } },
    { "contact_shadows", K_BOOL, AT(contact_shadows), { NULL } },
    { "baked_light", K_BOOL, AT(baked_light), { NULL } },
    { "materials", K_BOOL, AT(materials), { NULL } },
    { "reflections", K_BOOL, AT(reflections), { NULL } },
    { "reflection_probes", K_BOOL, AT(probes), { NULL } },
    { "rt_reflections", K_BOOL, AT(rt_reflections), { NULL } },
    { "rt_shadows", K_BOOL, AT(rt_shadows), { NULL } },
    { "rt_light", K_BOOL, AT(rt_light), { NULL } },
    { "rt_quality", K_ENUM, AT(rt_quality), { "low", "medium", "high" } },
    { "rt_dxr", K_BOOL, AT(rt_dxr), { NULL } },
    { "fog", K_UNIT, AT(fog), { NULL } },
    { "light_shafts", K_BOOL, AT(light_shafts), { NULL } },
    { "god_rays", K_BOOL, AT(god_rays), { NULL } },
    { "clouds", K_UNIT, AT(clouds), { NULL } },
    { "weather", K_ENUM, AT(weather), { "clear", "rain", "snow" } },
    { "weather_amount", K_UNIT, AT(weather_amount), { NULL } },
    { "weather_sound", K_BOOL, AT(weather_sound), { NULL } },
    { "sky", K_TEXT, AT(sky), { NULL } },
    { "sun_azimuth", K_ANGLE, AT(sun_azimuth), { NULL } },
    { "sun_elevation", K_ANGLE, AT(sun_elevation), { NULL } },
    { "bloom", K_UNIT, AT(bloom), { NULL } },
    { "lens_flare", K_UNIT, AT(lens_flare), { NULL } },
    { "lens_dirt", K_UNIT, AT(lens_dirt), { NULL } },
    { "motion_blur", K_UNIT, AT(motion_blur), { NULL } },
    { "depth_of_field", K_UNIT, AT(depth_of_field), { NULL } },
    { "chromatic_aberration", K_UNIT, AT(chromatic), { NULL } },
    { "vignette", K_UNIT, AT(vignette), { NULL } },
    { "grain", K_UNIT, AT(grain), { NULL } },
    { "heat_haze", K_UNIT, AT(heat_haze), { NULL } },
    { "camera_shake", K_UNIT, AT(camera_shake), { NULL } },
    { "auto_exposure", K_BOOL, AT(auto_exposure), { NULL } },
    { "lut", K_TEXT, AT(lut), { NULL } },
    { "lut_strength", K_UNIT, AT(lut_strength), { NULL } },
    { "taa", K_ENUM, AT(taa), { "off", "on", "tsr" } },
    { "smaa", K_BOOL, AT(smaa), { NULL } },
    { "dynamic_resolution", K_BOOL, AT(dynamic_resolution), { NULL } },
};
#define NF (sizeof(k_f) / sizeof(k_f[0]))

const char *const nr_scene_keys[] = {
    "depth_buffer", "models", "terrain", "draw_distance", "grass", "decals",
    "ao", "ao_strength", "shadows", "shadow_strength", "contact_shadows", "baked_light", "materials", "reflections", "reflection_probes",
    "rt_reflections", "rt_shadows", "rt_light", "rt_quality", "rt_dxr", "fog",
    "light_shafts", "god_rays", "clouds", "weather", "weather_amount", "weather_sound", "sky", "sun_azimuth", "sun_elevation", "bloom", "lens_flare",
    "lens_dirt", "motion_blur", "depth_of_field", "chromatic_aberration", "vignette", "grain", "heat_haze", "camera_shake",
    "auto_exposure", "lut", "lut_strength", "taa", "smaa", "dynamic_resolution", NULL
};

void nr_scene_defaults(nr_scene_settings *s)
{
    memset(s, 0, sizeof(*s));
    s->rt_quality = NR_SC_RT_MEDIUM;
    s->rt_dxr = true;
    s->ao_strength = 0.7f;
    s->shadow_strength = 0.7f;
    s->weather_amount = 0.7f;
    s->weather_sound = true;
    s->sun_azimuth = s->sun_elevation = -1.0f;
    s->lut_strength = 1.0f;
}

static bool on_off(const char *v, bool *out)
{
    static const char *const t[] = { "1", "on", "true", "yes" }, *const f[] = { "0", "off", "false", "no" };
    int i;
    for (i = 0; i < 4; i++) {
        if (nr_strcasecmp(v, t[i]) == 0) { *out = true; return true; }
        if (nr_strcasecmp(v, f[i]) == 0) { *out = false; return true; }
    }
    return false;
}

static bool number(const char *v, float *out)
{
    char *e;
    double d = strtod(v, &e);
    if (e == v || *e || !(d > -1e6 && d < 1e6)) return false;   /* also refuses NaN */
    *out = (float)d;
    return true;
}

bool nr_scene_parse(nr_scene_settings *s, const char *key, const char *v)
{
    size_t i;
    int n;
    if (nr_strcasecmp(key, "preset") == 0) {
        for (n = 0; n < NR_SC_PRESET_COUNT; n++)
            if (nr_strcasecmp(v, nr_scene_preset_name(n)) == 0) { nr_scene_preset(s, n); return true; }
        return false;
    }
    for (i = 0; i < NF; i++) {
        u8 *p = (u8 *)s + k_f[i].at;
        float f;
        bool b;
        if (nr_strcasecmp(key, k_f[i].key) != 0) continue;
        switch (k_f[i].k) {
        case K_BOOL:
            if (!on_off(v, &b)) return false;
            *(bool *)p = b;
            return true;
        case K_ENUM:
            for (n = 0; n < 5 && k_f[i].names[n]; n++)
                if (nr_strcasecmp(v, k_f[i].names[n]) == 0) { *(int *)p = n; return true; }
            return false;
        case K_UNIT:
            if (!number(v, &f)) return false;
            *(float *)p = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
            return true;
        case K_ANGLE:
            if (nr_strcasecmp(v, "auto") == 0) { *(float *)p = -1.0f; return true; }
            if (!number(v, &f)) return false;
            *(float *)p = f < 0.0f ? -1.0f : f > 360.0f ? 360.0f : f;
            return true;
        default:
            nr_strlcpy((char *)p, v, sizeof(s->sky));
            return true;
        }
    }
    return false;
}

bool nr_scene_format(const nr_scene_settings *s, const char *key, char *out, size_t n)
{
    size_t i;
    for (i = 0; i < NF; i++) {
        const u8 *p = (const u8 *)s + k_f[i].at;
        if (nr_strcasecmp(key, k_f[i].key) != 0) continue;
        switch (k_f[i].k) {
        case K_BOOL: snprintf(out, n, "%d", *(const bool *)p ? 1 : 0); break;
        case K_ENUM: snprintf(out, n, "%s", k_f[i].names[*(const int *)p]); break;
        case K_UNIT: snprintf(out, n, "%.2f", (double)*(const float *)p); break;
        case K_ANGLE:
            if (*(const float *)p < 0.0f) snprintf(out, n, "auto");
            else snprintf(out, n, "%.0f", (double)*(const float *)p);
            break;
        default: snprintf(out, n, "%s", (const char *)p); break;
        }
        return true;
    }
    return false;
}

const char *nr_scene_preset_name(int preset)
{
    static const char *const n[] = { "off", "low", "medium", "high", "ultra" };
    return (unsigned)preset < NR_SC_PRESET_COUNT ? n[preset] : "off";
}

void nr_scene_preset(nr_scene_settings *s, int p)
{
    nr_scene_settings d;
    nr_scene_defaults(&d);
    /* what a level does not choose is kept */
    d.weather = s->weather; d.weather_amount = s->weather_amount; d.weather_sound = s->weather_sound;
    d.sun_azimuth = s->sun_azimuth; d.sun_elevation = s->sun_elevation;
    d.clouds = s->clouds;
    d.lut_strength = s->lut_strength;
    d.dynamic_resolution = s->dynamic_resolution;
    d.rt_quality = s->rt_quality;
    d.rt_dxr = s->rt_dxr;
    memcpy(d.sky, s->sky, sizeof(d.sky));
    memcpy(d.lut, s->lut, sizeof(d.lut));
    *s = d;
    if (p >= NR_SC_PRESET_LOW) {
        s->ao = NR_SC_AO_SSAO;
        s->shadows = NR_SC_SH_HARD;
        s->bloom = 0.25f;
        s->smaa = true;
    }
    if (p >= NR_SC_PRESET_MEDIUM) {
        s->shadows = NR_SC_SH_SOFT;
        s->contact_shadows = true;
        s->materials = true;
        s->fog = 0.15f;
        s->god_rays = true;
        s->motion_blur = 0.3f;
    }
    if (p >= NR_SC_PRESET_HIGH) {
        s->ao = NR_SC_AO_SSGI;
        s->baked_light = true;
        s->reflections = true;
        s->depth_buffer = true;
        s->models = NR_SC_MODELS_SMOOTH;
        s->terrain = NR_SC_TERRAIN_SMOOTH;
        s->decals = NR_SC_DECALS_MARKS;
        s->probes = true;
        s->light_shafts = true;
        s->lens_flare = 0.3f;
        s->taa = NR_SC_TAA_ON;
        s->smaa = false;
    }
    if (p >= NR_SC_PRESET_ULTRA) {
        s->terrain = NR_SC_TERRAIN_RELIEF;
        s->draw_distance = 0.35f;
        s->grass = 0.5f;
        s->decals = NR_SC_DECALS_FULL;
        s->shadows = NR_SC_SH_PCSS;
        s->taa = NR_SC_TAA_TSR;
        s->depth_of_field = 0.3f;
        s->auto_exposure = true;
    }
}

int nr_scene_preset_of(const nr_scene_settings *s)
{
    int p;
    size_t i;
    for (p = 0; p < NR_SC_PRESET_COUNT; p++) {
        nr_scene_settings t = *s;
        nr_scene_preset(&t, p);
        for (i = 0; i < NF; i++) {
            char a[300], b[300];
            nr_scene_format(s, k_f[i].key, a, sizeof(a));
            nr_scene_format(&t, k_f[i].key, b, sizeof(b));
            if (strcmp(a, b) != 0) break;
        }
        if (i == NF) return p;
    }
    return -1;
}

bool nr_scene_wants_geometry(const nr_scene_settings *s)
{
    return s->depth_buffer || s->models || s->terrain || s->draw_distance > 0.0f || s->grass > 0.0f || s->decals;
}

bool nr_scene_needs_3d(const nr_scene_settings *s)
{
    return nr_scene_wants_geometry(s) || s->probes || s->rt_reflections || s->rt_shadows || s->rt_light || s->ao || s->shadows || s->contact_shadows || s->baked_light || s->materials || s->reflections || s->fog > 0.0f || s->god_rays ||
           s->clouds > 0.0f || s->weather || s->sky[0] || s->bloom > 0.0f || s->lens_flare > 0.0f || s->lens_dirt > 0.0f ||
           s->motion_blur > 0.0f || s->depth_of_field > 0.0f || s->chromatic > 0.0f || s->vignette > 0.0f || s->grain > 0.0f ||
           s->heat_haze > 0.0f || s->camera_shake > 0.0f || s->auto_exposure || s->taa || s->smaa;
}

bool nr_scene_active(const nr_scene_settings *s)
{
    return nr_scene_needs_3d(s) || s->lut[0];
}
