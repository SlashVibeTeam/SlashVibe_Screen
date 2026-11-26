#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#define SV_MD_MAX_BYTES 4096
#define SV_MD_MAX_BLOCKS 32
#define SV_MD_MAX_RUNS 128
#define SV_MD_MEMORY_BUDGET (96u * 1024u)
enum { SV_MD_STRONG=1, SV_MD_EM=2, SV_MD_CODE=4, SV_MD_LINK=8, SV_MD_ARROW=16 };
typedef struct { uint16_t offset, length; uint8_t style; } sv_md_run_t;
typedef struct { uint16_t first, count; uint8_t heading, indent; bool quote, code, cell_header; uint8_t table_id, table_row, table_col, table_columns, cell_align; char bullet[12]; } sv_md_block_t;
typedef struct {
    size_t source_length, text_used, blocks_count, runs_count;
    char *source, *text;
    size_t text_capacity; /* Backing storage follows this allocation. */
    sv_md_block_t blocks[SV_MD_MAX_BLOCKS];
    sv_md_run_t runs[SV_MD_MAX_RUNS];
} sv_md_document_t;
typedef enum { SV_MD_OK, SV_MD_LIMIT, SV_MD_NOMEM, SV_MD_INVALID } sv_md_result_t;
typedef struct { size_t live, peak, allocations; } sv_md_memory_t;
#ifdef __cplusplus
extern "C" {
#endif

/* ESP target: strictly SPIRAM|8BIT, no internal RAM fallback. */
void *sv_md_alloc(size_t size);
void *sv_md_realloc(void *pointer, size_t size);
void sv_md_free(void *pointer);
sv_md_memory_t sv_md_memory(void);
/* Does not modify *out on failure. Call from the serialized UI owner. */
sv_md_result_t sv_md_parse(const char *text, size_t size, sv_md_document_t **out);
void sv_md_document_free(sv_md_document_t *document);

#ifdef __cplusplus
}
#endif
