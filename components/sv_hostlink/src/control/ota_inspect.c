#include "sv_ctl1_session.h"
#include "sv_ota_inspect.h"
#include <stdio.h>

const char *sv_ctl1_ota_inspect(const sv_ctl1_device_t *device, sv_ctl1_value_t args, char *out, size_t size)
{
    if(sv_ctl1_json_count(args)) return "invalid_argument";
    sv_ota_inspection_t status;
    if(sv_ota_inspect(&status) != ESP_OK) return "unavailable";
    bool recovered;
    const char *last_invalid;
    char app[131], invalid[131], version[131], running[131], configured[131];
    if(!device->read_recovery_evidence || !device->read_recovery_evidence(&recovered, &last_invalid) ||
       !sv_ctl1_ascii_string(last_invalid, invalid) ||
       !sv_ctl1_ascii_string(device->application, app)) return "unavailable";
    if(!sv_ctl1_ascii_string(device->firmware, version) ||
       !sv_ctl1_ascii_string(status.running, running) ||
       !sv_ctl1_ascii_string(status.configured, configured)) return "unavailable";
    int n = snprintf(out, size,
        "{\"version\":%s,\"running\":%s,\"configured\":%s,\"health\":\"%s\",\"pending_verify\":%s,\"app\":%s,\"recovered\":%s,\"last_invalid\":%s}",
        version, running, configured, status.health, status.pending_verify ? "true" : "false",
        app, recovered ? "true" : "false", invalid);
    return n >= 0 && (size_t)n < size ? NULL : "too_large";
}
