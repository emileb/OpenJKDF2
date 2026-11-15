//
// OpenJKDF2's copy of the touch control layout, adapted from the sibling
// TheForceEngine and OpenJK modules (same app): TFE's base layout plus OpenJK's
// force-power pop-up, with Jedi Knight's 14 powers.
//
extern "C"
{
extern int mobile_screen_width;
extern int mobile_screen_height;

// Implemented in this engine's mobile/game_interface.cpp.
int PortableGetForcePowerKnown(int forceAction);
}

#include "touch_interface.h"
#include "SDL3/SDL_keycode.h"
#include "SDL3/SDL_scancode.h"

// Local UI code (not a game action) to toggle the force-select panel. Picked to
// not collide with the base KEY_* codes (0x1000-0x10013) or any PORT_ACT_*.
#define KEY_SHOW_FORCE 0x1100

// Alpha multiplier for a force button whose power the player hasn't got yet.
#define FORCE_DIM_ALPHA 0.3f

// The force-power buttons, kept so the ones the player can't use can be dimmed.
static struct
{
    touchcontrols::Button *button;
    int portAct;
} s_forceButtons[16];
static int s_forceButtonCount = 0;

static void addForceButton(touchcontrols::TouchControls *tc, touchcontrols::Button *b, int portAct)
{
    tc->addControl(b);
    if(s_forceButtonCount < (int) (sizeof(s_forceButtons) / sizeof(s_forceButtons[0])))
    {
        s_forceButtons[s_forceButtonCount].button = b;
        s_forceButtons[s_forceButtonCount].portAct = portAct;
        s_forceButtonCount++;
    }
}

// Dim the powers the player doesn't currently have. Called whenever the panel is
// shown and while it stays open (powers are gained between levels).
static void updateForceSelectAvailability()
{
    for(int i = 0; i < s_forceButtonCount; i++)
    {
        bool known = PortableGetForcePowerKnown(s_forceButtons[i].portAct);
        s_forceButtons[i].button->setAlpha(known ? 1.0f : FORCE_DIM_ALPHA);
    }
}

void TouchInterface::openGLStart()
{
    touchcontrols::gl_startRender();
};

void TouchInterface::openGLEnd()
{
    touchcontrols::gl_endRender();
};

void TouchInterface::mouseMove(int action, float x, float y, float mouse_x, float mouse_y)
{
    // Ignore the top where the buttons are
    if(y < (2.0 / 16.0))
        return;

    // The JK menus are big buttons, so tap-to-position: teleport the cursor to the
    // finger and click. mobile_screen_width/height are the device (== SDL window)
    // pixels, the space the engine maps the absolute mouse position from.
    float absX = x * mobile_screen_width;
    float absY = y * mobile_screen_height;

    if(action == TOUCHMOUSE_MOVE)
    {
        MouseMoveAbsolute(absX, absY);
    }
    else if(action == TOUCHMOUSE_TAP)
    {
        MouseMoveAbsolute(absX, absY);
        MouseButton(1, BUTTON_PRIMARY);
        waitFrames(3);
        MouseButton(0, BUTTON_PRIMARY);
    }
}

void TouchInterface::createControls(std::string filesPath)
{
    tcMenuMain = new touchcontrols::TouchControls("menu", false, true, 10, true);
    tcYesNo = new touchcontrols::TouchControls("yes_no", false, false);
    tcGameMain = new touchcontrols::TouchControls("game", false, true, 1, true);
    tcGameWeapons = new touchcontrols::TouchControls("weapons", false, true, 1, false);
    tcInventory = new touchcontrols::TouchControls("inventory", false, true, 2, false); //Different edit group
    tcForceSelect = new touchcontrols::TouchControls("force_select", false, true, 1);
    tcWeaponWheel = new touchcontrols::TouchControls("weapon_wheel", false, true, 1, false);
    // Hide the cog because when using the gamepad and weapon wheel is enabled, the cog will show otherwise
    tcWeaponWheel->hideEditButton = true;

    tcBlank = new touchcontrols::TouchControls("blank", true, false);
    tcCustomButtons = new touchcontrols::TouchControls("custom_buttons", false, true, 1, true);
    tcKeyboard = new touchcontrols::TouchControls("keyboard", false, false);
    tcGamepadUtility = new touchcontrols::TouchControls("gamepad_utility", false, false);
    tcMouse = new touchcontrols::TouchControls("mouse", false, false);

    //Menu -------------------------------------------
    //------------------------------------------------------
    tcMenuMain->setFixAspect(true);
    tcMenuMain->addControl(new touchcontrols::Button("back", touchcontrols::RectF(0, 0, 2, 2), "back_button", KEY_BACK_BUTTON));

    tcMenuMain->addControl(new touchcontrols::Button("keyboard", touchcontrols::RectF(2, 0, 4, 2), "keyboard", KEY_SHOW_KBRD));
    tcMenuMain->addControl(new touchcontrols::Button("console", touchcontrols::RectF(6, 0, 8, 2), "tild", PORT_ACT_CONSOLE));
    tcMenuMain->addControl(new touchcontrols::Button("show_custom", touchcontrols::RectF(9, 0, 11, 2), "custom_show", KEY_SHOW_CUSTOM));

    tcMenuMain->addControl(new touchcontrols::Button("gamepad", touchcontrols::RectF(22, 0, 24, 2), "gamepad", KEY_SHOW_GAMEPAD));
    tcMenuMain->addControl(new touchcontrols::Button("gyro", touchcontrols::RectF(24, 0, 26, 2), "gyro", KEY_SHOW_GYRO));
    tcMenuMain->addControl(new touchcontrols::Button("load_save_touch", touchcontrols::RectF(20, 0, 22, 2), "touchscreen_save", KEY_LOAD_SAVE_CONTROLS));

    // Left mouse button
    touchcontrols::Button *b = new touchcontrols::Button("left_mouse", touchcontrols::RectF(23, 4, 26, 7), "left_mouse", PORT_ACT_MOUSE_LEFT);
    b->setAllowPassThrough(false);
    tcMenuMain->addControl(b);

    // Mouse at end
    touchcontrols::Mouse *mouse = new touchcontrols::Mouse("mouse", touchcontrols::RectF(0, 0, 26, 16), "");
    mouse->setHideGraphics(true);
    mouse->setEditable(false);
    tcMenuMain->addControl(mouse);
    mouse->signal_action.connect(sigc::mem_fun(this, &TouchInterface::mouseMove));

    tcMenuMain->signal_button.connect(sigc::mem_fun(this, &TouchInterface::menuButton));
    tcMenuMain->setAlpha(0.8);

    //Game -------------------------------------------
    //------------------------------------------------------
    tcGameMain->setAlpha(touchSettings.alpha);
    tcGameMain->addControl(new touchcontrols::Button("back", touchcontrols::RectF(0, 0, 2, 2), "back_button", KEY_BACK_BUTTON, false, false, "Show menu"));
    tcGameMain->addControl(new touchcontrols::Button("attack", touchcontrols::RectF(20, 7, 23, 10), "shoot", KEY_SHOOT, false, false, "Attack!"));
    tcGameMain->addControl(new touchcontrols::Button("attack2", touchcontrols::RectF(3, 5, 6, 8), "shoot", KEY_SHOOT, false, true, "Attack! (duplicate)"));
    tcGameMain->addControl(new touchcontrols::Button("attack_alt", touchcontrols::RectF(21, 5, 23, 7), "shoot_alt", PORT_ACT_ALT_ATTACK, false, false, "Alt attack"));

    tcGameMain->addControl(new touchcontrols::Button("use", touchcontrols::RectF(23, 6, 26, 9), "use", PORT_ACT_USE, false, false, "Activate"));

    // The game has no quick load key (load from the escape menu), so only a save button.
    tcGameMain->addControl(new touchcontrols::Button("quick_save", touchcontrols::RectF(24, 0, 26, 2), "save", PORT_ACT_QUICKSAVE, false, false, "Quick save"));
    tcGameMain->addControl(new touchcontrols::Button("map", touchcontrols::RectF(2, 0, 4, 2), "map", PORT_ACT_MAP, false, false, "Toggle map"));
    tcGameMain->addControl(new touchcontrols::Button("camera", touchcontrols::RectF(4, 0, 6, 2), "camera", PORT_ACT_THIRD_PERSON, false, false, "Camera view"));

    tcGameMain->addControl(new touchcontrols::Button("keyboard", touchcontrols::RectF(8, 0, 10, 2), "keyboard", KEY_SHOW_KBRD, false, false, "Show Keyboard"));
    tcGameMain->addControl(new touchcontrols::Button("jump", touchcontrols::RectF(24, 3, 26, 5), "jump", PORT_ACT_JUMP, false, false, "Jump"));
    tcGameMain->addControl(new touchcontrols::Button("quick_command", touchcontrols::RectF(21, 3, 23, 5), "star", KEY_QUICK_COMMANDS, false, true, "Quick Commands"));

    tcGameMain->addControl(new touchcontrols::Button("crouch", touchcontrols::RectF(24, 14, 26, 16), "crouch", PORT_ACT_DOWN, false, false, "Crouch"));
    tcGameMain->addControl(new touchcontrols::Button("crouch_toggle", touchcontrols::RectF(22, 14, 24, 16), "crouch", PORT_ACT_TOGGLE_CROUCH, false, true, "Crouch (toggle)"));

    // Force: use the selected power, cycle it, or pick one from the pop-up panel.
    tcGameMain->addControl(new touchcontrols::Button("use_force", touchcontrols::RectF(23, 5, 25, 7), "shoot_force", PORT_ACT_FORCE_USE, false, false, "Use force"));
    tcGameMain->addControl(new touchcontrols::Button("prev_force", touchcontrols::RectF(8, 14, 10, 16), "prev_force", PORT_ACT_PREV_FORCE, false, false, "Prev force"));
    tcGameMain->addControl(new touchcontrols::Button("force_select", touchcontrols::RectF(10, 14, 12, 16), "quick_force", KEY_SHOW_FORCE, false, false, "Force powers"));
    tcGameMain->addControl(new touchcontrols::Button("next_force", touchcontrols::RectF(16, 14, 18, 16), "next_force", PORT_ACT_NEXT_FORCE, false, false, "Next force"));

    tcGameMain->addControl(new touchcontrols::Button("use_inventory", touchcontrols::RectF(0, 9, 2, 11), "inventory", KEY_SHOW_INV, false, false, "Show items"));

    tcGameMain->addControl(runButton); // Common run button created in touch_interface_base
    runButton->setHidden(false);

    tcGameMain->addControl(new touchcontrols::Button("show_custom", touchcontrols::RectF(0, 2, 2, 4), "custom_show", KEY_SHOW_CUSTOM, false, true, "Show custom"));
    tcGameMain->addControl(new touchcontrols::Button("show_weapons", touchcontrols::RectF(12, 14, 14, 16), "show_weapons", KEY_SHOW_WEAPONS, false, false, "Show numbers"));
    tcGameMain->addControl(new touchcontrols::Button("console", touchcontrols::RectF(6, 0, 8, 2), "tild", PORT_ACT_CONSOLE, false, true, "Console"));

    tcGameMain->addControl(new touchcontrols::Button("next_weapon", touchcontrols::RectF(0, 3, 3, 5), "next_weap", PORT_ACT_NEXT_WEP, false, false, "Next weapon"));
    tcGameMain->addControl(new touchcontrols::Button("prev_weapon", touchcontrols::RectF(0, 7, 3, 9), "prev_weap", PORT_ACT_PREV_WEP, false, false, "Prev weapon"));
    tcGameMain->addControl(new touchcontrols::Button("center_view", touchcontrols::RectF(4, 3, 6, 5), "key_move", PORT_ACT_FLY_CENTER, false, true, "Center view"));

    touchJoyRight = new touchcontrols::TouchJoy("touch", touchcontrols::RectF(17, 4, 26, 16), "look_arrow", "fixed_stick_circle");
    tcGameMain->addControl(touchJoyRight);
    touchJoyRight->signal_move.connect(sigc::mem_fun(this, &TouchInterface::rightStick));
    touchJoyRight->signal_double_tap.connect(sigc::mem_fun(this, &TouchInterface::rightDoubleTap));

    touchJoyLeft = new touchcontrols::TouchJoy("stick", touchcontrols::RectF(0, 7, 8, 16), "strafe_arrow", "fixed_stick_circle");
    tcGameMain->addControl(touchJoyLeft);
    touchJoyLeft->signal_move.connect(sigc::mem_fun(this, &TouchInterface::leftStick));
    touchJoyLeft->signal_double_tap.connect(sigc::mem_fun(this, &TouchInterface::leftDoubleTap));

    // SWAPFIX
    touchJoyLeft->registerTouchJoySWAPFIX(touchJoyRight);
    touchJoyRight->registerTouchJoySWAPFIX(touchJoyLeft);

    tcGameMain->signal_button.connect(sigc::mem_fun(this, &TouchInterface::gameButton));
    tcGameMain->signal_settingsButton.connect(sigc::mem_fun(this, &TouchInterface::gameSettingsButton));

    // Also now allow menu to enter the settings
    tcMenuMain->signal_settingsButton.connect(sigc::mem_fun(this, &TouchInterface::gameSettingsButton));

    //Weapons -------------------------------------------
    //------------------------------------------------------
    tcGameWeapons->addControl(new touchcontrols::Button("weapon1", touchcontrols::RectF(1, 14, 3, 16), "key_1", 1));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon2", touchcontrols::RectF(3, 14, 5, 16), "key_2", 2));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon3", touchcontrols::RectF(5, 14, 7, 16), "key_3", 3));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon4", touchcontrols::RectF(7, 14, 9, 16), "key_4", 4));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon5", touchcontrols::RectF(9, 14, 11, 16), "key_5", 5));

    tcGameWeapons->addControl(new touchcontrols::Button("weapon6", touchcontrols::RectF(15, 14, 17, 16), "key_6", 6));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon7", touchcontrols::RectF(17, 14, 19, 16), "key_7", 7));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon8", touchcontrols::RectF(19, 14, 21, 16), "key_8", 8));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon9", touchcontrols::RectF(21, 14, 23, 16), "key_9", 9));
    tcGameWeapons->addControl(new touchcontrols::Button("weapon0", touchcontrols::RectF(23, 14, 25, 16), "key_0", 0));

    tcGameWeapons->signal_button.connect(sigc::mem_fun(this, &TouchInterface::selectWeaponButton));
    tcGameWeapons->setAlpha(0.8);

    //Weapon wheel -------------------------------------------
    //------------------------------------------------------
    wheelSelect = new touchcontrols::WheelSelect("weapon_wheel", touchcontrols::RectF(7, 2, 19, 14), "weapon_wheel_10", 10);
    wheelSelect->signal_selected.connect(sigc::mem_fun(this, &TouchInterface::weaponWheel));
    wheelSelect->signal_enabled.connect(sigc::mem_fun(this, &TouchInterface::weaponWheelSelected));
    tcWeaponWheel->addControl(wheelSelect);

    if(touchSettings.weaponWheelOpaque)
        tcWeaponWheel->setAlpha(0.8);
    else
        tcWeaponWheel->setAlpha(touchSettings.alpha);

    // Force select -------------------------------------------
    //------------------------------------------------------
    // Pop-up grid of Jedi Knight's 14 force powers, in the game's own order.
    // Hidden by default; toggled by the KEY_SHOW_FORCE button on the game screen.
    // Picking one selects it and uses it while held (see PortableAction).
    s_forceButtonCount = 0; // reset in case controls get rebuilt
    // Neutral
    addForceButton(tcForceSelect, new touchcontrols::Button("force_jump",    touchcontrols::RectF(4, 2, 7, 5),   "jump",         PORT_ACT_JK_FORCE_JUMP),     PORT_ACT_JK_FORCE_JUMP);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_speed",   touchcontrols::RectF(4, 5, 7, 8),   "force_speed",  PORT_ACT_FORCE_SPEED),       PORT_ACT_FORCE_SPEED);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_seeing",  touchcontrols::RectF(4, 8, 7, 11),  "force_sence",  PORT_ACT_FORCE_SIGHT),       PORT_ACT_FORCE_SIGHT);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_pull",    touchcontrols::RectF(4, 11, 7, 14), "force_pull",   PORT_ACT_FORCE_PULL),        PORT_ACT_FORCE_PULL);
    // Light side
    addForceButton(tcForceSelect, new touchcontrols::Button("force_heal",    touchcontrols::RectF(8, 2, 11, 5),   "f_lt_heal",    PORT_ACT_FORCE_HEAL),        PORT_ACT_FORCE_HEAL);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_persuade",touchcontrols::RectF(8, 5, 11, 8),   "f_lt_mind",    PORT_ACT_FORCE_MIND),        PORT_ACT_FORCE_MIND);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_blinding",touchcontrols::RectF(8, 8, 11, 11),  "flashlight",   PORT_ACT_JK_FORCE_BLINDING), PORT_ACT_JK_FORCE_BLINDING);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_absorb",  touchcontrols::RectF(8, 11, 11, 14), "f_lt_absorb",  PORT_ACT_FORCE_ABSORB),      PORT_ACT_FORCE_ABSORB);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_protect", touchcontrols::RectF(12, 2, 15, 5),  "f_lt_protect", PORT_ACT_FORCE_PROTECT),     PORT_ACT_FORCE_PROTECT);
    // Dark side
    addForceButton(tcForceSelect, new touchcontrols::Button("force_throw",   touchcontrols::RectF(16, 2, 19, 5),   "force_push",     PORT_ACT_FORCE_PUSH),          PORT_ACT_FORCE_PUSH);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_grip",    touchcontrols::RectF(16, 5, 19, 8),   "f_dk_grip",      PORT_ACT_FORCE_GRIP),          PORT_ACT_FORCE_GRIP);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_lightning",touchcontrols::RectF(16, 8, 19, 11), "f_dk_lightning", PORT_ACT_FORCE_LIGHT),         PORT_ACT_FORCE_LIGHT);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_destruct",touchcontrols::RectF(16, 11, 19, 14), "f_dk_rage",      PORT_ACT_JK_FORCE_DESTRUCTION),PORT_ACT_JK_FORCE_DESTRUCTION);
    addForceButton(tcForceSelect, new touchcontrols::Button("force_deadly",  touchcontrols::RectF(20, 2, 23, 5),   "f_dk_drain",     PORT_ACT_JK_FORCE_DEADLYSIGHT),PORT_ACT_JK_FORCE_DEADLYSIGHT);

    tcForceSelect->signal_button.connect(sigc::mem_fun(this, &TouchInterface::forceSelectButton));
    tcForceSelect->setAlpha(0.8);

    // Inventory -------------------------------------------
    //------------------------------------------------------
    // Items (bacta tank, IR goggles, field light, ...): previous / use / next.
    uiInventoryButtonGrid = new touchcontrols::ButtonGrid("inventory_grid", touchcontrols::RectF(7, 6, 16, 9), "inventory_bg", 3, 1);
    uiInventoryButtonGrid->addCell(0, 0, "inventory_left", PORT_ACT_INVPREV);
    uiInventoryButtonGrid->addCell(1, 0, "inventory_use", PORT_ACT_INVUSE);
    uiInventoryButtonGrid->addCell(2, 0, "inventory_right", PORT_ACT_INVNEXT);

    uiInventoryButtonGrid->signal_outside.connect(sigc::mem_fun(this, &TouchInterface::inventoryOutside));

    tcInventory->addControl(uiInventoryButtonGrid);
    tcInventory->setPassThroughTouch(touchcontrols::TouchControls::PassThrough::NO_CONTROL);
    tcInventory->signal_button.connect(sigc::mem_fun(this, &TouchInterface::inventoryButton));
    tcInventory->setAlpha(0.9);

    //Blank -------------------------------------------
    //------------------------------------------------------
    tcBlank->addControl(new touchcontrols::Button("enter", touchcontrols::RectF(0, 0, 26, 16), "", 0x123));
    tcBlank->signal_button.connect(sigc::mem_fun(this, &TouchInterface::blankButton));

    //Keyboard -------------------------------------------
    //------------------------------------------------------
    uiKeyboard = new touchcontrols::UI_Keyboard("keyboard", touchcontrols::RectF(0, 8, 26, 16), "font_dual", 0, 0, 0);
    uiKeyboard->signal.connect(sigc::mem_fun(this, &TouchInterface::keyboardKeyPressed));
    tcKeyboard->addControl(uiKeyboard);
    // We want touch to pass through only where there is no keyboard
    tcKeyboard->setPassThroughTouch(touchcontrols::TouchControls::PassThrough::NO_CONTROL);

    //Yes No -------------------------------------------
    //------------------------------------------------------
    tcYesNo->addControl(new touchcontrols::Button("yes", touchcontrols::RectF(8, 12, 11, 15), "key_y", PORT_ACT_MENU_CONFIRM));
    tcYesNo->addControl(new touchcontrols::Button("no", touchcontrols::RectF(15, 12, 18, 15), "key_n", PORT_ACT_MENU_ABORT));
    tcYesNo->signal_button.connect(sigc::mem_fun(this, &TouchInterface::menuButton));
    tcYesNo->setAlpha(0.8);

    //Custom Controls -------------------------------------------
    //------------------------------------------------------
    tcCustomButtons->addControl(new touchcontrols::Button("A", touchcontrols::RectF(5, 5, 7, 7), "Custom_1", PORT_ACT_CUSTOM_0, false, false, "Custom 1 (H)", touchcontrols::COLOUR_RED2));
    tcCustomButtons->addControl(new touchcontrols::Button("B", touchcontrols::RectF(7, 5, 9, 7), "Custom_2", PORT_ACT_CUSTOM_1, false, false, "Custom 2 (I)", touchcontrols::COLOUR_RED2));
    tcCustomButtons->addControl(new touchcontrols::Button("C", touchcontrols::RectF(5, 7, 7, 9), "Custom_3", PORT_ACT_CUSTOM_2, false, false, "Custom 3 (J)", touchcontrols::COLOUR_BLUE1));

    tcCustomButtons->addControl(new touchcontrols::Button("D", touchcontrols::RectF(7, 7, 9, 9), "Custom_4", PORT_ACT_CUSTOM_3, false, false, "Custom 4 (K)", touchcontrols::COLOUR_BLUE1));
    tcCustomButtons->addControl(new touchcontrols::Button("E", touchcontrols::RectF(5, 9, 7, 11), "Custom_5", PORT_ACT_CUSTOM_4, false, false, "Custom 5 (L)", touchcontrols::COLOUR_GREEN2));
    tcCustomButtons->addControl(new touchcontrols::Button("F", touchcontrols::RectF(7, 9, 9, 11), "Custom_6", PORT_ACT_CUSTOM_5, false, false, "Custom 6 (M)", touchcontrols::COLOUR_GREEN2));

    tcCustomButtons->addControl(new touchcontrols::Button("G", touchcontrols::RectF(5, 11, 7, 13), "custom_a", PORT_ACT_CUSTOM_6, false, true, "Custom 7 (N)", touchcontrols::COLOUR_NONE));
    tcCustomButtons->addControl(new touchcontrols::Button("H", touchcontrols::RectF(7, 11, 9, 13), "custom_b", PORT_ACT_CUSTOM_7, false, true, "Custom 8 (O)", touchcontrols::COLOUR_NONE));
    tcCustomButtons->addControl(new touchcontrols::Button("I", touchcontrols::RectF(5, 13, 7, 15), "custom_c", PORT_ACT_CUSTOM_8, false, true, "Custom 9 (P)", touchcontrols::COLOUR_NONE));
    tcCustomButtons->addControl(new touchcontrols::Button("J", touchcontrols::RectF(7, 13, 9, 15), "custom_d", PORT_ACT_CUSTOM_9, false, true, "Custom 10 (Q)", touchcontrols::COLOUR_NONE));

    touchcontrols::QuadSlide *qs1 = new touchcontrols::QuadSlide("quad_slide_1", touchcontrols::RectF(10, 7, 12, 9), "quad_slide", "slide_arrow", PORT_ACT_CUSTOM_10, PORT_ACT_CUSTOM_11,
                                                                 PORT_ACT_CUSTOM_12, PORT_ACT_CUSTOM_13, false, "Quad Slide 1 (R - U)");
    tcCustomButtons->addControl(qs1);

    touchcontrols::QuadSlide *qs2 = new touchcontrols::QuadSlide("quad_slide_2", touchcontrols::RectF(14, 7, 16, 9), "quad_slide", "slide_arrow", PORT_ACT_CUSTOM_14, PORT_ACT_CUSTOM_15,
                                                                 PORT_ACT_CUSTOM_16, PORT_ACT_CUSTOM_17, false, "Quad Slide 2 (V - Y)");
    tcCustomButtons->addControl(qs2);

    qs1->signal.connect(sigc::mem_fun(this, &TouchInterface::customButton));
    qs2->signal.connect(sigc::mem_fun(this, &TouchInterface::customButton));

    tcCustomButtons->signal_button.connect(sigc::mem_fun(this, &TouchInterface::customButton));
    tcCustomButtons->signal_settingsButton.connect(sigc::mem_fun(this, &TouchInterface::customSettingsButton));
    tcCustomButtons->setAlpha(touchSettings.alpha);

    //Gamepad utility -------------------------------------------
    //------------------------------------------------------
    touchcontrols::ButtonGrid *gamepadUtils = new touchcontrols::ButtonGrid("gamepad_grid", touchcontrols::RectF(8, 5, 18, 11), "gamepad_utils_bg", 3, 2);

    gamepadUtils->addCell(0, 0, "back_button", KEY_BACK_BUTTON);
    gamepadUtils->addCell(1, 0, "keyboard", KEY_SHOW_KBRD);
    gamepadUtils->addCell(1, 1, "tild", PORT_ACT_CONSOLE);
    gamepadUtils->addCell(2, 0, "save", PORT_ACT_QUICKSAVE);
    gamepadUtils->addCell(2, 1, "load", PORT_ACT_QUICKLOAD);

    gamepadUtils->signal_outside.connect(sigc::mem_fun(this, &TouchInterface::gameUtilitiesOutside));

    tcGamepadUtility->addControl(gamepadUtils);
    tcGamepadUtility->setAlpha(0.9);
    tcGamepadUtility->signal_button.connect(sigc::mem_fun(this, &TouchInterface::gameUtilitiesButton));

    // Mouse -------------------------------------------
    //------------------------------------------------------
    touchcontrols::Mouse *mouseMouseMenu = new touchcontrols::Mouse("mouse", touchcontrols::RectF(0, 2, 26, 16), "");
    mouseMouseMenu->setHideGraphics(true);
    mouseMouseMenu->setEditable(false);
    tcMouse->addControl(mouseMouseMenu);
    mouseMouseMenu->signal_action.connect(sigc::mem_fun(this, &TouchInterface::mouseMove));

    tcMouse->addControl(new touchcontrols::Button("back", touchcontrols::RectF(0, 0, 2, 2), "back_button", KEY_BACK_BUTTON, false, false, "Back"));
    tcMouse->addControl(new touchcontrols::Button("hide_mouse", touchcontrols::RectF(4, 0, 6, 2), "mouse2", KEY_USE_MOUSE, false, false, "Hide mouse"));
    tcMouse->setAlpha(0.9);
    tcMouse->signal_button.connect(sigc::mem_fun(this, &TouchInterface::mouseButton));

    //---------------------------------------------------------------
    //---------------------------------------------------------------
    controlsContainer.addControlGroup(tcKeyboard);
    controlsContainer.addControlGroup(tcInventory); // before gamemain so touches don't go through
    controlsContainer.addControlGroup(tcGamepadUtility); // before gamemain so touches don't go through
    controlsContainer.addControlGroup(tcForceSelect);
    controlsContainer.addControlGroup(tcCustomButtons);
    controlsContainer.addControlGroup(tcGameMain);
    controlsContainer.addControlGroup(tcYesNo);
    controlsContainer.addControlGroup(tcGameWeapons);

    controlsContainer.addControlGroup(tcMenuMain);
    controlsContainer.addControlGroup(tcWeaponWheel);
    controlsContainer.addControlGroup(tcBlank);
    controlsContainer.addControlGroup(tcMouse);

    std::string
    newSettings = (std::string) filesPath + "/touch_settings_"
    ENGINE_NAME
    ".xml";

    UI_tc = touchcontrols::createDefaultSettingsUI(&controlsContainer, newSettings);
    UI_tc->setAlpha(1);

    tcMenuMain->setXMLFile((std::string) filesPath + "/menu_rtcw.xml");
    tcGameMain->setXMLFile((std::string) filesPath + "/game_"
    ENGINE_NAME
    ".xml");
    tcWeaponWheel->setXMLFile((std::string) filesPath + "/weaponwheel_"
    ENGINE_NAME
    ".xml");
    tcInventory->setXMLFile((std::string) filesPath + "/inventory_"
    ENGINE_NAME
    ".xml");
    tcForceSelect->setXMLFile((std::string) filesPath + "/forceselect_"
    ENGINE_NAME
    ".xml");
    tcGameWeapons->setXMLFile((std::string) filesPath + "/weapons_"
    ENGINE_NAME
    ".xml");
    tcCustomButtons->setXMLFile((std::string) filesPath + "/custom_buttons_0_"
    ENGINE_NAME
    ".xml");
}

void TouchInterface::blankButton(int state, int code)
{
    PortableKeyEvent(state, SDL_SCANCODE_RETURN, 0);
}

void TouchInterface::newFrame()
{
    touchscreemode_t screenMode = PortableGetScreenMode();

    // Hack to show custom buttons while in the menu to bind keys
    if(screenMode == TS_MENU && showCustomMenu == true)
    {
        screenMode = TS_CUSTOM;
    }

    // The menus are tap-to-position, so the on-screen mouse we render isn't used
    // there (the finger replaces it); only show it when the user asked for it.
    if((screenMode == TS_MENU) && useMouse)
        controlsContainer.showMouse(true);
    else
    {
        useMouse = false;
        gotMouseMove = false;
        controlsContainer.showMouse(false);
    }

    // The base mode logic doesn't know about the force panel, so make sure it
    // never lingers once we leave the game screen; keep its dim state current
    // while it is open.
    if(screenMode != TS_GAME && tcForceSelect && tcForceSelect->enabled)
        tcForceSelect->setEnabled(false);

    if(screenMode == TS_GAME && tcForceSelect && tcForceSelect->enabled)
        updateForceSelectAvailability();

    updateTouchScreenModeOut(screenMode);
    updateTouchScreenModeIn(screenMode);

    currentScreenMode = screenMode;
}

void TouchInterface::newGLContext()
{

}

// Adds the force-select pop-up toggle on top of the base game-button handling.
void TouchInterface::gameButton(int state, int code)
{
    if(code == KEY_SHOW_FORCE)
    {
        if(state == 1 && tcForceSelect)
        {
            if(!tcForceSelect->enabled)
            {
                updateForceSelectAvailability();
                tcForceSelect->animateIn(5);
            }
            else
                tcForceSelect->animateOut(5);
        }
        return;
    }

    TouchInterfaceBase::gameButton(state, code);
}

// A force power was chosen from the pop-up: it is selected and used while the
// button is held; close the panel on release.
void TouchInterface::forceSelectButton(int state, int code)
{
    PortableAction(state, code);

    if(!state && tcForceSelect)
        tcForceSelect->animateOut(5);
}
