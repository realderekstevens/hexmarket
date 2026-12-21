/* vendor_impl.c - the single translation unit that compiles the
 * implementations of the header-only libraries. */
#define CLAY_IMPLEMENTATION
#include "clay.h"

/* Scripted clicks for screenshot tests (HEXMARKET_CLICKS, see main.c): while
 * test_click_mode is set, raygui sees the scripted pointer and button. */
#include <stdbool.h>
#include "raylib.h"
bool test_click_mode;
Vector2 test_click_pos;
int test_click_state;   /* 0 up, 1 down, 2 released this frame */
#define GUI_POINTER_POSITION (test_click_mode ? test_click_pos : GetMousePosition())
#define GUI_BUTTON_DOWN      (test_click_mode ? test_click_state == 1 : IsMouseButtonDown(MOUSE_LEFT_BUTTON))
#define GUI_BUTTON_PRESSED   (test_click_mode ? false : IsMouseButtonPressed(MOUSE_LEFT_BUTTON))
#define GUI_BUTTON_RELEASED  (test_click_mode ? test_click_state == 2 : IsMouseButtonReleased(MOUSE_LEFT_BUTTON))

#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
