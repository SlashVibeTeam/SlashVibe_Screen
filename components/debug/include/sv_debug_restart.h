#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Maintain a restart callback: Call the function before the start; perform background delay, screen off, and restart.
 * The "context" field is not used. Reused restart requests are not duplicated, and tasks are not created again. */
void sv_debug_restart_request(void *context);

#ifdef __cplusplus
}
#endif
