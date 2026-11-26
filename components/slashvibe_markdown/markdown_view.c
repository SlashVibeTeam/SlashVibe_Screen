#include "markdown_view.h"
#include <string.h>
struct sv_md_view { lv_obj_t *root,*page; sv_md_document_t *document; sv_md_fonts_t fonts; lv_color_t accent; lv_obj_t *blocks[SV_MD_MAX_BLOCKS]; bool layout_dirty, compact; int32_t measured_width, measured_height; uint32_t layout_passes; };
static void deleted(lv_event_t *event) {
    sv_md_view_t *v=lv_event_get_user_data(event);
    /* Dispose every borrowing span before its PSRAM text backing. */
    lv_obj_clean(v->root); sv_md_document_free(v->document); sv_md_free(v);
}
static void layout_changed(lv_event_t *event) {
    sv_md_view_t *v=lv_event_get_user_data(event);
    v->layout_dirty=true;
}
sv_md_view_t *sv_md_view_create(lv_obj_t *parent,sv_md_fonts_t fonts) {
    sv_md_view_t *v=sv_md_alloc(sizeof(*v));if(!v)return NULL;
    memset(v,0,sizeof(*v));v->fonts=fonts;v->accent=lv_color_hex(0x72ff47);
    v->root=lv_obj_create(parent);if(!v->root){sv_md_free(v);return NULL;}
    lv_obj_set_size(v->root,LV_PCT(100),LV_PCT(100));
    lv_obj_set_style_bg_color(v->root,lv_color_hex(0x000000),0);
    lv_obj_set_style_border_width(v->root,0,0);lv_obj_set_style_radius(v->root,14,0);
    lv_obj_set_style_pad_all(v->root,18,0);lv_obj_set_scroll_dir(v->root,LV_DIR_VER);
    lv_obj_add_event_cb(v->root,deleted,LV_EVENT_DELETE,v);
    lv_obj_add_event_cb(v->root,layout_changed,LV_EVENT_STYLE_CHANGED,v);
    lv_obj_add_event_cb(v->root,layout_changed,LV_EVENT_SIZE_CHANGED,v);
    v->layout_dirty=true;return v;
}
static lv_obj_t *table_container(lv_obj_t *parent, lv_flex_flow_t flow) {
    lv_obj_t *o=lv_obj_create(parent);if(!o)return NULL;
    lv_obj_set_width(o,LV_PCT(100));lv_obj_set_height(o,LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);lv_obj_set_style_border_width(o,0,0);
    lv_obj_set_style_pad_all(o,0,0);lv_obj_set_style_pad_row(o,0,0);lv_obj_set_style_pad_column(o,0,0);
    lv_obj_set_style_radius(o,0,0);lv_obj_set_flex_flow(o,flow);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);return o;
}
/* CJK paragraphs use the Chinese typography profile; Latin-only paragraphs use
 * the English one. Font fallbacks still resolve each glyph in mixed content. */
static bool block_is_cjk(const sv_md_document_t *d, const sv_md_block_t *b) {
    for(unsigned j=0;j<b->count;j++) {
        const unsigned char *p=(const unsigned char *)d->text+d->runs[b->first+j].offset;
        while(*p) {
            uint32_t cp=*p++;
            if(cp>=0xe0 && cp<0xf0 && p[0] && p[1]) { cp=((cp&15)<<12)|((p[0]&63)<<6)|(p[1]&63);p+=2; }
            else if(cp>=0xf0 && cp<0xf8 && p[0] && p[1] && p[2]) { cp=((cp&7)<<18)|((p[0]&63)<<12)|((p[1]&63)<<6)|(p[2]&63);p+=3; }
            else if(cp>=0xc0 && cp<0xe0 && p[0]) { cp=((cp&31)<<6)|(p[0]&63);p++; }
            if((cp>=0x2e80 && cp<=0x9fff) || (cp>=0xf900 && cp<=0xfaff) || (cp>=0xff01 && cp<=0xff60) || (cp>=0x20000 && cp<=0x323af))return true;
        }
    }
    return false;
}
static const lv_font_t *block_font(const sv_md_view_t *v,const sv_md_block_t *b,bool cjk) {
    const sv_md_fonts_t *f=&v->fonts;
    if(b->code)return cjk && f->cjk_code?f->cjk_code:f->code;
    if(b->heading==1)return cjk && f->cjk_heading?f->cjk_heading:f->heading;
    if(b->heading==2)return cjk && f->cjk_heading2?f->cjk_heading2:(f->heading2?f->heading2:f->heading);
    if(b->heading)return cjk && f->cjk_heading3?f->cjk_heading3:(f->heading3?f->heading3:f->heading);
    return cjk && f->cjk_body?f->cjk_body:f->body;
}
static bool render(sv_md_view_t *v,lv_obj_t *page,sv_md_document_t *d,lv_obj_t **blocks) {
    unsigned table_id=0;lv_obj_t *table=NULL,*table_row=NULL;
    bool merged_header=false;
    int32_t bullet_width=24;
    for(size_t i=0;i<d->blocks_count;i++) if(d->blocks[i].bullet[0]) {
        bool cjk=block_is_cjk(d,&d->blocks[i]);
        const lv_font_t *font=cjk && v->fonts.cjk_body?v->fonts.cjk_body:(v->fonts.bullet?v->fonts.bullet:v->fonts.body);
        lv_point_t size;
        lv_text_get_size(&size,d->blocks[i].bullet,font,1,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        if(size.x>bullet_width)bullet_width=size.x;
    }
    for(size_t i=0;i<d->blocks_count;i++) {
        sv_md_block_t *b=&d->blocks[i];
        lv_obj_t *parent=page;
        if(b->table_id) {
            if(b->table_id!=table_id) {
                table_id=b->table_id;
                merged_header=b->cell_header && b->table_col==0 && b->count>0;
                for(unsigned c=1;c<b->table_columns && i+c<d->blocks_count;c++)
                    if(d->blocks[i+c].count>0)merged_header=false;
                table=table_container(page,LV_FLEX_FLOW_COLUMN);if(!table)return false;
                lv_obj_set_style_border_width(table,1,0);lv_obj_set_style_border_color(table,lv_color_hex(0x34443b),0);
                lv_obj_set_style_radius(table,8,0);
            }
            if(b->table_col==0) {
                table_row=table_container(table,LV_FLEX_FLOW_ROW);if(!table_row)return false;
                lv_obj_set_style_pad_ver(table,0,0);
                lv_obj_set_style_border_side(table_row,LV_BORDER_SIDE_BOTTOM,0);
                lv_obj_set_style_border_width(table_row,1,0);lv_obj_set_style_border_color(table_row,lv_color_hex(0x34443b),0);
                lv_obj_set_style_bg_opa(table_row,LV_OPA_COVER,0);
                lv_obj_set_style_bg_color(table_row,lv_color_hex(b->cell_header?0x17251c:(b->table_row%2?0x101713:0x0b110d)),0);
            }
            parent=table_row;
        }
        bool cjk=block_is_cjk(d,b);
        if(b->bullet[0]) {
            parent=table_container(page,LV_FLEX_FLOW_ROW);if(!parent)return false;
            lv_obj_set_style_pad_left(parent,b->indent*18,0);
            lv_obj_set_style_pad_column(parent,8,0);
            lv_obj_t *bullet=lv_label_create(parent);if(!bullet)return false;
            lv_label_set_text_static(bullet,b->bullet);
            lv_obj_set_width(bullet,bullet_width);
            lv_label_set_long_mode(bullet,LV_LABEL_LONG_CLIP);
            lv_obj_set_style_text_color(bullet,v->accent,0);
            lv_obj_set_style_text_font(bullet,cjk && v->fonts.cjk_body?v->fonts.cjk_body:(v->fonts.bullet?v->fonts.bullet:v->fonts.body),0);
            lv_obj_set_style_text_letter_space(bullet,1,0);
        }
        lv_obj_t *row=lv_spangroup_create(parent);if(!row)return false;blocks[i]=row;
        lv_obj_set_width(row,LV_PCT(100));
        lv_spangroup_set_mode(row,LV_SPAN_MODE_BREAK);
        if(b->bullet[0]) { lv_obj_set_width(row,0);lv_obj_set_flex_grow(row,1); }
        const lv_font_t *font=block_font(v,b,cjk);
        lv_obj_set_style_text_font(row,font,0);
        lv_obj_set_style_text_color(row,lv_color_hex(0xffffff),0);
        int32_t nominal=b->heading==1?32:b->heading==2?30:b->heading?28:24;
        if(cjk && v->fonts.constrained_cjk)nominal=b->heading==1?32:b->heading==2?26:24;
        /* LVGL spacing uses integer pixels; round the nominal 5% CJK spacing. */
        lv_obj_set_style_text_letter_space(row,b->code && !cjk?0:(cjk?(nominal*5+50)/100:1),0);
        int32_t line_height=(nominal*(b->code?150:170)+50)/100;
        lv_obj_set_style_text_line_space(row,cjk && line_height>font->line_height?line_height-font->line_height:0,0);
        lv_obj_set_style_pad_left(row,(b->bullet[0]?0:b->indent*18)+(b->quote?20:0),0);
        if(b->table_id) {
            int32_t width=b->table_columns==2?(b->table_col==0?64:36):100/b->table_columns;
            if(b->table_columns==4) { static const int32_t widths[]={10,20,40,30};width=widths[b->table_col]; }
            if(b->cell_header && merged_header) {
                width=b->table_col==0?100:0;
                if(b->table_col!=0)lv_obj_add_flag(row,LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_set_width(row,LV_PCT(width));lv_obj_set_style_pad_all(row,10,0);lv_obj_set_style_pad_ver(row,6,0);
            if(b->cell_header)lv_obj_set_style_text_font(row,cjk && v->fonts.cjk_strong?v->fonts.cjk_strong:v->fonts.strong,0);
            lv_spangroup_set_align(row,b->cell_align==3?LV_TEXT_ALIGN_RIGHT:b->cell_align==2?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT);
        }
        if(b->quote) { lv_obj_set_style_border_side(row,LV_BORDER_SIDE_LEFT,0);lv_obj_set_style_border_width(row,3,0);lv_obj_set_style_border_color(row,v->accent,0); }
        if(b->code) { lv_obj_set_style_bg_opa(row,LV_OPA_COVER,0);lv_obj_set_style_bg_color(row,lv_color_hex(0x111111),0);lv_obj_set_style_pad_all(row,24,0);lv_obj_set_style_radius(row,7,0);lv_obj_set_style_border_width(row,1,0);lv_obj_set_style_border_color(row,lv_color_hex(0x2b2b2b),0); }

        for(unsigned j=0;j<b->count;j++) {
            sv_md_run_t *run=&d->runs[b->first+j];lv_span_t *span=lv_spangroup_add_span(row);if(!span)return false;
            lv_span_set_text_static(span,((run->style&SV_MD_ARROW) && !(cjk?v->fonts.native_cjk_arrow:v->fonts.native_arrow))?LV_SYMBOL_RIGHT:d->text+run->offset);
            lv_style_t *style=lv_span_get_style(span);
            if((run->style&SV_MD_STRONG) && !b->heading)
                lv_style_set_text_font(style,cjk && v->fonts.cjk_strong?v->fonts.cjk_strong:v->fonts.strong);
            if(run->style&SV_MD_CODE) {
                lv_style_set_text_font(style,cjk && v->fonts.cjk_code?v->fonts.cjk_code:v->fonts.code);
                lv_style_set_text_letter_space(style,cjk?1:0);
                if(!b->code) { lv_style_set_bg_color(style,lv_color_hex(0x111111));lv_style_set_bg_opa(style,LV_OPA_COVER); }
            }
            if(run->style&SV_MD_LINK) {
                lv_style_set_text_color(style,v->accent);
                if(!b->heading && cjk && v->fonts.cjk_link)lv_style_set_text_font(style,v->fonts.cjk_link);
                lv_style_set_text_decor(style,LV_TEXT_DECOR_UNDERLINE);
            }
            if((run->style&SV_MD_ARROW) && !(cjk?v->fonts.native_cjk_arrow:v->fonts.native_arrow))lv_style_set_text_font(style,&lv_font_montserrat_20);
        }
        lv_spangroup_refresh(row);
    }
    return true;
}
sv_md_result_t sv_md_view_set(sv_md_view_t *v,const char *text,size_t size) {
    if(!v||!text)return SV_MD_INVALID;
    if(v->document && v->document->source_length==size && !memcmp(v->document->source,text,size))return SV_MD_OK;
    sv_md_document_t *d=NULL;sv_md_result_t result=sv_md_parse(text,size,&d);if(result!=SV_MD_OK)return result;
    lv_obj_t *page=lv_obj_create(v->root);if(!page){sv_md_document_free(d);return SV_MD_NOMEM;}
    lv_obj_set_width(page,LV_PCT(100));lv_obj_set_height(page,LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(page,LV_OPA_TRANSP,0);lv_obj_set_style_border_width(page,0,0);
    lv_obj_set_style_pad_all(page,0,0);lv_obj_set_style_pad_row(page,18,0);
    lv_obj_set_flex_flow(page,LV_FLEX_FLOW_COLUMN);lv_obj_remove_flag(page,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *blocks[SV_MD_MAX_BLOCKS]={0};
    if(!render(v,page,d,blocks)){lv_obj_delete(page);sv_md_document_free(d);return SV_MD_NOMEM;}
    if(v->page)lv_obj_delete(v->page);
    sv_md_document_free(v->document);
    memcpy(v->blocks,blocks,sizeof(blocks));
    v->page=page;v->document=d;v->layout_dirty=true;lv_obj_scroll_to_y(v->root,0,LV_ANIM_OFF);return SV_MD_OK;
}
lv_obj_t *sv_md_view_object(sv_md_view_t *v){return v?v->root:NULL;}
size_t sv_md_view_blocks(const sv_md_view_t *v){return v&&v->document?v->document->blocks_count:0;}

void sv_md_view_set_accent(sv_md_view_t *v, lv_color_t accent) {
    if(!v || lv_color_eq(v->accent,accent)) return;
    v->accent=accent;
    if(!v->document || !v->page) return;
    for(size_t i=0;i<v->document->blocks_count;i++) {
        const sv_md_block_t *b=&v->document->blocks[i];
        lv_obj_t *row=v->blocks[i];
        if(b->quote)lv_obj_set_style_border_color(row,accent,0);
        if(b->bullet[0])lv_obj_set_style_text_color(lv_obj_get_child(lv_obj_get_parent(row),0),accent,0);
        for(unsigned j=0;j<b->count;j++) {
            const sv_md_run_t *run=&v->document->runs[b->first+j];
            if(run->style&SV_MD_LINK) {
                lv_span_t *span=lv_spangroup_get_child(row,j);
                lv_style_set_text_color(lv_span_get_style(span),accent);
            }
        }
        lv_obj_invalidate(row);
    }
}

int32_t sv_md_view_measure_height(sv_md_view_t *v, int32_t width) {
    if(!v || width<=0) return 0;
    if(lv_obj_get_style_width(v->root,LV_PART_MAIN)!=width) {
        lv_obj_set_width(v->root,width);
        v->layout_dirty=true;
    }
    if(!v->layout_dirty && v->measured_width==width) return v->measured_height;
    lv_obj_update_layout(v->root);
    v->measured_width=width;
    v->measured_height=lv_obj_get_height(v->root);
    v->layout_dirty=false;
    v->layout_passes++;
    return v->measured_height;
}
uint32_t sv_md_view_layout_passes(const sv_md_view_t *v) {
    return v?v->layout_passes:0;
}

void sv_md_view_set_compact(sv_md_view_t *v,bool compact) {
    if(!v || v->compact==compact)return;
    v->compact=compact;v->layout_dirty=true;
    if(!v->page)return;
    /* Compact changes the surrounding detail chrome, never the V2 type scale. */
}
