/*
 * Full GB2312 Chinese binary font loader (CNF1 format)
 * Loads /storage/cn14.bin and /storage/cn16.bin into 8MB PSRAM at boot
 * for instant O(log N) binary-search glyph rendering with zero Flash latency.
 */
#include <stdio.h>
#include <string.h>
#include "ui_font_cn.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "font_ext";

typedef struct __attribute__((packed)) {
    char     magic[4];    /* "CNF1" */
    uint16_t line_height;
    uint16_t base_line;
    uint16_t glyph_count;
    uint16_t reserved;
    uint32_t bitmap_size;
} cnf1_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t unicode;
    uint32_t bitmap_ofs;
    uint16_t adv_w;
    uint8_t  box_w;
    uint8_t  box_h;
    int8_t   ofs_x;
    int8_t   ofs_y;
    uint16_t pad;
} cnf1_glyph_t;

typedef struct {
    uint8_t            *raw;
    const cnf1_glyph_t *glyphs;
    const uint8_t      *bitmaps;
    uint16_t            count;
    uint32_t            bitmap_size;
} cnf1_ctx_t;

static cnf1_ctx_t s_ctx14;
static cnf1_ctx_t s_ctx16;

static const cnf1_glyph_t *cnf1_find(const cnf1_ctx_t *ctx, uint32_t letter)
{
    if (!ctx || !ctx->glyphs || ctx->count == 0) return NULL;
    int lo = 0, hi = (int)ctx->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint32_t u = ctx->glyphs[mid].unicode;
        if (u == letter) return &ctx->glyphs[mid];
        if (u < letter) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

static bool cnf1_get_glyph_dsc(const lv_font_t *font, lv_font_glyph_dsc_t *dsc_out,
                               uint32_t unicode_letter, uint32_t unicode_letter_next)
{
    (void)unicode_letter_next;
    const cnf1_ctx_t *ctx = (const cnf1_ctx_t *)font->dsc;
    const cnf1_glyph_t *g = cnf1_find(ctx, unicode_letter);
    if (!g) return false;

    dsc_out->adv_w = g->adv_w / 16;
    dsc_out->box_w = g->box_w;
    dsc_out->box_h = g->box_h;
    dsc_out->ofs_x = g->ofs_x;
    dsc_out->ofs_y = g->ofs_y;
    dsc_out->format = LV_FONT_GLYPH_FORMAT_A8;
    dsc_out->is_placeholder = false;
    dsc_out->gid.index = (uint32_t)(g - ctx->glyphs);
    return true;
}

static const void *cnf1_get_glyph_bitmap(lv_font_glyph_dsc_t *g_dsc, lv_draw_buf_t *draw_buf)
{
    const cnf1_ctx_t *ctx = (const cnf1_ctx_t *)g_dsc->resolved_font->dsc;
    if (!ctx || !ctx->glyphs || g_dsc->gid.index >= ctx->count) return NULL;
    const cnf1_glyph_t *g = &ctx->glyphs[g_dsc->gid.index];
    if (g->box_w == 0 || g->box_h == 0) return NULL;

    uint32_t total_px = (uint32_t)g->box_w * (uint32_t)g->box_h;
    uint32_t packed_bytes = (total_px + 1) / 2;
    if (g->bitmap_ofs + packed_bytes > ctx->bitmap_size) return NULL;

    /* Unpack 4bpp nibble-stream into LVGL 9 A8 (1 byte/pixel, 0..255) draw_buf */
    const uint8_t *src = ctx->bitmaps + g->bitmap_ofs;
    uint8_t *dst = draw_buf->data;
    uint32_t dst_stride = draw_buf->header.stride;
    if (dst_stride < g->box_w) dst_stride = g->box_w;

    uint32_t pi = 0;
    for (uint32_t y = 0; y < g->box_h; ++y) {
        uint8_t *drow = dst + y * dst_stride;
        for (uint32_t x = 0; x < g->box_w; ++x) {
            uint8_t byte = src[pi >> 1];
            uint8_t nib = (pi & 1) ? (byte & 0x0F) : (byte >> 4);
            drow[x] = (uint8_t)(nib * 17);
            pi++;
        }
    }
    return draw_buf;
}

const lv_font_t ui_font_ext_14 = {
    .get_glyph_dsc = cnf1_get_glyph_dsc,
    .get_glyph_bitmap = cnf1_get_glyph_bitmap,
    .line_height = 19,
    .base_line = 4,
    .subpx = LV_FONT_SUBPX_NONE,
    .underline_position = -1,
    .underline_thickness = 1,
    .dsc = &s_ctx14,
    .fallback = &lv_font_montserrat_14,
};

const lv_font_t ui_font_ext_16 = {
    .get_glyph_dsc = cnf1_get_glyph_dsc,
    .get_glyph_bitmap = cnf1_get_glyph_bitmap,
    .line_height = 23,
    .base_line = 5,
    .subpx = LV_FONT_SUBPX_NONE,
    .underline_position = -1,
    .underline_thickness = 1,
    .dsc = &s_ctx16,
    .fallback = &lv_font_montserrat_16,
};

static bool cnf1_load_file(const char *path, cnf1_ctx_t *ctx)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < (long)sizeof(cnf1_hdr_t) || sz > 1400 * 1024) {
        fclose(fp);
        return false;
    }
    uint8_t *buf = heap_caps_malloc((size_t)sz, MALLOC_CAP_SPIRAM);
    if (!buf) {
        fclose(fp);
        return false;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        heap_caps_free(buf);
        fclose(fp);
        return false;
    }
    fclose(fp);

    const cnf1_hdr_t *h = (const cnf1_hdr_t *)buf;
    size_t expect = sizeof(cnf1_hdr_t) + (size_t)h->glyph_count * sizeof(cnf1_glyph_t) + h->bitmap_size;
    if (memcmp(h->magic, "CNF1", 4) != 0 || h->glyph_count == 0 || expect != (size_t)sz) {
        heap_caps_free(buf);
        ESP_LOGW(TAG, "Invalid CNF1 font %s", path);
        return false;
    }

    if (ctx->raw) {
        heap_caps_free(ctx->raw);
    }
    ctx->raw = buf;
    ctx->glyphs = (const cnf1_glyph_t *)(buf + sizeof(cnf1_hdr_t));
    ctx->bitmaps = buf + sizeof(cnf1_hdr_t) + (size_t)h->glyph_count * sizeof(cnf1_glyph_t);
    ctx->count = h->glyph_count;
    ctx->bitmap_size = h->bitmap_size;

    ESP_LOGI(TAG, "Loaded %s -> PSRAM (%u glyphs, %ld KB)", path, (unsigned)h->glyph_count, sz / 1024);
    return true;
}

void ui_font_ext_reload(void)
{
    cnf1_load_file("/storage/cn14.bin", &s_ctx14);
    cnf1_load_file("/storage/cn16.bin", &s_ctx16);
}
