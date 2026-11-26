#include "display_port.h"
#include "bsp/display_diagnostic.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_ldo_regulator.h"
#include <stdatomic.h>

enum { PORT_FREE, PORT_OPENING, PORT_NORMAL, PORT_DIAGNOSTIC, PORT_FAULT };
static atomic_int s_phase;
static bsp_lcd_handles_t s_owned;
static esp_ldo_channel_handle_t s_phy;

bool bsp_display_port_idle(void) { return atomic_load_explicit(&s_phase, memory_order_acquire) == PORT_FREE; }
esp_err_t bsp_display_port_begin(void)
{
    int expected = PORT_FREE;
    if(atomic_compare_exchange_strong_explicit(&s_phase, &expected, PORT_OPENING,
                                              memory_order_acq_rel, memory_order_acquire)) return ESP_OK;
    return expected == PORT_OPENING ? ESP_ERR_NOT_FINISHED : ESP_ERR_INVALID_STATE;
}
esp_err_t bsp_display_port_power(void)
{
#if BSP_MIPI_DSI_PHY_PWR_LDO_CHAN > 0
    if(s_phy) return ESP_OK;
    const esp_ldo_channel_config_t config = {
        .chan_id = BSP_MIPI_DSI_PHY_PWR_LDO_CHAN, .voltage_mv = BSP_MIPI_DSI_PHY_PWR_LDO_VOLTAGE_MV,
    };
    return esp_ldo_acquire_channel(&config, &s_phy);
#else
    return ESP_OK;
#endif
}
static esp_err_t discard(bsp_lcd_handles_t *handles)
{
    /* If the deletion of a sub-object fails, it and its parent resources will be retained. Ports that may still be used by DMA will not be handed over. */
    esp_err_t result;
    if(handles->panel) {
        result = esp_lcd_panel_del(handles->panel);
        if(result != ESP_OK) return result;
        handles->panel = NULL;
    }
    if(handles->io) {
        result = esp_lcd_panel_io_del(handles->io);
        if(result != ESP_OK) return result;
        handles->io = NULL;
    }
    if(handles->mipi_dsi_bus) {
        result = esp_lcd_del_dsi_bus(handles->mipi_dsi_bus);
        if(result != ESP_OK) return result;
        handles->mipi_dsi_bus = NULL;
    }
    return ESP_OK;
}
esp_err_t bsp_display_port_finish(esp_err_t result, bsp_lcd_handles_t *handles, bool diagnostic)
{
    s_owned = *handles;
    if(result == ESP_OK) {
        atomic_store_explicit(&s_phase, diagnostic ? PORT_DIAGNOSTIC : PORT_NORMAL, memory_order_release);
    } else {
        esp_err_t released = discard(&s_owned);
        atomic_store_explicit(&s_phase, released == ESP_OK ? PORT_FREE : PORT_FAULT, memory_order_release);
    }
    return result;
}
esp_lcd_panel_handle_t bsp_display_port_panel(void)
{
    /* Only the normal UI and the observer of Recovery will not obtain the temporary borrowing handle for diagnostics. */
    return atomic_load_explicit(&s_phase, memory_order_acquire) == PORT_NORMAL ? s_owned.panel : NULL;
}
esp_err_t bsp_display_release_diagnostic(void)
{
    int expected = PORT_DIAGNOSTIC;
    if(!atomic_compare_exchange_strong_explicit(&s_phase, &expected, PORT_OPENING,
                                               memory_order_acq_rel, memory_order_acquire))
        return expected == PORT_OPENING ? ESP_ERR_NOT_FINISHED : ESP_ERR_INVALID_STATE;
    esp_err_t result = discard(&s_owned);
    atomic_store_explicit(&s_phase, result == ESP_OK ? PORT_FREE : PORT_FAULT, memory_order_release);
    return result;
}
