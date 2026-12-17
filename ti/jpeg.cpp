/*
 * JPEG through libjpeg, written for the API of 6a (IRIX 6.5) that every
 * later libjpeg and libjpeg-turbo keeps: our own source manager (6a has
 * no jpeg_mem_src) and error manager. CMYK and YCCK files (Adobe's) and
 * grey ones are converted here; libjpeg 6a turns only YCbCr into RGB.
 * Writing has its own destination manager, as 6a has no jpeg_mem_dest;
 * builds without libjpeg write with stb_image_write.
 */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

extern "C" {
int ti_stbiw_jpg(void (*fn)(void* ctx, void* data, int n), void* ctx, int w, int h,
                 const unsigned char* rgb, int quality);
}

#if defined(TTR_HAVE_JPEG)

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include <jpeglib.h>
}

namespace ti {
namespace internal {

namespace {

struct Err {
    struct jpeg_error_mgr mgr;
    jmp_buf jump;
    char msg[JMSG_LENGTH_MAX];
};

void error_exit(j_common_ptr j)
{
    Err* e = (Err*)j->err;
    (*j->err->format_message)(j, e->msg);
    longjmp(e->jump, 1);
}

void output_message(j_common_ptr)
{
}

const JOCTET k_eoi[2] = { 0xff, JPEG_EOI };

void init_source(j_decompress_ptr)
{
}

/* The whole file is in the buffer from the start: running out means a
 * truncated file, which gets an end marker so the rows so far show. */
boolean fill_input_buffer(j_decompress_ptr j)
{
    j->src->next_input_byte = k_eoi;
    j->src->bytes_in_buffer = 2;
    return TRUE;
}

void skip_input_data(j_decompress_ptr j, long n)
{
    if (n <= 0)
        return;
    if ((size_t)n > j->src->bytes_in_buffer) {
        fill_input_buffer(j);
        return;
    }
    j->src->next_input_byte += n;
    j->src->bytes_in_buffer -= (size_t)n;
}

void term_source(j_decompress_ptr)
{
}

} /* namespace */

const char* jpeg_system_name()
{
#if defined(LIBJPEG_TURBO_VERSION)
#define TI_STR2(x) #x
#define TI_STR(x) TI_STR2(x)
    return "libjpeg-turbo " TI_STR(LIBJPEG_TURBO_VERSION);
#else
    static char name[40];
    if (!name[0])
        sprintf(name, "libjpeg %d%c", JPEG_LIB_VERSION / 10,
                JPEG_LIB_VERSION % 10 ? 'a' + JPEG_LIB_VERSION % 10 - 1 : ' ');
    return name;
#endif
}

bool jpeg_system(Ctx& c)
{
    struct jpeg_decompress_struct j;
    Err err;
    unsigned char* volatile line = 0;
    j.err = jpeg_std_error(&err.mgr);
    err.mgr.error_exit = error_exit;
    err.mgr.output_message = output_message;
    err.msg[0] = 0;
    if (setjmp(err.jump)) {
        free(line);
        jpeg_destroy_decompress(&j);
        return fail(c, "JPEG: %s", err.msg);
    }
    jpeg_create_decompress(&j);
    struct jpeg_source_mgr src;
    src.init_source = init_source;
    src.fill_input_buffer = fill_input_buffer;
    src.skip_input_data = skip_input_data;
    src.resync_to_restart = jpeg_resync_to_restart;
    src.term_source = term_source;
    src.next_input_byte = (const JOCTET*)c.d;
    src.bytes_in_buffer = c.n;
    j.src = &src;
    jpeg_read_header(&j, TRUE);
    long iw = (long)j.image_width, ih = (long)j.image_height;
    /* DCT scaling: 1/2, 1/4 or 1/8 while the result stays big enough. */
    unsigned denom = 1;
    if (c.reduce_to > 0) {
        long side = iw > ih ? iw : ih;
        while (denom < 8 && side / (long)(denom * 2) >= c.reduce_to)
            denom *= 2;
    }
    /* The limit is on what is decoded: a JPEG too big whole still makes
     * a thumbnail or a screen's worth. */
    if (iw <= 0 || ih <= 0 ||
        !check_size(c, (iw + (long)denom - 1) / (long)denom, (ih + (long)denom - 1) / (long)denom)) {
        jpeg_destroy_decompress(&j);
        if (iw > 0 && ih > 0)
            fail(c, "The image is too big (%ld x %ld).", iw, ih);
        else
            check_size(c, iw, ih);
        c.info->width = (int)iw;
        c.info->height = (int)ih;
        return false;
    }
    c.info->width = (int)iw;
    c.info->height = (int)ih;
    bool cmyk = j.jpeg_color_space == JCS_CMYK || j.jpeg_color_space == JCS_YCCK;
    /* 6a cannot turn grey into RGB: ti does. */
    bool grey = j.jpeg_color_space == JCS_GRAYSCALE;
    j.out_color_space = cmyk ? JCS_CMYK : grey ? JCS_GRAYSCALE : JCS_RGB;
    if (denom > 1) {
        j.scale_num = 1;
        j.scale_denom = denom;
    }
    jpeg_start_decompress(&j);
    int w = (int)j.output_width, h = (int)j.output_height, comps = j.output_components;
    if ((comps != 1 && comps != 3 && comps != 4) || !c.out->alloc(w, h)) {
        jpeg_destroy_decompress(&j);
        return fail(c, c.out->empty() ? "Out of memory." : "JPEG: unexpected colour layout.");
    }
    line = (unsigned char*)malloc((size_t)w * (size_t)comps);
    if (!line) {
        jpeg_destroy_decompress(&j);
        return fail(c, "Out of memory.");
    }
    /* Adobe writes CMYK inverted. */
    bool inverted = cmyk && j.saw_Adobe_marker;
    while (j.output_scanline < j.output_height) {
        int y = (int)j.output_scanline;
        JSAMPROW rp = (JSAMPROW)line;
        jpeg_read_scanlines(&j, &rp, 1);
        unsigned char* o = c.out->row(y);
        const unsigned char* p = line;
        for (int x = 0; x < w; x++, o += 4, p += comps) {
            if (comps == 1) {
                o[0] = o[1] = o[2] = p[0];
            } else if (comps == 3) {
                o[0] = p[0];
                o[1] = p[1];
                o[2] = p[2];
            } else {
                unsigned cc = p[0], m = p[1], yy = p[2], k = p[3];
                if (!inverted) {
                    cc = 255 - cc;
                    m = 255 - m;
                    yy = 255 - yy;
                    k = 255 - k;
                }
                o[0] = (unsigned char)(cc * k / 255);
                o[1] = (unsigned char)(m * k / 255);
                o[2] = (unsigned char)(yy * k / 255);
            }
            o[3] = 255;
        }
    }
    jpeg_finish_decompress(&j);
    jpeg_destroy_decompress(&j);
    free(line);
    return true;
}

namespace {

struct Dest {
    struct jpeg_destination_mgr mgr;
    Out* o;
    JOCTET buf[16384];
};

void init_destination(j_compress_ptr j)
{
    Dest* d = (Dest*)j->dest;
    d->mgr.next_output_byte = d->buf;
    d->mgr.free_in_buffer = sizeof(d->buf);
}

boolean empty_output_buffer(j_compress_ptr j)
{
    Dest* d = (Dest*)j->dest;
    d->o->put(d->buf, sizeof(d->buf));
    d->mgr.next_output_byte = d->buf;
    d->mgr.free_in_buffer = sizeof(d->buf);
    return TRUE;
}

void term_destination(j_compress_ptr j)
{
    Dest* d = (Dest*)j->dest;
    d->o->put(d->buf, sizeof(d->buf) - d->mgr.free_in_buffer);
}

} /* namespace */

bool jpeg_encode(Enc& e)
{
    const Image& im = *e.rgba;
    struct jpeg_compress_struct j;
    Err err;
    unsigned char* volatile line = 0;
    j.err = jpeg_std_error(&err.mgr);
    err.mgr.error_exit = error_exit;
    err.mgr.output_message = output_message;
    err.msg[0] = 0;
    Dest* volatile dest = (Dest*)malloc(sizeof(Dest));
    if (!dest)
        return efail(e, "Out of memory.");
    if (setjmp(err.jump)) {
        free(line);
        free(dest);
        jpeg_destroy_compress(&j);
        return efail(e, "JPEG: %s", err.msg);
    }
    jpeg_create_compress(&j);
    dest->mgr.init_destination = init_destination;
    dest->mgr.empty_output_buffer = empty_output_buffer;
    dest->mgr.term_destination = term_destination;
    dest->o = &e.out;
    j.dest = &dest->mgr;
    j.image_width = (JDIMENSION)im.w;
    j.image_height = (JDIMENSION)im.h;
    j.input_components = 3;
    j.in_color_space = JCS_RGB;
    jpeg_set_defaults(&j);
    int q = e.opt->quality < 1 ? 1 : e.opt->quality > 100 ? 100 : e.opt->quality;
    jpeg_set_quality(&j, q, TRUE);
    line = (unsigned char*)malloc((size_t)im.w * 3);
    if (!line) {
        free(dest);
        jpeg_destroy_compress(&j);
        return efail(e, "Out of memory.");
    }
    jpeg_start_compress(&j, TRUE);
    while (j.next_scanline < j.image_height) {
        const unsigned char* s = im.row((int)j.next_scanline);
        for (int x = 0; x < im.w; x++)
            memcpy(line + x * 3, s + x * 4, 3);
        JSAMPROW rp = (JSAMPROW)line;
        jpeg_write_scanlines(&j, &rp, 1);
    }
    jpeg_finish_compress(&j);
    jpeg_destroy_compress(&j);
    free(line);
    free(dest);
    return !e.out.failed || efail(e, "Out of memory.");
}

} /* namespace internal */
} /* namespace ti */

#else

namespace ti {
namespace internal {

const char* jpeg_system_name()
{
    return 0;
}

bool jpeg_system(Ctx& c)
{
    return fail(c, "No libjpeg in this build.");
}

namespace {

void stb_write(void* ctx, void* data, int n)
{
    ((Out*)ctx)->put(data, (size_t)n);
}

} /* namespace */

bool jpeg_encode(Enc& e)
{
    const Image& im = *e.rgba;
    unsigned char* rgb = (unsigned char*)malloc((size_t)im.w * (size_t)im.h * 3);
    if (!rgb)
        return efail(e, "Out of memory.");
    size_t np = (size_t)im.w * (size_t)im.h;
    for (size_t i = 0; i < np; i++)
        memcpy(rgb + i * 3, im.rgba + i * 4, 3);
    int q = e.opt->quality < 1 ? 1 : e.opt->quality > 100 ? 100 : e.opt->quality;
    bool ok = ti_stbiw_jpg(stb_write, &e.out, im.w, im.h, rgb, q) != 0;
    free(rgb);
    return ok || efail(e, "JPEG: stb_image_write failed.");
}

} /* namespace internal */
} /* namespace ti */

#endif
