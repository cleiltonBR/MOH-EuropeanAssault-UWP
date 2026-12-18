/**
 * UWP/Xbox icon_swap: the physical pad IS an Xbox pad, so the game's own
 * Xbox button prompts are already the correct art. The desktop GDI
 * redraw (icon_swap.c) exists for keyboard/mouse and PlayStation pads;
 * neither exists in the app container. Matching therefore keeps the
 * original art (the documented "return 0" path), publish/serial stay
 * real, and texmod_downsample is the same pure pixel code.
 */
#include "icon_swap.h"

#include <stdlib.h>
#include <string.h>

static IconView s_view;
static uint32_t s_serial;

void icon_swap_publish(const IconView *v)
{
    if (v && memcmp(&s_view, v, sizeof(s_view)) != 0) {
        s_view = *v;
        s_serial++;
    }
}

uint32_t icon_swap_serial(void)
{
    return s_serial;
}

int icon_swap_match(uint32_t w, uint32_t h, uint32_t block_bytes,
                    const uint8_t *level0, uint32_t bytes, uint64_t *hash)
{
    (void)w; (void)h; (void)block_bytes; (void)level0; (void)bytes;
    if (hash)
        *hash = 0;
    return 0; /* keep the game's original Xbox prompts */
}

int icon_swap_fill(int ic, uint32_t *dst, uint32_t w, uint32_t h)
{
    (void)ic; (void)dst; (void)w; (void)h;
    return 0;
}

int icon_swap_match_sheet(uint32_t w, uint32_t h, uint32_t fmt, uint64_t hash)
{
    (void)w; (void)h; (void)fmt; (void)hash;
    return 0;
}

int icon_swap_fill_sheet(uint32_t *dst, uint32_t w, uint32_t h)
{
    (void)dst; (void)w; (void)h;
    return 0;
}

uint32_t *texmod_load(uint64_t hash, uint32_t *w, uint32_t *h)
{
    /* Texture mods arrive with the M4 import (app data), not GDI+/WIC
     * desktop loaders. No mod folder yet: no replacement. */
    (void)hash; (void)w; (void)h;
    return NULL;
}

void texmod_downsample(const uint32_t *src, uint32_t sw, uint32_t sh,
                       uint32_t *dst)
{
    uint32_t dw = sw > 1 ? sw / 2 : 1;
    uint32_t dh = sh > 1 ? sh / 2 : 1;
    uint32_t x, y;
    for (y = 0; y < dh; y++) {
        for (x = 0; x < dw; x++) {
            uint32_t sx = x * 2, sy = y * 2;
            uint32_t sx1 = sx + 1 < sw ? sx + 1 : sx;
            uint32_t sy1 = sy + 1 < sh ? sy + 1 : sy;
            uint32_t p00 = src[sy * sw + sx], p10 = src[sy * sw + sx1];
            uint32_t p01 = src[sy1 * sw + sx], p11 = src[sy1 * sw + sx1];
            uint32_t r = (((p00 >> 16) & 0xFF) + ((p10 >> 16) & 0xFF) +
                          ((p01 >> 16) & 0xFF) + ((p11 >> 16) & 0xFF)) / 4;
            uint32_t g = (((p00 >> 8) & 0xFF) + ((p10 >> 8) & 0xFF) +
                          ((p01 >> 8) & 0xFF) + ((p11 >> 8) & 0xFF)) / 4;
            uint32_t b = ((p00 & 0xFF) + (p10 & 0xFF) +
                          (p01 & 0xFF) + (p11 & 0xFF)) / 4;
            uint32_t a = (((p00 >> 24) & 0xFF) + ((p10 >> 24) & 0xFF) +
                          ((p01 >> 24) & 0xFF) + ((p11 >> 24) & 0xFF)) / 4;
            dst[y * dw + x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void icon_swap_dump(const uint32_t *argb, uint32_t w, uint32_t h,
                    uint32_t fmt, uint64_t hash)
{
    (void)argb; (void)w; (void)h; (void)fmt; (void)hash;
}
