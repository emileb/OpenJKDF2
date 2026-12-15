#ifndef touch_interface_h
#define touch_interface_h

#define NO_SEC

#include "touch_interface_base.h"

// OpenJKDF2's TouchInterface. This header must be the one the shared Clibs
// touch_interface_base.cpp / android_jni_inc.cpp see (mobile/ first on the
// include path), see the Psi Touch CLAUDE.md.
class TouchInterface : public TouchInterfaceBase
{
public:
    void createControls(std::string filesPath);

    void openGLEnd();

    void openGLStart();

    void blankButton(int state, int code);

    void newFrame();

    void newGLContext();

    void mouseMove(int action, float x, float y, float mouse_x, float mouse_y);

    // Touch look stick: rightStick() with its joystick values marked as touch, not gamepad.
    void lookStick(float joy_x, float joy_y, float mouse_x, float mouse_y);

    // Force-power pop-up panel (as in the OpenJK module). gameButton() overrides
    // the base to add its show/hide toggle.
    void gameButton(int state, int code);

    void forceSelectButton(int state, int code);

    touchcontrols::TouchControls *tcForceSelect = 0;
};

#endif /* touch_interface_h */
