/**
 * UWP/Xbox mkb_input: there is no mouse+keyboard virtual pad in the app
 * container -- the physical Xbox pad is the input, read through
 * XInput/Windows.Gaming.Input. Every entry point therefore reports the
 * layer disabled (its documented off state) and merges nothing; the pad
 * state passes through untouched. Settings values are stored so a
 * settings screen round-trips them, but they drive nothing here.
 */
#include "mkb_input.h"

#include <string.h>

static double s_sens = 1.0;
static int s_invert_y;
static float s_sprint_speed = 1.0f, s_sprint_time = 0.0f, s_sprint_recover = 0.0f;
static int s_icon_mode, s_icon_style;

/* F-key/mouse counters do not exist here: nothing ever accumulates. */
volatile long g_mkb_fov_steps;
volatile unsigned g_mkb_last_btn;
volatile long g_mkb_zoom_steps;
volatile unsigned g_mkb_rt_presses;
volatile double g_mkb_gate_until_ms;
volatile int g_mkb_scoped;
volatile long g_mkb_fog_steps;
volatile long g_mkb_draw_steps;
volatile long g_mkb_pin_toggles;
volatile long g_mkb_cap_toggles;

int mkb_enabled(void) { return 0; }

int mkb_native_aim_take(float *yaw, float *pitch)
{
    if (yaw) *yaw = 0.0f;
    if (pitch) *pitch = 0.0f;
    return 0;
}

int mkb_sprint_query(float *speed, float *secs, float *recover)
{
    if (speed) *speed = s_sprint_speed;
    if (secs) *secs = s_sprint_time;
    if (recover) *recover = s_sprint_recover;
    return 0;
}

int mkb_merge(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    (void)dwPort; (void)pState;
    return 0;
}

double mkb_get_sens(void) { return s_sens; }
void mkb_set_sens(double v) { s_sens = v; }
int mkb_get_invert_y(void) { return s_invert_y; }
void mkb_set_invert_y(int on) { s_invert_y = on; }
float mkb_get_sprint_speed(void) { return s_sprint_speed; }
void mkb_set_sprint_speed(float v) { s_sprint_speed = v; }
float mkb_get_sprint_time(void) { return s_sprint_time; }
void mkb_set_sprint_time(float v) { s_sprint_time = v; }
float mkb_get_sprint_recover(void) { return s_sprint_recover; }
void mkb_set_sprint_recover(float v) { s_sprint_recover = v; }

void mkb_release_all(void) {}
void mkb_sprint_pad_moving(int moving, int tired) { (void)moving; (void)tired; }

int mkb_action_count(void) { return 0; }
const char *mkb_action_label(int a) { (void)a; return ""; }
int mkb_action_keys(int a, unsigned short out[4]) { (void)a; (void)out; return 0; }
void mkb_action_set_keys(int a, const unsigned short *keys, int n)
{ (void)a; (void)keys; (void)n; }
unsigned short mkb_move_key(int dir) { (void)dir; return 0; }
void mkb_set_move_key(int dir, unsigned short code) { (void)dir; (void)code; }
int mkb_pad_buttons(int a, signed char pb[2]) { (void)a; (void)pb; return 0; }
void mkb_action_set_pad(int a, const signed char pb[2]) { (void)a; (void)pb; }
const char *mkb_pad_label(int pb) { (void)pb; return ""; }
void mkb_key_label(unsigned code, char *out, size_t n)
{
    (void)code;
    if (out && n)
        out[0] = '\0';
}
void mkb_bindings_reset(void) {}
void mkb_bindings_write(void *file) { (void)file; }

int mkb_get_icon_mode(void) { return s_icon_mode; }
void mkb_set_icon_mode(int mode) { s_icon_mode = mode; }
int mkb_get_icon_style(void) { return s_icon_style; }
void mkb_set_icon_style(int style) { s_icon_style = style; }
void mkb_note_pad(const XBOX_INPUT_STATE *raw) { (void)raw; }
void mkb_icons_poll(void) {}
void mkb_pad_translate(XBOX_INPUT_STATE *pState) { (void)pState; }

void mkb_snapshot(int n) { (void)n; } /* debug snapshot of merged pad; no virtual pad here */
