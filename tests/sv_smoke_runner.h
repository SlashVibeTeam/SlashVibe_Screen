#pragma once
#include <stdbool.h>

/* Only the CDC command owner's invocation is allowed; any other lines return false.
 * The check is performed by a background task, and the serial writer of the reused BSP is reused in the response. */
bool sv_smoke_process_command(const char *line);
/* Read-only and non-blocking; includes late UI callbacks/audio return pending occupancy. */
bool sv_smoke_busy(void);
