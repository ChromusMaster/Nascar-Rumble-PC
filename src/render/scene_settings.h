/* Settings of the scene effects (scenefx.h): the [scene] section of
 * nrengine.ini, --scene KEY=VALUE and the launcher's Scene tab. Everything is
 * off by default: the picture is then exactly the one of the other options. */
#ifndef NR_SCENE_SETTINGS_H
#define NR_SCENE_SETTINGS_H

#include "../common/common.h"

enum { NR_SC_AO_OFF = 0, NR_SC_AO_SSAO, NR_SC_AO_SSGI, NR_SC_AO_COUNT };
enum { NR_SC_SH_OFF = 0, NR_SC_SH_HARD, NR_SC_SH_SOFT, NR_SC_SH_PCSS, NR_SC_SH_COUNT };
enum { NR_SC_TAA_OFF = 0, NR_SC_TAA_ON, NR_SC_TAA_TSR, NR_SC_TAA_COUNT };
enum { NR_SC_WX_CLEAR = 0, NR_SC_WX_RAIN, NR_SC_WX_SNOW, NR_SC_WX_COUNT };
enum { NR_SC_MODELS_ORIGINAL = 0, NR_SC_MODELS_SMOOTH, NR_SC_MODELS_COUNT };
enum { NR_SC_TERRAIN_OFF = 0, NR_SC_TERRAIN_SMOOTH, NR_SC_TERRAIN_RELIEF, NR_SC_TERRAIN_COUNT };
enum { NR_SC_DECALS_OFF = 0, NR_SC_DECALS_MARKS, NR_SC_DECALS_FULL, NR_SC_DECALS_COUNT };
enum { NR_SC_RT_LOW = 0, NR_SC_RT_MEDIUM, NR_SC_RT_HIGH, NR_SC_RT_COUNT };
enum { NR_SC_PRESET_OFF = 0, NR_SC_PRESET_LOW, NR_SC_PRESET_MEDIUM, NR_SC_PRESET_HIGH, NR_SC_PRESET_ULTRA, NR_SC_PRESET_COUNT };

typedef struct {
    /* geometry, built again from the game's data in RAM (app/scene_geom.h) */
    bool depth_buffer;       /* the 3D is drawn with a depth per pixel instead of back to front */
    int models;              /* cars and objects: as they are, or curved */
    int terrain;             /* the track: as it is, curved, or curved with relief on rock and soil */
    float draw_distance;     /* 0..1: stretches the game leaves out, up to 1.5 km; 0 = the game's own */
    float grass;             /* 0..1: blades where the track shows grass */
    int decals;              /* tyre marks and dust; and wear of the road */
    /* light */
    int ao;                  /* ambient occlusion, and one bounce of light (SSGI) */
    float ao_strength;       /* 0..1 */
    int shadows;             /* sun shadows: cascaded maps, hard / filtered / PCSS */
    float shadow_strength;   /* 0..1 */
    bool contact_shadows;    /* short screen-space shadows */
    bool baked_light;        /* ray-traced sky visibility of the track, baked in a grid of probes */
    bool materials;          /* sun highlights (GGX), clear coat, relief and detail from the textures */
    bool reflections;        /* screen-space reflections: paint, water, wet road */
    bool probes;             /* surroundings of the car drawn into a cube, for what is not on screen */
    bool rt_reflections;     /* rays through the game's geometry on the graphics card */
    bool rt_shadows;
    bool rt_light;           /* occlusion and one bounce, instead of the screen-space ones */
    int rt_quality;          /* rays per pixel and their reach */
    bool rt_dxr;             /* rays by the card's own units where it has them (Direct3D 12) */
    /* air and weather */
    float fog;               /* 0..1: height fog with aerial perspective */
    bool light_shafts;       /* the fog is lit through the shadow maps */
    bool god_rays;           /* rays around the sun when it is on screen */
    float clouds;            /* 0..1: coverage */
    int weather;             /* rain (wet road, drops) or snow (cover, flakes) */
    float weather_amount;    /* 0..1 */
    bool weather_sound;      /* synthesised rain and wind (audio/ambience.h) */
    char sky[260];           /* HDR panorama (.hdr, equirectangular) instead of the game's sky dome */
    float sun_azimuth;       /* degrees, or below 0: the game's own sun */
    float sun_elevation;     /* degrees above the horizon, or below 0: the game's own sun */
    /* lens and camera */
    float bloom;             /* 0..1 */
    float lens_flare;        /* 0..1 */
    float lens_dirt;         /* 0..1 */
    float motion_blur;       /* 0..1 */
    float depth_of_field;    /* 0..1 */
    float chromatic;         /* 0..1: chromatic aberration */
    float vignette;          /* 0..1 */
    float grain;             /* 0..1 */
    float heat_haze;         /* 0..1 */
    float camera_shake;      /* 0..1 */
    bool auto_exposure;
    char lut[260];           /* colour table (.cube) */
    float lut_strength;      /* 0..1 */
    /* edges and resolution */
    int taa;                 /* temporal anti-aliasing, or temporal upscaling to twice the resolution (TSR) */
    bool smaa;
    bool dynamic_resolution; /* lowers the internal resolution while the frame rate is not kept */
    /* not settings: what nr_fx_configure found out from the others */
    bool upscale;            /* DLSS or FSR 2/3/4 takes the place of the temporal anti-aliasing */
    bool hud_apart;          /* the HUD goes into a layer of its own */
} nr_scene_settings;

void nr_scene_defaults(nr_scene_settings *s);
/* one setting by its name in the [scene] section; false: unknown name or value */
bool nr_scene_parse(nr_scene_settings *s, const char *key, const char *value);
/* the value as written to the file; false: unknown name */
bool nr_scene_format(const nr_scene_settings *s, const char *key, char *out, size_t n);
/* names of all settings, NULL at the end ("preset" is not one of them) */
extern const char *const nr_scene_keys[];
const char *nr_scene_preset_name(int preset);
/* sets the effects of a quality level; keeps files, sun and weather */
void nr_scene_preset(nr_scene_settings *s, int preset);
/* the level whose values s has, or -1 (changed by hand) */
int nr_scene_preset_of(const nr_scene_settings *s);

/* effects that need the 3D scene (depth, camera) / work on any picture */
/* the 3D must be built again (draws with a depth buffer) */
bool nr_scene_wants_geometry(const nr_scene_settings *s);
bool nr_scene_needs_3d(const nr_scene_settings *s);
bool nr_scene_active(const nr_scene_settings *s);

#endif
