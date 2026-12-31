/* Launcher strings. See l10n.h. Files are UTF-8. */
#include "l10n.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "../common/paths.h"

/* ===================================================================== en-US */
static const char *const k_en_US[S_COUNT] = {
    [S_TAB_SCENE] = "Scene",
    [S_SC_PRESET] = "Quality level",
    [S_SC_CUSTOM] = "Custom",
    [S_SC_LOW] = "Low",
    [S_SC_MEDIUM] = "Medium",
    [S_SC_HIGH] = "High",
    [S_SC_ULTRA] = "Ultra",
    [S_H_SC_PRESET] = "Sets every effect of this page at once; each one can be changed afterwards. They act on the picture only: the game computes the same. Needs a GPU renderer.",
    [S_SC_AO] = "Ambient occlusion",
    [S_SC_SSAO] = "SSAO",
    [S_SC_SSGI] = "SSAO + bounced light (SSGI)",
    [S_H_SC_AO] = "Darkens corners and the ground under the cars; SSGI also spreads the colour of what is around (global illumination in screen space).",
    [S_SC_SHADOWS] = "Sun shadows",
    [S_SC_SH_HARD] = "Hard",
    [S_SC_SH_SOFT] = "Soft",
    [S_SC_SH_PCSS] = "Soft with distance (PCSS)",
    [S_H_SC_SHADOWS] = "Shadows of the scenery, trees and cars from the direction of the light the game itself uses on the cars (four cascaded shadow maps).",
    [S_SC_CONTACT] = "Contact shadows",
    [S_H_SC_CONTACT] = "Short, fine shadows where things touch, too small for the shadow maps.",
    [S_SC_BAKED] = "Baked light (ray traced)",
    [S_H_SC_BAKED] = "How much sky each point of the track sees, ray traced on the processor while you drive and kept: tunnels and canyons get darker.",
    [S_SC_MATERIALS] = "Materials",
    [S_H_SC_MATERIALS] = "Sun highlights by type of surface (PBR), clear coat on the cars, relief and fine detail taken from the textures.",
    [S_SC_REFLECT] = "Reflections",
    [S_H_SC_REFLECT] = "Screen-space reflections on the paint, on water and on the wet road.",
    [S_SC_FOG] = "Fog",
    [S_H_SC_FOG] = "Haze that grows with the distance and lies low on the ground, in the colour of the sky.",
    [S_SC_SHAFTS] = "Light shafts in the fog",
    [S_H_SC_SHAFTS] = "The fog is lit through the sun shadows (volumetric light). Needs fog and sun shadows.",
    [S_SC_GODRAYS] = "Rays around the sun",
    [S_H_SC_GODRAYS] = "Rays that come out from behind trees and hills when the sun is in view (god rays).",
    [S_SC_CLOUDS] = "Clouds",
    [S_H_SC_CLOUDS] = "Volumetric clouds over the sky of the game: how much of it they cover.",
    [S_SC_WEATHER] = "Weather",
    [S_SC_CLEAR] = "Clear",
    [S_SC_RAIN] = "Rain",
    [S_SC_SNOW] = "Snow",
    [S_SC_WX_AMOUNT] = "Rain/snow amount",
    [S_H_SC_WEATHER] = "Rain with a wet road that reflects, or snow that covers the scenery. Looks and sound only: the grip of the tyres does not change.",
    [S_SC_BLOOM] = "Bloom",
    [S_H_SC_BLOOM] = "Bright parts glow.",
    [S_SC_FLARE] = "Lens flare",
    [S_H_SC_FLARE] = "Glare and discs of light when the sun shines into the camera.",
    [S_SC_MBLUR] = "Motion blur",
    [S_H_SC_MBLUR] = "Blurs along the real movement of each surface; the car you follow stays sharp.",
    [S_SC_DOF] = "Depth of field",
    [S_H_SC_DOF] = "The distance goes out of focus (round bokeh); the focus is on your car.",
    [S_SC_EDGES] = "Edges",
    [S_SC_TAA] = "TAA (temporal)",
    [S_SC_TSR] = "TSR (temporal, 2x resolution)",
    [S_H_SC_EDGES] = "SMAA smooths the edges of each frame; TAA averages several frames; TSR also builds a picture of twice the resolution from them. The HUD stays sharp.",
    [S_SC_EXPOSURE] = "Automatic exposure",
    [S_H_SC_EXPOSURE] = "The brightness follows the scene, like the eye that gets used to a tunnel.",
    [S_SC_MORE] = "More options...",
    [S_SC_BACK] = "Back",
    [S_SC_AO_STR] = "Occlusion strength",
    [S_SC_SH_STR] = "Shadow strength",
    [S_SC_SUN_AZ] = "Sun: direction",
    [S_SC_SUN_EL] = "Sun: height",
    [S_SC_SKY] = "Sky picture (.hdr)",
    [S_SC_LUT] = "Colour table (.cube)",
    [S_SC_LUT_STR] = "Colour table strength",
    [S_SC_WX_SOUND] = "Weather sound",
    [S_H_SC_WX_SOUND] = "Rain and wind made by the engine (synthesised, no recordings).",
    [S_SC_DIRT] = "Lens dirt",
    [S_H_SC_DIRT] = "Smudges that light up next to bright parts.",
    [S_SC_CHROMA] = "Chromatic aberration",
    [S_H_SC_CHROMA] = "Colour fringes towards the corners.",
    [S_SC_VIGNETTE] = "Vignette",
    [S_SC_GRAIN] = "Film grain",
    [S_SC_HAZE] = "Heat haze",
    [S_H_SC_HAZE] = "The air shimmers over the road far ahead.",
    [S_SC_SHAKE] = "Camera shake",
    [S_H_SC_SHAKE] = "The camera trembles with the speed and jolts when the car hits something.",
    [S_SC_MORE3D] = "3D and ray tracing...",
    [S_SC_ORIGINAL] = "As the game",
    [S_SC_DEPTH] = "Depth buffer",
    [S_H_SC_DEPTH] = "Draws the track and the cars from the game's own data with a depth for every pixel, instead of the console's back-to-front order: nothing shows through what is in front. The options below turn it on by themselves.",
    [S_SC_MODELS] = "Cars and objects",
    [S_SC_SMOOTH] = "Curved",
    [S_H_SC_MODELS] = "Rounds the faceted models while the game runs, and uses the most detailed model at any distance. Models of your own go in the models folder of a mod.",
    [S_SC_TERRAIN] = "Track",
    [S_SC_RELIEF] = "Curved + relief",
    [S_H_SC_TERRAIN] = "Curves the road and the hills; relief adds bumps to rock, soil and grass. The game's physics keeps its own ground, and the cars are drawn at the height of the new one.",
    [S_SC_DISTANCE] = "Draw distance",
    [S_H_SC_DISTANCE] = "Also draws the stretches of track the game leaves out because they are far away.",
    [S_SC_GRASS] = "Grass",
    [S_H_SC_GRASS] = "Blades of grass near the camera where the track shows grass.",
    [S_SC_DECALS] = "Marks on the ground",
    [S_SC_DC_MARKS] = "Tyre marks",
    [S_SC_DC_FULL] = "Tyre marks + worn road",
    [S_H_SC_DECALS] = "Cars that slide or brake hard leave marks; on soil and grass they always do. The worn road adds cracks, stains and patches.",
    [S_SC_PROBES] = "Surroundings in the paint",
    [S_H_SC_PROBES] = "Draws what surrounds the car, so that its paint and glass also reflect what is not on screen.",
    [S_SC_RT_REFL] = "Ray-traced reflections",
    [S_SC_RT_SHADOW] = "Ray-traced sun shadows",
    [S_SC_RT_LIGHT] = "Ray-traced ambient light",
    [S_H_SC_RT] = "Rays through the track and the cars, traced by the graphics card. No RTX card is needed; OpenGL, Vulkan or Direct3D 10 to 12.",
    [S_SC_RT_QUALITY] = "Ray tracing quality",
    [S_H_SC_RT_QUALITY] = "Rays per pixel and how far they go.",
    [S_SC_RT_DXR] = "Card's ray tracing units",
    [S_H_SC_RT_DXR] = "Direct3D 12 (DXR) and Vulkan: the units made for it do the work (GeForce RTX, Radeon RX 6000 or later, Arc). Same picture, less work. Cards without them use the shaders, as with No.",
    [S_SC_DYNRES] = "Dynamic resolution",
    [S_H_SC_DYNRES] = "Lowers the internal resolution while the frame rate is not kept, and raises it again.",
    [S_SC_NEEDS_GPU] = "These effects need a GPU renderer: choose OpenGL, Vulkan, Direct3D or Automatic in the Graphics tab.",
    [S_WINDOW_TITLE] = "NR Engine Launcher",
    [S_SUBTITLE] = "PC launcher - NASCAR Rumble (USA) reimplementation engine",
    [S_TAB_GENERAL] = "General", [S_TAB_GRAPHICS] = "Graphics", [S_TAB_EFFECTS] = "Effects",
    [S_TAB_CONTROLS] = "Controls", [S_TAB_ADVANCED] = "Advanced",
    [S_BTN_PLAY] = "Play!", [S_BTN_SAVE] = "Save", [S_BTN_QUIT] = "Quit",
    [S_BTN_OPEN_GAMEDATA] = "Open gamedata folder", [S_BTN_RESCAN] = "Search again", [S_BTN_DEFAULTS] = "Restore defaults",
    [S_BTN_OPEN_USER] = "Open settings folder", [S_BTN_CANCEL] = "Cancel", [S_BTN_UP] = "Up one folder",
    [S_YES] = "Yes", [S_NO] = "No", [S_ON] = "On", [S_OFF] = "Off", [S_AUTO] = "Automatic", [S_NONE] = "None",
    [S_DISC] = "Disc image", [S_DISC_AUTO] = "Automatic (gamedata folder)", [S_DISC_BROWSE] = "Browse...",
    [S_DISPLAY] = "Display", [S_WINDOWED] = "Window", [S_FULLSCREEN] = "Full screen", [S_WINDOW_SIZE] = "Window size",
    [S_FPS] = "Frame rate", [S_FPS_ORIGINAL] = "Original (console)", [S_FPS_30] = "Limit to 30 fps", [S_FPS_20] = "Limit to 20 fps",
    [S_FPS_60] = "60 fps (unlocked)", [S_SHOW_FPS] = "Show FPS counter", [S_GAME_LANG] = "Game language",
    [S_GAME_LANG_ORIGINAL] = "Original (English)", [S_UI_LANG] = "Launcher language",
    [S_MEMCARD1] = "Memory card 1", [S_MEMCARD2] = "Memory card 2", [S_INSERTED] = "Inserted", [S_EMPTY_SLOT] = "Empty",
    [S_DISC_OK] = "ready", [S_DISC_OTHER] = "another game", [S_DISC_UNREADABLE] = "unreadable",
    [S_STATUS_READY] = "%s - NTSC-U (USA) - ready",
    [S_STATUS_NODISC] = "No disc image found. Put your own NASCAR Rumble (USA) image in the gamedata folder or use Browse.",
    [S_STATUS_BAD] = "This image cannot be used: %s",
    [S_STATUS_SAVED] = "Settings saved.",
    [S_STATUS_RUNNING] = "The game is running...",
    [S_STATUS_ENGINE_ERR] = "The engine stopped with an error (code %d). Details: %s",
    [S_STATUS_ENGINE_MISSING] = "The engine (nrengine) was not found next to the launcher.",
    [S_STATUS_FONT_MISSING] = "No font for this language was found on this system; the launcher stays in English.",
    [S_STATUS_SAVE_FAILED] = "The settings could not be saved (see the log). The game was not started.",
    [S_DLSS_MODEL] = "DLSS model",
    [S_DLSS_FG] = "Frame Generation",
    [S_DLSS_QUALITY] = "Quality",
    [S_DLSS_BALANCED] = "Balanced",
    [S_DLSS_PERFORMANCE] = "Performance",
    [S_DLSS_ULTRA] = "Ultra Performance",
    [S_H_DLSS_MODEL] = "The neural network DLSS works with. NVIDIA chooses one for each mode; the others are for whoever wants to compare.",
    [S_FSR_SHARPNESS] = "FSR sharpening",
    [S_H_FSR] = "AMD FSR 1.0 enlarges the picture to the window with edge-aware upscaling and sharpening; works on any graphics card (OpenGL, Vulkan or Direct3D 10/11/12).",
    [S_H_FSR_SHARPNESS] = "Strength of the FSR 1.0 sharpening (RCAS): 0 is the sharpest, 2 the softest.",
    [S_FSR_SHARPEST] = "sharpest",
    [S_FSR_DEFAULT] = "default",
    [S_FSR_SOFTEST] = "softest",
    [S_FSR_NOT_ACTIVE] = "Not in this build (it needs the AMD FidelityFX code when compiling, see docs/BUILD.md): the setting is saved, but the engine scales with bilinear filtering.",
    [S_UP_NO_LIBRARY] = "The file %s is not in the program's folder: without it the picture is drawn as if this were off. It comes with the maker's development kit, which the user downloads (docs/CONFIG.md).",
    [S_UP_MISSING] = "file missing",
    [S_BY_UPSCALER] = "Chosen by the upscaler",
    [S_H_BY_UPSCALER] = "The upscaler sets this from its mode and the size of the window. The value chosen here comes back when the upscaler is off.",
    [S_DLSS_MODEL_AUTO] = "NVIDIA's choice",
    [S_UPSCALER] = "Upscaler",
    [S_H_UPSCALER] = "Draws fewer pixels and rebuilds the picture from several frames: lighter for the card, with smooth edges. The speedometer, map and texts stay out of it. Only what this card supports is listed. All of them need the Direct3D 12 or Vulkan renderer (Linux: Vulkan, only DLSS) and the maker's file in the program's folder.",
    [S_UPSCALE_MODE] = "Upscaler mode",
    [S_H_UPSCALE_MODE] = "Native keeps the resolution and only smooths edges (DLAA / Native AA); Quality, Balanced, Performance and Ultra Performance draw at 67, 58-59, 50 and 33 percent per axis.",
    [S_UPSCALE_NATIVE] = "Native (DLAA / Native AA)",
    [S_H_FG] = "Generates extra frames between the drawn ones (Direct3D 12): 2x with DLSS on RTX 40 or newer, with FSR 3 or FSR 4; 3x and 4x with DLSS on RTX 50 or newer.",
    [S_UP_NOT_ACTIVE] = "Not active in this version yet: the setting is saved, but the engine still draws without it.",
    [S_MSAA] = "Anti-aliasing (MSAA)",
    [S_H_MSAA] = "Multisampling smooths polygon edges (not textures) and is cheaper than SSAA; both can be used together. GPU renderers only.",
    [S_MSAA_NEEDS_GPU] = "Needs a GPU renderer (OpenGL, Vulkan or Direct3D).",
    [S_GPU_DETECTED] = "Detected GPU: %s.",
    [S_ANISO] = "Anisotropic filtering",
    [S_H_ANISO] = "Keeps textures sharp on surfaces seen at a steep angle, such as the track far ahead. 3D textures with bilinear filtering only; GPU renderers.",
    [S_CAS] = "AMD FidelityFX CAS",
    [S_CAS_STRENGTH] = "CAS strength",
    [S_H_CAS] = "Contrast Adaptive Sharpening: sharpens the final picture more where it is soft and less on strong edges. GPU renderers.",
    [S_CAS_FSR] = "Not applied while AMD FSR 1.0 is the scaling filter: its RCAS pass already sharpens.",
    [S_CAS_NOT_IN_BUILD] = "Not in this build (it needs the AMD FidelityFX code when compiling, see docs/BUILD.md): the setting is saved, but not applied.",
    [S_FXAA] = "FXAA",
    [S_H_FXAA] = "Fast approximate anti-aliasing: smooths the edges of the finished picture at the internal resolution. Light and on every renderer; it also softens the edges of the HUD and other 2D. Combines with SSAA and MSAA.",
    [S_RENDERER] = "Renderer", [S_REN_SOFTWARE] = "Software", [S_VSYNC] = "VSync",
    [S_INTERNAL_RES] = "Internal resolution", [S_RES_NATIVE] = "Native", [S_AA] = "Anti-aliasing (SSAA)",
    [S_COLOR] = "Color depth", [S_COLOR_15] = "15-bit (console)", [S_COLOR_24] = "24-bit", [S_DITHER] = "Dithering",
    [S_TEXFILTER] = "Texture filtering", [S_FILTER_NEAREST] = "Nearest (console)", [S_FILTER_3D] = "Bilinear (3D only)",
    [S_FILTER_ALL] = "Bilinear (everything)", [S_SCALING] = "Scaling", [S_SCALE_INTEGER] = "Integer", [S_SCALE_NEAREST] = "Nearest",
    [S_SCALE_BILINEAR] = "Bilinear", [S_SCALE_SHARP] = "Sharp bilinear", [S_ASPECT] = "Aspect ratio", [S_ASPECT_STRETCH] = "Stretch",
    [S_PGXP] = "Precise geometry (PGXP)", [S_WIDESCREEN] = "Widescreen 16:9",
    [S_POSTFX] = "Post-processing", [S_FX_CRT] = "CRT", [S_FX_SCANLINES] = "Scanlines", [S_FX_VIGNETTE] = "Vignette",
    [S_FX_GRADE] = "Color grading", [S_FX_GRAIN] = "Film grain", [S_FX_SHARPEN] = "Sharpen", [S_FX_CINEMATIC] = "Cinematic",
    [S_FX_STRENGTH] = "Effect strength", [S_TONEMAP] = "Tone mapping", [S_BRIGHTNESS] = "Brightness", [S_CONTRAST] = "Contrast",
    [S_SATURATION] = "Saturation", [S_GAMMA] = "Gamma", [S_PREVIEW] = "Preview (test picture)",
    [S_PLAYER] = "Player", [S_PLAYER1] = "Player 1", [S_PLAYER2] = "Player 2", [S_DEVICE] = "Controller",
    [S_DEV_KEYBOARD_ONLY] = "Keyboard only", [S_DEV_AUTO] = "Automatic (first controller found)",
    [S_DRV_SYSTEM] = "system driver", [S_DRV_DIRECT] = "direct USB", [S_DRV_NO_ACCESS] = "no permission",
    [S_PORT2] = "Controller plugged into port 2", [S_STICK_DPAD] = "Left stick also moves the D-pad",
    [S_COL_BUTTON] = "Button", [S_COL_KEY] = "Keyboard", [S_COL_PAD] = "Controller",
    [S_PS_UP] = "Up", [S_PS_DOWN] = "Down", [S_PS_LEFT] = "Left", [S_PS_RIGHT] = "Right",
    [S_PS_CROSS] = "Cross", [S_PS_CIRCLE] = "Circle", [S_PS_SQUARE] = "Square", [S_PS_TRIANGLE] = "Triangle",
    [S_PS_L1] = "L1", [S_PS_R1] = "R1", [S_PS_L2] = "L2", [S_PS_R2] = "R2", [S_PS_START] = "Start", [S_PS_SELECT] = "Select",
    [S_PRESS_KEY] = "Press a key for %s (Esc cancels, Backspace clears)",
    [S_PRESS_BUTTON] = "Press a controller button for %s (Esc cancels, Backspace clears)",
    [S_NOT_SET] = "-", [S_DEFAULT] = "default", [S_NO_DEVICE_OPEN] = "Connect and select a controller to assign its buttons.",
    [S_NATIVE] = "Native routines (C reimplementation)", [S_GPU_TIMING] = "GPU drawing-time model", [S_OVERCLOCK] = "Emulated CPU speed",
    [S_OC_CONSOLE] = "1x (console)", [S_THREADS] = "Software renderer threads", [S_LOG_LEVEL] = "Log detail",
    [S_LOG_ERRORS] = "Errors", [S_LOG_WARNINGS] = "Warnings", [S_LOG_INFO] = "Information", [S_LOG_DEBUG] = "Debug",
    [S_VERIFY_DISC] = "Check every disc file at start (CRC32)", [S_FOLDERS] = "Folders",
    [S_H_MODS] = "A folder of mods/: asset pack (textures, sounds, music) and/or cheats. Cheats change what the game computes.",
    [S_TAB_AUDIO] = "Audio",
    [S_AUD_SPATIAL] = "3D audio",
    [S_AUD_SPEAKERS] = "Speakers",
    [S_AUD_HEADPHONES] = "Headphones (HRTF)",
    [S_H_AUD_SPATIAL] = "Places the sounds of the cars around you, where they are in the race. On headphones a model of the head (HRTF) is used. The game's own volumes are kept.",
    [S_AUD_RT] = "Ray tracing",
    [S_AUD_OCCLUSION] = "Occlusion",
    [S_AUD_RT_FULL] = "Occlusion, echoes, reverb",
    [S_H_AUD_RT] = "Rays on the track: sounds behind walls are muffled, walls echo, tunnels ring. Runs on the processor: no special graphics card is needed.",
    [S_AUD_ENGINE] = "Audio engine",
    [S_H_AUD_ENGINE] = "Steam Audio (Valve) needs a build with it and phonon.dll next to the program; otherwise the engine's own processing is used.",
    [S_AUD_RATE] = "Output rate",
    [S_H_AUD_RATE] = "The console makes 44.1 kHz; other rates are converted with a high-quality filter.",
    [S_AUD_CHANNELS] = "Speakers",
    [S_AUD_STEREO] = "Stereo",
    [S_H_AUD_CHANNELS] = "Number of speakers (headphones are always stereo).",
    [S_AUD_UPMIX] = "Upmix",
    [S_H_AUD_UPMIX] = "5.1/7.1: spreads music and voices to the centre, surround and LFE speakers.",
    [S_AUD_INTERP] = "Interpolation",
    [S_AUD_GAUSS] = "Console (Gaussian)",
    [S_AUD_CUBIC] = "Cubic (more treble)",
    [S_H_AUD_INTERP] = "How the console's samples are read between their points. Cubic keeps more treble; the game runs the same.",
    [S_AUD_GAME_REVERB] = "Console reverb",
    [S_H_AUD_GAME_REVERB] = "Level of the console's own reverb (100% = as the console).",
    [S_AUD_RT_REVERB] = "Ray-traced reverb",
    [S_H_AUD_RT_REVERB] = "Level of the reverb computed from the surroundings (ray tracing with echoes and reverb).",
    [S_BROWSE_TITLE] = "Choose your disc image (.cue, .bin, .iso, .img, .chd)",
    [S_BROWSE_HINT] = "Enter opens a folder or picks the image. Esc cancels.",
    [S_H_DISC] = "Your own copy of NASCAR Rumble (USA). Images in the gamedata folder are found automatically; nothing is copied or changed.",
    [S_H_DISPLAY] = "Play in a window or on the full screen. F11 also switches while playing.",
    [S_H_WINDOW_SIZE] = "Starting size of the game window (multiples of the console's 320x240 picture).",
    [S_H_FPS] = "Original keeps the console's pace. 20/30 only limit what is shown. 60 speeds up the emulated CPU and changes the pace.",
    [S_H_SHOW_FPS] = "Shows the game's frame rate in a corner of the window.",
    [S_H_GAME_LANG] = "Translation of the game's texts installed by you in mods/Language (see docs/MODS.md).",
    [S_H_UI_LANG] = "Language of this launcher only. The game's own texts are changed with Game language.",
    [S_H_MEMCARD] = "Memory card image files (128 KB) kept in your data folder; created automatically.",
    [S_H_RENDERER] = "Graphics API. Automatic tries Direct3D 11, OpenGL, Direct3D 10 and 9, then Software.",
    [S_H_VSYNC] = "Synchronizes the picture with the monitor to avoid tearing.",
    [S_H_INTERNAL_RES] = "Draws the 3D scene at a higher resolution. The game itself is not changed.",
    [S_H_AA] = "Real supersampling: 2x, 4x, 8x or 16x samples per pixel, averaged. Needs a strong GPU at high values.",
    [S_H_COLOR] = "24-bit shading and blending instead of the console's 15-bit colors.",
    [S_H_DITHER] = "The console's dot pattern used to hide color banding. Turn it off with 24-bit color.",
    [S_H_TEXFILTER] = "Smooths textures. Nearest keeps the console's sharp texels.",
    [S_H_SCALING] = "How the picture is enlarged to the window. Sharp bilinear keeps pixels crisp without uneven sizes.",
    [S_H_ASPECT] = "Shape of the picture in the window.",
    [S_H_PGXP] = "Sub-pixel vertex positions and perspective-correct textures.",
    [S_H_WIDESCREEN] = "16:9 picture with a wider view; the HUD keeps its proportions and menus are shown at 4:3. Changes what the game computes.",
    [S_H_POSTFX] = "Effect applied to the final picture.",
    [S_H_FX_STRENGTH] = "How much of the post-processing chosen above is applied: 0% is none of it, 100% all of it.",
    [S_H_TONEMAP] = "Color curve applied to the final picture.",
    [S_H_DEVICE] = "System driver uses Windows/Linux gamepad support. Direct USB reads the controller's own reports.",
    [S_H_PORT2] = "Connects a second controller for two-player modes.",
    [S_H_STICK_DPAD] = "The left analog stick works as the D-pad (the game only uses digital buttons).",
    [S_H_BINDING] = "Click a cell (or press Enter) and then the key or controller button to assign.",
    [S_H_NATIVE] = "Uses the C reimplementations of game routines, each verified against the original code.",
    [S_H_GPU_TIMING] = "Models how long the console GPU takes to draw, so the game keeps its original pace.",
    [S_H_OVERCLOCK] = "Multiplier of the emulated CPU. 1x is the console; higher values change the game's pace.",
    [S_PHYS_STEP] = "Physics step", [S_PHYS_ORIGINAL] = "Original (variable)", [S_PHYS_30] = "Steady 30 Hz", [S_PHYS_60] = "Steady 60 Hz",
    [S_H_PHYS_STEP] = "Gives every game frame the same time step, so handling and collisions no longer change with frame-rate drops. Automatic: 30 Hz, or 60 Hz in the 60 fps mode. Original: the console behaviour.",
    [S_H_THREADS] = "CPU threads used by the Software renderer.",
    [S_H_LOG_LEVEL] = "How much is written to nrengine.log.",
    [S_H_VERIFY] = "Compares the CRC32 of all 108 files with the reference before starting (slower start).",
    [S_H_PLAY] = "Saves the settings and starts the game.",
    [S_H_SAVE] = "Writes the settings to nrengine.ini.",
    [S_C_DISC] = "Takes the first good image it finds in the gamedata folder.|This image of the gamedata folder.|Choose a file anywhere on the computer.",
    [S_H_GAMEDATA] = "Opens the folder where the launcher looks for disc images.",
    [S_H_RESCAN] = "Looks in the gamedata folder again, for example after you copied an image to it.",
    [S_C_DISPLAY] = "A window that you can move and resize.|Fills the whole monitor.",
    [S_C_WINDOW_SIZE] = "Small, for monitors of low resolution.|Fits a 1080-line monitor with room to spare.|Almost fills a 1080-line monitor.|For monitors of 1440 lines or more.|For 4K monitors.",
    [S_C_FPS] = "The console's own pace.|Shows at most 30 pictures a second: lighter for the computer.|Shows at most 20: lighter still, but less smooth.|The game draws up to 60: smoother, needs a faster processor and changes the pace of the game.",
    [S_C_SHOW_FPS] = "Pictures of the game and pictures shown each second; with a limit, also how much the graphics card works.|Nothing over the picture.",
    [S_CPU_LIMIT] = "Processor limit",
    [S_GPU_LIMIT] = "Graphics card limit",
    [S_NO_LIMIT] = "No limit",
    [S_LIMIT_75] = "Up to 75%",
    [S_LIMIT_50] = "Up to 50%",
    [S_LIMIT_25] = "Up to 25%",
    [S_H_CPU_LIMIT] = "The most of the processor that the game may use, for less heat and noise: it only runs on that part of the cores. If the race slows down, choose a higher limit.",
    [S_C_CPU_LIMIT] = "Uses what it needs.|Three quarters of the cores.|Half of the cores: enough on most computers.|A quarter of the cores: the coolest. With few cores the game may slow down.",
    [S_H_GPU_LIMIT] = "The most work that the graphics card may do for the game, out of what it is capable of, for less heat and noise. To stay below it, the engine first lowers the supersampling (SSAA) and the internal resolution, then shows fewer pictures, and gives everything back when there is room. The Task Manager may show a higher number: a card with little to do slows down and stays busy for longer.",
    [S_C_GPU_LIMIT] = "Uses what it needs.|Only holds back the heaviest moments.|A balance between picture and heat.|The coolest: heavy effects lose sharpness or smoothness.",
    [S_C_GAME_LANG] = "The texts of the disc, in English.|The translation in this folder of mods/Language.",
    [S_C_MEMCARD] = "The game can save and load.|As a console without a card: nothing is saved.",
    [S_C_RENDERER] = "Takes the best one that works on this computer.|Works with almost any card, on Windows and Linux.|Windows and Linux: every effect, the ray tracing units of the card and the upscalers. For recent cards; on Linux it does more than OpenGL.|For old cards. Without ray tracing.|The same picture as Direct3D 11, for older cards.|A safe choice on Windows, with every effect.|Every effect, and the ray tracing units of the card (DXR).|Draws with the processor, without the graphics card. Without scene effects.",
    [S_C_VSYNC] = "The picture never tears; it may arrive a little later.|The least delay, but the picture may tear.",
    [S_C_RES] = "As on the console.|More detail in the 3D. Every step asks more of the graphics card.",
    [S_C_AA] = "Jagged edges, as on the console.|Slightly smoother edges.|Smooth edges: a good balance.|Very smooth, heavy.|The smoothest, very heavy.",
    [S_C_MSAA] = "The edges stay as they are.|Slightly smoother edges, light.|Smooth edges: a good balance.|The smoothest edges of this method.",
    [S_C_FXAA] = "Smooths the whole picture at little cost; texts get slightly softer.|The picture stays as it was drawn.",
    [S_C_COLOR] = "The console's 32,768 colors. Use it with dithering.|16.7 million colors: gradients without bands.",
    [S_C_DITHER] = "The console's dots, which hide the color bands of 15-bit.|Clean areas: best with 24-bit.",
    [S_C_TEXFILTER] = "Square texels, as on the console.|Smooths the textures of the track and the cars; menus and HUD stay as they are.|Smooths everything, menus and HUD too.",
    [S_C_SCALING] = "Whole multiples only: even pixels, with a border around the picture.|Fills the window; some pixels come out larger than others.|Fills the window with a softer picture.|Fills the window and keeps the pixels crisp.|AMD's upscaling: rebuilds the edges and sharpens.",
    [S_C_ASPECT] = "The shape of the original game.|Fills the window, whatever its shape: it may look distorted.|Wide. Without Widescreen 16:9 the original picture is stretched.",
    [S_C_PGXP] = "Steady shapes and straight textures.|The trembling shapes and warped textures of the console.",
    [S_C_WIDESCREEN] = "Shows more of the track at the sides.|The original view.",
    [S_C_ANISO] = "The road far ahead gets blurred.|Slightly sharper far away.|Sharper far away, light.|Very sharp far away.|The sharpest; light on current cards.",
    [S_C_FSR_SHARPNESS] = "The strongest; it may leave halos around edges.|The value AMD recommends.|Moderate.|Light.|Almost none.",
    [S_C_UPSCALER] = "The picture is drawn at its full size.|NVIDIA's, with artificial intelligence, for GeForce RTX cards.|AMD's, for any card.|AMD's, for any card: steadier than FSR 2.|AMD's newest, with artificial intelligence, for the Radeon RX 6000 to 9000. Nobody has tested it with this game yet.",
    [S_C_UPSCALE_MODE] = "Full resolution: only smooths the edges.|67% per axis: the closest to full resolution.|58 to 59% per axis: between quality and speed.|Half per axis: lighter.|A third per axis: the lightest, visibly softer.",
    [S_C_FG] = "Only the frames the game draws.|One extra frame for each one drawn.|Two extra frames for each one drawn.|Three extra frames for each one drawn.",
    [S_C_DLSS_MODEL] = "K for DLAA, Quality and Balanced, M for Performance, L for Ultra Performance.|The lightest of the three.|The sharpest and steadiest, and the heaviest; best on RTX 40 and newer.|Close to L, nearly as light as K; best on RTX 40 and newer.",
    [S_C_POSTFX] = "The picture as it is.|A tube television: curved, with lines and colored dots.|Only the dark lines of a tube television.|Darker corners.|Slightly warmer and more vivid colors.|The fine noise of photographic film.|Makes the edges stand out.|Color grading, grain and darker corners together.",
    [S_C_TONEMAP] = "The colors of the game.|Tones down the brightest parts gently.|More contrast, the look of today's films.|Soft bright parts and deeper shadows, like photographic film.",
    [S_H_BRIGHTNESS] = "Makes the whole picture lighter or darker. +0% changes nothing.",
    [S_H_CONTRAST] = "The distance between light and dark. 100% changes nothing.",
    [S_H_SATURATION] = "The strength of the colors: 0% is black and white, 100% changes nothing.",
    [S_H_GAMMA] = "The brightness of the middle tones; black and white stay the same. Above 1.00 is lighter, below is darker.",
    [S_C_CAS] = "Sharpens the final picture.|The picture stays as it is.",
    [S_H_CAS_STRENGTH] = "How much CAS sharpens: 0% is its lightest, 100% its strongest.",
    [S_C_SC_PRESET] = "The picture of the game, without these effects.|Ambient occlusion, hard shadows, bloom and smooth edges: light.|Also soft shadows, materials, fog, sun rays and motion blur.|Also bounced light, reflections, and curved cars and track: for a good card.|Also relief, grass, a worn road and depth of field: very heavy.|Your own choice of effects.",
    [S_C_SC_AO] = "No extra shading.|Darkens corners and the places where things touch: light.|Also spreads the color of what is around: heavier.",
    [S_C_SC_SHADOWS] = "Only the game's own shadows under the cars.|Sharp edges: the lightest.|Blurred edges.|Sharp near the object and softer far from it, as in reality: the heaviest.",
    [S_C_SC_CONTACT] = "Things sit firmly on the ground.|Only the larger shadows.",
    [S_C_SC_BAKED] = "Tunnels and canyons get darker; the processor works a little more.|The same light everywhere.",
    [S_C_SC_MATERIALS] = "Paint, glass and asphalt shine each in their own way.|Everything matt, as in the game.",
    [S_C_SC_REFLECT] = "Mirrors what is on the screen.|Without these reflections.",
    [S_C_SC_SHAFTS] = "The shadows draw beams in the fog.|Even fog.",
    [S_C_SC_GODRAYS] = "The sun sends out rays when it is in view.|The sun without rays.",
    [S_C_SC_WEATHER] = "A dry day.|Rain in the air, a wet road that reflects, and its sound.|Snow in the air and on the scenery.",
    [S_H_SC_WX_AMOUNT] = "How much it rains or snows. Only acts with rain or snow chosen above.",
    [S_C_SC_EDGES] = "The edges as they were drawn.|Smooths each frame: sharp and light.|Averages several frames: very smooth, slightly softer in motion.|Like TAA, but sharper: the heaviest.",
    [S_C_SC_EXPOSURE] = "Dark places get lighter and bright ones darker, little by little.|The brightness never changes.",
    [S_C_SC_DEPTH] = "Nothing shows through what is in front of it.|The console's drawing order, with its small mistakes.",
    [S_C_SC_MODELS] = "The faceted models of the game.|Rounded, and always with the most detail.",
    [S_C_SC_TERRAIN] = "The flat faces of the game.|A rounded road and hills.|Also bumps on rock, soil and grass: heavier.",
    [S_C_SC_DECALS] = "A clean road.|Marks where cars brake or slide.|Also cracks, stains and patches on the road.",
    [S_C_SC_PROBES] = "Paint and glass also mirror what is behind you: the surroundings are drawn again.|Without the surroundings.",
    [S_C_SC_RT_REFL] = "Exact, also of what is not on the screen: heavy.|Only the reflections chosen in the other options.",
    [S_C_SC_RT_SHADOW] = "Exact at any distance: heavy.|The kind chosen in Sun shadows.",
    [S_C_SC_RT_LIGHT] = "Light that bounces off the real surfaces: the heaviest of the three.|The kind chosen in Ambient occlusion.",
    [S_C_SC_RT_QUALITY] = "One ray for shadows and one for light: some noise.|Two rays of each.|Four for shadows and five for light: the heaviest.",
    [S_C_SC_RT_DXR] = "The units made for it trace the rays: less than half of the work.|The card's common shaders trace them.",
    [S_H_SC_AO_STR] = "How dark the ambient occlusion gets. 0% removes it.",
    [S_H_SC_SH_STR] = "How dark the sun shadows get. 0% removes them.",
    [S_H_SC_SUN_AZ] = "The side the light comes from, in degrees. Automatic (all the way to the left) is the light the game itself uses on the track.",
    [S_H_SC_SUN_EL] = "How high the sun stands: 0 is the horizon, 90 is overhead. Automatic (all the way to the left) is the light the game itself uses on the track.",
    [S_C_SC_WX_SOUND] = "Rain and wind are heard over the race.|Only the sounds of the game.",
    [S_H_SC_SKY] = "A panorama (.hdr) from the scene folder of the user data takes the place of the sky and lights the reflections.",
    [S_C_SC_SKY] = "The sky of the game.|This panorama.",
    [S_H_SC_LUT] = "A color table (.cube) from the scene folder of the user data changes the colors of the 3D.",
    [S_C_SC_LUT] = "The colors stay as they are.|The colors of this table.",
    [S_H_SC_LUT_STR] = "How much of the color table is applied. 100% is all of it.",
    [S_H_SC_VIGNETTE] = "Darkens the corners of the 3D. The HUD is drawn over it.",
    [S_H_SC_GRAIN] = "Fine noise over the 3D, like photographic film. The HUD is drawn over it.",
    [S_C_SC_DYNRES] = "The resolution goes down in heavy moments, so that the race stays smooth.|Always the resolution you chose.",
    [S_H_SC_MORE] = "Strengths, position of the sun, sky, colors, lens and dynamic resolution.",
    [S_H_SC_MORE3D] = "The 3D built again: curves, relief, grass and marks; reflections and ray tracing.",
    [S_H_SC_BACK] = "Goes back to the first page of effects.",
    [S_C_AUD_SPATIAL] = "The console's own stereo.|The cars sound from the side where they are. In split screen each player has one half of the room.|Also ahead and behind. For headphones only.",
    [S_C_AUD_RT] = "Sound goes through everything.|Walls and hills muffle what is behind them.|Also the echoes of walls and the ring of tunnels.",
    [S_C_AUD_ENGINE] = "The engine's own processing: light.|Valve's, with a measured model of the head: heavier.",
    [S_C_AUD_RATE] = "The console's own rate, without conversion.|The one most sound cards use.|For high-end equipment: slightly heavier.",
    [S_C_AUD_CHANNELS] = "Two speakers, or headphones.|Five speakers and a subwoofer.|Seven speakers and a subwoofer.",
    [S_C_AUD_UPMIX] = "Music and voices come from every speaker.|Music and voices only from the front ones.",
    [S_C_AUD_INTERP] = "The soft sound of the console.|A brighter sound.",
    [S_H_PLAYER] = "Whose controller and keys are shown below.",
    [S_C_PLAYER] = "Port 1 of the console.|Port 2, for races with two players.",
    [S_C_DEVICE] = "No controller: only the keys below.|The first controller that is connected.|Always this controller.",
    [S_C_PORT2] = "The game sees a second controller: needed for two players.|The game only sees player 1.",
    [S_C_STICK_DPAD] = "The stick steers too.|Only the D-pad steers.",
    [S_H_DEFAULTS] = "Gives this player the original keys and buttons back.",
    [S_C_NATIVE] = "Faster, with the same result.|Only the game's original code: for comparing.",
    [S_C_GPU_TIMING] = "The pace of the console.|Drawing takes no time: the pace may change. For tests.",
    [S_C_OVERCLOCK] = "The speed of the console; more only with 60 fps.|Always the speed of the console.|Fewer slowdowns, but another pace.|Fewer still, and heavier for the computer.|The most: needs a fast processor.",
    [S_C_THREADS] = "As many as the processor limit allows.|One: the lightest and the slowest.|Two.|Four: good for most processors.|Eight.|Sixteen: only for processors with many cores.",
    [S_C_LOG_LEVEL] = "Only what failed.|Also what may cause problems.|Also what the engine is doing: good for a problem report.|Everything: large files, only for investigating.",
    [S_C_VERIFY] = "Finds a damaged disc image, but takes longer to start.|Starts right away.",
    [S_PHYS_PARTS] = "Collision checks", [S_PHYS_WHOLE] = "Original", [S_PHYS_FINE] = "Twice as often",
    [S_H_PHYS_PARTS] = "How often springs, walls and contact between cars are worked out. Twice as often, the cars move in parts of 1/60 s and bounce off walls more exactly; the handling changes a little. The emulated processor runs at 2x for it when its speed is automatic.",
    [S_C_PHYS_PARTS] = "As in the game: once per game frame.|In every part of 1/60 s, at any frame rate.",
    [S_LOST_TRUCK] = "Lost truck (number 3)",
    [S_H_LOST_TRUCK] = "The disc holds a complete truck, Jay Sauter's number 3, that the original game never shows. It takes the place of the truck you choose here, in the menus and in races.",
    [S_C_LOST_TRUCK] = "The six trucks of the original.|In the place of truck number 2.|In the place of truck number 6.|In the place of truck number 16.|In the place of truck number 24.|In the place of truck number 52.|In the place of truck number 86.",
    [S_LOST_LINES] = "Narrator's lost lines",
    [S_H_LOST_LINES] = "The narrator has lines for when the same car hits you again. They are on the disc, but a mistake in the original keeps them silent.",
    [S_C_LOST_LINES] = "The narrator complains when a car hits you again.|As in the original: never heard.",
    [S_C_PHYS_STEP] = "Chooses 30 or 60 Hz by the frame rate.|As on the console: the handling changes when the game slows down.|The same handling at every moment.|For the 60 fps mode; without it, 30 Hz is used.",
    [S_H_OPEN_USER] = "Opens the folder with the settings, the log, the memory cards and the screenshots.",
    [S_C_MODS] = "Loaded with the game.|Left out.",
    [S_H_QUIT] = "Closes the launcher. Changes that were not saved are lost.",
    [S_H_BTN_UP] = "Shows the folder that holds this one.",
    [S_H_BTN_CANCEL] = "Goes back without choosing a file.",
};

/* ===================================================================== en-GB */
static const char *const k_en_GB[S_COUNT] = {
    [S_COLOR] = "Colour depth", [S_H_COLOR] = "24-bit shading and blending instead of the console's 15-bit colours.",
    [S_H_DITHER] = "The console's dot pattern used to hide colour banding. Turn it off with 24-bit colour.",
    [S_FX_GRADE] = "Colour grading", [S_H_TONEMAP] = "Colour curve applied to the final picture.",
    [S_H_VSYNC] = "Synchronises the picture with the monitor to avoid tearing.",
    [S_H_INTERNAL_RES] = "Draws the 3D scene at a higher resolution. The game itself is not altered.",
    [S_C_COLOR] = "The console's 32,768 colours. Use it with dithering.|16.7 million colours: gradients without bands.",
    [S_C_DITHER] = "The console's dots, which hide the colour bands of 15-bit.|Clean areas: best with 24-bit.",
    [S_C_POSTFX] = "The picture as it is.|A tube television: curved, with lines and coloured dots.|Only the dark lines of a tube television.|Darker corners.|Slightly warmer and more vivid colours.|The fine noise of photographic film.|Makes the edges stand out.|Colour grading, grain and darker corners together.",
    [S_C_TONEMAP] = "The colours of the game.|Tones down the brightest parts gently.|More contrast, the look of today's films.|Soft bright parts and deeper shadows, like photographic film.",
    [S_H_SATURATION] = "The strength of the colours: 0% is black and white, 100% changes nothing.",
    [S_C_SC_AO] = "No extra shading.|Darkens corners and the places where things touch: light.|Also spreads the colour of what is around: heavier.",
    [S_H_SC_LUT] = "A colour table (.cube) from the scene folder of the user data changes the colours of the 3D.",
    [S_C_SC_LUT] = "The colours stay as they are.|The colours of this table.",
    [S_H_SC_LUT_STR] = "How much of the colour table is applied. 100% is all of it.",
    [S_H_SC_MORE] = "Strengths, position of the sun, sky, colours, lens and dynamic resolution.",
};

/* ===================================================================== en-CA */
static const char *const k_en_CA[S_COUNT] = {
    [S_COLOR] = "Colour depth", [S_H_COLOR] = "24-bit shading and blending instead of the console's 15-bit colours.",
    [S_H_DITHER] = "The console's dot pattern used to hide colour banding. Turn it off with 24-bit colour.",
    [S_FX_GRADE] = "Colour grading", [S_H_TONEMAP] = "Colour curve applied to the final picture.",
    [S_H_VSYNC] = "Synchronizes the picture with the monitor to avoid tearing.",
    [S_C_COLOR] = "The console's 32,768 colours. Use it with dithering.|16.7 million colours: gradients without bands.",
    [S_C_DITHER] = "The console's dots, which hide the colour bands of 15-bit.|Clean areas: best with 24-bit.",
    [S_C_POSTFX] = "The picture as it is.|A tube television: curved, with lines and coloured dots.|Only the dark lines of a tube television.|Darker corners.|Slightly warmer and more vivid colours.|The fine noise of photographic film.|Makes the edges stand out.|Colour grading, grain and darker corners together.",
    [S_C_TONEMAP] = "The colours of the game.|Tones down the brightest parts gently.|More contrast, the look of today's films.|Soft bright parts and deeper shadows, like photographic film.",
    [S_H_SATURATION] = "The strength of the colours: 0% is black and white, 100% changes nothing.",
    [S_C_SC_AO] = "No extra shading.|Darkens corners and the places where things touch: light.|Also spreads the colour of what is around: heavier.",
    [S_H_SC_LUT] = "A colour table (.cube) from the scene folder of the user data changes the colours of the 3D.",
    [S_C_SC_LUT] = "The colours stay as they are.|The colours of this table.",
    [S_H_SC_LUT_STR] = "How much of the colour table is applied. 100% is all of it.",
    [S_H_SC_MORE] = "Strengths, position of the sun, sky, colours, lens and dynamic resolution.",
};

#include "l10n_tables.inc"

/* ===================================================================== list */
static const l10n_lang k_langs[] = {
    { "en-US", "English (United States)", LT_LATIN, k_en_US, -1 },
    { "en-GB", "English (United Kingdom)", LT_LATIN, k_en_GB, 0 },
    { "en-CA", "English (Canada)", LT_LATIN, k_en_CA, 0 },
    { "pt-BR", "Português (Brasil)", LT_LATIN, k_pt_BR, 0 },
    { "pt-PT", "Português (Portugal)", LT_LATIN, k_pt_PT, 3 },
    { "es-ES", "Español (España)", LT_LATIN, k_es_ES, 0 },
    { "es-MX", "Español (México)", LT_LATIN, k_es_419, 5 },
    { "es-419", "Español (Latinoamérica)", LT_LATIN, k_es_419, 5 },
    { "es-AR", "Español (Argentina)", LT_LATIN, k_es_AR, 7 },
    { "es-US", "Español (Estados Unidos)", LT_LATIN, k_es_US, 7 },
    { "zh-Hans-CN", "简体中文（中国大陆）", LT_HANS, k_zh_Hans, 0 },
    { "zh-Hans-SG", "简体中文（新加坡）", LT_HANS, k_zh_SG, 10 },
    { "zh-Hant-TW", "繁體中文（台灣）", LT_HANT, k_zh_Hant, 0 },
    { "zh-Hant-HK", "繁體中文（香港）", LT_HANT_HK, k_zh_HK, 12 },
    { "zh-Hant-MO", "繁體中文（澳門）", LT_HANT_HK, k_zh_HK, 12 },
    { "ja-JP", "日本語", LT_JA, k_ja, 0 },
    { "ko-KR", "한국어", LT_KO, k_ko, 0 },
};

static const char *const catalog_keys[S_COUNT] = {
    [S_WINDOW_TITLE] = "S_WINDOW_TITLE",
    [S_SUBTITLE] = "S_SUBTITLE",
    [S_TAB_GENERAL] = "S_TAB_GENERAL",
    [S_TAB_GRAPHICS] = "S_TAB_GRAPHICS",
    [S_TAB_EFFECTS] = "S_TAB_EFFECTS",
    [S_TAB_CONTROLS] = "S_TAB_CONTROLS",
    [S_TAB_ADVANCED] = "S_TAB_ADVANCED",
    [S_BTN_PLAY] = "S_BTN_PLAY",
    [S_BTN_SAVE] = "S_BTN_SAVE",
    [S_BTN_QUIT] = "S_BTN_QUIT",
    [S_BTN_OPEN_GAMEDATA] = "S_BTN_OPEN_GAMEDATA",
    [S_BTN_RESCAN] = "S_BTN_RESCAN",
    [S_BTN_DEFAULTS] = "S_BTN_DEFAULTS",
    [S_BTN_OPEN_USER] = "S_BTN_OPEN_USER",
    [S_BTN_CANCEL] = "S_BTN_CANCEL",
    [S_BTN_UP] = "S_BTN_UP",
    [S_YES] = "S_YES",
    [S_NO] = "S_NO",
    [S_ON] = "S_ON",
    [S_OFF] = "S_OFF",
    [S_AUTO] = "S_AUTO",
    [S_NONE] = "S_NONE",
    [S_DISC] = "S_DISC",
    [S_DISC_AUTO] = "S_DISC_AUTO",
    [S_DISC_BROWSE] = "S_DISC_BROWSE",
    [S_DISPLAY] = "S_DISPLAY",
    [S_WINDOWED] = "S_WINDOWED",
    [S_FULLSCREEN] = "S_FULLSCREEN",
    [S_WINDOW_SIZE] = "S_WINDOW_SIZE",
    [S_FPS] = "S_FPS",
    [S_FPS_ORIGINAL] = "S_FPS_ORIGINAL",
    [S_FPS_30] = "S_FPS_30",
    [S_FPS_20] = "S_FPS_20",
    [S_FPS_60] = "S_FPS_60",
    [S_SHOW_FPS] = "S_SHOW_FPS",
    [S_GAME_LANG] = "S_GAME_LANG",
    [S_GAME_LANG_ORIGINAL] = "S_GAME_LANG_ORIGINAL",
    [S_UI_LANG] = "S_UI_LANG",
    [S_MEMCARD1] = "S_MEMCARD1",
    [S_MEMCARD2] = "S_MEMCARD2",
    [S_INSERTED] = "S_INSERTED",
    [S_EMPTY_SLOT] = "S_EMPTY_SLOT",
    [S_DISC_OK] = "S_DISC_OK",
    [S_DISC_OTHER] = "S_DISC_OTHER",
    [S_DISC_UNREADABLE] = "S_DISC_UNREADABLE",
    [S_STATUS_READY] = "S_STATUS_READY",
    [S_STATUS_NODISC] = "S_STATUS_NODISC",
    [S_STATUS_BAD] = "S_STATUS_BAD",
    [S_STATUS_SAVED] = "S_STATUS_SAVED",
    [S_STATUS_RUNNING] = "S_STATUS_RUNNING",
    [S_STATUS_ENGINE_ERR] = "S_STATUS_ENGINE_ERR",
    [S_STATUS_ENGINE_MISSING] = "S_STATUS_ENGINE_MISSING",
    [S_STATUS_FONT_MISSING] = "S_STATUS_FONT_MISSING",
    [S_STATUS_SAVE_FAILED] = "S_STATUS_SAVE_FAILED",
    [S_DLSS_MODEL] = "S_DLSS_MODEL",
    [S_DLSS_FG] = "S_DLSS_FG",
    [S_DLSS_QUALITY] = "S_DLSS_QUALITY",
    [S_DLSS_BALANCED] = "S_DLSS_BALANCED",
    [S_DLSS_PERFORMANCE] = "S_DLSS_PERFORMANCE",
    [S_DLSS_ULTRA] = "S_DLSS_ULTRA",
    [S_H_DLSS_MODEL] = "S_H_DLSS_MODEL",
    [S_FSR_SHARPNESS] = "S_FSR_SHARPNESS",
    [S_H_FSR] = "S_H_FSR",
    [S_H_FSR_SHARPNESS] = "S_H_FSR_SHARPNESS",
    [S_FSR_SHARPEST] = "S_FSR_SHARPEST",
    [S_FSR_DEFAULT] = "S_FSR_DEFAULT",
    [S_FSR_SOFTEST] = "S_FSR_SOFTEST",
    [S_FSR_NOT_ACTIVE] = "S_FSR_NOT_ACTIVE",
    [S_UP_NO_LIBRARY] = "S_UP_NO_LIBRARY",
    [S_UP_MISSING] = "S_UP_MISSING",
    [S_BY_UPSCALER] = "S_BY_UPSCALER",
    [S_H_BY_UPSCALER] = "S_H_BY_UPSCALER",
    [S_DLSS_MODEL_AUTO] = "S_DLSS_MODEL_AUTO",
    [S_UPSCALER] = "S_UPSCALER",
    [S_H_UPSCALER] = "S_H_UPSCALER",
    [S_UPSCALE_MODE] = "S_UPSCALE_MODE",
    [S_H_UPSCALE_MODE] = "S_H_UPSCALE_MODE",
    [S_UPSCALE_NATIVE] = "S_UPSCALE_NATIVE",
    [S_H_FG] = "S_H_FG",
    [S_UP_NOT_ACTIVE] = "S_UP_NOT_ACTIVE",
    [S_MSAA] = "S_MSAA",
    [S_H_MSAA] = "S_H_MSAA",
    [S_MSAA_NEEDS_GPU] = "S_MSAA_NEEDS_GPU",
    [S_GPU_DETECTED] = "S_GPU_DETECTED",
    [S_ANISO] = "S_ANISO",
    [S_H_ANISO] = "S_H_ANISO",
    [S_CAS] = "S_CAS",
    [S_CAS_STRENGTH] = "S_CAS_STRENGTH",
    [S_H_CAS] = "S_H_CAS",
    [S_CAS_FSR] = "S_CAS_FSR",
    [S_CAS_NOT_IN_BUILD] = "S_CAS_NOT_IN_BUILD",
    [S_FXAA] = "S_FXAA",
    [S_H_FXAA] = "S_H_FXAA",
    [S_RENDERER] = "S_RENDERER",
    [S_REN_SOFTWARE] = "S_REN_SOFTWARE",
    [S_VSYNC] = "S_VSYNC",
    [S_INTERNAL_RES] = "S_INTERNAL_RES",
    [S_RES_NATIVE] = "S_RES_NATIVE",
    [S_AA] = "S_AA",
    [S_COLOR] = "S_COLOR",
    [S_COLOR_15] = "S_COLOR_15",
    [S_COLOR_24] = "S_COLOR_24",
    [S_DITHER] = "S_DITHER",
    [S_TEXFILTER] = "S_TEXFILTER",
    [S_FILTER_NEAREST] = "S_FILTER_NEAREST",
    [S_FILTER_3D] = "S_FILTER_3D",
    [S_FILTER_ALL] = "S_FILTER_ALL",
    [S_SCALING] = "S_SCALING",
    [S_SCALE_INTEGER] = "S_SCALE_INTEGER",
    [S_SCALE_NEAREST] = "S_SCALE_NEAREST",
    [S_SCALE_BILINEAR] = "S_SCALE_BILINEAR",
    [S_SCALE_SHARP] = "S_SCALE_SHARP",
    [S_ASPECT] = "S_ASPECT",
    [S_ASPECT_STRETCH] = "S_ASPECT_STRETCH",
    [S_PGXP] = "S_PGXP",
    [S_WIDESCREEN] = "S_WIDESCREEN",
    [S_POSTFX] = "S_POSTFX",
    [S_FX_CRT] = "S_FX_CRT",
    [S_FX_SCANLINES] = "S_FX_SCANLINES",
    [S_FX_VIGNETTE] = "S_FX_VIGNETTE",
    [S_FX_GRADE] = "S_FX_GRADE",
    [S_FX_GRAIN] = "S_FX_GRAIN",
    [S_FX_SHARPEN] = "S_FX_SHARPEN",
    [S_FX_CINEMATIC] = "S_FX_CINEMATIC",
    [S_FX_STRENGTH] = "S_FX_STRENGTH",
    [S_TONEMAP] = "S_TONEMAP",
    [S_BRIGHTNESS] = "S_BRIGHTNESS",
    [S_CONTRAST] = "S_CONTRAST",
    [S_SATURATION] = "S_SATURATION",
    [S_GAMMA] = "S_GAMMA",
    [S_PREVIEW] = "S_PREVIEW",
    [S_PLAYER] = "S_PLAYER",
    [S_PLAYER1] = "S_PLAYER1",
    [S_PLAYER2] = "S_PLAYER2",
    [S_DEVICE] = "S_DEVICE",
    [S_DEV_KEYBOARD_ONLY] = "S_DEV_KEYBOARD_ONLY",
    [S_DEV_AUTO] = "S_DEV_AUTO",
    [S_DRV_SYSTEM] = "S_DRV_SYSTEM",
    [S_DRV_DIRECT] = "S_DRV_DIRECT",
    [S_DRV_NO_ACCESS] = "S_DRV_NO_ACCESS",
    [S_PORT2] = "S_PORT2",
    [S_STICK_DPAD] = "S_STICK_DPAD",
    [S_COL_BUTTON] = "S_COL_BUTTON",
    [S_COL_KEY] = "S_COL_KEY",
    [S_COL_PAD] = "S_COL_PAD",
    [S_PS_UP] = "S_PS_UP",
    [S_PS_DOWN] = "S_PS_DOWN",
    [S_PS_LEFT] = "S_PS_LEFT",
    [S_PS_RIGHT] = "S_PS_RIGHT",
    [S_PS_CROSS] = "S_PS_CROSS",
    [S_PS_CIRCLE] = "S_PS_CIRCLE",
    [S_PS_SQUARE] = "S_PS_SQUARE",
    [S_PS_TRIANGLE] = "S_PS_TRIANGLE",
    [S_PS_L1] = "S_PS_L1",
    [S_PS_R1] = "S_PS_R1",
    [S_PS_L2] = "S_PS_L2",
    [S_PS_R2] = "S_PS_R2",
    [S_PS_START] = "S_PS_START",
    [S_PS_SELECT] = "S_PS_SELECT",
    [S_PRESS_KEY] = "S_PRESS_KEY",
    [S_PRESS_BUTTON] = "S_PRESS_BUTTON",
    [S_NOT_SET] = "S_NOT_SET",
    [S_DEFAULT] = "S_DEFAULT",
    [S_NO_DEVICE_OPEN] = "S_NO_DEVICE_OPEN",
    [S_NATIVE] = "S_NATIVE",
    [S_GPU_TIMING] = "S_GPU_TIMING",
    [S_OVERCLOCK] = "S_OVERCLOCK",
    [S_OC_CONSOLE] = "S_OC_CONSOLE",
    [S_THREADS] = "S_THREADS",
    [S_LOG_LEVEL] = "S_LOG_LEVEL",
    [S_LOG_ERRORS] = "S_LOG_ERRORS",
    [S_LOG_WARNINGS] = "S_LOG_WARNINGS",
    [S_LOG_INFO] = "S_LOG_INFO",
    [S_LOG_DEBUG] = "S_LOG_DEBUG",
    [S_VERIFY_DISC] = "S_VERIFY_DISC",
    [S_FOLDERS] = "S_FOLDERS",
    [S_H_MODS] = "S_H_MODS",
    [S_TAB_AUDIO] = "S_TAB_AUDIO",
    [S_AUD_SPATIAL] = "S_AUD_SPATIAL",
    [S_AUD_SPEAKERS] = "S_AUD_SPEAKERS",
    [S_AUD_HEADPHONES] = "S_AUD_HEADPHONES",
    [S_H_AUD_SPATIAL] = "S_H_AUD_SPATIAL",
    [S_AUD_RT] = "S_AUD_RT",
    [S_AUD_OCCLUSION] = "S_AUD_OCCLUSION",
    [S_AUD_RT_FULL] = "S_AUD_RT_FULL",
    [S_H_AUD_RT] = "S_H_AUD_RT",
    [S_AUD_ENGINE] = "S_AUD_ENGINE",
    [S_H_AUD_ENGINE] = "S_H_AUD_ENGINE",
    [S_AUD_RATE] = "S_AUD_RATE",
    [S_H_AUD_RATE] = "S_H_AUD_RATE",
    [S_AUD_CHANNELS] = "S_AUD_CHANNELS",
    [S_AUD_STEREO] = "S_AUD_STEREO",
    [S_H_AUD_CHANNELS] = "S_H_AUD_CHANNELS",
    [S_AUD_UPMIX] = "S_AUD_UPMIX",
    [S_H_AUD_UPMIX] = "S_H_AUD_UPMIX",
    [S_AUD_INTERP] = "S_AUD_INTERP",
    [S_AUD_GAUSS] = "S_AUD_GAUSS",
    [S_AUD_CUBIC] = "S_AUD_CUBIC",
    [S_H_AUD_INTERP] = "S_H_AUD_INTERP",
    [S_AUD_GAME_REVERB] = "S_AUD_GAME_REVERB",
    [S_H_AUD_GAME_REVERB] = "S_H_AUD_GAME_REVERB",
    [S_AUD_RT_REVERB] = "S_AUD_RT_REVERB",
    [S_H_AUD_RT_REVERB] = "S_H_AUD_RT_REVERB",
    [S_PHYS_STEP] = "S_PHYS_STEP",
    [S_PHYS_ORIGINAL] = "S_PHYS_ORIGINAL",
    [S_PHYS_30] = "S_PHYS_30",
    [S_PHYS_60] = "S_PHYS_60",
    [S_PHYS_PARTS] = "S_PHYS_PARTS",
    [S_PHYS_WHOLE] = "S_PHYS_WHOLE",
    [S_PHYS_FINE] = "S_PHYS_FINE",
    [S_H_PHYS_PARTS] = "S_H_PHYS_PARTS",
    [S_C_PHYS_PARTS] = "S_C_PHYS_PARTS",
    [S_LOST_TRUCK] = "S_LOST_TRUCK",
    [S_H_LOST_TRUCK] = "S_H_LOST_TRUCK",
    [S_C_LOST_TRUCK] = "S_C_LOST_TRUCK",
    [S_LOST_LINES] = "S_LOST_LINES",
    [S_H_LOST_LINES] = "S_H_LOST_LINES",
    [S_C_LOST_LINES] = "S_C_LOST_LINES",
    [S_BROWSE_TITLE] = "S_BROWSE_TITLE",
    [S_BROWSE_HINT] = "S_BROWSE_HINT",
    [S_H_DISC] = "S_H_DISC",
    [S_H_DISPLAY] = "S_H_DISPLAY",
    [S_H_WINDOW_SIZE] = "S_H_WINDOW_SIZE",
    [S_H_FPS] = "S_H_FPS",
    [S_H_SHOW_FPS] = "S_H_SHOW_FPS",
    [S_H_GAME_LANG] = "S_H_GAME_LANG",
    [S_H_UI_LANG] = "S_H_UI_LANG",
    [S_H_MEMCARD] = "S_H_MEMCARD",
    [S_H_RENDERER] = "S_H_RENDERER",
    [S_H_VSYNC] = "S_H_VSYNC",
    [S_H_INTERNAL_RES] = "S_H_INTERNAL_RES",
    [S_H_AA] = "S_H_AA",
    [S_H_COLOR] = "S_H_COLOR",
    [S_H_DITHER] = "S_H_DITHER",
    [S_H_TEXFILTER] = "S_H_TEXFILTER",
    [S_H_SCALING] = "S_H_SCALING",
    [S_H_ASPECT] = "S_H_ASPECT",
    [S_H_PGXP] = "S_H_PGXP",
    [S_H_WIDESCREEN] = "S_H_WIDESCREEN",
    [S_H_POSTFX] = "S_H_POSTFX",
    [S_H_FX_STRENGTH] = "S_H_FX_STRENGTH",
    [S_H_TONEMAP] = "S_H_TONEMAP",
    [S_H_DEVICE] = "S_H_DEVICE",
    [S_H_PORT2] = "S_H_PORT2",
    [S_H_STICK_DPAD] = "S_H_STICK_DPAD",
    [S_H_BINDING] = "S_H_BINDING",
    [S_H_NATIVE] = "S_H_NATIVE",
    [S_H_GPU_TIMING] = "S_H_GPU_TIMING",
    [S_H_OVERCLOCK] = "S_H_OVERCLOCK",
    [S_H_THREADS] = "S_H_THREADS",
    [S_H_LOG_LEVEL] = "S_H_LOG_LEVEL",
    [S_H_VERIFY] = "S_H_VERIFY",
    [S_H_PHYS_STEP] = "S_H_PHYS_STEP",
    [S_H_PLAY] = "S_H_PLAY",
    [S_H_SAVE] = "S_H_SAVE",
    [S_TAB_SCENE] = "S_TAB_SCENE",
    [S_SC_PRESET] = "S_SC_PRESET",
    [S_SC_CUSTOM] = "S_SC_CUSTOM",
    [S_SC_LOW] = "S_SC_LOW",
    [S_SC_MEDIUM] = "S_SC_MEDIUM",
    [S_SC_HIGH] = "S_SC_HIGH",
    [S_SC_ULTRA] = "S_SC_ULTRA",
    [S_H_SC_PRESET] = "S_H_SC_PRESET",
    [S_SC_AO] = "S_SC_AO",
    [S_SC_SSAO] = "S_SC_SSAO",
    [S_SC_SSGI] = "S_SC_SSGI",
    [S_H_SC_AO] = "S_H_SC_AO",
    [S_SC_SHADOWS] = "S_SC_SHADOWS",
    [S_SC_SH_HARD] = "S_SC_SH_HARD",
    [S_SC_SH_SOFT] = "S_SC_SH_SOFT",
    [S_SC_SH_PCSS] = "S_SC_SH_PCSS",
    [S_H_SC_SHADOWS] = "S_H_SC_SHADOWS",
    [S_SC_CONTACT] = "S_SC_CONTACT",
    [S_H_SC_CONTACT] = "S_H_SC_CONTACT",
    [S_SC_BAKED] = "S_SC_BAKED",
    [S_H_SC_BAKED] = "S_H_SC_BAKED",
    [S_SC_MATERIALS] = "S_SC_MATERIALS",
    [S_H_SC_MATERIALS] = "S_H_SC_MATERIALS",
    [S_SC_REFLECT] = "S_SC_REFLECT",
    [S_H_SC_REFLECT] = "S_H_SC_REFLECT",
    [S_SC_FOG] = "S_SC_FOG",
    [S_H_SC_FOG] = "S_H_SC_FOG",
    [S_SC_SHAFTS] = "S_SC_SHAFTS",
    [S_H_SC_SHAFTS] = "S_H_SC_SHAFTS",
    [S_SC_GODRAYS] = "S_SC_GODRAYS",
    [S_H_SC_GODRAYS] = "S_H_SC_GODRAYS",
    [S_SC_CLOUDS] = "S_SC_CLOUDS",
    [S_H_SC_CLOUDS] = "S_H_SC_CLOUDS",
    [S_SC_WEATHER] = "S_SC_WEATHER",
    [S_SC_CLEAR] = "S_SC_CLEAR",
    [S_SC_RAIN] = "S_SC_RAIN",
    [S_SC_SNOW] = "S_SC_SNOW",
    [S_SC_WX_AMOUNT] = "S_SC_WX_AMOUNT",
    [S_H_SC_WEATHER] = "S_H_SC_WEATHER",
    [S_SC_BLOOM] = "S_SC_BLOOM",
    [S_H_SC_BLOOM] = "S_H_SC_BLOOM",
    [S_SC_FLARE] = "S_SC_FLARE",
    [S_H_SC_FLARE] = "S_H_SC_FLARE",
    [S_SC_MBLUR] = "S_SC_MBLUR",
    [S_H_SC_MBLUR] = "S_H_SC_MBLUR",
    [S_SC_DOF] = "S_SC_DOF",
    [S_H_SC_DOF] = "S_H_SC_DOF",
    [S_SC_EDGES] = "S_SC_EDGES",
    [S_SC_TAA] = "S_SC_TAA",
    [S_SC_TSR] = "S_SC_TSR",
    [S_H_SC_EDGES] = "S_H_SC_EDGES",
    [S_SC_EXPOSURE] = "S_SC_EXPOSURE",
    [S_H_SC_EXPOSURE] = "S_H_SC_EXPOSURE",
    [S_SC_MORE] = "S_SC_MORE",
    [S_SC_BACK] = "S_SC_BACK",
    [S_SC_AO_STR] = "S_SC_AO_STR",
    [S_SC_SH_STR] = "S_SC_SH_STR",
    [S_SC_SUN_AZ] = "S_SC_SUN_AZ",
    [S_SC_SUN_EL] = "S_SC_SUN_EL",
    [S_SC_SKY] = "S_SC_SKY",
    [S_SC_LUT] = "S_SC_LUT",
    [S_SC_LUT_STR] = "S_SC_LUT_STR",
    [S_SC_WX_SOUND] = "S_SC_WX_SOUND",
    [S_H_SC_WX_SOUND] = "S_H_SC_WX_SOUND",
    [S_SC_DIRT] = "S_SC_DIRT",
    [S_H_SC_DIRT] = "S_H_SC_DIRT",
    [S_SC_CHROMA] = "S_SC_CHROMA",
    [S_H_SC_CHROMA] = "S_H_SC_CHROMA",
    [S_SC_VIGNETTE] = "S_SC_VIGNETTE",
    [S_SC_GRAIN] = "S_SC_GRAIN",
    [S_SC_HAZE] = "S_SC_HAZE",
    [S_H_SC_HAZE] = "S_H_SC_HAZE",
    [S_SC_SHAKE] = "S_SC_SHAKE",
    [S_H_SC_SHAKE] = "S_H_SC_SHAKE",
    [S_SC_MORE3D] = "S_SC_MORE3D",
    [S_SC_ORIGINAL] = "S_SC_ORIGINAL",
    [S_SC_DEPTH] = "S_SC_DEPTH",
    [S_H_SC_DEPTH] = "S_H_SC_DEPTH",
    [S_SC_MODELS] = "S_SC_MODELS",
    [S_SC_SMOOTH] = "S_SC_SMOOTH",
    [S_H_SC_MODELS] = "S_H_SC_MODELS",
    [S_SC_TERRAIN] = "S_SC_TERRAIN",
    [S_SC_RELIEF] = "S_SC_RELIEF",
    [S_H_SC_TERRAIN] = "S_H_SC_TERRAIN",
    [S_SC_DISTANCE] = "S_SC_DISTANCE",
    [S_H_SC_DISTANCE] = "S_H_SC_DISTANCE",
    [S_SC_GRASS] = "S_SC_GRASS",
    [S_H_SC_GRASS] = "S_H_SC_GRASS",
    [S_SC_DECALS] = "S_SC_DECALS",
    [S_SC_DC_MARKS] = "S_SC_DC_MARKS",
    [S_SC_DC_FULL] = "S_SC_DC_FULL",
    [S_H_SC_DECALS] = "S_H_SC_DECALS",
    [S_SC_PROBES] = "S_SC_PROBES",
    [S_H_SC_PROBES] = "S_H_SC_PROBES",
    [S_SC_RT_REFL] = "S_SC_RT_REFL",
    [S_SC_RT_SHADOW] = "S_SC_RT_SHADOW",
    [S_SC_RT_LIGHT] = "S_SC_RT_LIGHT",
    [S_H_SC_RT] = "S_H_SC_RT",
    [S_SC_RT_QUALITY] = "S_SC_RT_QUALITY",
    [S_H_SC_RT_QUALITY] = "S_H_SC_RT_QUALITY",
    [S_SC_RT_DXR] = "S_SC_RT_DXR",
    [S_H_SC_RT_DXR] = "S_H_SC_RT_DXR",
    [S_SC_DYNRES] = "S_SC_DYNRES",
    [S_H_SC_DYNRES] = "S_H_SC_DYNRES",
    [S_SC_NEEDS_GPU] = "S_SC_NEEDS_GPU",
    [S_C_DISC] = "S_C_DISC",
    [S_H_GAMEDATA] = "S_H_GAMEDATA",
    [S_H_RESCAN] = "S_H_RESCAN",
    [S_C_DISPLAY] = "S_C_DISPLAY",
    [S_C_WINDOW_SIZE] = "S_C_WINDOW_SIZE",
    [S_C_FPS] = "S_C_FPS",
    [S_C_SHOW_FPS] = "S_C_SHOW_FPS",
    [S_CPU_LIMIT] = "S_CPU_LIMIT",
    [S_GPU_LIMIT] = "S_GPU_LIMIT",
    [S_NO_LIMIT] = "S_NO_LIMIT",
    [S_LIMIT_75] = "S_LIMIT_75",
    [S_LIMIT_50] = "S_LIMIT_50",
    [S_LIMIT_25] = "S_LIMIT_25",
    [S_H_CPU_LIMIT] = "S_H_CPU_LIMIT",
    [S_C_CPU_LIMIT] = "S_C_CPU_LIMIT",
    [S_H_GPU_LIMIT] = "S_H_GPU_LIMIT",
    [S_C_GPU_LIMIT] = "S_C_GPU_LIMIT",
    [S_C_GAME_LANG] = "S_C_GAME_LANG",
    [S_C_MEMCARD] = "S_C_MEMCARD",
    [S_C_RENDERER] = "S_C_RENDERER",
    [S_C_VSYNC] = "S_C_VSYNC",
    [S_C_RES] = "S_C_RES",
    [S_C_AA] = "S_C_AA",
    [S_C_MSAA] = "S_C_MSAA",
    [S_C_FXAA] = "S_C_FXAA",
    [S_C_COLOR] = "S_C_COLOR",
    [S_C_DITHER] = "S_C_DITHER",
    [S_C_TEXFILTER] = "S_C_TEXFILTER",
    [S_C_SCALING] = "S_C_SCALING",
    [S_C_ASPECT] = "S_C_ASPECT",
    [S_C_PGXP] = "S_C_PGXP",
    [S_C_WIDESCREEN] = "S_C_WIDESCREEN",
    [S_C_ANISO] = "S_C_ANISO",
    [S_C_FSR_SHARPNESS] = "S_C_FSR_SHARPNESS",
    [S_C_UPSCALER] = "S_C_UPSCALER",
    [S_C_UPSCALE_MODE] = "S_C_UPSCALE_MODE",
    [S_C_FG] = "S_C_FG",
    [S_C_DLSS_MODEL] = "S_C_DLSS_MODEL",
    [S_C_POSTFX] = "S_C_POSTFX",
    [S_C_TONEMAP] = "S_C_TONEMAP",
    [S_H_BRIGHTNESS] = "S_H_BRIGHTNESS",
    [S_H_CONTRAST] = "S_H_CONTRAST",
    [S_H_SATURATION] = "S_H_SATURATION",
    [S_H_GAMMA] = "S_H_GAMMA",
    [S_C_CAS] = "S_C_CAS",
    [S_H_CAS_STRENGTH] = "S_H_CAS_STRENGTH",
    [S_C_SC_PRESET] = "S_C_SC_PRESET",
    [S_C_SC_AO] = "S_C_SC_AO",
    [S_C_SC_SHADOWS] = "S_C_SC_SHADOWS",
    [S_C_SC_CONTACT] = "S_C_SC_CONTACT",
    [S_C_SC_BAKED] = "S_C_SC_BAKED",
    [S_C_SC_MATERIALS] = "S_C_SC_MATERIALS",
    [S_C_SC_REFLECT] = "S_C_SC_REFLECT",
    [S_C_SC_SHAFTS] = "S_C_SC_SHAFTS",
    [S_C_SC_GODRAYS] = "S_C_SC_GODRAYS",
    [S_C_SC_WEATHER] = "S_C_SC_WEATHER",
    [S_H_SC_WX_AMOUNT] = "S_H_SC_WX_AMOUNT",
    [S_C_SC_EDGES] = "S_C_SC_EDGES",
    [S_C_SC_EXPOSURE] = "S_C_SC_EXPOSURE",
    [S_C_SC_DEPTH] = "S_C_SC_DEPTH",
    [S_C_SC_MODELS] = "S_C_SC_MODELS",
    [S_C_SC_TERRAIN] = "S_C_SC_TERRAIN",
    [S_C_SC_DECALS] = "S_C_SC_DECALS",
    [S_C_SC_PROBES] = "S_C_SC_PROBES",
    [S_C_SC_RT_REFL] = "S_C_SC_RT_REFL",
    [S_C_SC_RT_SHADOW] = "S_C_SC_RT_SHADOW",
    [S_C_SC_RT_LIGHT] = "S_C_SC_RT_LIGHT",
    [S_C_SC_RT_QUALITY] = "S_C_SC_RT_QUALITY",
    [S_C_SC_RT_DXR] = "S_C_SC_RT_DXR",
    [S_H_SC_AO_STR] = "S_H_SC_AO_STR",
    [S_H_SC_SH_STR] = "S_H_SC_SH_STR",
    [S_H_SC_SUN_AZ] = "S_H_SC_SUN_AZ",
    [S_H_SC_SUN_EL] = "S_H_SC_SUN_EL",
    [S_C_SC_WX_SOUND] = "S_C_SC_WX_SOUND",
    [S_H_SC_SKY] = "S_H_SC_SKY",
    [S_C_SC_SKY] = "S_C_SC_SKY",
    [S_H_SC_LUT] = "S_H_SC_LUT",
    [S_C_SC_LUT] = "S_C_SC_LUT",
    [S_H_SC_LUT_STR] = "S_H_SC_LUT_STR",
    [S_H_SC_VIGNETTE] = "S_H_SC_VIGNETTE",
    [S_H_SC_GRAIN] = "S_H_SC_GRAIN",
    [S_C_SC_DYNRES] = "S_C_SC_DYNRES",
    [S_H_SC_MORE] = "S_H_SC_MORE",
    [S_H_SC_MORE3D] = "S_H_SC_MORE3D",
    [S_H_SC_BACK] = "S_H_SC_BACK",
    [S_C_AUD_SPATIAL] = "S_C_AUD_SPATIAL",
    [S_C_AUD_RT] = "S_C_AUD_RT",
    [S_C_AUD_ENGINE] = "S_C_AUD_ENGINE",
    [S_C_AUD_RATE] = "S_C_AUD_RATE",
    [S_C_AUD_CHANNELS] = "S_C_AUD_CHANNELS",
    [S_C_AUD_UPMIX] = "S_C_AUD_UPMIX",
    [S_C_AUD_INTERP] = "S_C_AUD_INTERP",
    [S_H_PLAYER] = "S_H_PLAYER",
    [S_C_PLAYER] = "S_C_PLAYER",
    [S_C_DEVICE] = "S_C_DEVICE",
    [S_C_PORT2] = "S_C_PORT2",
    [S_C_STICK_DPAD] = "S_C_STICK_DPAD",
    [S_H_DEFAULTS] = "S_H_DEFAULTS",
    [S_C_NATIVE] = "S_C_NATIVE",
    [S_C_GPU_TIMING] = "S_C_GPU_TIMING",
    [S_C_OVERCLOCK] = "S_C_OVERCLOCK",
    [S_C_THREADS] = "S_C_THREADS",
    [S_C_LOG_LEVEL] = "S_C_LOG_LEVEL",
    [S_C_VERIFY] = "S_C_VERIFY",
    [S_C_PHYS_STEP] = "S_C_PHYS_STEP",
    [S_H_OPEN_USER] = "S_H_OPEN_USER",
    [S_C_MODS] = "S_C_MODS",
    [S_H_QUIT] = "S_H_QUIT",
    [S_H_BTN_UP] = "S_H_BTN_UP",
    [S_H_BTN_CANCEL] = "S_H_BTN_CANCEL",
};

#define CATALOG_LANGS (sizeof(k_langs) / sizeof(k_langs[0]))
static char *catalogs[CATALOG_LANGS][S_COUNT];
static bool catalog_loaded[CATALOG_LANGS];

static bool catalog_utf8(const unsigned char *s)
{
    while (*s) {
        unsigned cp, min;
        int n, j;
        if (*s < 0x80) { if (*s < 32 && *s != '\t') return false; s++; continue; }
        if (*s >= 0xC2 && *s <= 0xDF) { n = 2; min = 0x80; cp = *s & 31; }
        else if (*s >= 0xE0 && *s <= 0xEF) { n = 3; min = 0x800; cp = *s & 15; }
        else if (*s >= 0xF0 && *s <= 0xF4) { n = 4; min = 0x10000; cp = *s & 7; }
        else return false;
        for (j = 1; j < n; j++) { if ((s[j] & 0xC0) != 0x80) return false; cp = (cp << 6) | (s[j] & 63); }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        s += n;
    }
    return true;
}

static bool catalog_format(const char *base, const char *value)
{
    for (;;) {
        base = strchr(base, '%'); value = strchr(value, '%');
        if (!base || !value) return base == NULL && value == NULL;
        if (!base[1] || !value[1] || !strchr("sd%", value[1]) || base[1] != value[1]) return false;
        base += 2; value += 2;
    }
}

static bool parse_catalog(int lang, u8 *data, long size);

bool l10n_load_catalog(int lang, const char *path)
{
    u8 *data;
    long size;
    if (lang < 0 || (size_t)lang >= CATALOG_LANGS || catalog_loaded[lang]) return false;
    size = nr_read_file_limited(path, &data, 256u * 1024u);
    if (size < 0) return false;
    return parse_catalog(lang, data, size);
}

/* parses (and frees) the bytes of a catalog file */
static bool parse_catalog(int lang, u8 *data, long size)
{
    char *line, *next;
    bool seen[S_COUNT] = {false}, any = false;
    if (memchr(data, 0, (size_t)size)) { free(data); return false; }
    line = (char *)data;
    if (size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) line += 3;
    for (; line && *line; line = next) {
        char *eq, *end, *value;
        int id;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        end = line + strlen(line);
        while (end > line && isspace((unsigned char)end[-1])) *--end = 0;
        if (!*line || *line == ';' || *line == '#' || strcmp(line, "[strings]") == 0) continue;
        eq = strchr(line, '=');
        if (!eq) { NR_WARN("l10n", "invalid catalog line ignored"); continue; }
        *eq = 0;
        end = eq;
        while (end > line && isspace((unsigned char)end[-1])) *--end = 0;
        value = eq+1;
        while (*value == ' ' || *value == '\t') value++;
        for (id = 0; id < S_COUNT; id++) if (strcmp(line, catalog_keys[id]) == 0) break;
        if (id == S_COUNT || seen[id] || strlen(value) > 4096 || !catalog_utf8((unsigned char *)value) ||
            !catalog_format(k_en_US[id] ? k_en_US[id] : "", value)) {
            NR_WARN("l10n", "unknown, duplicate or invalid catalog entry ignored"); continue;
        }
        seen[id] = true;
        catalogs[lang][id] = (char *)malloc(strlen(value)+1);
        if (!catalogs[lang][id]) { NR_ERR("l10n", "catalog allocation failed"); break; }
        strcpy(catalogs[lang][id], value);
        any = true;
    }
    free(data);
    catalog_loaded[lang] = true;
    return any;
}

static void load_catalog_for(int lang)
{
    const char *bases[4];
    char rel[128], path[2048];
    int i;
    if (catalog_loaded[lang]) return;
    bases[0] = "."; bases[1] = nr_data_dir(); bases[2] = nr_exe_folder(); bases[3] = nr_share_dir();
    snprintf(rel, sizeof(rel), "mods/Language/%s/launcher.ini", k_langs[lang].code);
    for (i = 0; i < 4; i++) {
        u8 *data;
        long size;
        nr_path_join(path, sizeof(path), bases[i], rel);
        if (!nr_file_exists(path)) continue;
        /* read through nr_read_file_under: the path check and the read cannot
         * be separated by a link swapped into mods/ */
        size = nr_read_file_under(bases[i], rel, &data, 256u * 1024u);
        if (size < 0) continue;   /* refused (unsafe path) or unreadable: next folder */
        parse_catalog(lang, data, size);
        break;
    }
    catalog_loaded[lang] = true;
}

static int g_cur;

int l10n_count(void) { return (int)(sizeof(k_langs) / sizeof(k_langs[0])); }
const l10n_lang *l10n_get(int i) { return (i >= 0 && i < l10n_count()) ? &k_langs[i] : &k_langs[0]; }

int l10n_find(const char *code)
{
    int i;
    if (!code) return -1;
    for (i = 0; i < l10n_count(); i++) if (nr_strcasecmp(k_langs[i].code, code) == 0) return i;
    return -1;
}

/* index of a language by code (0 = en-US if the table no longer has it) */
static int lang_index(const char *code)
{
    int i = l10n_find(code);
    return i < 0 ? 0 : i;
}

int l10n_match_locale(const char *lang, const char *country)
{
    char c[3] = { 0, 0, 0 };
    if (!lang || !*lang) return 0;
    if (country) { c[0] = (char)(country[0] & ~0x20); if (country[0]) c[1] = (char)(country[1] & ~0x20); }
#define IS(x) (nr_strcasecmp(lang, x) == 0)
#define CC(x) (strcmp(c, x) == 0)
    if (IS("en")) return lang_index(CC("GB") || CC("IE") || CC("AU") || CC("NZ") ? "en-GB" : CC("CA") ? "en-CA" : "en-US");
    if (IS("pt")) return lang_index(CC("BR") || !c[0] ? "pt-BR" : "pt-PT");
    if (IS("es")) {
        if (CC("ES") || !c[0]) return lang_index("es-ES");
        if (CC("MX")) return lang_index("es-MX");
        if (CC("AR") || CC("UY") || CC("PY")) return lang_index("es-AR");
        if (CC("US")) return lang_index("es-US");
        return lang_index("es-419");
    }
    if (IS("zh")) {
        if (CC("TW")) return lang_index("zh-Hant-TW");
        if (CC("HK")) return lang_index("zh-Hant-HK");
        if (CC("MO")) return lang_index("zh-Hant-MO");
        if (CC("SG")) return lang_index("zh-Hans-SG");
        return lang_index("zh-Hans-CN");
    }
    if (IS("ja")) return lang_index("ja-JP");
    if (IS("ko")) return lang_index("ko-KR");
#undef IS
#undef CC
    return 0;
}

void l10n_set(int i)
{
    int l;
    g_cur = (i >= 0 && i < l10n_count()) ? i : 0;
    for (l = g_cur; l >= 0; l = k_langs[l].parent) load_catalog_for(l);
}
int l10n_current(void) { return g_cur; }

const char *T(int id)
{
    int l = g_cur;
    if (id < 0 || id >= S_COUNT) return "";
    while (l >= 0) {
        const char *s = catalogs[l][id] ? catalogs[l][id] : k_langs[l].table[id];
        if (s) return s;
        l = k_langs[l].parent;
    }
    return k_en_US[id] ? k_en_US[id] : "";
}

void l10n_fill(char *out, size_t n, int id, const char *a, const char *b)
{
    const char *s = T(id), *with[2];
    size_t at = 0;
    int k = 0;
    if (!n) return;
    with[0] = a ? a : ""; with[1] = b ? b : "";
    for (; *s && at + 1 < n; s++) {
        if (*s == '%' && (s[1] == 's' || s[1] == 'd')) {
            const char *w = k < 2 ? with[k++] : "";
            while (*w && at + 1 < n) out[at++] = *w++;
            s++;
        } else {
            if (*s == '%' && s[1] == '%') s++;
            out[at++] = *s;
        }
    }
    out[at] = 0;
}
