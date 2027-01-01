// SDL2 display and input for the original indexed framebuffer.
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "hu_stuff.h"
#include "i_system.h"
#include "i_sound.h"
#include "i_video.h"
#include "m_argv.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"

#include <SDL.h>

extern int usemouse;
extern boolean message_dontfuckwithme;
static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static Uint32 colors[256];
static Uint32 pixels[SCREENWIDTH * SCREENHEIGHT];
static int mouse_enabled;
static int mouse_buttons;

void I_InitGraphics(void)
{
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0)
        I_Error("SDL video: %s", SDL_GetError());

    window = SDL_CreateWindow("DOOM", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              960, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window)
        I_Error("SDL window: %s", SDL_GetError());

    renderer = SDL_CreateRenderer(window, -1, 0);
    // The original 320x200 display used non-square pixels on a 4:3 monitor.
    if (!renderer || SDL_RenderSetLogicalSize(renderer, 320, 240) < 0)
        I_Error("SDL renderer: %s", SDL_GetError());
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_STREAMING, SCREENWIDTH, SCREENHEIGHT);
    if (!texture)
        I_Error("SDL texture: %s", SDL_GetError());

    I_SetPalette(W_CacheLumpName("PLAYPAL", PU_CACHE));
    mouse_enabled = usemouse && !M_CheckParm("-nomouse");
    mouse_buttons = 0;
    if (mouse_enabled && SDL_SetRelativeMouseMode(SDL_TRUE) < 0)
        SDL_Log("Relative mouse unavailable: %s", SDL_GetError());
}

void I_ShutdownGraphics(void)
{
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    texture = NULL;
    renderer = NULL;
    window = NULL;
    SDL_Quit();
}

void I_SetPalette(byte *palette)
{
    const byte *gamma = gammatable[usegamma >= 0 && usegamma < 5 ? usegamma : 0];
    for (int i = 0; i < 256; ++i, palette += 3)
        colors[i] = 0xff000000u | (gamma[palette[0]] << 16)
                    | (gamma[palette[1]] << 8) | gamma[palette[2]];
}

void I_FinishUpdate(void)
{
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        pixels[i] = colors[screens[0][i]];
    if (SDL_UpdateTexture(texture, NULL, pixels, SCREENWIDTH * sizeof(*pixels)) < 0
        || SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer, texture, NULL, NULL) < 0)
        I_Error("SDL display: %s", SDL_GetError());
    SDL_RenderPresent(renderer);
}

void I_ReadScreen(byte *scr)
{
    memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

void I_StartFrame(void) {}
void I_UpdateNoBlit(void) {}

static int DoomKey(SDL_Keycode key)
{
    if (key >= SDLK_F1 && key <= SDLK_F10)
        return KEY_F1 + key - SDLK_F1;
    switch (key)
    {
        case SDLK_F11: return KEY_F11;
        case SDLK_F12: return KEY_F12;
        case SDLK_LEFT: return KEY_LEFTARROW;
        case SDLK_RIGHT: return KEY_RIGHTARROW;
        case SDLK_UP: return KEY_UPARROW;
        case SDLK_DOWN: return KEY_DOWNARROW;
        case SDLK_LSHIFT: case SDLK_RSHIFT: return KEY_RSHIFT;
        case SDLK_LCTRL: case SDLK_RCTRL: return KEY_RCTRL;
        case SDLK_LALT: case SDLK_RALT: return KEY_RALT;
        case SDLK_BACKSPACE: case SDLK_DELETE: return KEY_BACKSPACE;
        case SDLK_PAUSE: return KEY_PAUSE;
        case SDLK_KP_ENTER: return KEY_ENTER;
        case SDLK_KP_EQUALS: return KEY_EQUALS;
        case SDLK_KP_MINUS: return KEY_MINUS;
        default: return key > 0 && key < 128 ? key : 0;
    }
}

void I_StartTic(void)
{
    SDL_Event input;
    event_t mouse = {ev_mouse, 0, 0, 0};
    int mouse_changed = 0;
    while (SDL_PollEvent(&input))
    {
        switch (input.type)
        {
            case SDL_QUIT:
                I_Quit();
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                if (input.key.keysym.sym == SDLK_BACKQUOTE && gamestate == GS_LEVEL
                    && !menuactive && !chat_on && !demoplayback && I_MusicEnabled())
                {
                    if (input.type == SDL_KEYDOWN && !input.key.repeat
                        && !(input.key.keysym.mod & (KMOD_GUI | KMOD_ALT)))
                    {
                        players[consoleplayer].message = I_CycleMusicMode();
                        message_dontfuckwithme = true;
                    }
                    break;
                }
                event_t key = {input.type == SDL_KEYDOWN ? ev_keydown : ev_keyup,
                               DoomKey(input.key.keysym.sym), 0, 0};
                if (key.data1 && (!input.key.repeat || menuactive
                                  || (chat_on && key.data1 == KEY_BACKSPACE)))
                    D_PostEvent(&key);
                break;
            }
            case SDL_MOUSEMOTION:
                mouse.data2 += input.motion.xrel * 4;
                mouse.data3 -= input.motion.yrel * 4;
                mouse_changed = 1;
                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                if (mouse_enabled && input.button.button >= SDL_BUTTON_LEFT
                    && input.button.button <= SDL_BUTTON_RIGHT)
                {
                    int mask = SDL_BUTTON(input.button.button);
                    if (input.type == SDL_MOUSEBUTTONDOWN)
                        mouse_buttons |= mask;
                    else
                        mouse_buttons &= ~mask;
                    event_t button = {ev_mouse, mouse_buttons, 0, 0};
                    D_PostEvent(&button);
                }
                break;
        }
    }
    // Coalesce motion so a high polling rate cannot fill the event queue.
    if (mouse_enabled && mouse_changed)
    {
        mouse.data1 = mouse_buttons;
        D_PostEvent(&mouse);
    }
}
