#include "bsp/mic_rx.h"

#include "driver/i2s_std.h"
#include "esp_check.h"
#include "sdkconfig.h"

#if defined(CONFIG_SLASHVIBE_SPEAKER_I2S_NUM) && CONFIG_SLASHVIBE_AW_I2S_NUM == CONFIG_SLASHVIBE_SPEAKER_I2S_NUM
#error "JL RX and V6 speaker must use separate I2S peripherals"
#endif

static const char *TAG = "jl_rx_i2s";
static i2s_chan_handle_t s_i2s_rx;
static bool enabled;
static uint32_t rate, frames;

esp_err_t bsp_mic_rx_i2s_init(uint32_t rate_hz, uint32_t dma_frames)
{
    if(!rate_hz || !dma_frames) return ESP_ERR_INVALID_ARG;
    if(s_i2s_rx) return enabled && rate_hz == rate && dma_frames == frames ? ESP_OK : ESP_ERR_INVALID_STATE;
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(
        CONFIG_SLASHVIBE_AW_I2S_NUM, I2S_ROLE_SLAVE);
    channel_config.dma_frame_num = dma_frames;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel_config, NULL, &s_i2s_rx),
                        TAG, "allocate AW I2S RX");

    i2s_std_slot_config_t slot_config = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
        I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    slot_config.slot_bit_width = I2S_SLOT_BIT_WIDTH_16BIT;
    slot_config.slot_mask = I2S_STD_SLOT_BOTH;
    const i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate_hz),
        .slot_cfg = slot_config,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CONFIG_SLASHVIBE_AW_I2S_SCLK_GPIO,
            .ws = CONFIG_SLASHVIBE_AW_I2S_LRCK_GPIO,
            .dout = I2S_GPIO_UNUSED,
            .din = CONFIG_SLASHVIBE_AW_I2S_DATA_GPIO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    esp_err_t result = i2s_channel_init_std_mode(s_i2s_rx, &config);
    if (result == ESP_OK) result = i2s_channel_enable(s_i2s_rx);
    if (result != ESP_OK) {
        if(i2s_del_channel(s_i2s_rx) == ESP_OK) s_i2s_rx = NULL;
    } else {
        enabled = true;
        rate = rate_hz;
        frames = dma_frames;
    }
    return result;
}

esp_err_t bsp_mic_rx_i2s_read(int16_t *slots, size_t capacity_bytes, size_t *bytes_read, uint32_t timeout_ms)
{
    if(!enabled) return ESP_ERR_INVALID_STATE;
    if(!slots || !bytes_read) return ESP_ERR_INVALID_ARG;
    return i2s_channel_read(s_i2s_rx, slots, capacity_bytes, bytes_read, timeout_ms);
}

esp_err_t bsp_mic_rx_i2s_close(void)
{
    if(!s_i2s_rx) return ESP_OK;
    if(enabled) {
        esp_err_t result = i2s_channel_disable(s_i2s_rx);
        if(result != ESP_OK) return result;
        enabled = false;
    }
    esp_err_t result = i2s_del_channel(s_i2s_rx);
    if(result == ESP_OK) s_i2s_rx = NULL;
    return result;
}
