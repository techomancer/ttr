/*
 * The wrapper through which ti compiles stb_image_write (third_party/stb,
 * pinned; AGENTS.md: third-party code is never edited, only compiled
 * through wrapper files): PNG into memory, for ti::encode_png, its zlib
 * compressor for ti's own writers, and JPEG for builds without libjpeg.
 * It keeps no state between calls, so threads may share it.
 */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stdlib.h>
#include "../../third_party/stb/stb_image_write.h"

int ti_stbiw_png(void (*fn)(void* ctx, void* data, int n), void* ctx, int w, int h,
                 const unsigned char* rgba)
{
    return stbi_write_png_to_func(fn, ctx, w, h, 4, rgba, w * 4);
}

unsigned char* ti_stbiw_zlib(const unsigned char* d, int n, int* out_n)
{
    return stbi_zlib_compress((unsigned char*)d, n, out_n, 8);
}

int ti_stbiw_jpg(void (*fn)(void* ctx, void* data, int n), void* ctx, int w, int h,
                 const unsigned char* rgb, int quality)
{
    return stbi_write_jpg_to_func(fn, ctx, w, h, 3, rgb, quality);
}
