#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>
#include <webp/decode.h>
#include <webp/demux.h>

typedef struct {
    uint8_t *rgba;
    uint32_t delay_ms;
} BfFrame;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t frame_count;
    uint32_t is_animated;
    uint32_t loop_count;
    BfFrame *frames;
} BfImage;

static uint8_t *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz <= 0 || sz > 64 * 1024 * 1024) {
        fclose(fp);
        return NULL;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    if (got != (size_t)sz) {
        free(buf);
        return NULL;
    }
    *out_len = got;
    return buf;
}

static BfImage *alloc_single_image(uint32_t w, uint32_t h, uint8_t *rgba) {
    BfImage *img = (BfImage *)calloc(1, sizeof(BfImage));
    if (!img) {
        free(rgba);
        return NULL;
    }
    img->frames = (BfFrame *)calloc(1, sizeof(BfFrame));
    if (!img->frames) {
        free(rgba);
        free(img);
        return NULL;
    }
    img->width = w;
    img->height = h;
    img->frame_count = 1;
    img->is_animated = 0;
    img->frames[0].rgba = rgba;
    img->frames[0].delay_ms = 0;
    return img;
}

static BfImage *decode_png(const uint8_t *data, size_t len) {
    png_image pimg;
    memset(&pimg, 0, sizeof(pimg));
    pimg.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&pimg, data, len)) {
        return NULL;
    }
    if (pimg.width == 0 || pimg.height == 0 || pimg.width > 8192 || pimg.height > 8192) {
        png_image_free(&pimg);
        return NULL;
    }
    pimg.format = PNG_FORMAT_RGBA;
    size_t stride = (size_t)pimg.width * 4;
    uint8_t *rgba = (uint8_t *)malloc(stride * pimg.height);
    if (!rgba) {
        png_image_free(&pimg);
        return NULL;
    }
    if (!png_image_finish_read(&pimg, NULL, rgba, (png_int_32)stride, NULL)) {
        free(rgba);
        png_image_free(&pimg);
        return NULL;
    }
    uint32_t w = pimg.width;
    uint32_t h = pimg.height;
    png_image_free(&pimg);
    return alloc_single_image(w, h, rgba);
}

typedef struct {
    struct jpeg_error_mgr pub;
    jmp_buf env;
} BfJpegErr;

static void bf_jpeg_error_exit(j_common_ptr cinfo) {
    BfJpegErr *err = (BfJpegErr *)cinfo->err;
    longjmp(err->env, 1);
}

static BfImage *decode_jpeg(const uint8_t *data, size_t len) {
    struct jpeg_decompress_struct cinfo;
    BfJpegErr jerr;
    memset(&cinfo, 0, sizeof(cinfo));
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = bf_jpeg_error_exit;
    uint8_t *rgba = NULL;
    uint8_t *row_buf = NULL;

    if (setjmp(jerr.env)) {
        free(row_buf);
        free(rgba);
        jpeg_destroy_decompress(&cinfo);
        return NULL;
    }
    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, data, (unsigned long)len);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return NULL;
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    uint32_t w = cinfo.output_width;
    uint32_t h = cinfo.output_height;
    if (w == 0 || h == 0 || w > 8192 || h > 8192) {
        jpeg_destroy_decompress(&cinfo);
        return NULL;
    }
    rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    row_buf = (uint8_t *)malloc((size_t)w * 3);
    if (!rgba || !row_buf) {
        free(row_buf);
        free(rgba);
        jpeg_destroy_decompress(&cinfo);
        return NULL;
    }
    while (cinfo.output_scanline < h) {
        JDIMENSION y = cinfo.output_scanline;
        JSAMPROW ptr = row_buf;
        jpeg_read_scanlines(&cinfo, &ptr, 1);
        uint8_t *dst = rgba + (size_t)y * (size_t)w * 4;
        for (uint32_t x = 0; x < w; x++) {
            dst[x * 4 + 0] = row_buf[x * 3 + 0];
            dst[x * 4 + 1] = row_buf[x * 3 + 1];
            dst[x * 4 + 2] = row_buf[x * 3 + 2];
            dst[x * 4 + 3] = 255;
        }
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    free(row_buf);
    return alloc_single_image(w, h, rgba);
}

static BfImage *decode_webp(const uint8_t *data, size_t len, uint32_t max_frames) {
    uint32_t cap = (max_frames == 0U || max_frames > 240U) ? 60U : max_frames;
    WebPAnimDecoderOptions dec_opts;
    if (WebPAnimDecoderOptionsInit(&dec_opts)) {
        dec_opts.color_mode = MODE_RGBA;
        WebPData wp = { data, len };
        WebPAnimDecoder *dec = WebPAnimDecoderNew(&wp, &dec_opts);
        if (dec) {
            WebPAnimInfo info;
            if (WebPAnimDecoderGetInfo(dec, &info) &&
                info.canvas_width > 0U && info.canvas_height > 0U &&
                info.canvas_width <= 8192U && info.canvas_height <= 8192U &&
                info.frame_count > 0U) {
                uint32_t want = (info.frame_count < cap) ? info.frame_count : cap;
                size_t nbytes = (size_t)info.canvas_width * (size_t)info.canvas_height * 4U;
                BfFrame *frames = (BfFrame *)calloc((size_t)want, sizeof(BfFrame));
                if (frames) {
                    uint32_t got = 0U;
                    int prev_ts = 0;
                    while (got < want && WebPAnimDecoderHasMoreFrames(dec)) {
                        uint8_t *buf = NULL;
                        int ts = 0;
                        if (!WebPAnimDecoderGetNext(dec, &buf, &ts) || !buf) {
                            break;
                        }
                        uint8_t *copy = (uint8_t *)malloc(nbytes);
                        if (!copy) {
                            break;
                        }
                        memcpy(copy, buf, nbytes);
                        int dt = ts - prev_ts;
                        prev_ts = ts;
                        uint32_t delay = (dt > 0) ? (uint32_t)dt : 100U;
                        if (delay < 20U) delay = 20U;
                        frames[got].rgba = copy;
                        frames[got].delay_ms = delay;
                        got++;
                    }
                    WebPAnimDecoderDelete(dec);
                    if (got > 0U) {
                        BfImage *img = (BfImage *)calloc(1, sizeof(BfImage));
                        if (!img) {
                            for (uint32_t k = 0U; k < got; k++) free(frames[k].rgba);
                            free(frames);
                            return NULL;
                        }
                        img->width = info.canvas_width;
                        img->height = info.canvas_height;
                        img->frame_count = got;
                        img->is_animated = (got > 1U) ? 1U : 0U;
                        img->loop_count = info.loop_count;
                        img->frames = frames;
                        return img;
                    }
                    free(frames);
                } else {
                    WebPAnimDecoderDelete(dec);
                }
            } else {
                WebPAnimDecoderDelete(dec);
            }
        }
    }

    int w = 0, h = 0;
    uint8_t *raw = WebPDecodeRGBA(data, len, &w, &h);
    if (!raw || w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        if (raw) WebPFree(raw);
        return NULL;
    }
    size_t nbytes = (size_t)w * (size_t)h * 4;
    uint8_t *rgba = (uint8_t *)malloc(nbytes);
    if (!rgba) {
        WebPFree(raw);
        return NULL;
    }
    memcpy(rgba, raw, nbytes);
    WebPFree(raw);
    return alloc_single_image((uint32_t)w, (uint32_t)h, rgba);
}

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t pos;
} BfGifMem;

static int gif_mem_read(GifFileType *gif, GifByteType *buf, int count) {
    if (!gif || !gif->UserData || !buf || count <= 0) return 0;
    BfGifMem *mem = (BfGifMem *)gif->UserData;
    if (mem->pos >= mem->len) return 0;
    size_t avail = mem->len - mem->pos;
    size_t want = (size_t)count;
    size_t take = (want < avail) ? want : avail;
    memcpy(buf, mem->data + mem->pos, take);
    mem->pos += take;
    return (int)take;
}

static void blit_gif_row(
    uint8_t *canvas,
    uint32_t cw,
    uint32_t ch,
    const uint8_t *row,
    int fx,
    int dy,
    int fw,
    const ColorMapObject *cm,
    int transparent
) {
    if (dy < 0 || dy >= (int)ch || !row || !cm) return;
    for (int x = 0; x < fw; x++) {
        int dx = fx + x;
        if (dx < 0 || dx >= (int)cw) continue;
        uint8_t idx = row[x];
        if (transparent != NO_TRANSPARENT_COLOR && (int)idx == transparent) {
            continue;
        }
        if ((int)idx >= cm->ColorCount) continue;
        GifColorType col = cm->Colors[idx];
        size_t off = ((size_t)dy * (size_t)cw + (size_t)dx) * 4U;
        canvas[off + 0] = col.Red;
        canvas[off + 1] = col.Green;
        canvas[off + 2] = col.Blue;
        canvas[off + 3] = 255;
    }
}

static uint32_t gif_extract_loop_count(const ExtensionBlock *blocks, int count) {
    for (int i = 0; i + 1 < count; i++) {
        const ExtensionBlock *eb = &blocks[i];
        if (eb->Function != APPLICATION_EXT_FUNC_CODE || eb->ByteCount < 11 || !eb->Bytes) {
            continue;
        }
        if (memcmp(eb->Bytes, "NETSCAPE2.0", 11) == 0 || memcmp(eb->Bytes, "ANIMEXTS1.0", 11) == 0) {
            const ExtensionBlock *sub = &blocks[i + 1];
            if (sub->ByteCount >= 3 && sub->Bytes && sub->Bytes[0] == 1) {
                uint32_t lo = (uint32_t)sub->Bytes[1];
                uint32_t hi = (uint32_t)sub->Bytes[2];
                return lo | (hi << 8U);
            }
        }
    }
    return 0U;
}

static BfImage *decode_gif(const uint8_t *data, size_t len, uint32_t max_frames) {
    BfGifMem mem = { data, len, 0 };
    int err = 0;
    GifFileType *gif = DGifOpen(&mem, gif_mem_read, &err);
    if (!gif) return NULL;
    if (DGifSlurp(gif) != GIF_OK) {
        DGifCloseFile(gif, &err);
        return NULL;
    }
    uint32_t w = (uint32_t)gif->SWidth;
    uint32_t h = (uint32_t)gif->SHeight;
    int count = gif->ImageCount;
    if (w == 0 || h == 0 || w > 4096 || h > 4096 || count <= 0) {
        DGifCloseFile(gif, &err);
        return NULL;
    }
    uint32_t cap = (max_frames == 0 || max_frames > 240U) ? 60U : max_frames;
    if (count > (int)cap) count = (int)cap;

    size_t nbytes = (size_t)w * (size_t)h * 4;
    uint8_t *canvas = (uint8_t *)calloc(1, nbytes);
    uint8_t *prev_canvas = (uint8_t *)calloc(1, nbytes);
    BfFrame *frames = (BfFrame *)calloc((size_t)count, sizeof(BfFrame));
    if (!canvas || !prev_canvas || !frames) {
        free(canvas);
        free(prev_canvas);
        free(frames);
        DGifCloseFile(gif, &err);
        return NULL;
    }

    int last_disposal = 0;
    int prev_x = 0, prev_y = 0, prev_w = 0, prev_h = 0;
    uint32_t loop_count = gif_extract_loop_count(gif->ExtensionBlocks, gif->ExtensionBlockCount);

    for (int i = 0; i < count; i++) {
        SavedImage *si = &gif->SavedImages[i];
        if (loop_count == 0U && si->ExtensionBlockCount > 0) {
            uint32_t sub_loop = gif_extract_loop_count(si->ExtensionBlocks, si->ExtensionBlockCount);
            if (sub_loop != 0U) loop_count = sub_loop;
        }
        GraphicsControlBlock gcb;
        memset(&gcb, 0, sizeof(gcb));
        gcb.TransparentColor = NO_TRANSPARENT_COLOR;
        gcb.DelayTime = 10;
        DGifSavedExtensionToGCB(gif, i, &gcb);

        if (last_disposal == DISPOSE_BACKGROUND) {
            for (int y = prev_y; y < prev_y + prev_h; y++) {
                if (y < 0 || y >= (int)h) continue;
                for (int x = prev_x; x < prev_x + prev_w; x++) {
                    if (x < 0 || x >= (int)w) continue;
                    size_t off = ((size_t)y * (size_t)w + (size_t)x) * 4;
                    canvas[off + 0] = 0;
                    canvas[off + 1] = 0;
                    canvas[off + 2] = 0;
                    canvas[off + 3] = 0;
                }
            }
        } else if (last_disposal == DISPOSE_PREVIOUS) {
            memcpy(canvas, prev_canvas, nbytes);
        }

        if (gcb.DisposalMode == DISPOSE_PREVIOUS) {
            memcpy(prev_canvas, canvas, nbytes);
        }

        ColorMapObject *cm = si->ImageDesc.ColorMap ? si->ImageDesc.ColorMap : gif->SColorMap;
        int fx = si->ImageDesc.Left;
        int fy = si->ImageDesc.Top;
        int fw = si->ImageDesc.Width;
        int fh = si->ImageDesc.Height;

        if (cm && si->RasterBits) {
            if (si->ImageDesc.Interlace != 0) {
                static const int il_offset[4] = { 0, 4, 2, 1 };
                static const int il_jump[4] = { 8, 8, 4, 2 };
                int src_row = 0;
                for (int pass = 0; pass < 4; pass++) {
                    for (int y = il_offset[pass]; y < fh && src_row < fh; y += il_jump[pass]) {
                        const uint8_t *row = si->RasterBits + (size_t)src_row * (size_t)fw;
                        blit_gif_row(canvas, w, h, row, fx, fy + y, fw, cm, gcb.TransparentColor);
                        src_row++;
                    }
                }
            } else {
                for (int y = 0; y < fh; y++) {
                    const uint8_t *row = si->RasterBits + (size_t)y * (size_t)fw;
                    blit_gif_row(canvas, w, h, row, fx, fy + y, fw, cm, gcb.TransparentColor);
                }
            }
        }

        uint8_t *copy = (uint8_t *)malloc(nbytes);
        if (!copy) {
            for (int k = 0; k < i; k++) free(frames[k].rgba);
            free(frames);
            free(canvas);
            free(prev_canvas);
            DGifCloseFile(gif, &err);
            return NULL;
        }
        memcpy(copy, canvas, nbytes);
        uint32_t delay = (uint32_t)gcb.DelayTime * 10U;
        if (delay < 20U) delay = 100U;
        frames[i].rgba = copy;
        frames[i].delay_ms = delay;

        last_disposal = gcb.DisposalMode;
        prev_x = fx;
        prev_y = fy;
        prev_w = fw;
        prev_h = fh;
    }

    free(canvas);
    free(prev_canvas);
    DGifCloseFile(gif, &err);

    BfImage *img = (BfImage *)calloc(1, sizeof(BfImage));
    if (!img) {
        for (int k = 0; k < count; k++) free(frames[k].rgba);
        free(frames);
        return NULL;
    }
    img->width = w;
    img->height = h;
    img->frame_count = (uint32_t)count;
    img->is_animated = (count > 1) ? 1U : 0U;
    img->loop_count = loop_count;
    img->frames = frames;
    return img;
}

uint64_t bf_img_open_opts(const char *path, uint32_t max_frames) {
    if (!path || path[0] == '\0') return 0;
    size_t len = 0;
    uint8_t *data = read_entire_file(path, &len);
    if (!data || len < 12) {
        free(data);
        return 0;
    }

    BfImage *img = NULL;
    if (memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) {
        img = decode_png(data, len);
    } else if (data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        img = decode_jpeg(data, len);
    } else if (memcmp(data, "GIF87a", 6) == 0 || memcmp(data, "GIF89a", 6) == 0) {
        img = decode_gif(data, len, max_frames);
    } else if (memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0) {
        img = decode_webp(data, len, max_frames);
    }
    free(data);
    return (uint64_t)(uintptr_t)img;
}

uint64_t bf_img_open(const char *path) {
    return bf_img_open_opts(path, 60U);
}

int32_t bf_img_encode_png(
    const uint8_t *rgba,
    uint64_t rgba_len,
    uint64_t w,
    uint64_t h,
    uint8_t *out,
    uint64_t out_cap
) {
    if (!rgba || !out || w == 0 || h == 0 || w > 4096ULL || h > 4096ULL) return -1;
    if (rgba_len < w * h * 4ULL || out_cap == 0) return -1;
    png_image pimg;
    memset(&pimg, 0, sizeof(pimg));
    pimg.version = PNG_IMAGE_VERSION;
    pimg.width = (png_uint_32)w;
    pimg.height = (png_uint_32)h;
    pimg.format = PNG_FORMAT_RGBA;
    png_alloc_size_t mem_bytes = (png_alloc_size_t)out_cap;
    if (!png_image_write_to_memory(&pimg, out, &mem_bytes, 0, rgba, (png_int_32)(w * 4ULL), NULL)) {
        png_image_free(&pimg);
        return -1;
    }
    png_image_free(&pimg);
    if ((uint64_t)mem_bytes > out_cap || (uint64_t)mem_bytes > 0x7FFFFFFFULL) {
        return -1;
    }
    return (int32_t)mem_bytes;
}

int32_t bf_img_info(uint64_t handle, uint64_t *out, uint64_t out_len) {
    if (handle == 0 || !out || out_len < 4) return -1;
    BfImage *img = (BfImage *)(uintptr_t)handle;
    out[0] = img->width;
    out[1] = img->height;
    out[2] = img->frame_count;
    out[3] = img->is_animated;
    return 0;
}

uint32_t bf_img_loop_count(uint64_t handle) {
    if (handle == 0) return 0U;
    BfImage *img = (BfImage *)(uintptr_t)handle;
    return img->loop_count;
}

uint64_t bf_img_frame_delay(uint64_t handle, uint64_t idx) {
    if (handle == 0) return 100;
    BfImage *img = (BfImage *)(uintptr_t)handle;
    if (idx >= img->frame_count) return 100;
    return img->frames[idx].delay_ms;
}

int32_t bf_img_frame_rgba(uint64_t handle, uint64_t idx, uint8_t *dst, uint64_t dst_len) {
    if (handle == 0 || !dst) return -1;
    BfImage *img = (BfImage *)(uintptr_t)handle;
    if (idx >= img->frame_count) return -1;
    uint64_t need = (uint64_t)img->width * (uint64_t)img->height * 4ULL;
    if (dst_len < need) return -1;
    memcpy(dst, img->frames[idx].rgba, (size_t)need);
    return 0;
}

static uint8_t clamp_u8_double(double v) {
    if (v <= 0.0) return 0;
    if (v >= 255.0) return 255;
    return (uint8_t)(v + 0.5);
}

// Unified premultiplied-alpha per-axis resampler (fractional box downscale / bilinear upscale).
int32_t bf_img_resize_rgba(
    const uint8_t *src, uint64_t src_len, uint64_t sw, uint64_t sh,
    uint8_t *dst, uint64_t dst_len, uint64_t dw, uint64_t dh
) {
    if (!src || !dst || sw == 0 || sh == 0 || dw == 0 || dh == 0) return -1;
    if (sw > 16384 || sh > 16384 || dw > 16384 || dh > 16384) return -1;
    if (src_len < sw * sh * 4ULL || dst_len < dw * dh * 4ULL) return -1;
    if (sw == dw && sh == dh) {
        memcpy(dst, src, (size_t)(dw * dh * 4ULL));
        return 0;
    }

    double sx_scale = (double)sw / (double)dw;
    double sy_scale = (double)sh / (double)dh;
    int up_x = (sx_scale <= 1.0);
    int up_y = (sy_scale <= 1.0);

    for (uint64_t dy = 0; dy < dh; dy++) {
        uint64_t sy_start = 0;
        uint64_t sy_end = 0;
        double y0 = 0.0;
        double y1 = 0.0;
        double uy_w0 = 1.0;
        double uy_w1 = 0.0;

        if (up_y) {
            double pos_y = ((double)dy + 0.5) * sy_scale - 0.5;
            if (pos_y < 0.0) pos_y = 0.0;
            double max_y = (double)(sh - 1ULL);
            if (pos_y > max_y) pos_y = max_y;
            uint64_t iy0 = (uint64_t)pos_y;
            uint64_t iy1 = (iy0 + 1ULL < sh) ? (iy0 + 1ULL) : iy0;
            double fy = pos_y - (double)iy0;
            sy_start = iy0;
            sy_end = iy1 + 1ULL;
            if (iy0 == iy1) {
                uy_w0 = 1.0;
                uy_w1 = 0.0;
            } else {
                uy_w0 = 1.0 - fy;
                uy_w1 = fy;
            }
        } else {
            y0 = (double)dy * sy_scale;
            y1 = (double)(dy + 1ULL) * sy_scale;
            sy_start = (uint64_t)y0;
            sy_end = (uint64_t)ceil(y1);
            if (sy_end <= sy_start) sy_end = sy_start + 1ULL;
            if (sy_end > sh) sy_end = sh;
        }

        for (uint64_t dx = 0; dx < dw; dx++) {
            uint64_t sx_start = 0;
            uint64_t sx_end = 0;
            double x0 = 0.0;
            double x1 = 0.0;
            double ux_w0 = 1.0;
            double ux_w1 = 0.0;

            if (up_x) {
                double pos_x = ((double)dx + 0.5) * sx_scale - 0.5;
                if (pos_x < 0.0) pos_x = 0.0;
                double max_x = (double)(sw - 1ULL);
                if (pos_x > max_x) pos_x = max_x;
                uint64_t ix0 = (uint64_t)pos_x;
                uint64_t ix1 = (ix0 + 1ULL < sw) ? (ix0 + 1ULL) : ix0;
                double fx = pos_x - (double)ix0;
                sx_start = ix0;
                sx_end = ix1 + 1ULL;
                if (ix0 == ix1) {
                    ux_w0 = 1.0;
                    ux_w1 = 0.0;
                } else {
                    ux_w0 = 1.0 - fx;
                    ux_w1 = fx;
                }
            } else {
                x0 = (double)dx * sx_scale;
                x1 = (double)(dx + 1ULL) * sx_scale;
                sx_start = (uint64_t)x0;
                sx_end = (uint64_t)ceil(x1);
                if (sx_end <= sx_start) sx_end = sx_start + 1ULL;
                if (sx_end > sw) sx_end = sw;
            }

            double sr = 0.0, sg = 0.0, sb = 0.0, sa = 0.0, wsum = 0.0;
            for (uint64_t sy = sy_start; sy < sy_end; sy++) {
                double wy = 0.0;
                if (up_y) {
                    wy = (sy == sy_start) ? uy_w0 : uy_w1;
                } else {
                    double oy0 = fmax(y0, (double)sy);
                    double oy1 = fmin(y1, (double)(sy + 1ULL));
                    wy = oy1 - oy0;
                }
                if (wy <= 0.0) continue;

                const uint8_t *row = src + sy * sw * 4ULL;
                for (uint64_t sx = sx_start; sx < sx_end; sx++) {
                    double wx = 0.0;
                    if (up_x) {
                        wx = (sx == sx_start) ? ux_w0 : ux_w1;
                    } else {
                        double ox0 = fmax(x0, (double)sx);
                        double ox1 = fmin(x1, (double)(sx + 1ULL));
                        wx = ox1 - ox0;
                    }
                    if (wx <= 0.0) continue;

                    double w = wy * wx;
                    const uint8_t *p = row + sx * 4ULL;
                    double aw = (double)p[3] * w;
                    sr += (double)p[0] * aw;
                    sg += (double)p[1] * aw;
                    sb += (double)p[2] * aw;
                    sa += aw;
                    wsum += w;
                }
            }

            uint8_t *out = dst + (dy * dw + dx) * 4ULL;
            if (sa > 1e-9 && wsum > 0.0) {
                out[0] = clamp_u8_double(sr / sa);
                out[1] = clamp_u8_double(sg / sa);
                out[2] = clamp_u8_double(sb / sa);
                out[3] = clamp_u8_double(sa / wsum);
            } else {
                out[0] = 0;
                out[1] = 0;
                out[2] = 0;
                out[3] = 0;
            }
        }
    }
    return 0;
}

void bf_img_close(uint64_t handle) {
    if (handle == 0) return;
    BfImage *img = (BfImage *)(uintptr_t)handle;
    if (img->frames) {
        for (uint32_t i = 0; i < img->frame_count; i++) {
            free(img->frames[i].rgba);
        }
        free(img->frames);
    }
    free(img);
}
