/*
 * ti's decoders, one per format and backend (ti/DESIGN.md). Each takes
 * the file from a Ctx and fills ctx.out and ctx.info, or calls fail().
 */
#ifndef TI_INTERNAL_H
#define TI_INTERNAL_H

#include "ti.h"

namespace ti {
namespace internal {

struct Ctx {
    const unsigned char* d;
    size_t n;
    Image* out;
    /* decode_picture(): where a paletted file's indices go instead of
     * out; 0 for decode(). */
    Indexed* idx;
    Info* info;
    char* err;
    size_t errlen;
    int reduce_to;
};

/* The message (printf-style) into ctx.err; returns false. */
bool fail(Ctx& c, const char* fmt, ...);
/* Records the file's size; false (with a message) if it is too big. */
bool check_size(Ctx& c, long w, long h);

/* The system libraries' decoders, and their names: 0 when the build
 * does not have the library. */
const char* png_system_name();
bool png_system(Ctx& c);
const char* jpeg_system_name();
bool jpeg_system(Ctx& c);
const char* gif_system_name();
bool gif_system(Ctx& c);
const char* tiff_system_name();
bool tiff_system(Ctx& c);

/* Whether the build has the system library for f. */
bool system_has(Format f);

/* ti's own readers. SGI and PNM's P7 (PAM) only to c.out; the others to
 * c.idx when it is set and the file has a palette. ILBM and PCX need
 * c.idx when the file has a palette (decode() gives them one and
 * expands it); gif_decode and bmp_decode always do (decode_picture). */
bool sgi_decode(Ctx& c);
bool xpm_decode(Ctx& c);
bool gif_decode(Ctx& c);
bool ilbm_decode(Ctx& c);
bool pcx_decode(Ctx& c);
bool bmp_decode(Ctx& c);
bool pam_decode(Ctx& c);
/* A BMP of at most 8 bits a pixel (which bmp_decode reads). */
bool bmp_paletted(const unsigned char* d, size_t n);
/* A PNM file that is a PAM (P7). */
bool is_pam(const unsigned char* d, size_t n);

/* A growing buffer for the writers. */
class Out {
public:
    Out() : d(0), n(0), cap(0), failed(false) {}
    ~Out();
    bool grow(size_t more);
    void put(const void* p, size_t len);
    void byte(int b);
    void be16(unsigned long v);
    void be32(unsigned long v);
    void le16(unsigned long v);
    void le32(unsigned long v);
    /* The bytes, which the caller frees; the buffer is empty after. */
    unsigned char* release();

    unsigned char* d;
    size_t n, cap;
    bool failed;

private:
    Out(const Out&);
    Out& operator=(const Out&);
};

/* A writer's input, already in a form its format holds: indexed (idx)
 * or RGBA (rgba, alpha only where the format holds it). */
struct Enc {
    const Indexed* idx;
    const Image* rgba;
    const EncodeOptions* opt;
    Out out;
    char* err;
    size_t errlen;
};
bool efail(Enc& e, const char* fmt, ...);

/* The writers. */
bool png_encode(Enc& e);
bool gif_encode(Enc& e);
bool ilbm_encode(Enc& e);
bool pcx_encode(Enc& e);
bool bmp_encode(Enc& e);
bool sgi_encode(Enc& e);
bool xpm_encode(Enc& e);
bool pnm_encode(Enc& e);
bool jpeg_encode(Enc& e);
bool tiff_encode(Enc& e);

/* stb_image_write's zlib compressor (RFC 1950), malloc'd. */
unsigned char* zlib_compress(const unsigned char* d, size_t n, size_t* out_n);
/* PNG's and zlib's CRC-32 (encode.cpp). */
unsigned long crc32(const unsigned char* p, size_t n, unsigned long crc = 0);
/* An X colour name ("light gray", "Gray50"; case and spaces ignored) as
 * 0xRRGGBB, from the system's rgb.txt or a few built-in ones; -1 if
 * unknown. */
long xpm_color_name(const char* name, size_t len);

/* The raw decoder raw_init() installs (raw.cpp), or 0. */
struct RawDecoder {
    const char* (*name)();
    bool (*decode)(Ctx& c);
};
extern const RawDecoder* g_raw;

/* set_lock()'s lock; no-ops without one. */
void lock();
void unlock();

/* stb_image: PNG, JPEG, GIF, BMP and PNM; the name is 0 for the rest. */
const char* builtin_name(Format f);
bool builtin_decode(Ctx& c, Format f);

} /* namespace internal */
} /* namespace ti */

#endif
