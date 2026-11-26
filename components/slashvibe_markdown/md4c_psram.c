#include <stdlib.h>
#include "markdown.h"
/* Keep upstream parser unchanged while routing every parser allocation. */
#define malloc sv_md_alloc
#define realloc sv_md_realloc
#define free sv_md_free
#include "vendor/md4c.c"
