#include "speaker_internal.h"

#include "driver/gpio.h"
#include "esp_attr.h"
#include "sdkconfig.h"

static esp_err_t amp_set(bool enabled)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << CONFIG_SLASHVIBE_POWER_AMP_EN_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t result = gpio_config(&config);
    if(result != ESP_OK) return result;
    #if CONFIG_SLASHVIBE_POWER_AMP_ACTIVE_HIGH
    return gpio_set_level(CONFIG_SLASHVIBE_POWER_AMP_EN_GPIO, enabled);
#else
    return gpio_set_level(CONFIG_SLASHVIBE_POWER_AMP_EN_GPIO, !enabled);
#endif
}

static bool IRAM_ATTR sent(i2s_chan_handle_t channel, i2s_event_data_t *event, void *context)
{
    (void)channel;
    (void)event;
    (void)context;
    atomic_fetch_add_explicit(&sv_speaker_state.sent, 1, memory_order_relaxed);
    return false;
}

static bool IRAM_ATTR tx_queue_overflow(i2s_chan_handle_t channel, i2s_event_data_t *event, void *context)
{
    (void)channel;
    (void)event;
    (void)context;
    atomic_fetch_add_explicit(&sv_speaker_state.tx_queue_overflows, 1, memory_order_relaxed);
    return false;
}

esp_err_t sv_speaker_hw_stop(void)
{
    esp_err_t result = amp_set(false);
    if(sv_speaker_state.enabled) {
        esp_err_t stopped = i2s_channel_disable(sv_speaker_state.channel);
        if(stopped == ESP_OK) {
            sv_speaker_state.enabled = false;
            sv_speaker_state.preloaded = false;
        }
        if(result == ESP_OK) result = stopped;
    }
    return result;
}

esp_err_t sv_speaker_hw_destroy(void)
{
    esp_err_t result = sv_speaker_hw_stop();
    if(result != ESP_OK) return result;
    sv_speaker_state.ready = false;
    if(sv_speaker_state.channel) {
        result = i2s_del_channel(sv_speaker_state.channel);
        if(result == ESP_OK) {
            sv_speaker_state.channel = NULL;
            sv_speaker_state.preloaded = false;
        }
    }
    return result;
}

esp_err_t sv_speaker_hw_prepare(void)
{
    esp_err_t result = amp_set(false);
    if(result != ESP_OK) return result;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(CONFIG_SLASHVIBE_SPEAKER_I2S_NUM, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    channel.dma_desc_num = SV_SPEAKER_DMA_DESCRIPTORS;
    channel.dma_frame_num = SV_SPEAKER_DMA_FRAMES;
    result = i2s_new_channel(&channel, &sv_speaker_state.channel, NULL);
    if(result != ESP_OK) return result;
    i2s_std_slot_config_t slots = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
        I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    slots.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    slots.ws_width = 32;
    slots.slot_mask = I2S_STD_SLOT_BOTH;
    const i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(22050),
        .slot_cfg = slots,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = CONFIG_SLASHVIBE_SPEAKER_I2S_BCLK_GPIO,
            .ws = CONFIG_SLASHVIBE_SPEAKER_I2S_LRCLK_GPIO,
            .dout = CONFIG_SLASHVIBE_SPEAKER_I2S_SDATA_GPIO,
            .din = I2S_GPIO_UNUSED,
        },
    };
    result = i2s_channel_init_std_mode(sv_speaker_state.channel, &config);
    if(result == ESP_OK) {
        const i2s_event_callbacks_t callbacks = {.on_sent = sent, .on_send_q_ovf = tx_queue_overflow};
        result = i2s_channel_register_event_callback(sv_speaker_state.channel, &callbacks, NULL);
    }
    if(result == ESP_OK) sv_speaker_state.ready = true;
    else (void)sv_speaker_hw_destroy();
    return result;
}

esp_err_t sv_speaker_hw_start(uint32_t rate_hz)
{
    /* A previous failed stop must be recovered before changing clocks. */
    esp_err_t result = sv_speaker_hw_stop();
    if(result != ESP_OK) return result;
    const i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(rate_hz);
    result = i2s_channel_reconfig_std_clock(sv_speaker_state.channel, &clock);
    if(result != ESP_OK) return result;
    static const int16_t silence[SV_SPEAKER_DMA_FRAMES * SV_SPEAKER_DMA_DESCRIPTORS * 2];
    if(!sv_speaker_state.preloaded) {
        size_t loaded = 0;
        result = i2s_channel_preload_data(sv_speaker_state.channel, silence, sizeof(silence), &loaded);
        if(result == ESP_OK && loaded != sizeof(silence)) result = ESP_ERR_INVALID_SIZE;
        if(result != ESP_OK) {
            (void)sv_speaker_hw_destroy();
            return result;
        }
        sv_speaker_state.preloaded = true;
    }
    result = i2s_channel_enable(sv_speaker_state.channel);
    if(result != ESP_OK) return result;
    sv_speaker_state.enabled = true;
    result = amp_set(true);
    if(result != ESP_OK) (void)sv_speaker_hw_stop();
    return result;
}
