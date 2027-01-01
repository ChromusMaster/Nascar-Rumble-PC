#include "../src/platform/nr_sdl.h"
#include "../src/input/input.h"
#include <stdio.h>
#include <string.h>
#ifdef NR_SDL3
#define NR_SDL_JOY(d) (d)
#define SET_BUTTON(j, b, v) SDL_SetJoystickVirtualButton(j, b, (v) != 0)
#define SET_AXIS(j, a, v) SDL_SetJoystickVirtualAxis(j, a, v)
#define UPDATE() SDL_UpdateJoysticks()
#define RUMBLED true
#else
#define NR_SDL_JOY(d) ((int)(d))
#define SET_BUTTON(j, b, v) (SDL_JoystickSetVirtualButton(j, b, (v) != 0) == 0)
#define SET_AXIS(j, a, v) (SDL_JoystickSetVirtualAxis(j, a, v) == 0)
#define UPDATE() SDL_JoystickUpdate()
#define RUMBLED 0
#endif
static Uint16 g_low, g_high;
static nr_sdl_rumbled SDLCALL on_rumble(void *user, Uint16 low, Uint16 high)
{
    (void)user;
    g_low = low; g_high = high;
    return RUMBLED;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s (%s)\n", __LINE__, #x, SDL_GetError()); return 1; } } while (0)
/* What the player can do in a race, each with the input of a controller SDL knows
 * (numbers of its buttons; -1 the left, -2 the right trigger) and the button the
 * game must get. nr_port_read is what the window sends to the game each frame. */
static int test_actions(nr_pad *pad, SDL_Joystick *js)
{
    static const struct { const char *what; int input; u16 button; } act[] = {
        { "steer left", SDL_GAMEPAD_BUTTON_DPAD_LEFT, 0x0080 }, { "steer right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 0x0020 },
        { "camera", SDL_GAMEPAD_BUTTON_DPAD_UP, 0x0010 }, { "D-pad down", SDL_GAMEPAD_BUTTON_DPAD_DOWN, 0x0040 },
        { "accelerate (cross)", SDL_GAMEPAD_BUTTON_SOUTH, 0x4000 }, { "square", SDL_GAMEPAD_BUTTON_WEST, 0x8000 },
        { "circle", SDL_GAMEPAD_BUTTON_EAST, 0x2000 }, { "triangle", SDL_GAMEPAD_BUTTON_NORTH, 0x1000 },
        { "L1", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0x0400 }, { "R1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0x0800 },
        { "L2", -1, 0x0100 }, { "R2", -2, 0x0200 },
        { "pause (start)", SDL_GAMEPAD_BUTTON_START, 0x0008 }, { "select", SDL_GAMEPAD_BUTTON_BACK, 0x0001 },
    };
    static const struct { s16 x, y; u16 dpad; u8 sx, sy; } stick[] = {
        { 0, 0, 0, 0x80, 0x80 }, { -32768, 0, 0x0080, 0, 0x80 }, { 32767, 0, 0x0020, 0xFF, 0x80 },
        { 0, -32768, 0x0010, 0x80, 0 }, { 0, 32767, 0x0040, 0x80, 0xFF }, { 8192, -8192, 0, 0xA0, 0x60 },
    };
    const u8 keys[512] = { 0 };
    nr_port_config pc;
    u8 s[4];
    int i;
    memset(&pc, 0, sizeof(pc));
    pc.stick_as_dpad = true;
    for (i = 4; i < 6; i++) REQUIRE(SET_AXIS(js, i, -32768));       /* triggers let go */
    UPDATE();
    REQUIRE(nr_port_read(&pc, pad, keys, false) == 0);
    for (i = 0; i < (int)(sizeof(act) / sizeof(act[0])); i++) {
        const int axis = act[i].input == -1 ? 4 : 5;
        u16 got;
        if (act[i].input < 0) REQUIRE(SET_AXIS(js, axis, 32767)); else REQUIRE(SET_BUTTON(js, act[i].input, 1));
        UPDATE();
        got = nr_port_read(&pc, pad, keys, true);
        if (got != act[i].button) { fprintf(stderr, "FAIL %s: %04X instead of %04X\n", act[i].what, got, act[i].button); return 1; }
        if (act[i].input < 0) REQUIRE(SET_AXIS(js, axis, -32768)); else REQUIRE(SET_BUTTON(js, act[i].input, 0));
        UPDATE();
        REQUIRE(nr_port_read(&pc, pad, keys, true) == 0);
    }
    /* a digital controller gets the stick as its D-pad, a DualShock as it is */
    REQUIRE(nr_pad_has_sticks(pad));
    for (i = 0; i < (int)(sizeof(stick) / sizeof(stick[0])); i++) {
        REQUIRE(SET_AXIS(js, 0, stick[i].x) && SET_AXIS(js, 1, stick[i].y));
        UPDATE();
        REQUIRE(nr_port_read(&pc, pad, keys, false) == stick[i].dpad);
        REQUIRE(nr_port_read(&pc, pad, keys, true) == 0);
        nr_pad_sticks(pad, s);
        REQUIRE(s[0] == 0x80 && s[1] == 0x80 && s[2] == stick[i].sx && s[3] == stick[i].sy);
    }
    REQUIRE(SET_AXIS(js, 0, 0) && SET_AXIS(js, 1, 0));
    /* the large motor is the slow one ("low frequency"), the small one only on or off */
    REQUIRE(nr_pad_rumble(pad, 0xFF, 0x80));
    REQUIRE(g_low == 0x8080 && g_high == 0xFFFF);
    REQUIRE(nr_pad_rumble(pad, 0, 0xFF));
    REQUIRE(g_low == 0xFFFF && g_high == 0);
    REQUIRE(nr_pad_rumble(pad, 0, 0));
    REQUIRE(g_low == 0 && g_high == 0);
    return 0;
}

int main(int argc, char **argv)
{
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex;
    SDL_Event event, got;
    nr_sdl_audio audio;
    u32 pixels[64 * 48];
    s16 silence[512 * 2] = {0};
    int w = 0, h = 0, pitch, x, y, found = 0, count, pick = -1;
    void *dst;
    nr_input_device devices[NR_MAX_INPUT_DEVICES];
    nr_pad *pad;
    SDL_Joystick *joystick;
    u32 device;
    (void)argc; (void)argv;
    REQUIRE(nr_sdl_init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD));
    win = nr_sdl_window("NR SDL test", 64, 48, false, false);
    REQUIRE(win);
    ren = nr_sdl_renderer(win, true, false);
    REQUIRE(ren && nr_sdl_output_size(ren, &w, &h) == 0 && w == 64 && h == 48);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, 4, 4);
    REQUIRE(tex && nr_sdl_lock_texture(tex, &dst, &pitch));
    for (y = 0; y < 4; y++) for (x = 0; x < 4; x++) ((u32 *)((u8 *)dst + (size_t)y * (size_t)pitch))[x] = 0xff0000ffu;
    SDL_UnlockTexture(tex);
    SDL_RenderClear(ren);
    nr_sdl_render_texture(ren, tex, NULL, NULL);
    REQUIRE(nr_sdl_read_pixels(ren, pixels, w, h));
    REQUIRE(pixels[0] == 0xff0000ffu && pixels[64 * 48 - 1] == 0xff0000ffu);
    SDL_RenderPresent(ren);
    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    NR_SDL_KEY(event) = SDLK_F11;
    NR_SDL_SCAN(event) = SDL_SCANCODE_F11;
    SDL_PushEvent(&event);
    while (SDL_PollEvent(&got)) if (got.type == SDL_EVENT_KEY_DOWN && NR_SDL_KEY(got) == SDLK_F11 && NR_SDL_SCAN(got) == SDL_SCANCODE_F11) found++;
    REQUIRE(found == 1);
    audio = nr_sdl_audio_open(44100, 2);
    REQUIRE(audio);
    REQUIRE(nr_sdl_audio_queue(audio, silence, sizeof(silence)));
    REQUIRE(nr_sdl_audio_queued(audio) == sizeof(silence));
    nr_sdl_audio_clear(audio);
    REQUIRE(nr_sdl_audio_queued(audio) == 0);
    nr_sdl_audio_pause(audio, false);
    nr_sdl_audio_pause(audio, true);
    nr_sdl_audio_close(audio);
    REQUIRE(nr_sdl_virtual_pad(on_rumble, &device));
    count = nr_input_list(devices, NR_MAX_INPUT_DEVICES);
    for (x = 0; x < count; x++) if (devices[x].kind == NR_DEV_SDL && devices[x].sdl_index == device) pick = x;
    REQUIRE(pick >= 0);
    pad = nr_pad_open(devices[pick].id, 0);
    REQUIRE(pad);
    joystick = SDL_OpenJoystick(NR_SDL_JOY(device));
    REQUIRE(joystick);
    REQUIRE(SET_BUTTON(joystick, 0, 1));
    UPDATE();
    REQUIRE(nr_pad_binding_active(pad, "b0"));
    REQUIRE(SET_BUTTON(joystick, 0, 0));
    UPDATE();
    if (test_actions(pad, joystick)) return 1;
    REQUIRE(nr_sdl_button_from_string("a") == SDL_GAMEPAD_BUTTON_SOUTH);
    REQUIRE(nr_sdl_button_from_string("b") == SDL_GAMEPAD_BUTTON_EAST);
    REQUIRE(strcmp(nr_sdl_button_name(SDL_GAMEPAD_BUTTON_SOUTH), "a") == 0);
    nr_pad_close(pad);
    SDL_CloseJoystick(joystick);
#ifdef NR_SDL3
    REQUIRE(SDL_DetachVirtualJoystick(device));
#else
    REQUIRE(SDL_JoystickDetachVirtual((int)device) == 0);
#endif
    SDL_DestroyTexture(tex); SDL_DestroyRenderer(ren); SDL_DestroyWindow(win);
    SDL_Quit();
    puts("SDL adapter: video, pixels, events, audio, virtual joystick, every button, sticks and motors passed");
    return 0;
}
