// OpenJKDF2's Portable* implementation (the OpenTouch touch-UI contract in
// Clibs_OpenTouch/game_interface.h). See the Psi Touch docs/engines/openjkdf2.md.
//
// Gameplay input goes in at the engine's *input function* level (INPUT_FUNC_*),
// through the OpenTouch_Touch* hooks that sithControl_GetKey / GetKeyAsAxis*
// call, so it keeps working whatever keys the player rebinds in-game. Menu
// navigation uses synthetic SDL keys (the GUI reads raw keys), and look uses the
// mouse path so the player's own mouse settings (sensitivity, invert) apply.
//
// Threading: the Portable* functions run on the touch thread and only write
// plain volatile state; OpenTouch_TouchBeginFrame(), called from
// sithControl_ReadControls() on the engine thread once per input read, is the
// only place that touches engine state.

// System headers first: the engine's own headers redefine common names.
#include <unistd.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <android/log.h>

#include "SDL3/SDL.h"

#include "game_interface.h"
#include "LogWritter.h"

// Engine headers (C, no linkage guards of their own).
extern "C" {
#include "Main/jkSmack.h"
#include "Main/jkMain.h"
#include "Gui/jkGUIRend.h"
#include "Gameplay/sithPlayer.h"
#include "Gameplay/sithInventory.h"
#include "World/sithWeapon.h"
#include "Main/jkQuakeConsole.h"
#include "Engine/sithCamera.h"
#include "World/jkPlayer.h"
}

#define LOG_TAG "OpenJKDF2"
#define JK_LOGI(...) ((void)__android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__))

// main.c's main(), renamed by SDL3's SDL_main.h (pulled in via SDL2_helper.h).
extern "C" int SDL_main(int argc, char *argv[]);

// The SDL window, for the shared Clibs touch layer (SDL_StartTextInput). Set by
// Window_RecreateSDL2Window() each time the engine (re)creates its window.
extern "C" SDL_Window *window = NULL;

static void log_line(const char *line)
{
    // Drop blank lines and the libpng warning every touch-control image prints.
    if (!line[0] || !strncmp(line, "libpng warning: iCCP", 20))
        return;

    JK_LOGI("%s", line);
    LogWritter_Write(line); // adds the newline
}

// The engine logs through printf/stdout, which goes nowhere on Android.
static void *stdio_pump(void *arg)
{
    int fd = (int) (long) arg;
    char buf[1024];
    size_t len = 0;
    ssize_t n;

    while ((n = read(fd, buf + len, sizeof(buf) - 1 - len)) > 0)
    {
        len += n;
        buf[len] = 0;

        // One log entry per line; a partial line waits for the rest.
        char *start = buf;
        char *nl;
        while ((nl = strchr(start, '\n')))
        {
            *nl = 0;
            log_line(start);
            start = nl + 1;
        }

        len = buf + len - start;
        memmove(buf, start, len);
        buf[len] = 0;

        if (len == sizeof(buf) - 1) // line longer than the buffer
        {
            log_line(buf);
            len = 0;
        }
    }

    return NULL;
}

static void redirect_stdio_to_logcat()
{
    int pipes[2];
    pthread_t thread;

    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    if (pipe(pipes) != 0)
        return;

    dup2(pipes[1], STDOUT_FILENO);
    dup2(pipes[1], STDERR_FILENO);

    if (pthread_create(&thread, NULL, stdio_pump, (void *) (long) pipes[0]) == 0)
        pthread_detach(thread);
}

// Strafe and back up at full forward speed (engine option, read by sithControl.c).
extern "C" int OpenTouch_bFullSpeedMove = 0;

void PortableInit(int argc, const char **argv)
{
    redirect_stdio_to_logcat();

    // --gamepath <dir> and --fullspeedmove are ours (from the launcher), so they are
    // stripped: Main_ParseCmdLine() exits on any argument it doesn't know.
    // --gamepath becomes the engine's desktop-style root override
    // (InstallHelper_GetLocalDataDir). The MoTS
    // name is set too: the engine only decides which one it reads after it has
    // looked at the assets.
    static const char *args[64];
    int n = 0;

    for (int i = 0; i < argc && n < 63; i++)
    {
        if (!strcmp(argv[i], "--fullspeedmove"))
        {
            OpenTouch_bFullSpeedMove = 1;
            continue;
        }
        if (!strcmp(argv[i], "--gamepath") && i + 1 < argc)
        {
            setenv("OPENJKDF2_ROOT", argv[i + 1], 1);
            setenv("OPENJKMOTS_ROOT", argv[i + 1], 1);
            i++;
            continue;
        }
        args[n++] = argv[i];
    }
    args[n] = NULL;

    JK_LOGI("PortableInit, starting engine (%s)", getenv("OPENJKDF2_ROOT") ? getenv("OPENJKDF2_ROOT") : "no --gamepath");

    SDL_main(n, (char **) args);
}

// -------------------------------------------------------------------------
// Menu keys. Synthetic key through the public SDL3 event queue: thread-safe,
// and the GUI / console read exactly these events.
// -------------------------------------------------------------------------
static void sendKey(int state, SDL_Scancode scancode)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = state ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    ev.key.timestamp = SDL_GetTicksNS();
    ev.key.scancode = scancode;
    ev.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
    ev.key.down = state ? true : false;
    SDL_PushEvent(&ev);
}

void PortableBackButton(void)
{
    sendKey(1, SDL_SCANCODE_ESCAPE);
    sendKey(0, SDL_SCANCODE_ESCAPE);
}

int PortableKeyEvent(int state, int code, int unitcode)
{
    // The shared touch layer (keyboard, blank-screen tap) sends SDL scancodes.
    sendKey(state, (SDL_Scancode) code);
    return 0;
}

// -------------------------------------------------------------------------
// Gameplay input state. Touch thread writes; engine thread reads through the
// OpenTouch_Touch* hooks.
// -------------------------------------------------------------------------

// Held state and press counts per input function. Presses are counted on the
// touch thread and latched per input read, matching stdControl's
// aKeyPressed (cleared every stdControl_ReadControls).
static volatile int s_held[INPUT_FUNC_MAX];
static volatile int s_pressPending[INPUT_FUNC_MAX];
static int s_pressFrame[INPUT_FUNC_MAX];

// Analog movement / look (joystick mode), -1..1 where 1 = a fully held key.
static volatile float s_moveFwd, s_moveSide;
static volatile int s_fwdDigital, s_sideDigital; // dpad, -1/0/+1
static volatile float s_yawJoy, s_pitchJoy;      // held rates, touch look stick
static volatile float s_yawPad, s_pitchPad;      // held rates, gamepad stick
static volatile int s_turnDigital, s_pitchDigital;

// Mouse-mode look: accumulated swipe deltas (screen fractions), drained per
// input read into the engine's mouse path via MouseMove().
static volatile float s_yawMouse, s_pitchMouse;

// Force power picked from the touch panel; selected on the engine thread.
static volatile int s_forceSelectBin = -1;

// Quick commands, run on the engine thread.
static pthread_mutex_t s_cmdLock = PTHREAD_MUTEX_INITIALIZER;
static char s_cmdQueue[8][256];
static int s_cmdCount = 0;

// Keys sent by the user-bindable custom buttons: ones the game leaves unbound.
static const SDL_Scancode s_customKeys[26] = {
    SDL_SCANCODE_H, SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L,
    SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_U,
    SDL_SCANCODE_B, SDL_SCANCODE_Y, SDL_SCANCODE_COMMA, SDL_SCANCODE_BACKSLASH,
    SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_DIVIDE,
    SDL_SCANCODE_KP_MULTIPLY, SDL_SCANCODE_KP_PERIOD, SDL_SCANCODE_F10, SDL_SCANCODE_F13,
    SDL_SCANCODE_F14, SDL_SCANCODE_F15, SDL_SCANCODE_KP_EQUALS, SDL_SCANCODE_KP_ENTER,
};

// Look sensitivities. Mouse: screen fraction -> mouse counts (same numbers as
// TFE). Joystick: 1.0 is a held turn key; a full stick at default sensitivity
// turns 5x (yaw) / 4x (pitch) that, and the cap leaves room for the sliders.
#define LOOK_MOUSE_YAW_SCALE   2500.0f
#define LOOK_MOUSE_PITCH_SCALE  800.0f
#define LOOK_JOY_YAW_SCALE       0.5f
#define LOOK_JOY_PITCH_SCALE     2.0f
// Gamepad sticks arrive as -1..1 (the touch stick's yaw is x10, pitch x2).
#define LOOK_PAD_YAW_SCALE       5.0f
#define LOOK_PAD_PITCH_SCALE     4.0f
#define LOOK_JOY_MAX             10.0f
#define TOUCH_STRAFE_SCALE       2.0f

// MoTS scales look by the camera's horizontal FOV / 90 (slower when zoomed). Undo it for the
// unzoomed view so touch look matches DF2, keeping the zoom slowdown.
static float motsLookScale()
{
    if (!Main_bMotsCompat || !sithCamera_g_pCurCamera)
        return 1.0f;
    float fov = (float) jkPlayer_fov;
    float aspect = sithCamera_g_pCurCamera->rdCamera.aspectRatio;
    if (jkPlayer_fovIsVertical && aspect > 0.0f)
        fov = 2.0f * atanf(tanf(fov * 0.5f * (float) M_PI / 180.0f) / aspect) * 180.0f / (float) M_PI;
    if (fov < 5.0f)
        fov = 5.0f;
    else if (fov > 179.0f)
        fov = 179.0f;
    static float lastFov = 0.0f;
    if (fov != lastFov)
    {
        lastFov = fov;
        JK_LOGI("MoTS touch look scale %.3f (horizontal FOV %.1f, camera %.1f)", 90.0f / fov, fov, sithCamera_g_pCurCamera->rdCamera.fov);
    }
    return 90.0f / fov;
}

static float clampUnit(float v)
{
    if (v > 1.0f) return 1.0f;
    if (v < -1.0f) return -1.0f;
    return v;
}

static float clampLook(float v)
{
    if (v > LOOK_JOY_MAX) return LOOK_JOY_MAX;
    if (v < -LOOK_JOY_MAX) return -LOOK_JOY_MAX;
    return v;
}

static void setHeld(int state, int func)
{
    if (state)
    {
        if (!s_held[func])
            __atomic_fetch_add(&s_pressPending[func], 1, __ATOMIC_RELAXED);
        s_held[func] = 1;
    }
    else
    {
        s_held[func] = 0;
    }
}

// One-shot: a press with no matching release needed (weapon numbers, map, ...).
static void press(int state, int func)
{
    if (state)
        __atomic_fetch_add(&s_pressPending[func], 1, __ATOMIC_RELAXED);
}

// Bin for a touch-layer PORT_ACT_FORCE_* / PORT_ACT_JK_FORCE_*; -1 if none.
static int forceBinForPortAct(int action)
{
    switch (action)
    {
        case PORT_ACT_JK_FORCE_JUMP:        return SITHBIN_F_JUMP;
        case PORT_ACT_FORCE_SPEED:          return SITHBIN_F_SPEED;
        case PORT_ACT_FORCE_SIGHT:          return SITHBIN_F_SEEING;
        case PORT_ACT_FORCE_PULL:           return SITHBIN_F_PULL;
        case PORT_ACT_FORCE_HEAL:           return SITHBIN_F_HEALING;
        case PORT_ACT_FORCE_MIND:           return SITHBIN_F_PERSUASION;
        case PORT_ACT_JK_FORCE_BLINDING:    return SITHBIN_F_BLINDING;
        case PORT_ACT_FORCE_ABSORB:         return SITHBIN_F_ABSORB;
        case PORT_ACT_FORCE_PROTECT:        return SITHBIN_F_PROTECTION;
        case PORT_ACT_FORCE_PUSH:           return SITHBIN_F_THROW;
        case PORT_ACT_FORCE_GRIP:           return SITHBIN_F_GRIP;
        case PORT_ACT_FORCE_LIGHT:          return SITHBIN_F_LIGHTNING;
        case PORT_ACT_JK_FORCE_DESTRUCTION: return SITHBIN_F_DESTRUCTION;
        case PORT_ACT_JK_FORCE_DEADLYSIGHT: return SITHBIN_F_DEADLYSIGHT;
        default:                            return -1;
    }
}

// Engine-thread hooks (declared in sithControl.c).
// Touch input bypasses stdControl, which is what clears the idle flag (else the 30 s idle camera never exits).
static void touchNotIdle()
{
    sithControl_msIdle = 0;
    stdControl_bControlsIdle = 0;
}

extern "C" int OpenTouch_TouchGetKey(int funcId, int *pPressedOut)
{
    if (funcId < 0 || funcId >= INPUT_FUNC_MAX)
        return 0;
    if (s_held[funcId] || s_pressFrame[funcId])
        touchNotIdle();
    if (pPressedOut)
        *pPressedOut += s_pressFrame[funcId];
    return s_held[funcId];
}

static float touchGetAxis(int funcId);

extern "C" float OpenTouch_TouchGetAxis(int funcId)
{
    float v = touchGetAxis(funcId);
    if (v != 0.0f)
        touchNotIdle();
    return v;
}

static float touchGetAxis(int funcId)
{
    switch (funcId)
    {
        case INPUT_FUNC_FORWARD:
            return s_fwdDigital ? (float) s_fwdDigital : clampUnit(s_moveFwd);
        // SLIDE: +1 is right (physics x), the base's strafe is +left. MoTS negates the axis (and swaps its A/D binds).
        case INPUT_FUNC_SLIDE:
            return (Main_bMotsCompat ? -1.0f : 1.0f) * (s_sideDigital ? (float) s_sideDigital : clampUnit(s_moveSide));
        // TURN: +1 turns left. Joystick-mode yaw is negative for right (as MouseMove takes it).
        case INPUT_FUNC_TURN:
            return motsLookScale() * (s_turnDigital ? (float) s_turnDigital
                : clampLook(s_yawJoy * LOOK_JOY_YAW_SCALE + s_yawPad * LOOK_PAD_YAW_SCALE));
        // PITCH: +1 looks up. Joystick-mode pitch is positive for down.
        case INPUT_FUNC_PITCH:
            return motsLookScale() * (s_pitchDigital ? (float) s_pitchDigital
                : clampLook(-(s_pitchJoy * LOOK_JOY_PITCH_SCALE + s_pitchPad * LOOK_PAD_PITCH_SCALE)));
        default:
            return 0.0f;
    }
}

extern "C" void OpenTouch_TouchBeginFrame(void)
{
    for (int i = 0; i < INPUT_FUNC_MAX; i++)
        s_pressFrame[i] = __atomic_exchange_n(&s_pressPending[i], 0, __ATOMIC_RELAXED);

    // Mouse-mode look: hand the accumulated swipe to the engine's own mouse path
    // (MouseMove keeps the sub-count remainder, so slow drags still register).
    float yaw = s_yawMouse, pitch = s_pitchMouse;
    s_yawMouse = 0.0f;
    s_pitchMouse = 0.0f;
    if (yaw != 0.0f || pitch != 0.0f)
    {
        float scale = motsLookScale();
        MouseMove(yaw * LOOK_MOUSE_YAW_SCALE * scale, pitch * LOOK_MOUSE_PITCH_SCALE * scale);
    }

    int bin = s_forceSelectBin;
    if (bin >= 0)
    {
        s_forceSelectBin = -1;
        if (sithPlayer_g_pLocalPlayerThing)
            sithInventory_SelectPower(sithPlayer_g_pLocalPlayerThing, bin);
    }

    if (s_cmdCount)
    {
        pthread_mutex_lock(&s_cmdLock);
        for (int i = 0; i < s_cmdCount; i++)
            jkQuakeConsole_ExecuteCommand(s_cmdQueue[i]);
        s_cmdCount = 0;
        pthread_mutex_unlock(&s_cmdLock);
    }
}

// Does the player currently have this force power (for dimming the panel)?
// Read-only, so safe from the touch layer's frame callback.
extern "C" int PortableGetForcePowerKnown(int forceAction)
{
    int bin = forceBinForPortAct(forceAction);
    SithThing *player = sithPlayer_g_pLocalPlayerThing;
    if (bin < 0 || !player || !player->actorParams.pPlayer || player->actorParams.pPlayer == (SithPlayer *) -136)
        return 1;
    return (player->actorParams.pPlayer->aItems[bin].state & SITHINVENTORY_ITEM_AVAILABLE) != 0;
}

void PortableAction(int state, int action)
{
    // Generic user-bindable buttons: a fixed key the player can bind in-game.
    if (action >= PORT_ACT_CUSTOM_0 && action <= PORT_ACT_CUSTOM_25)
    {
        sendKey(state, s_customKeys[action - PORT_ACT_CUSTOM_0]);
        return;
    }

    // Force powers: select the power, then use it for as long as the button is
    // held (grip / lightning are hold-to-use).
    int bin = forceBinForPortAct(action);
    if (bin >= 0)
    {
        if (state)
            s_forceSelectBin = bin;
        setHeld(state, INPUT_FUNC_USESKILL);
        return;
    }

    // Menu keys: the GUI reads raw SDL keys. Never gated on the screen mode so
    // a release can't get lost when the mode flips between press and release.
    switch (action)
    {
        case PORT_ACT_MENU_UP:      sendKey(state, SDL_SCANCODE_UP); return;
        case PORT_ACT_MENU_DOWN:    sendKey(state, SDL_SCANCODE_DOWN); return;
        case PORT_ACT_MENU_LEFT:    sendKey(state, SDL_SCANCODE_LEFT); return;
        case PORT_ACT_MENU_RIGHT:   sendKey(state, SDL_SCANCODE_RIGHT); return;
        case PORT_ACT_MENU_SELECT:  sendKey(state, SDL_SCANCODE_RETURN); return;
        case PORT_ACT_MENU_BACK:
        case PORT_ACT_MENU_ABORT:
        case PORT_ACT_MENU_SHOW:    sendKey(state, SDL_SCANCODE_ESCAPE); return;
        case PORT_ACT_MENU_CONFIRM: sendKey(state, SDL_SCANCODE_Y); return;
        case PORT_ACT_CONSOLE:      sendKey(state, SDL_SCANCODE_GRAVE); return;

        case PORT_ACT_MOUSE_LEFT:   MouseButton(state, BUTTON_PRIMARY); return;
        case PORT_ACT_MOUSE_RIGHT:  MouseButton(state, BUTTON_SECONDARY); return;
    }

    // Gameplay: input functions.
    switch (action)
    {
        case PORT_ACT_ATTACK:      setHeld(state, INPUT_FUNC_FIRE1); break;
        case PORT_ACT_ALT_ATTACK:  setHeld(state, INPUT_FUNC_FIRE2); break;
        case PORT_ACT_USE:         setHeld(state, INPUT_FUNC_ACTIVATE); break;
        case PORT_ACT_JUMP:
        case PORT_ACT_UP:          setHeld(state, INPUT_FUNC_JUMP); break;
        case PORT_ACT_DOWN:
        case PORT_ACT_CROUCH:      setHeld(state, INPUT_FUNC_DUCK); break;
        case PORT_ACT_TOGGLE_CROUCH:
            if (state) setHeld(!s_held[INPUT_FUNC_DUCK], INPUT_FUNC_DUCK);
            break;

        // Run modifier. With the game's own "always run" on, FAST is already
        // implied, so the button walks instead.
        case PORT_ACT_SPEED:
        case PORT_ACT_SPRINT:
            setHeld(state, (sithWeapon_controlOptions & 2) ? INPUT_FUNC_SLOW : INPUT_FUNC_FAST);
            break;
        case PORT_ACT_STRAFE:      setHeld(state, INPUT_FUNC_SLIDETOGGLE); break;

        // Digital movement / look buttons; the sticks use PortableMove* / Look*.
        case PORT_ACT_FWD:        s_fwdDigital = state ? 1 : 0; break;
        case PORT_ACT_BACK:       s_fwdDigital = state ? -1 : 0; break;
        case PORT_ACT_MOVE_RIGHT: s_sideDigital = state ? 1 : 0; break;
        case PORT_ACT_MOVE_LEFT:  s_sideDigital = state ? -1 : 0; break;
        case PORT_ACT_LEFT:       s_turnDigital = state ? 1 : 0; break;
        case PORT_ACT_RIGHT:      s_turnDigital = state ? -1 : 0; break;
        case PORT_ACT_LOOK_UP:    s_pitchDigital = state ? 1 : 0; break;
        case PORT_ACT_LOOK_DOWN:  s_pitchDigital = state ? -1 : 0; break;
        case PORT_ACT_FLY_CENTER: setHeld(state, INPUT_FUNC_CENTER); break;

        case PORT_ACT_NEXT_WEP:   press(state, INPUT_FUNC_NEXTWEAPON); break;
        case PORT_ACT_PREV_WEP:   press(state, INPUT_FUNC_PREVWEAPON); break;

        // Items (bacta, goggles, field light, ...).
        case PORT_ACT_INVNEXT:    press(state, INPUT_FUNC_NEXTINV); break;
        case PORT_ACT_INVPREV:    press(state, INPUT_FUNC_PREVINV); break;
        case PORT_ACT_INVUSE:     setHeld(state, INPUT_FUNC_USEINV); break;

        // Force: cycle / use the selected power.
        case PORT_ACT_NEXT_FORCE: press(state, INPUT_FUNC_NEXTSKILL); break;
        case PORT_ACT_PREV_FORCE: press(state, INPUT_FUNC_PREVSKILL); break;
        case PORT_ACT_FORCE_USE:  setHeld(state, INPUT_FUNC_USESKILL); break;

        case PORT_ACT_MAP:          press(state, INPUT_FUNC_MAP); break;
        case PORT_ACT_MAP_ZOOM_IN:  press(state, INPUT_FUNC_INCREASE); break;
        case PORT_ACT_MAP_ZOOM_OUT: press(state, INPUT_FUNC_DECREASE); break;
        case PORT_ACT_THIRD_PERSON: press(state, INPUT_FUNC_CAMERAMODE); break;
        case PORT_ACT_QUICKSAVE:    press(state, INPUT_FUNC_GAMESAVE); break;
        case PORT_ACT_GAMMA:        press(state, INPUT_FUNC_GAMMA); break;
        case PORT_ACT_MP_SAY:       press(state, INPUT_FUNC_TALK); break;

        default:
            // Weapon numbers: 1-9 select weapons 1-9, 0 is the lightsaber slot.
            if (action >= PORT_ACT_WEAP0 && action <= PORT_ACT_WEAP9)
            {
                int n = action - PORT_ACT_WEAP0;
                press(state, n ? INPUT_FUNC_SELECT1 + (n - 1) : INPUT_FUNC_SELECT0);
            }
            else if (action == PORT_ACT_WEAP10)
            {
                press(state, INPUT_FUNC_SELECT0);
            }
            break;
    }
}

void PortableMove(float fwd, float strafe)
{
    PortableMoveFwd(fwd);
    // Touch stick only: strafe reaches full speed in half the travel.
    PortableMoveSide(strafe * TOUCH_STRAFE_SCALE);
}

void PortableMoveFwd(float fwd)
{
    s_moveFwd = clampUnit(fwd);
}

void PortableMoveSide(float strafe)
{
    s_moveSide = clampUnit(strafe);
}

// Set by the touch look stick around its rightStick() call (gamepad look comes from the Java thread).
static thread_local bool s_lookFromTouch;

void JK_SetLookFromTouch(bool touch)
{
    s_lookFromTouch = touch;
}

void PortableLookPitch(int mode, float pitch)
{
    if (mode != LOOK_MODE_JOYSTICK)
        s_pitchMouse += pitch;
    else if (s_lookFromTouch)
        s_pitchJoy = pitch;
    else
        s_pitchPad = pitch;
}

void PortableLookYaw(int mode, float yaw)
{
    if (mode != LOOK_MODE_JOYSTICK)
        s_yawMouse += yaw;
    else if (s_lookFromTouch)
        s_yawJoy = yaw;
    else
        s_yawPad = yaw;
}

void PortableMouse(float dx, float dy)
{
    // A bare swipe (no virtual stick) counts as mouse-mode look.
    s_yawMouse += dx;
    s_pitchMouse += dy;
}

void PortableMouseAbs(float x, float y)
{
}

void PortableMouseButton(int state, int button, float dx, float dy)
{
    if (button == BUTTON_PRIMARY)
        setHeld(state, INPUT_FUNC_FIRE1);
    else if (button == BUTTON_SECONDARY)
        setHeld(state, INPUT_FUNC_FIRE2);
}

void PortableCommand(const char *cmd)
{
    pthread_mutex_lock(&s_cmdLock);
    if (s_cmdCount < (int) (sizeof(s_cmdQueue) / sizeof(s_cmdQueue[0])))
    {
        snprintf(s_cmdQueue[s_cmdCount], sizeof(s_cmdQueue[0]), "%s", cmd);
        s_cmdCount++;
    }
    pthread_mutex_unlock(&s_cmdLock);
}

void PortableAutomapControl(float zoom, float x, float y)
{
}

int PortableShowKeyboard(void)
{
    return 0;
}

// The game's own "always run" option (Setup > Controls); FAST then walks.
bool PortableSetAlwaysRun(bool run)
{
    if (run)
        sithWeapon_controlOptions |= 2;
    else
        sithWeapon_controlOptions &= ~2;
    return run;
}

touchscreemode_t PortableGetScreenMode()
{
    // A GUI menu can be up in any game mode (e.g. the post-load "OK" dialog and
    // the escape menu are shown while the mode is already GAMEPLAY).
    // The console shade takes all input: show the menu bar (keyboard, ~ to close).
    if (jkGuiRend_IsMenuActive() || jkQuakeConsole_bOpen)
        return TS_MENU;

    switch (jkSmack_GetCurrentGuiState())
    {
        case JK_GAMEMODE_GAMEPLAY:
            return TS_GAME;

        // Cutscene videos: a tap skips them.
        case JK_GAMEMODE_VIDEO:
        case JK_GAMEMODE_VIDEO2:
        case JK_GAMEMODE_VIDEO3:
        case JK_GAMEMODE_VIDEO4:
        case JK_GAMEMODE_MOTS_CUTSCENE:
            return TS_BLANK;

        // Title, main menu, cutscene replay list, end-level, credits, ...
        default:
            return TS_MENU;
    }
}
