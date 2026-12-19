/**
 * UWP/Xbox framebuffer presentation state.
 *
 * On desktop, fb_present.c owns a GDI window and gpu_present.c a D3D11
 * swap chain for it. In the app container there is no window to own: the
 * UWP host owns the CoreWindow and its swap chain (menu host today, game
 * host in M3). This file is the runtime half of that split: it records
 * exactly what the desktop window recorded -- framebuffer address/pitch,
 * AA factor, title, flip stats -- and converts each presented frame into
 * a host-readable ARGB buffer with the same conversion fb_present.c uses.
 * The host scans that buffer out through its own swap chain; nothing is
 * silently dropped, and xbox_FramebufferUwpFrame() is the hand-off.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

extern ptrdiff_t xbox_GetMemoryOffset(void);
/* Log de etapas do host (inicio-jogo.log, flush por linha): presenter
 * fora da bridge kernel -- sem isto uma queda grafica nao nomeia etapa. */
extern void ea1943_stage_log(const char *msg);
static volatile LONG s_stage_set, s_stage_present, s_stage_stats;

static uint32_t s_fb_va, s_fb_pitch, s_fb_width = 640, s_fb_height = 480;
static uint32_t s_fb_aa_sy = 1;
static volatile LONG s_running;
static volatile LONG s_flips;
static volatile LONG s_frame_draws;
static wchar_t s_title[48] = L"European Assault 1943";
static uint32_t *s_present[2];
static volatile LONG s_present_idx;
static volatile LONG s_present_seq;

void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch)
{
    if (InterlockedCompareExchange(&s_stage_set, 1, 0) == 0) {
        char b[128];
        snprintf(b, sizeof b,
                 "grafico: NV2A/presenter definiu framebuffer va=0x%08X pitch=%u",
                 fb_va, pitch);
        ea1943_stage_log(b);
    }
    s_fb_va = fb_va;
    if (pitch)
        s_fb_pitch = pitch;
}

void xbox_FramebufferWindowSetAA(uint32_t sy)
{
    s_fb_aa_sy = sy ? sy : 1;
}

/* Same conversion as fb_present.c's Present: 32-bit copy, 2x-AA stride,
 * 16-bit 565 expansion. Published only once whole. */
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch)
{
    const uint8_t *src;
    LONG next;
    uint32_t bpp, x, y;

    if (!fb_va || !pitch)
        return;
    /* pitch vem do guest: fora de 1..8 bytes/pixel a conversao leria
     * memoria alem do framebuffer e derrubaria o processo no container. */
    if (pitch < s_fb_width || pitch > s_fb_width * 8u)
        return;
    if (InterlockedCompareExchange(&s_stage_present, 1, 0) == 0) {
        char b[128];
        snprintf(b, sizeof b,
                 "grafico: primeiro frame do guest apresentado va=0x%08X pitch=%u",
                 fb_va, pitch);
        ea1943_stage_log(b);
    }
    next = (s_present_idx == 0) ? 1 : 0;
    if (!s_present[next]) {
        s_present[next] = (uint32_t *)calloc((size_t)s_fb_width * s_fb_height, 4);
        if (!s_present[next])
            return;
    }
    bpp = pitch / s_fb_width;
    src = (const uint8_t *)((uintptr_t)fb_va + xbox_GetMemoryOffset());
    for (y = 0; y < s_fb_height; y++) {
        const uint8_t *row = src + (size_t)y * pitch * (bpp == 8 ? s_fb_aa_sy : 1);
        uint32_t *dst = s_present[next] + (size_t)y * s_fb_width;
        if (bpp == 4) {
            memcpy(dst, row, (size_t)s_fb_width * 4);
        } else if (bpp == 8) {
            const uint32_t *p = (const uint32_t *)row;
            for (x = 0; x < s_fb_width; x++)
                dst[x] = p[x * 2];
        } else if (bpp == 2) {
            const uint16_t *p = (const uint16_t *)row;
            for (x = 0; x < s_fb_width; x++) {
                uint16_t v = p[x];
                uint32_t r = (uint32_t)((v >> 11) & 0x1F) * 255u / 31u;
                uint32_t g = (uint32_t)((v >>  5) & 0x3F) * 255u / 63u;
                uint32_t b = (uint32_t)( v        & 0x1F) * 255u / 31u;
                dst[x] = (r << 16) | (g << 8) | b;
            }
        } else {
            memset(dst, 0, (size_t)s_fb_width * 4);
        }
    }
    InterlockedExchange(&s_present_idx, next);
    InterlockedIncrement(&s_present_seq);
}

void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars)
{
    int i;
    for (i = 0; i < max_chars && i < 47 && name[i]; i++)
        s_title[i] = (wchar_t)name[i];
    if (i)
        s_title[i] = 0;
}

/* No HWND in the app container: the host's CoreWindow is not the
 * runtime's to hand out. Callers already treat NULL as "no window". */
void *xbox_FramebufferWindowHwnd(void)
{
    return NULL;
}

void xbox_FramebufferWindowLogicalSize(uint32_t *w, uint32_t *h)
{
    *w = s_fb_width;
    *h = s_fb_height;
}

void xbox_FramebufferWindowGpuShown(void)
{
    /* Host presented through its swap chain; nothing to step aside for. */
}

int xbox_FramebufferWindowPvideoActive(void)
{
    /* PVIDEO overlay compositing is host work in M3; until then the
     * overlay does not claim the screen. */
    return 0;
}

void xbox_FramebufferWindowFrameStats(uint32_t draws)
{
    if (InterlockedCompareExchange(&s_stage_stats, 1, 0) == 0) {
        char b[112];
        snprintf(b, sizeof b,
                 "grafico: primeiro flip NV2A/GPU (draws=%u)", draws);
        ea1943_stage_log(b);
    }
    InterlockedIncrement(&s_flips);
    InterlockedExchange(&s_frame_draws, (LONG)draws);
}

void xbox_FramebufferWindowStart(void)
{
    if (InterlockedCompareExchange(&s_running, 1, 0) == 0) {
        fprintf(stderr, "  [FBWIN-UWP] presentation state active; "
                        "host owns CoreWindow scanout\n");
        ea1943_stage_log("grafico: presenter UWP ativo (host dono do scanout D3D11)");
    }
}

int xbox_FramebufferDumpBmp(const char *path)
{
    FILE *f;
    uint32_t row = ((s_fb_width * 3u) + 3u) & ~3u;
    uint32_t img = row * s_fb_height, total = 54u + img, y, x;
    uint8_t hdr[54], *line;
    const uint32_t *frame = s_present[s_present_idx];

    if (!frame || !s_fb_va)
        return -1;
    f = fopen(path, "wb");
    if (!f)
        return -1;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(hdr + 2, &total, 4);
    hdr[10] = 54; hdr[14] = 40;
    memcpy(hdr + 18, &s_fb_width, 4);
    memcpy(hdr + 22, &s_fb_height, 4);
    hdr[26] = 1; hdr[28] = 24;
    memcpy(hdr + 34, &img, 4);
    fwrite(hdr, 1, sizeof(hdr), f);
    line = (uint8_t *)calloc(1, row);
    if (!line) {
        fclose(f);
        return -1;
    }
    for (y = 0; y < s_fb_height; y++) {
        const uint32_t *src = frame + (size_t)(s_fb_height - 1 - y) * s_fb_width;
        for (x = 0; x < s_fb_width; x++) {
            line[x * 3 + 0] = (uint8_t)(src[x] & 0xFF);
            line[x * 3 + 1] = (uint8_t)((src[x] >> 8) & 0xFF);
            line[x * 3 + 2] = (uint8_t)((src[x] >> 16) & 0xFF);
        }
        fwrite(line, 1, row, f);
    }
    free(line);
    fclose(f);
    return 0;
}

/* Host hand-off (M3): latest converted frame, or NULL before first flip.
 * seq increments per presented frame so the host can skip duplicates. */
const uint32_t *xbox_FramebufferUwpFrame(uint32_t *w, uint32_t *h, long *seq)
{
    if (w) *w = s_fb_width;
    if (h) *h = s_fb_height;
    if (seq) *seq = s_present_seq;
    return s_present[s_present_idx];
}

/* Symbols fb_present.c provided on desktop. */
volatile LONG g_screenshot_request;
volatile LONG g_audio_mark; /* F8 marker (apu_vp RECOMP_APU_3D log) */
volatile LONG g_fb_capture_request; /* desktop F-key capture; host owns captures */
volatile int g_suppress_present; /* PB replay suppresses scanout (d3d8_gl.c on desktop) */
volatile int g_show_fps;

void recomp_osd_show(const char *msg)
{
    fprintf(stderr, "  [OSD] %s\n", msg ? msg : "");
}
