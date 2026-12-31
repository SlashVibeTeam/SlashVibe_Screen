#include "slashvibe_sim_capture.h"

#include "sv_screen_geometry.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

bool sv_sim_capture_prepare_directory(const char *path)
{
    if(path == NULL || path[0] == '\0') return false;
    if(mkdir(path, 0755) == 0) return true;
    return errno == EEXIST;
}

/* The cover hides these columns, so no page may draw there. */
static bool covered_columns_are_black(const lv_draw_buf_t *buffer)
{
    for(uint32_t y = 0U; y < buffer->header.h; ++y) {
        const uint16_t *row =
            (const uint16_t *)(buffer->data + y * buffer->header.stride);
        for(uint32_t x = SV_SCREEN_VISIBLE_W; x < buffer->header.w; ++x) {
            if(row[x] == 0U) continue;
            fprintf(stderr, "FAIL covered column drawn at x=%u y=%u\n",
                    (unsigned)x, (unsigned)y);
            return false;
        }
    }
    return true;
}

bool sv_sim_capture_bmp(lv_display_t *display, const char *path, bool full_panel)
{
    if(display == NULL || path == NULL) return false;
    lv_obj_t *screen = lv_display_get_screen_active(display);
    if(screen == NULL) return false;

    /* Captures are an offline host concern. Force one complete redraw so the
     * public direct-mode draw buffer contains a coherent frame even when the
     * preceding animation tick only invalidated a small region. */
    lv_obj_invalidate(screen);
    lv_refr_now(display);
    lv_draw_buf_t *buffer = lv_display_get_buf_active(display);
    if(buffer == NULL || buffer->data == NULL ||
       buffer->header.cf != LV_COLOR_FORMAT_RGB565 ||
       buffer->header.w != SV_SCREEN_PANEL_W ||
       buffer->header.h != SV_SCREEN_H) return false;
    const bool inside = full_panel || covered_columns_are_black(buffer);

    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom(
        buffer->data,
        (int)buffer->header.w,
        (int)buffer->header.h,
        16,
        (int)buffer->header.stride,
        SDL_PIXELFORMAT_RGB565);
    if(surface == NULL) return false;
    int result = SDL_SaveBMP(surface, path);
    SDL_FreeSurface(surface);
    return result == 0 && inside;
}
