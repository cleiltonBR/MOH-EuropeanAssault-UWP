/* Screen effects (blood/dirt/rain splatters, stamina bar, grenade timer)
 * for the UWP host.
 *
 * Desktop draws these on a click-through layered GDI+ window over the game
 * window (screen_fx.c); the app container has no such window, so that file
 * is excluded from the UWP build and the six recomp_screenfx_* symbols it
 * exported were unresolved at link (private run #8).
 *
 * This file keeps the real state the game side depends on, with the same
 * semantics as desktop: levels 0..3 per kind (blood/dirt default 2, rain
 * 0, RECOMP_SCREEN_* env overrides), trigger throttling (one splatter per
 * 140 ms per kind, queued requests), sustained rain with strength and
 * 1.5 s refresh window, menu callback registration, and bar/timer values
 * with their 200 ms visibility windows. The host scanout can read the
 * state through recomp_screenfx_uwp_* accessors and draw it; until the
 * host overlay draws splatters, nothing is faked on screen -- the state
 * stays consistent so settings, rain logic and HUD calls behave exactly
 * as on desktop (docs/UWP_M3.md). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FX_BLOOD 0
#define FX_DIRT  1
#define FX_RAIN  2
#define FX_KINDS 3
#define FX_QUEUE 8

typedef struct { int kind; float strength; DWORD born; } FxReq;

static volatile int s_level[FX_KINDS] = { 2, 2, 0 };
static volatile LONG s_init;
static CRITICAL_SECTION s_cs;
static FxReq s_q[FX_QUEUE];
static int s_qn;
static DWORD s_last_trig[FX_KINDS];
static volatile DWORD s_rain_until;
static volatile LONG s_rain_x1000;
static int s_rain_force;
static int (*volatile s_menu_cb)(void);
static volatile DWORD s_bar_until, s_tm_until;
static volatile LONG s_bar_v[5];   /* x0 y0 x1 y1 fill, fractions x1000 */
static volatile LONG s_tm_v[3];    /* x y h, fractions x1000 */
static volatile LONG s_tm_val;     /* tenths of a second */

static void fx_init(void)
{
    if (InterlockedCompareExchange(&s_init, 1, 0))
        return;
    InitializeCriticalSection(&s_cs);
    {
        const char *b = getenv("RECOMP_SCREEN_BLOOD");
        const char *d = getenv("RECOMP_SCREEN_DIRT");
        const char *r = getenv("RECOMP_SCREEN_RAIN");
        const char *rf = getenv("RECOMP_SCREEN_RAIN_FORCE");
        if (b && *b) s_level[FX_BLOOD] = atoi(b) < 0 ? 0 : atoi(b) > 3 ? 3 : atoi(b);
        if (d && *d) s_level[FX_DIRT] = atoi(d) < 0 ? 0 : atoi(d) > 3 ? 3 : atoi(d);
        if (r && *r) s_level[FX_RAIN] = atoi(r) < 0 ? 0 : atoi(r) > 3 ? 3 : atoi(r);
        s_rain_force = rf && *rf == '1';
    }
}

static int fx_kind(int kind)
{
    return kind < 0 ? 0 : kind >= FX_KINDS ? FX_KINDS - 1 : kind;
}

void recomp_screenfx_set_menu_cb(int (*cb)(void))
{
    fx_init();
    s_menu_cb = cb;
}

/* 1 while a menu / pause screen is up (nothing drawn then), per callback. */
int recomp_screenfx_uwp_menu_up(void)
{
    int (*cb)(void) = s_menu_cb;
    return cb ? cb() : 0;
}

void recomp_screenfx_bar(float x0, float y0, float x1, float y1, float fill)
{
    fx_init();
    s_bar_v[0] = (LONG)(x0 * 1000.0f);
    s_bar_v[1] = (LONG)(y0 * 1000.0f);
    s_bar_v[2] = (LONG)(x1 * 1000.0f);
    s_bar_v[3] = (LONG)(y1 * 1000.0f);
    s_bar_v[4] = (LONG)(fill * 1000.0f + 0.5f);
    s_bar_until = GetTickCount() + 200;
}

void recomp_screenfx_timer(float x, float y, float h, int tenths)
{
    fx_init();
    s_tm_v[0] = (LONG)(x * 1000.0f);
    s_tm_v[1] = (LONG)(y * 1000.0f);
    s_tm_v[2] = (LONG)(h * 1000.0f);
    s_tm_val = tenths;
    s_tm_until = GetTickCount() + 200;
}

/* Host scanout accessors: return 1 while the element is in its visibility
 * window, filling fractions (0..1) for drawing. */
int recomp_screenfx_uwp_bar(float *x0, float *y0, float *x1, float *y1,
                            float *fill)
{
    if ((int)(s_bar_until - GetTickCount()) <= 0)
        return 0;
    *x0 = s_bar_v[0] / 1000.0f; *y0 = s_bar_v[1] / 1000.0f;
    *x1 = s_bar_v[2] / 1000.0f; *y1 = s_bar_v[3] / 1000.0f;
    *fill = s_bar_v[4] / 1000.0f;
    return 1;
}

int recomp_screenfx_uwp_timer(float *x, float *y, float *h, int *tenths)
{
    if ((int)(s_tm_until - GetTickCount()) <= 0)
        return 0;
    *x = s_tm_v[0] / 1000.0f; *y = s_tm_v[1] / 1000.0f;
    *h = s_tm_v[2] / 1000.0f; *tenths = (int)s_tm_val;
    return 1;
}

/* No game window in the container: the host owns the CoreWindow. Kept so
 * callers shared with desktop link unchanged; state init still happens. */
void recomp_screenfx_set_game_window(void *hwnd)
{
    (void)hwnd;
    fx_init();
}

int recomp_screenfx_get(int kind)
{
    fx_init();
    return s_level[fx_kind(kind)];
}

void recomp_screenfx_set(int kind, int level)
{
    fx_init();
    s_level[fx_kind(kind)] = level < 0 ? 0 : level > 3 ? 3 : level;
}

void recomp_screenfx_rain(float strength)
{
    fx_init();
    if (strength <= 0.0f) {
        s_rain_until = 0;
        return;
    }
    s_rain_x1000 = (LONG)((strength > 1.0f ? 1.0f : strength) * 1000.0f);
    s_rain_until = GetTickCount() + 1500;
}

int recomp_screenfx_rain_on(void)
{
    fx_init();
    return s_level[FX_RAIN] > 0 &&
           (s_rain_force || (int)(s_rain_until - GetTickCount()) > 0);
}

/* Current rain strength 0..1 while raining, else 0 (host drawing). */
float recomp_screenfx_uwp_rain_strength(void)
{
    return recomp_screenfx_rain_on() ? s_rain_x1000 / 1000.0f : 0.0f;
}

/* strength 0..1; ignored while that effect is off; at most one queued
 * splatter per 140 ms per kind, same as desktop. Requests are kept (with
 * birth time) for the host overlay to consume; stale ones expire. */
void recomp_screenfx_trigger(int kind, float strength)
{
    DWORD now;
    fx_init();
    kind = kind == 1 ? 1 : 0;
    if (s_level[kind] <= 0)
        return;
    now = GetTickCount();
    if (now - s_last_trig[kind] < 140)
        return;
    s_last_trig[kind] = now;
    EnterCriticalSection(&s_cs);
    if (s_qn < FX_QUEUE) {
        s_q[s_qn].kind = kind;
        s_q[s_qn].strength = strength;
        s_q[s_qn].born = now;
        s_qn++;
    }
    LeaveCriticalSection(&s_cs);
}

/* Host overlay: pop one pending splatter request (1 = filled). Requests
 * older than 2 s are dropped instead of drawn late. */
int recomp_screenfx_uwp_pop_trigger(int *kind, float *strength)
{
    int got = 0;
    DWORD now = GetTickCount();
    fx_init();
    EnterCriticalSection(&s_cs);
    while (s_qn > 0) {
        FxReq r = s_q[0];
        memmove(&s_q[0], &s_q[1], sizeof(FxReq) * (size_t)(--s_qn));
        if (now - r.born <= 2000) {
            *kind = r.kind;
            *strength = r.strength;
            got = 1;
            break;
        }
    }
    LeaveCriticalSection(&s_cs);
    return got;
}
