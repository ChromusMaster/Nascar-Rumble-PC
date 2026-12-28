/* Models of the user's own instead of the game's (docs/MODS.md, "Models"):
 * mods/<pack>/models/<id>.obj, where <id> names a model of the game by the
 * CRC32 of its shape. With a dump folder the models the game uses are
 * written there as a starting point; those files hold the game's shapes and
 * stay on the user's PC. */
#ifndef NR_MODELS_H
#define NR_MODELS_H

#include "../app/gamescene.h"

typedef struct {
    u32 v[3];
    float n[3][3], uv[3][2];   /* uv: 0..1 of the picture, v downwards */
    s16 slot;                  /* number of the game's own texture (nr_user_slot), -1 = not one of them */
    u16 rep;                   /* picture of the pack (render/texrep.h), 0 = none: plain white */
} nr_user_face;

typedef struct {
    u32 id;
    float (*v)[3];             /* world units, in the axes of the game's model */
    u32 nv;
    nr_user_face *f;
    u32 nf;
} nr_user_model;

void nr_user_models_reset(void);
void nr_user_models_load_dir(const char *dir, const char *rel);
void nr_user_models_set_dump(const char *dir);
/* a pack has models, or models are being dumped */
bool nr_user_models_active(void);
const nr_user_model *nr_user_model_find(u32 id);
/* vram: for the pictures that go with it */
void nr_user_model_dump(const nr_game_model *m, const u16 *vram);
/* the textures of a model numbered by first use: number of face i's */
int nr_user_slot(const nr_game_model *m, int i);
/* the part of its texture page that a model uses, for the texture of face i:
 * u0, v0, width, height. Cars with the same shape have their paint in other
 * places, so the coordinates of an OBJ are relative to this part */
void nr_user_part(const nr_game_model *m, int i, int o[4]);

/* reads an OBJ; dir (may be NULL) is where its pictures are. false: err */
bool nr_user_model_parse(const char *text, size_t n, const char *dir, nr_user_model *o, char *err, size_t en);
void nr_user_model_free(nr_user_model *m);

#endif
