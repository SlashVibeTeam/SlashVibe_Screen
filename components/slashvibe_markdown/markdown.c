#include "markdown.h"
#include "vendor/md4c.h"
#include <stdio.h>
#include <string.h>
#define DEPTH 12
/* Parser context is small; documents and parser work buffers live in PSRAM. */
typedef struct {
    sv_md_document_t *doc;
    int current, depth, lists, quote;
    uint8_t heading;
    bool code, cell, cell_header;
    unsigned table_count, table_id, table_columns, table_row, table_col, cell_align;
    unsigned strong, em, inline_code, link;
    unsigned number[DEPTH]; bool ordered[DEPTH];
    char bullet[12];
} parser_t;
static int ensure_block(parser_t *p) {
    if(p->current>=0) return 0;
    if(p->doc->blocks_count>=SV_MD_MAX_BLOCKS) return -2;
    p->current=(int)p->doc->blocks_count++;
    sv_md_block_t *b=&p->doc->blocks[p->current];
    b->first=p->doc->runs_count; b->heading=p->heading; b->code=p->code;
    b->quote=p->quote>0; b->indent=p->lists>0?p->lists-1:0;
    if(p->cell) {
        b->table_id=p->table_id; b->table_row=p->table_row; b->table_col=p->table_col;
        b->table_columns=p->table_columns; b->cell_header=p->cell_header; b->cell_align=p->cell_align;
    }
    memcpy(b->bullet,p->bullet,sizeof(b->bullet)); p->bullet[0]=0;
    return 0;
}
static int enter_block(MD_BLOCKTYPE type,void *detail,void *ctx) {
    parser_t *p=ctx; if(++p->depth>DEPTH) return -2;
    if(type==MD_BLOCK_TABLE) {
        MD_BLOCK_TABLE_DETAIL *t=detail;
        if(t->col_count==0 || t->col_count>4 || t->head_row_count+t->body_row_count>16) return -2;
        p->table_id=++p->table_count; p->table_columns=t->col_count;
        p->table_row=0; p->table_col=0;
    }
    if(type==MD_BLOCK_TR) p->table_col=0;
    if(type==MD_BLOCK_TH || type==MD_BLOCK_TD) {
        p->cell=true; p->cell_header=type==MD_BLOCK_TH;
        p->cell_align=((MD_BLOCK_TD_DETAIL*)detail)->align; p->current=-1;
        if(ensure_block(p)) return -2;
    }
    if(type==MD_BLOCK_UL || type==MD_BLOCK_OL) {
        if(p->lists>=DEPTH) return -2;
        p->ordered[p->lists]=type==MD_BLOCK_OL;
        p->number[p->lists]=type==MD_BLOCK_OL?((MD_BLOCK_OL_DETAIL*)detail)->start:0;
        p->lists++; p->current=-1;
    }
    if(type==MD_BLOCK_QUOTE) { p->quote++; p->current=-1; }
    if(type==MD_BLOCK_LI) {
        p->current=-1;
        if(p->lists && p->ordered[p->lists-1]) snprintf(p->bullet,sizeof(p->bullet),"%u.",p->number[p->lists-1]++);
        else snprintf(p->bullet,sizeof(p->bullet),"-");
    }
    if(type==MD_BLOCK_H) { p->heading=((MD_BLOCK_H_DETAIL*)detail)->level; p->current=-1; }
    if(type==MD_BLOCK_CODE) { p->code=true; p->current=-1; }
    if(type==MD_BLOCK_P || type==MD_BLOCK_HTML) p->current=-1;
    if(type==MD_BLOCK_HR) { p->current=-1; if(ensure_block(p)) return -2; p->doc->blocks[p->current].quote=true; }
    return 0;
}
static int leave_block(MD_BLOCKTYPE type,void *detail,void *ctx) {
    (void)detail; parser_t *p=ctx; p->depth--;
    if(type==MD_BLOCK_TH || type==MD_BLOCK_TD) { p->cell=false; p->table_col++; }
    if(type==MD_BLOCK_TR) p->table_row++;
    if(type==MD_BLOCK_TABLE) p->table_id=0;
    if(type==MD_BLOCK_UL || type==MD_BLOCK_OL) p->lists--;
    if(type==MD_BLOCK_QUOTE) p->quote--;
    if(type==MD_BLOCK_H) p->heading=0;
    if(type==MD_BLOCK_CODE) p->code=false;
    p->current=-1; p->bullet[0]=0; return 0;
}
static int enter_span(MD_SPANTYPE type,void *detail,void *ctx) {
    (void)detail; parser_t *p=ctx;
    if(type==MD_SPAN_STRONG)p->strong++;
    if(type==MD_SPAN_EM)p->em++;
    if(type==MD_SPAN_CODE)p->inline_code++;
    if(type==MD_SPAN_A)p->link++;
    return 0;
}
static int leave_span(MD_SPANTYPE type,void *detail,void *ctx) {
    (void)detail; parser_t *p=ctx;
    if(type==MD_SPAN_STRONG)p->strong--;
    if(type==MD_SPAN_EM)p->em--;
    if(type==MD_SPAN_CODE)p->inline_code--;
    if(type==MD_SPAN_A)p->link--;
    return 0;
}
static int append_text(parser_t *p, const char *text, size_t length, bool arrow) {
    sv_md_document_t *d=p->doc;
    if(!length)return 0;
    if(ensure_block(p) || d->runs_count>=SV_MD_MAX_RUNS || length+1>d->text_capacity-d->text_used) return -2;
    sv_md_run_t *r=&d->runs[d->runs_count++];r->offset=d->text_used;r->length=length;
    r->style=(p->strong?SV_MD_STRONG:0)|(p->em?SV_MD_EM:0)|((p->inline_code||p->code)?SV_MD_CODE:0)|(p->link?SV_MD_LINK:0)|(arrow?SV_MD_ARROW:0);
    memcpy(d->text+d->text_used,text,length);d->text_used+=length;d->text[d->text_used++]=0;
    d->blocks[p->current].count++;return 0;
}
static int text_run(MD_TEXTTYPE type,const MD_CHAR *text,MD_SIZE length,void *ctx) {
    parser_t *p=ctx;
    if(type==MD_TEXT_SOFTBR) { text=" "; length=1; }
    if(type==MD_TEXT_BR) { text="\n"; length=1; }
    if(type==MD_TEXT_NULLCHAR) { text="\xef\xbf\xbd"; length=3; }
    size_t start=0;
    for(size_t i=0;i+3<=length;i++) {
        if(memcmp(text+i,"→",3))continue;
        int result=append_text(p,text+start,i-start,false);if(result)return result;
        result=append_text(p,text+i,3,true);if(result)return result;
        i+=2;start=i+1;
    }
    return append_text(p,text+start,length-start,false);
}
sv_md_result_t sv_md_parse(const char *text,size_t size,sv_md_document_t **out) {
    if(!text || !out) return SV_MD_INVALID;
    if(size>SV_MD_MAX_BYTES) return SV_MD_LIMIT;
    /* Text callbacks reference source slices. Only NUL replacement expands bytes;
     * reserve one terminator per bounded run rather than a fixed 8 KiB arena. */
    size_t nul_count=0;
    for(size_t i=0;i<size;i++)if(text[i]=='\0')nul_count++;
    size_t capacity=size+nul_count*2+SV_MD_MAX_RUNS+1;
    sv_md_document_t *d=sv_md_alloc(sizeof(*d)+size+1+capacity);if(!d)return SV_MD_NOMEM;
    memset(d,0,sizeof(*d));
    d->source=(char *)(d+1);d->text=d->source+size+1;d->text_capacity=capacity;
    memcpy(d->source,text,size);d->source[size]=0;d->source_length=size;
    parser_t context={.doc=d,.current=-1};
    MD_PARSER parser={.abi_version=0,.flags=MD_FLAG_NOHTML | MD_FLAG_TABLES,
        .enter_block=enter_block,.leave_block=leave_block,.enter_span=enter_span,.leave_span=leave_span,.text=text_run};
    int result=md_parse(d->source,size,&parser,&context);
    if(result) { sv_md_free(d);return result==-2?SV_MD_LIMIT:SV_MD_NOMEM; }
    *out=d;return SV_MD_OK;
}
void sv_md_document_free(sv_md_document_t *d) { sv_md_free(d); }
