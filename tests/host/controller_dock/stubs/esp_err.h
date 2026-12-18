#pragma once

typedef int esp_err_t;
enum {
    ESP_OK = 0,
    ESP_ERR_NO_MEM = 0x101,
    ESP_ERR_INVALID_SIZE = 0x104,
    ESP_ERR_INVALID_ARG = 0x102,
    ESP_ERR_INVALID_STATE = 0x103,
    ESP_ERR_TIMEOUT = 0x107,
};
static inline const char *esp_err_to_name(esp_err_t error)
{
    return error == ESP_OK ? "ESP_OK" : "error";
}
