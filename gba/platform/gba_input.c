/* GBA buttons -> Doom key events (vanilla key bindings).
   D-pad: move/turn   A: fire (also Enter/'y' in menus)   B: use
   L/R: strafe        Start: menu (Escape)                 Select: automap */
#include "pico.h"
#include "gba_hw.h"
#include "doomkeys.h"
#include "doomtype.h"
#include "d_event.h"
#include "i_input.h"

#define NUM_BUTTONS 10
/* KEYINPUT bit order: A B Select Start Right Left Up Down R L */
static const int button_keys[NUM_BUTTONS][3] = {
    { KEY_RCTRL, KEY_ENTER, 'y' },      /* A */
    { ' ', 0, 0 },                      /* B */
    { KEY_TAB, 0, 0 },                  /* Select */
    { KEY_ESCAPE, 0, 0 },               /* Start */
    { KEY_RIGHTARROW, 0, 0 },           /* Right */
    { KEY_LEFTARROW, 0, 0 },            /* Left */
    { KEY_UPARROW, 0, 0 },              /* Up */
    { KEY_DOWNARROW, 0, 0 },            /* Down */
    { '.', 0, 0 },                      /* R: strafe right */
    { ',', 0, 0 },                      /* L: strafe left */
};

static uint16_t prev_held;
/* Test harnesses can inject button state here instead of reading KEYINPUT. */
volatile uint16_t gba_input_override;
volatile uint8_t gba_input_override_enabled;

static void post(evtype_t type, int key) {
    event_t ev;
    ev.type = type;
    ev.data1 = key;
    ev.data2 = type == ev_keydown ? key : 0;
    ev.data3 = type == ev_keydown ? key : 0;
    ev.data4 = 0;
    ev.data5 = 0;
    D_PostEvent(&ev);
}

void I_GetEvent(void) {
    uint16_t held = gba_input_override_enabled ? gba_input_override : (uint16_t)(~REG_KEYINPUT & 0x3FF);
    uint16_t changed = held ^ prev_held;
    for (int b = 0; b < NUM_BUTTONS; b++) {
        if (!(changed & (1u << b))) continue;
        evtype_t type = (held & (1u << b)) ? ev_keydown : ev_keyup;
        for (int k = 0; k < 3; k++) {
            if (button_keys[b][k]) post(type, button_keys[b][k]);
        }
    }
    prev_held = held;
}

void I_InputInit(void) { prev_held = 0; }
void I_BindInputVariables(void) {}
void I_StartTextInput(int x1, int y1, int x2, int y2) { (void)x1; (void)y1; (void)x2; (void)y2; }
void I_StopTextInput(void) {}
