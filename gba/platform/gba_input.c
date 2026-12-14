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

static inline uint16_t read_buttons(void) {
    return gba_input_override_enabled ? gba_input_override : (uint16_t)(~REG_KEYINPUT & 0x3FF);
}

/* Sampled every VBlank (from the interrupt), so a press shorter than a game frame is not lost
 * when the frame rate is low. */
static volatile uint16_t vbl_pressed;
static uint16_t vbl_prev;
GBA_IWRAM_CODE void gba_input_vblank(void) {
    uint16_t held = read_buttons();
    vbl_pressed |= held & ~vbl_prev;
    vbl_prev = held;
}

void I_GetEvent(void) {
    uint16_t held = read_buttons();
    REG_IME = 0;
    uint16_t pressed = vbl_pressed;
    vbl_pressed = 0;
    REG_IME = 1;
    uint16_t down = (held | pressed) & ~prev_held;      // includes taps already released
    uint16_t up = (prev_held | pressed) & ~held;
    for (int b = 0; b < NUM_BUTTONS; b++) {
        for (int k = 0; k < 3; k++) {
            if (button_keys[b][k] && (down & (1u << b))) post(ev_keydown, button_keys[b][k]);
        }
    }
    for (int b = 0; b < NUM_BUTTONS; b++) {
        for (int k = 0; k < 3; k++) {
            if (button_keys[b][k] && (up & (1u << b))) post(ev_keyup, button_keys[b][k]);
        }
    }
    prev_held = held;
}

void I_InputInit(void) { prev_held = 0; }
void I_BindInputVariables(void) {}
void I_StartTextInput(int x1, int y1, int x2, int y2) { (void)x1; (void)y1; (void)x2; (void)y2; }
void I_StopTextInput(void) {}
