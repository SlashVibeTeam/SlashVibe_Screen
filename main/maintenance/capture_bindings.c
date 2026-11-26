#include "capture_bindings.h"
#include "sv_hostlink_capture.h"
#include "sv_ui_capture.h"

static esp_err_t take(sv_hostlink_capture_frame_t *frame)
{
    sv_ui_capture_frame_t image;
    esp_err_t result = sv_ui_capture_take(&image);
    if(result != ESP_OK) return result;
    *frame = (sv_hostlink_capture_frame_t){.lease = image.lease, .pixels = image.pixels, .size = image.size,
        .physical_width = image.physical_width, .physical_height = image.physical_height,
        .logical_width = image.logical_width, .logical_height = image.logical_height,
        .rotation = image.rotation, .bytes_per_pixel = image.bytes_per_pixel};
    return ESP_OK;
}
static esp_err_t release(const sv_hostlink_capture_frame_t *frame)
{
    const sv_ui_capture_frame_t image = {.lease = frame->lease, .pixels = frame->pixels};
    return sv_ui_capture_release(&image);
}
esp_err_t sv_capture_bindings_start(void)
{
    const sv_hostlink_capture_provider_t provider = {.take = take, .release = release};
    return sv_hostlink_capture_configure(&provider);
}
