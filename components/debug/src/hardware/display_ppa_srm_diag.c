#include "display_ppa_srm_diag.h"

#include <stdbool.h>
#include <ctype.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "driver/ppa.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal/color_hal.h"
#include "hal/ppa_ll.h"

#define DISPLAY_PPA_SRM_DIAG_ALIGN_UP(num, align) (((num) + ((align) - 1U)) & ~((align) - 1U))
#define DISPLAY_PPA_SRM_DIAG_BUF_ALIGN 128U
#define DISPLAY_PPA_SRM_DIAG_TIMEOUT_MS 2000U
#define DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX 16U
#define DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W 64U
#define DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H 64U
#define DISPLAY_PPA_SRM_DIAG_SEARCH_PIC_W 96U
#define DISPLAY_PPA_SRM_DIAG_SEARCH_PIC_H 96U
#define DISPLAY_PPA_SRM_DIAG_LOOP_DEFAULT 50U
#define DISPLAY_PPA_SRM_DIAG_LOOP_MAX 1000U
#define DISPLAY_PPA_SRM_DIAG_STRESS_DEFAULT 1000U
#define DISPLAY_PPA_SRM_DIAG_STRESS_MAX 50000U
#define DISPLAY_PPA_SRM_DIAG_STRESS_PROGRESS_STEP 500U
#define DISPLAY_PPA_SRM_DIAG_CASE_ARG_MAX 512U
#define DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM 2048U
#define DISPLAY_PPA_SRM_DIAG_CASE_MAX_BUFFER (8U * 1024U * 1024U)
#define DISPLAY_PPA_SRM_DIAG_LINE_MAX 2048U
#define DISPLAY_PPA_SRM_DIAG_CASE(rot, cm, name, bw, bh, sx, sy) \
    {                                                           \
        .rotation = (rot),                                      \
        .color_mode = (cm),                                     \
        .color_name = (name),                                   \
        .block_w = (bw),                                        \
        .block_h = (bh),                                        \
        .scale_x = (sx),                                        \
        .scale_y = (sy),                                        \
    }

typedef struct {
    ppa_srm_rotation_angle_t rotation;
    ppa_srm_color_mode_t color_mode;
    const char *color_name;
    uint32_t block_w;
    uint32_t block_h;
    float scale_x;
    float scale_y;
    uint32_t in_offset_x;
    uint32_t in_offset_y;
    uint32_t out_offset_x;
    uint32_t out_offset_y;
    uint32_t out_pic_w;
    uint32_t out_pic_h;
    bool mirror_x;
    bool mirror_y;
} display_ppa_srm_diag_case_t;

typedef struct {
    uint32_t pic_w;
    uint32_t pic_h;
} display_ppa_srm_diag_run_config_t;

typedef struct {
    uint32_t in_block_w;
    uint32_t in_block_h;
    uint32_t scale_x_int;
    uint32_t scale_x_frag;
    uint32_t scale_y_int;
    uint32_t scale_y_frag;
    uint32_t w_out;
    uint32_t w_left;
    uint32_t h_in_left;
    uint32_t h_left;
    uint32_t w_divisor;
    uint32_t h_mb;
    uint32_t out_pixel_depth;
    uint32_t fifo_depth_bits;
    bool bypass;
} display_ppa_srm_diag_bypass_calc_t;

typedef struct {
    char lines[3][DISPLAY_PPA_SRM_DIAG_LINE_MAX];
    size_t count;
} display_ppa_srm_diag_capture_t;

static const display_ppa_srm_diag_case_t s_loop_cases[] = {
    DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
    DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
    DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
    DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
};

static bool display_ppa_srm_diag_done_cb(ppa_client_handle_t ppa_client,
                                         ppa_event_data_t *event_data,
                                         void *user_data)
{
    (void)ppa_client;
    (void)event_data;

    BaseType_t high_priority_task_woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user_data, &high_priority_task_woken);
    return high_priority_task_woken == pdTRUE;
}

static void display_ppa_srm_diag_emit(display_ppa_srm_diag_emit_cb_t emit,
                                      void *user_ctx,
                                      const char *line)
{
    if(emit != NULL) {
        emit(line, user_ctx);
    }
}

static void display_ppa_srm_diag_capture_emit(const char *line, void *user_ctx)
{
    display_ppa_srm_diag_capture_t *capture = (display_ppa_srm_diag_capture_t *)user_ctx;
    if(capture == NULL || line == NULL || capture->count >= (sizeof(capture->lines) / sizeof(capture->lines[0]))) {
        return;
    }
    snprintf(capture->lines[capture->count], sizeof(capture->lines[capture->count]), "%s", line);
    capture->count++;
}

static uint32_t display_ppa_srm_diag_scaled_len(uint32_t len, float scale)
{
    uint32_t out = (uint32_t)(len * scale);
    return out == 0U ? 1U : out;
}

static void display_ppa_srm_diag_scale_parts(float scale, uint32_t *scale_int, uint32_t *scale_frag)
{
    *scale_int = (uint32_t)scale;
    *scale_frag = (uint32_t)(scale * DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX) &
                  (DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX - 1U);
}

static uint32_t display_ppa_srm_diag_scale_fixed(uint32_t len, uint32_t scale_int, uint32_t scale_frag)
{
    return len * scale_int + len * scale_frag / DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX;
}

static uint32_t display_ppa_srm_diag_w_divisor(ppa_srm_color_mode_t color_mode)
{
    return (color_mode == PPA_SRM_COLOR_MODE_ARGB8888 || color_mode == PPA_SRM_COLOR_MODE_RGB888) ? 32U : 64U;
}

static uint32_t display_ppa_srm_diag_pixel_depth(ppa_srm_color_mode_t color_mode)
{
    switch(color_mode) {
    case PPA_SRM_COLOR_MODE_ARGB8888:
        return 32U;
    case PPA_SRM_COLOR_MODE_RGB888:
    case PPA_SRM_COLOR_MODE_YUV444:
        return 24U;
    case PPA_SRM_COLOR_MODE_RGB565:
    case PPA_SRM_COLOR_MODE_YUV422_UYVY:
    case PPA_SRM_COLOR_MODE_YUV422_VYUY:
    case PPA_SRM_COLOR_MODE_YUV422_YUYV:
    case PPA_SRM_COLOR_MODE_YUV422_YVYU:
        return 16U;
    case PPA_SRM_COLOR_MODE_YUV420:
        return 12U;
    case PPA_SRM_COLOR_MODE_GRAY8:
        return 8U;
    default:
        break;
    }

    color_space_pixel_format_t pixel_format = {
        .color_type_id = color_mode,
    };
    return color_hal_pixel_format_get_bit_depth(pixel_format);
}

static uint32_t display_ppa_srm_diag_image_size(uint32_t pic_w,
                                                uint32_t pic_h,
                                                ppa_srm_color_mode_t color_mode)
{
    const uint32_t pixel_depth = display_ppa_srm_diag_pixel_depth(color_mode);
    const uint64_t bit_size = (uint64_t)pic_w * (uint64_t)pic_h * (uint64_t)pixel_depth;
    const uint64_t byte_size = (bit_size + 7U) / 8U;
    return byte_size > UINT32_MAX ? UINT32_MAX : (uint32_t)byte_size;
}

static display_ppa_srm_diag_bypass_calc_t display_ppa_srm_diag_calc_bypass(const display_ppa_srm_diag_case_t *test_case,
                                                                           bool rotate_dimensions,
                                                                           uint32_t h_mb)
{
    display_ppa_srm_diag_bypass_calc_t calc = {
        .h_mb = h_mb,
        .fifo_depth_bits = 12U * 128U,
    };
    uint32_t scale_x_int = 0;
    uint32_t scale_x_frag = 0;
    uint32_t scale_y_int = 0;
    uint32_t scale_y_frag = 0;
    display_ppa_srm_diag_scale_parts(test_case->scale_x, &scale_x_int, &scale_x_frag);
    display_ppa_srm_diag_scale_parts(test_case->scale_y, &scale_y_int, &scale_y_frag);

    uint32_t in_block_w = test_case->block_w;
    uint32_t in_block_h = test_case->block_h;
    if(rotate_dimensions) {
        in_block_w = test_case->block_h;
        in_block_h = test_case->block_w;
        uint32_t tmp_int = scale_x_int;
        uint32_t tmp_frag = scale_x_frag;
        scale_x_int = scale_y_int;
        scale_x_frag = scale_y_frag;
        scale_y_int = tmp_int;
        scale_y_frag = tmp_frag;
    }

    calc.in_block_w = in_block_w;
    calc.in_block_h = in_block_h;
    calc.scale_x_int = scale_x_int;
    calc.scale_x_frag = scale_x_frag;
    calc.scale_y_int = scale_y_int;
    calc.scale_y_frag = scale_y_frag;
    calc.w_divisor = display_ppa_srm_diag_w_divisor(test_case->color_mode);
    calc.out_pixel_depth = display_ppa_srm_diag_pixel_depth(test_case->color_mode);
    calc.w_out = display_ppa_srm_diag_scale_fixed(in_block_w, scale_x_int, scale_x_frag);
    calc.w_left = calc.w_out % calc.w_divisor;
    calc.w_left = (calc.w_left == 0U) ? calc.w_divisor : calc.w_left;
    calc.h_in_left = in_block_h % h_mb;
    calc.h_in_left = (calc.h_in_left == 0U) ? h_mb : calc.h_in_left;
    calc.h_left = display_ppa_srm_diag_scale_fixed(calc.h_in_left, scale_y_int, scale_y_frag);

    calc.bypass = ((calc.w_out > calc.w_divisor) || (in_block_h > h_mb)) &&
                  ((calc.w_left * calc.h_left * calc.out_pixel_depth) < calc.fifo_depth_bits);
    return calc;
}

static bool display_ppa_srm_diag_predict_bypass(const display_ppa_srm_diag_case_t *test_case,
                                                bool rotate_dimensions,
                                                uint32_t h_mb)
{
    return display_ppa_srm_diag_calc_bypass(test_case, rotate_dimensions, h_mb).bypass;
}

static uint32_t display_ppa_srm_diag_actual_h_mb(void)
{
    return ppa_ll_srm_get_mb_size(PPA_LL_GET_HW) == PPA_LL_SRM_MB_SIZE_16_16 ? 16U : 32U;
}

static bool display_ppa_srm_diag_reg_bypass(void)
{
    return (PPA_LL_GET_HW)->sr_byte_order.sr_macro_bk_ro_bypass != 0;
}

static void *display_ppa_srm_diag_alloc(size_t size)
{
    void *buf = heap_caps_aligned_alloc(DISPLAY_PPA_SRM_DIAG_BUF_ALIGN,
                                        size,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if(buf == NULL) {
        buf = heap_caps_aligned_alloc(DISPLAY_PPA_SRM_DIAG_BUF_ALIGN,
                                      size,
                                      MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    }
    if(buf != NULL) {
        memset(buf, 0x5A, size);
    }
    return buf;
}

static esp_err_t display_ppa_srm_diag_run_case(const display_ppa_srm_diag_case_t *test_case,
                                               const display_ppa_srm_diag_run_config_t *run_config,
                                               size_t case_index,
                                               size_t case_count,
                                               display_ppa_srm_diag_emit_cb_t emit,
                                               void *user_ctx)
{
    const uint32_t in_pic_w = run_config != NULL ? run_config->pic_w : DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W;
    const uint32_t in_pic_h = run_config != NULL ? run_config->pic_h : DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H;
    const ppa_srm_color_mode_t color_mode = test_case->color_mode;
    const uint32_t in_buf_size = DISPLAY_PPA_SRM_DIAG_ALIGN_UP(display_ppa_srm_diag_image_size(in_pic_w,
                                                                                                in_pic_h,
                                                                                                color_mode),
                                                               DISPLAY_PPA_SRM_DIAG_BUF_ALIGN);
    const bool rotated = test_case->rotation == PPA_SRM_ROTATION_ANGLE_90 ||
                         test_case->rotation == PPA_SRM_ROTATION_ANGLE_270;
    const uint32_t out_block_w = rotated ?
                                 display_ppa_srm_diag_scaled_len(test_case->block_h, test_case->scale_y) :
                                 display_ppa_srm_diag_scaled_len(test_case->block_w, test_case->scale_x);
    const uint32_t out_block_h = rotated ?
                                 display_ppa_srm_diag_scaled_len(test_case->block_w, test_case->scale_x) :
                                 display_ppa_srm_diag_scaled_len(test_case->block_h, test_case->scale_y);
    const uint32_t out_pic_w = test_case->out_pic_w != 0U ?
                               test_case->out_pic_w :
                               out_block_w + test_case->out_offset_x;
    const uint32_t out_pic_h = test_case->out_pic_h != 0U ?
                               test_case->out_pic_h :
                               out_block_h + test_case->out_offset_y;
    const uint32_t out_buf_size = DISPLAY_PPA_SRM_DIAG_ALIGN_UP(display_ppa_srm_diag_image_size(out_pic_w,
                                                                                                 out_pic_h,
                                                                                                 color_mode),
                                                                DISPLAY_PPA_SRM_DIAG_BUF_ALIGN);

    uint8_t *in_buf = display_ppa_srm_diag_alloc(in_buf_size);
    uint8_t *out_buf = display_ppa_srm_diag_alloc(out_buf_size);
    SemaphoreHandle_t done_sem = xSemaphoreCreateBinary();
    ppa_client_handle_t client = NULL;
    esp_err_t ret = ESP_OK;
    esp_err_t register_ret = ESP_OK;
    esp_err_t callback_ret = ESP_OK;
    esp_err_t op_ret = ESP_OK;
    esp_err_t unregister_ret = ESP_OK;
    bool completed = false;
    bool keep_dma_resources = false;
    const bool reg_bypass_before = display_ppa_srm_diag_reg_bypass();
    bool reg_bypass_after = reg_bypass_before;
    char line[DISPLAY_PPA_SRM_DIAG_LINE_MAX];

    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_TEST NEXT index=%lu/%lu cm=%s rotation=%d block=%lux%lu scale=%.3f/%.3f pic=%lux%lu in_off=%lux%lu out=%lux%lu out_off=%lux%lu mirror=%d/%d",
             (unsigned long)(case_index + 1U),
             (unsigned long)case_count,
             test_case->color_name,
             test_case->rotation,
             (unsigned long)test_case->block_w,
             (unsigned long)test_case->block_h,
             (double)test_case->scale_x,
             (double)test_case->scale_y,
             (unsigned long)in_pic_w,
             (unsigned long)in_pic_h,
             (unsigned long)test_case->in_offset_x,
             (unsigned long)test_case->in_offset_y,
             (unsigned long)out_pic_w,
             (unsigned long)out_pic_h,
             (unsigned long)test_case->out_offset_x,
             (unsigned long)test_case->out_offset_y,
             test_case->mirror_x ? 1 : 0,
             test_case->mirror_y ? 1 : 0);
    display_ppa_srm_diag_emit(emit, user_ctx, line);

    if(in_buf == NULL || out_buf == NULL || done_sem == NULL) {
        ret = ESP_ERR_NO_MEM;
        goto done;
    }

    ppa_client_config_t client_config = {
        .oper_type = PPA_OPERATION_SRM,
        .max_pending_trans_num = 1,
    };
    register_ret = ppa_register_client(&client_config, &client);
    if(register_ret != ESP_OK) {
        ret = register_ret;
        goto done;
    }

    ppa_event_callbacks_t callbacks = {
        .on_trans_done = display_ppa_srm_diag_done_cb,
    };
    callback_ret = ppa_client_register_event_callbacks(client, &callbacks);
    if(callback_ret != ESP_OK) {
        ret = callback_ret;
        goto done;
    }

    ppa_srm_oper_config_t oper_config = {
        .in.buffer = in_buf,
        .in.pic_w = in_pic_w,
        .in.pic_h = in_pic_h,
        .in.block_w = test_case->block_w,
        .in.block_h = test_case->block_h,
        .in.block_offset_x = test_case->in_offset_x,
        .in.block_offset_y = test_case->in_offset_y,
        .in.srm_cm = color_mode,

        .out.buffer = out_buf,
        .out.buffer_size = out_buf_size,
        .out.pic_w = out_pic_w,
        .out.pic_h = out_pic_h,
        .out.block_offset_x = test_case->out_offset_x,
        .out.block_offset_y = test_case->out_offset_y,
        .out.srm_cm = color_mode,

        .rotation_angle = test_case->rotation,
        .scale_x = test_case->scale_x,
        .scale_y = test_case->scale_y,
        .mirror_x = test_case->mirror_x,
        .mirror_y = test_case->mirror_y,
        .mode = PPA_TRANS_MODE_NON_BLOCKING,
        .user_data = done_sem,
    };

    op_ret = ppa_do_scale_rotate_mirror(client, &oper_config);
    if(op_ret == ESP_OK) {
        completed = xSemaphoreTake(done_sem, pdMS_TO_TICKS(DISPLAY_PPA_SRM_DIAG_TIMEOUT_MS)) == pdTRUE;
        ret = completed ? ESP_OK : ESP_ERR_TIMEOUT;
    } else {
        ret = op_ret;
    }
    reg_bypass_after = display_ppa_srm_diag_reg_bypass();

done:
    if(client != NULL) {
        unregister_ret = ppa_unregister_client(client);
        if(ret == ESP_OK && unregister_ret != ESP_OK) {
            ret = unregister_ret;
        }
        if(unregister_ret == ESP_ERR_INVALID_STATE) {
            keep_dma_resources = true;
        }
    }

    const bool bypass_old16 = display_ppa_srm_diag_predict_bypass(test_case, false, 16U);
    const bool bypass_new16 = display_ppa_srm_diag_predict_bypass(test_case, rotated, 16U);
    const bool bypass_old32 = display_ppa_srm_diag_predict_bypass(test_case, false, 32U);
    const bool bypass_new32 = display_ppa_srm_diag_predict_bypass(test_case, rotated, 32U);
    const uint32_t actual_h_mb = display_ppa_srm_diag_actual_h_mb();
    const display_ppa_srm_diag_bypass_calc_t old_actual_calc =
        display_ppa_srm_diag_calc_bypass(test_case, false, actual_h_mb);
    const display_ppa_srm_diag_bypass_calc_t new_actual_calc =
        display_ppa_srm_diag_calc_bypass(test_case, rotated, actual_h_mb);
    const bool bypass_old_actual = old_actual_calc.bypass;
    const bool bypass_new_actual = new_actual_calc.bypass;

    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_TEST CASE index=%lu/%lu cm=%s rotation=%d block=%lux%lu scale=%.3f/%.3f pic=%lux%lu in_off=%lux%lu out_block=%lux%lu out=%lux%lu out_off=%lux%lu mirror=%d/%d out_bytes=%lu actual_mb=%lu bypass_old16=%d new16=%d old32=%d new32=%d old_actual=%d new_actual=%d old_calc=w%lu_h%lu_s%lu.%lu/%lu.%lu_wo%lu_wl%lu_hi%lu_hl%lu_wd%lu_pd%lu_fd%lu new_calc=w%lu_h%lu_s%lu.%lu/%lu.%lu_wo%lu_wl%lu_hi%lu_hl%lu_wd%lu_pd%lu_fd%lu reg_before=%d reg_after=%d reg=%s cb=%s op=%s completed=%d unreg=%s result=%s",
             (unsigned long)(case_index + 1U),
             (unsigned long)case_count,
             test_case->color_name,
             test_case->rotation,
             (unsigned long)test_case->block_w,
             (unsigned long)test_case->block_h,
             (double)test_case->scale_x,
             (double)test_case->scale_y,
             (unsigned long)in_pic_w,
             (unsigned long)in_pic_h,
             (unsigned long)test_case->in_offset_x,
             (unsigned long)test_case->in_offset_y,
             (unsigned long)out_block_w,
             (unsigned long)out_block_h,
             (unsigned long)out_pic_w,
             (unsigned long)out_pic_h,
             (unsigned long)test_case->out_offset_x,
             (unsigned long)test_case->out_offset_y,
             test_case->mirror_x ? 1 : 0,
             test_case->mirror_y ? 1 : 0,
             (unsigned long)out_buf_size,
             (unsigned long)actual_h_mb,
             bypass_old16 ? 1 : 0,
             bypass_new16 ? 1 : 0,
             bypass_old32 ? 1 : 0,
             bypass_new32 ? 1 : 0,
             bypass_old_actual ? 1 : 0,
             bypass_new_actual ? 1 : 0,
             (unsigned long)old_actual_calc.in_block_w,
             (unsigned long)old_actual_calc.in_block_h,
             (unsigned long)old_actual_calc.scale_x_int,
             (unsigned long)old_actual_calc.scale_x_frag,
             (unsigned long)old_actual_calc.scale_y_int,
             (unsigned long)old_actual_calc.scale_y_frag,
             (unsigned long)old_actual_calc.w_out,
             (unsigned long)old_actual_calc.w_left,
             (unsigned long)old_actual_calc.h_in_left,
             (unsigned long)old_actual_calc.h_left,
             (unsigned long)old_actual_calc.w_divisor,
             (unsigned long)old_actual_calc.out_pixel_depth,
             (unsigned long)old_actual_calc.fifo_depth_bits,
             (unsigned long)new_actual_calc.in_block_w,
             (unsigned long)new_actual_calc.in_block_h,
             (unsigned long)new_actual_calc.scale_x_int,
             (unsigned long)new_actual_calc.scale_x_frag,
             (unsigned long)new_actual_calc.scale_y_int,
             (unsigned long)new_actual_calc.scale_y_frag,
             (unsigned long)new_actual_calc.w_out,
             (unsigned long)new_actual_calc.w_left,
             (unsigned long)new_actual_calc.h_in_left,
             (unsigned long)new_actual_calc.h_left,
             (unsigned long)new_actual_calc.w_divisor,
             (unsigned long)new_actual_calc.out_pixel_depth,
             (unsigned long)new_actual_calc.fifo_depth_bits,
             reg_bypass_before ? 1 : 0,
             reg_bypass_after ? 1 : 0,
             esp_err_to_name(register_ret),
             esp_err_to_name(callback_ret),
             esp_err_to_name(op_ret),
             completed ? 1 : 0,
             esp_err_to_name(unregister_ret),
             esp_err_to_name(ret));
    display_ppa_srm_diag_emit(emit, user_ctx, line);

    if(done_sem != NULL && !keep_dma_resources) {
        vSemaphoreDelete(done_sem);
    }
    if(!keep_dma_resources) {
        free(in_buf);
        free(out_buf);
    }
    return ret;
}

static esp_err_t display_ppa_srm_diag_run_cases(const char *tag,
                                                const display_ppa_srm_diag_case_t *test_cases,
                                                size_t case_count,
                                                const display_ppa_srm_diag_run_config_t *run_config,
                                                display_ppa_srm_diag_emit_cb_t emit,
                                                void *user_ctx)
{
    char line[128];
    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_%s START cases=%lu timeout_ms=%u pic=%lux%lu",
             tag,
             (unsigned long)case_count,
             (unsigned)DISPLAY_PPA_SRM_DIAG_TIMEOUT_MS,
             (unsigned long)(run_config != NULL ? run_config->pic_w : DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W),
             (unsigned long)(run_config != NULL ? run_config->pic_h : DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H));
    display_ppa_srm_diag_emit(emit, user_ctx, line);

    esp_err_t first_error = ESP_OK;
    size_t cases_run = 0;
    for(size_t i = 0; i < case_count; i++) {
        esp_err_t ret = display_ppa_srm_diag_run_case(&test_cases[i], run_config, i, case_count, emit, user_ctx);
        cases_run++;
        if(first_error == ESP_OK && ret != ESP_OK) {
            first_error = ret;
            break;
        }
    }

    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_%s DONE result=%s cases_run=%lu cases_total=%lu",
             tag,
             esp_err_to_name(first_error),
             (unsigned long)cases_run,
             (unsigned long)case_count);
    display_ppa_srm_diag_emit(emit, user_ctx, line);
    return first_error;
}

static bool display_ppa_srm_diag_token_equals(const char *lhs, const char *rhs)
{
    if(lhs == NULL || rhs == NULL) {
        return false;
    }
    while(*lhs != '\0' && *rhs != '\0') {
        if(toupper((unsigned char)*lhs) != toupper((unsigned char)*rhs)) {
            return false;
        }
        lhs++;
        rhs++;
    }
    return *lhs == '\0' && *rhs == '\0';
}

static const char *display_ppa_srm_diag_color_name(ppa_srm_color_mode_t color_mode)
{
    switch(color_mode) {
    case PPA_SRM_COLOR_MODE_ARGB8888:
        return "ARGB8888";
    case PPA_SRM_COLOR_MODE_RGB888:
        return "RGB888";
    case PPA_SRM_COLOR_MODE_RGB565:
        return "RGB565";
    case PPA_SRM_COLOR_MODE_YUV420:
        return "YUV420";
    case PPA_SRM_COLOR_MODE_YUV444:
        return "YUV444";
    case PPA_SRM_COLOR_MODE_YUV422_UYVY:
        return "YUV422_UYVY";
    case PPA_SRM_COLOR_MODE_YUV422_VYUY:
        return "YUV422_VYUY";
    case PPA_SRM_COLOR_MODE_YUV422_YUYV:
        return "YUV422_YUYV";
    case PPA_SRM_COLOR_MODE_YUV422_YVYU:
        return "YUV422_YVYU";
    case PPA_SRM_COLOR_MODE_GRAY8:
        return "GRAY8";
    default:
        return "UNKNOWN";
    }
}

static bool display_ppa_srm_diag_parse_color(const char *text, ppa_srm_color_mode_t *out)
{
    if(text == NULL || out == NULL) {
        return false;
    }
    if(display_ppa_srm_diag_token_equals(text, "ARGB8888") ||
       display_ppa_srm_diag_token_equals(text, "ARGB")) {
        *out = PPA_SRM_COLOR_MODE_ARGB8888;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "RGB888")) {
        *out = PPA_SRM_COLOR_MODE_RGB888;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "RGB565")) {
        *out = PPA_SRM_COLOR_MODE_RGB565;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "YUV420")) {
        *out = PPA_SRM_COLOR_MODE_YUV420;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "YUV444")) {
        *out = PPA_SRM_COLOR_MODE_YUV444;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "YUV422") ||
       display_ppa_srm_diag_token_equals(text, "UYVY") ||
       display_ppa_srm_diag_token_equals(text, "YUV422_UYVY")) {
        *out = PPA_SRM_COLOR_MODE_YUV422_UYVY;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "VYUY") ||
       display_ppa_srm_diag_token_equals(text, "YUV422_VYUY")) {
        *out = PPA_SRM_COLOR_MODE_YUV422_VYUY;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "YUYV") ||
       display_ppa_srm_diag_token_equals(text, "YUV422_YUYV")) {
        *out = PPA_SRM_COLOR_MODE_YUV422_YUYV;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "YVYU") ||
       display_ppa_srm_diag_token_equals(text, "YUV422_YVYU")) {
        *out = PPA_SRM_COLOR_MODE_YUV422_YVYU;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "GRAY8") ||
       display_ppa_srm_diag_token_equals(text, "GRAY")) {
        *out = PPA_SRM_COLOR_MODE_GRAY8;
        return true;
    }
    return false;
}

static bool display_ppa_srm_diag_parse_u32(const char *text, uint32_t *out)
{
    if(text == NULL || *text == '\0' || out == NULL) {
        return false;
    }
    char *end = NULL;
    unsigned long value = strtoul(text, &end, 0);
    if(end == text || *end != '\0' || value > UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)value;
    return true;
}

static bool display_ppa_srm_diag_parse_float_arg(const char *text, float *out)
{
    if(text == NULL || *text == '\0' || out == NULL) {
        return false;
    }
    char *end = NULL;
    float value = strtof(text, &end);
    if(end == text || *end != '\0') {
        return false;
    }
    *out = value;
    return true;
}

static bool display_ppa_srm_diag_parse_bool_arg(const char *text, bool *out)
{
    if(text == NULL || out == NULL) {
        return false;
    }
    if(display_ppa_srm_diag_token_equals(text, "1") ||
       display_ppa_srm_diag_token_equals(text, "true") ||
       display_ppa_srm_diag_token_equals(text, "on") ||
       display_ppa_srm_diag_token_equals(text, "yes")) {
        *out = true;
        return true;
    }
    if(display_ppa_srm_diag_token_equals(text, "0") ||
       display_ppa_srm_diag_token_equals(text, "false") ||
       display_ppa_srm_diag_token_equals(text, "off") ||
       display_ppa_srm_diag_token_equals(text, "no")) {
        *out = false;
        return true;
    }
    return false;
}

static bool display_ppa_srm_diag_parse_rotation(const char *text, ppa_srm_rotation_angle_t *out)
{
    uint32_t value = 0;
    if(!display_ppa_srm_diag_parse_u32(text, &value) || out == NULL) {
        return false;
    }
    switch(value) {
    case 0:
        *out = PPA_SRM_ROTATION_ANGLE_0;
        return true;
    case 1:
    case 90:
        *out = PPA_SRM_ROTATION_ANGLE_90;
        return true;
    case 2:
    case 180:
        *out = PPA_SRM_ROTATION_ANGLE_180;
        return true;
    case 3:
    case 270:
        *out = PPA_SRM_ROTATION_ANGLE_270;
        return true;
    default:
        return false;
    }
}

static bool display_ppa_srm_diag_case_is_safe(const display_ppa_srm_diag_case_t *test_case,
                                              const display_ppa_srm_diag_run_config_t *run_config)
{
    if(test_case == NULL || run_config == NULL ||
       test_case->block_w == 0U || test_case->block_h == 0U ||
       run_config->pic_w == 0U || run_config->pic_h == 0U ||
       test_case->scale_x < (1.0f / DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX) ||
       test_case->scale_y < (1.0f / DISPLAY_PPA_SRM_DIAG_SCALE_FRAG_MAX) ||
       test_case->scale_x >= 16.0f || test_case->scale_y >= 16.0f) {
        return false;
    }
    if(run_config->pic_w > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM ||
       run_config->pic_h > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM ||
       test_case->out_pic_w > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM ||
       test_case->out_pic_h > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM) {
        return false;
    }
    if(test_case->in_offset_x > run_config->pic_w ||
       test_case->in_offset_y > run_config->pic_h ||
       test_case->block_w > (run_config->pic_w - test_case->in_offset_x) ||
       test_case->block_h > (run_config->pic_h - test_case->in_offset_y)) {
        return false;
    }

    const bool rotated = test_case->rotation == PPA_SRM_ROTATION_ANGLE_90 ||
                         test_case->rotation == PPA_SRM_ROTATION_ANGLE_270;
    const uint32_t out_block_w = rotated ?
                                 display_ppa_srm_diag_scaled_len(test_case->block_h, test_case->scale_y) :
                                 display_ppa_srm_diag_scaled_len(test_case->block_w, test_case->scale_x);
    const uint32_t out_block_h = rotated ?
                                 display_ppa_srm_diag_scaled_len(test_case->block_w, test_case->scale_x) :
                                 display_ppa_srm_diag_scaled_len(test_case->block_h, test_case->scale_y);
    const uint32_t out_pic_w = test_case->out_pic_w != 0U ?
                               test_case->out_pic_w :
                               out_block_w + test_case->out_offset_x;
    const uint32_t out_pic_h = test_case->out_pic_h != 0U ?
                               test_case->out_pic_h :
                               out_block_h + test_case->out_offset_y;
    if(out_pic_w == 0U || out_pic_h == 0U ||
       out_pic_w > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM ||
       out_pic_h > DISPLAY_PPA_SRM_DIAG_CASE_MAX_DIM ||
       test_case->out_offset_x > out_pic_w ||
       test_case->out_offset_y > out_pic_h ||
       out_block_w > (out_pic_w - test_case->out_offset_x) ||
       out_block_h > (out_pic_h - test_case->out_offset_y)) {
        return false;
    }

    const uint32_t in_buf_size = DISPLAY_PPA_SRM_DIAG_ALIGN_UP(display_ppa_srm_diag_image_size(run_config->pic_w,
                                                                                                run_config->pic_h,
                                                                                                test_case->color_mode),
                                                               DISPLAY_PPA_SRM_DIAG_BUF_ALIGN);
    const uint32_t out_buf_size = DISPLAY_PPA_SRM_DIAG_ALIGN_UP(display_ppa_srm_diag_image_size(out_pic_w,
                                                                                                 out_pic_h,
                                                                                                 test_case->color_mode),
                                                                DISPLAY_PPA_SRM_DIAG_BUF_ALIGN);
    return in_buf_size <= DISPLAY_PPA_SRM_DIAG_CASE_MAX_BUFFER &&
           out_buf_size <= DISPLAY_PPA_SRM_DIAG_CASE_MAX_BUFFER;
}

static esp_err_t display_ppa_srm_diag_case_bad_arg(display_ppa_srm_diag_emit_cb_t emit,
                                                   void *user_ctx,
                                                   const char *detail)
{
    char line[256];
    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_CASE ERROR %s usage=cm=RGB565 rot=90 bw=17 bh=35 sx=1.5 sy=1.875 pw=64 ph=64 ix=0 iy=0 ox=0 oy=0 mx=0 my=0",
             detail != NULL ? detail : "invalid_arg");
    display_ppa_srm_diag_emit(emit, user_ctx, line);
    return ESP_ERR_INVALID_ARG;
}

esp_err_t display_ppa_srm_diag_case(const char *args,
                                    display_ppa_srm_diag_emit_cb_t emit,
                                    void *user_ctx)
{
    display_ppa_srm_diag_case_t test_case = {
        .rotation = PPA_SRM_ROTATION_ANGLE_90,
        .color_mode = PPA_SRM_COLOR_MODE_RGB565,
        .color_name = "RGB565",
        .block_w = 17U,
        .block_h = 35U,
        .scale_x = 1.5f,
        .scale_y = 1.875f,
    };
    display_ppa_srm_diag_run_config_t run_config = {
        .pic_w = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W,
        .pic_h = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H,
    };

    if(args == NULL) {
        args = "";
    }

    char scratch[DISPLAY_PPA_SRM_DIAG_CASE_ARG_MAX];
    size_t arg_len = strlen(args);
    if(arg_len >= sizeof(scratch)) {
        return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "too_long");
    }
    memcpy(scratch, args, arg_len + 1U);

    char *saveptr = NULL;
    for(char *token = strtok_r(scratch, " ", &saveptr);
        token != NULL;
        token = strtok_r(NULL, " ", &saveptr)) {
        char *eq = strchr(token, '=');
        if(eq == NULL) {
            return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "expected_key_value");
        }
        *eq = '\0';
        const char *key = token;
        const char *value = eq + 1;
        uint32_t u32 = 0;
        float f32 = 0.0f;
        bool bool_value = false;

        if(display_ppa_srm_diag_token_equals(key, "cm") ||
           display_ppa_srm_diag_token_equals(key, "color")) {
            if(!display_ppa_srm_diag_parse_color(value, &test_case.color_mode)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_cm");
            }
            test_case.color_name = display_ppa_srm_diag_color_name(test_case.color_mode);
        } else if(display_ppa_srm_diag_token_equals(key, "rot") ||
                  display_ppa_srm_diag_token_equals(key, "rotation")) {
            if(!display_ppa_srm_diag_parse_rotation(value, &test_case.rotation)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_rotation");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "bw") ||
                  display_ppa_srm_diag_token_equals(key, "block_w")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.block_w)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_bw");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "bh") ||
                  display_ppa_srm_diag_token_equals(key, "block_h")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.block_h)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_bh");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "sx") ||
                  display_ppa_srm_diag_token_equals(key, "scale_x")) {
            if(!display_ppa_srm_diag_parse_float_arg(value, &test_case.scale_x)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_sx");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "sy") ||
                  display_ppa_srm_diag_token_equals(key, "scale_y")) {
            if(!display_ppa_srm_diag_parse_float_arg(value, &test_case.scale_y)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_sy");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "pw") ||
                  display_ppa_srm_diag_token_equals(key, "pic_w")) {
            if(!display_ppa_srm_diag_parse_u32(value, &run_config.pic_w)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_pw");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "ph") ||
                  display_ppa_srm_diag_token_equals(key, "pic_h")) {
            if(!display_ppa_srm_diag_parse_u32(value, &run_config.pic_h)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_ph");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "ix") ||
                  display_ppa_srm_diag_token_equals(key, "in_x")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.in_offset_x)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_ix");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "iy") ||
                  display_ppa_srm_diag_token_equals(key, "in_y")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.in_offset_y)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_iy");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "ox") ||
                  display_ppa_srm_diag_token_equals(key, "out_x")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.out_offset_x)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_ox");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "oy") ||
                  display_ppa_srm_diag_token_equals(key, "out_y")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.out_offset_y)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_oy");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "ow") ||
                  display_ppa_srm_diag_token_equals(key, "out_w")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.out_pic_w)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_ow");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "oh") ||
                  display_ppa_srm_diag_token_equals(key, "out_h")) {
            if(!display_ppa_srm_diag_parse_u32(value, &test_case.out_pic_h)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_oh");
            }
        } else if(display_ppa_srm_diag_token_equals(key, "mx") ||
                  display_ppa_srm_diag_token_equals(key, "mirror_x")) {
            if(!display_ppa_srm_diag_parse_bool_arg(value, &bool_value)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_mx");
            }
            test_case.mirror_x = bool_value;
        } else if(display_ppa_srm_diag_token_equals(key, "my") ||
                  display_ppa_srm_diag_token_equals(key, "mirror_y")) {
            if(!display_ppa_srm_diag_parse_bool_arg(value, &bool_value)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_my");
            }
            test_case.mirror_y = bool_value;
        } else if(display_ppa_srm_diag_token_equals(key, "size")) {
            if(!display_ppa_srm_diag_parse_u32(value, &u32)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_size");
            }
            run_config.pic_w = u32;
            run_config.pic_h = u32;
        } else if(display_ppa_srm_diag_token_equals(key, "scale")) {
            if(!display_ppa_srm_diag_parse_float_arg(value, &f32)) {
                return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "bad_scale");
            }
            test_case.scale_x = f32;
            test_case.scale_y = f32;
        } else {
            return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "unknown_key");
        }
    }

    test_case.color_name = display_ppa_srm_diag_color_name(test_case.color_mode);
    if(!display_ppa_srm_diag_case_is_safe(&test_case, &run_config)) {
        return display_ppa_srm_diag_case_bad_arg(emit, user_ctx, "unsafe_or_invalid_geometry");
    }

    return display_ppa_srm_diag_run_cases("CASE", &test_case, 1U, &run_config, emit, user_ctx);
}

esp_err_t display_ppa_srm_diag_run(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx)
{
    static const display_ppa_srm_diag_case_t test_cases[] = {
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
    };

    return display_ppa_srm_diag_run_cases("TEST",
                                          test_cases,
                                          sizeof(test_cases) / sizeof(test_cases[0]),
                                          NULL,
                                          emit,
                                          user_ctx);
}

esp_err_t display_ppa_srm_diag_scan(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx)
{
    static const display_ppa_srm_diag_case_t test_cases[] = {
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 36U, 1.75f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 36U, 1.75f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 33U, 1.0f, 1.25f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 33U, 1.0f, 1.25f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 33U, 1.0f, 1.1875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 33U, 1.0f, 1.1875f),
    };

    return display_ppa_srm_diag_run_cases("SCAN",
                                          test_cases,
                                          sizeof(test_cases) / sizeof(test_cases[0]),
                                          NULL,
                                          emit,
                                          user_ctx);
}

esp_err_t display_ppa_srm_diag_search(display_ppa_srm_diag_emit_cb_t emit, void *user_ctx)
{
    static const display_ppa_srm_diag_case_t test_cases[] = {
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 8U, 33U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 15U, 47U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 15U, 47U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 17U, 35U, 1.5f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 31U, 63U, 1.25f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 31U, 63U, 1.25f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 47U, 35U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 63U, 31U, 1.875f, 1.125f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB565, "RGB565", 63U, 31U, 1.875f, 1.125f),

        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 33U, 1.0f, 1.25f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 8U, 33U, 1.0f, 1.25f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 17U, 47U, 1.5f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 17U, 47U, 1.5f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 31U, 63U, 1.125f, 1.75f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_RGB888, "RGB888", 31U, 63U, 1.125f, 1.75f),

        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 7U, 17U, 1.0f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 18U, 1.0f, 1.875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 33U, 1.0f, 1.1875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 8U, 33U, 1.0f, 1.1875f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 17U, 47U, 1.5f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 17U, 47U, 1.5f, 1.0f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 31U, 63U, 1.125f, 1.75f),
        DISPLAY_PPA_SRM_DIAG_CASE(PPA_SRM_ROTATION_ANGLE_270, PPA_SRM_COLOR_MODE_ARGB8888, "ARGB8888", 31U, 63U, 1.125f, 1.75f),
    };
    const display_ppa_srm_diag_run_config_t run_config = {
        .pic_w = DISPLAY_PPA_SRM_DIAG_SEARCH_PIC_W,
        .pic_h = DISPLAY_PPA_SRM_DIAG_SEARCH_PIC_H,
    };

    return display_ppa_srm_diag_run_cases("SEARCH",
                                          test_cases,
                                          sizeof(test_cases) / sizeof(test_cases[0]),
                                          &run_config,
                                          emit,
                                          user_ctx);
}

esp_err_t display_ppa_srm_diag_loop(uint32_t iterations, display_ppa_srm_diag_emit_cb_t emit, void *user_ctx)
{
    const display_ppa_srm_diag_run_config_t run_config = {
        .pic_w = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W,
        .pic_h = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H,
    };

    if(iterations == 0U) {
        iterations = DISPLAY_PPA_SRM_DIAG_LOOP_DEFAULT;
    }
    if(iterations > DISPLAY_PPA_SRM_DIAG_LOOP_MAX) {
        iterations = DISPLAY_PPA_SRM_DIAG_LOOP_MAX;
    }

    char line[160];
    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_LOOP START iterations=%lu cases_per_iter=%lu timeout_ms=%u",
             (unsigned long)iterations,
             (unsigned long)(sizeof(s_loop_cases) / sizeof(s_loop_cases[0])),
             (unsigned)DISPLAY_PPA_SRM_DIAG_TIMEOUT_MS);
    display_ppa_srm_diag_emit(emit, user_ctx, line);

    esp_err_t first_error = ESP_OK;
    uint32_t iterations_run = 0;
    for(uint32_t i = 0; i < iterations; i++) {
        snprintf(line,
                 sizeof(line),
                 "SVDBG:PPA_SRM_LOOP ITER index=%lu/%lu",
                 (unsigned long)(i + 1U),
                 (unsigned long)iterations);
        display_ppa_srm_diag_emit(emit, user_ctx, line);

        first_error = display_ppa_srm_diag_run_cases("LOOP_ITER",
                                                     s_loop_cases,
                                                     sizeof(s_loop_cases) / sizeof(s_loop_cases[0]),
                                                     &run_config,
                                                     emit,
                                                     user_ctx);
        iterations_run++;
        if(first_error != ESP_OK) {
            break;
        }
    }

    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_LOOP DONE result=%s iterations_run=%lu iterations_total=%lu",
             esp_err_to_name(first_error),
             (unsigned long)iterations_run,
             (unsigned long)iterations);
    display_ppa_srm_diag_emit(emit, user_ctx, line);
    return first_error;
}

esp_err_t display_ppa_srm_diag_stress(uint32_t iterations, display_ppa_srm_diag_emit_cb_t emit, void *user_ctx)
{
    const display_ppa_srm_diag_run_config_t run_config = {
        .pic_w = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_W,
        .pic_h = DISPLAY_PPA_SRM_DIAG_DEFAULT_PIC_H,
    };

    if(iterations == 0U) {
        iterations = DISPLAY_PPA_SRM_DIAG_STRESS_DEFAULT;
    }
    if(iterations > DISPLAY_PPA_SRM_DIAG_STRESS_MAX) {
        iterations = DISPLAY_PPA_SRM_DIAG_STRESS_MAX;
    }

    char line[192];
    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_STRESS START iterations=%lu cases_per_iter=%lu timeout_ms=%u progress_step=%u",
             (unsigned long)iterations,
             (unsigned long)(sizeof(s_loop_cases) / sizeof(s_loop_cases[0])),
             (unsigned)DISPLAY_PPA_SRM_DIAG_TIMEOUT_MS,
             (unsigned)DISPLAY_PPA_SRM_DIAG_STRESS_PROGRESS_STEP);
    display_ppa_srm_diag_emit(emit, user_ctx, line);

    esp_err_t first_error = ESP_OK;
    uint32_t iterations_run = 0;
    uint32_t cases_run = 0;
    uint32_t failure_case = 0;
    display_ppa_srm_diag_capture_t *capture = calloc(1, sizeof(*capture));
    if(capture == NULL) {
        first_error = ESP_ERR_NO_MEM;
        snprintf(line,
                 sizeof(line),
                 "SVDBG:PPA_SRM_STRESS ERROR result=%s stage=capture_alloc",
                 esp_err_to_name(first_error));
        display_ppa_srm_diag_emit(emit, user_ctx, line);
        goto done;
    }

    for(uint32_t i = 0; i < iterations; i++) {
        for(size_t j = 0; j < (sizeof(s_loop_cases) / sizeof(s_loop_cases[0])); j++) {
            capture->count = 0;
            first_error = display_ppa_srm_diag_run_case(&s_loop_cases[j],
                                                        &run_config,
                                                        j,
                                                        sizeof(s_loop_cases) / sizeof(s_loop_cases[0]),
                                                        display_ppa_srm_diag_capture_emit,
                                                        capture);
            cases_run++;
            if(first_error != ESP_OK) {
                failure_case = (uint32_t)(j + 1U);
                snprintf(line,
                         sizeof(line),
                         "SVDBG:PPA_SRM_STRESS ERROR iteration=%lu/%lu case=%lu/%lu result=%s",
                         (unsigned long)(i + 1U),
                         (unsigned long)iterations,
                         (unsigned long)failure_case,
                         (unsigned long)(sizeof(s_loop_cases) / sizeof(s_loop_cases[0])),
                         esp_err_to_name(first_error));
                display_ppa_srm_diag_emit(emit, user_ctx, line);
                for(size_t k = 0; k < capture->count; k++) {
                    display_ppa_srm_diag_emit(emit, user_ctx, capture->lines[k]);
                }
                goto done;
            }
        }

        iterations_run++;
        if(((i + 1U) % DISPLAY_PPA_SRM_DIAG_STRESS_PROGRESS_STEP) == 0U || (i + 1U) == iterations) {
            snprintf(line,
                     sizeof(line),
                     "SVDBG:PPA_SRM_STRESS PROGRESS iterations_run=%lu/%lu cases_run=%lu",
                     (unsigned long)iterations_run,
                     (unsigned long)iterations,
                     (unsigned long)cases_run);
            display_ppa_srm_diag_emit(emit, user_ctx, line);
        }
    }

done:
    free(capture);
    snprintf(line,
             sizeof(line),
             "SVDBG:PPA_SRM_STRESS DONE result=%s iterations_run=%lu iterations_total=%lu cases_run=%lu failure_case=%lu",
             esp_err_to_name(first_error),
             (unsigned long)iterations_run,
             (unsigned long)iterations,
             (unsigned long)cases_run,
             (unsigned long)failure_case);
    display_ppa_srm_diag_emit(emit, user_ctx, line);
    return first_error;
}

