/*
 * ti: ttr's images (ti/DESIGN.md). Decodes PNG, JPEG, GIF, TIFF, BMP,
 * PNM, SGI, XPM, IFF ILBM and PCX images from memory into 8-bit RGBA,
 * or as palette indices where the file has a palette (decode_picture);
 * writes all of them but JPEG-less builds' JPEG (encode); scales them,
 * and encodes them for terminals (ti/term.h).
 *
 * Each format has two decoders. The system library, when the build has
 * it (TTR_HAVE_PNG libpng 1.2 to 1.6, TTR_HAVE_JPEG libjpeg 6a to
 * libjpeg-turbo 3, TTR_HAVE_GIF giflib 4 or 5, TTR_HAVE_TIFF libtiff 3.4
 * to 4), written against the API every one of those versions has; and
 * the built-in one (stb_image, third_party/stb), used where the library
 * is missing, as IRIX has no giflib. TIFF has no built-in decoder, SGI
 * and XPM no library: ti reads them itself.
 *
 * C++98, no STL, no exceptions. Errors are messages, never aborts.
 * Threads: decode() and probe() may run in several threads at once once
 * set_lock() has been called (ti/DESIGN.md, "Threads").
 */
#ifndef TI_TI_H
#define TI_TI_H

#include <stddef.h>

namespace ti {

enum Format {
    FMT_UNKNOWN,
    FMT_PNG,
    FMT_JPEG,
    FMT_GIF,
    FMT_TIFF,
    FMT_BMP,
    FMT_PNM,
    FMT_SGI,
    FMT_XPM,
    FMT_RAW,            /* a camera's raw file, through libraw (ti_raw.o) */
    FMT_ILBM,           /* IFF ILBM, and DPaint IIe's chunky PBM */
    FMT_PCX,
    FMT_COUNT
};

/* "PNG", "JPEG", ... */
const char* format_name(Format f);
/* The format from the first bytes (16 are enough; XPM's comment may come
 * after leading white space, up to 64 bytes). */
Format sniff(const unsigned char* d, size_t n);

/* Which decoder to use: the library if there is one (else the built-in
 * one), or only one of them (tests compare the two). */
enum Backend {
    BACKEND_ANY,
    BACKEND_SYSTEM,
    BACKEND_BUILTIN
};

/* "libpng 1.6.51", "stb_image 2.30", "ti"; 0 if this backend has none. */
const char* decoder_name(Format f, Backend b = BACKEND_ANY);

/* Pixels: w * h * 4 bytes, R G B A, rows from the top, alpha not
 * premultiplied. Not copyable; take() moves. */
class Image {
public:
    Image();
    ~Image();
    bool alloc(int w, int h);   /* false if too big or out of memory */
    void clear();
    void take(Image& o);        /* o becomes empty */
    bool empty() const { return !rgba; }
    unsigned char* row(int y) const { return rgba + (size_t)y * (size_t)w * 4; }

    int w, h;
    unsigned char* rgba;

private:
    Image(const Image&);
    Image& operator=(const Image&);
};

/* Images larger than max_pixels() are refused, before anything is
 * allocated: 2^25 (32 Mpixel) unless set_max_pixels() said otherwise
 * (ttrv sets it from the memory there is). Set it before threads
 * decode. */
const long k_default_max_pixels = 1L << 25;
long max_pixels();
void set_max_pixels(long n);

struct Info {
    Format format;
    int width, height;          /* of the file; the image may be reduced */
    /* Bits a pixel in the file (1, 4, 8, 24, 32, 48, ...), all channels;
     * colors: the palette's entries for an indexed image, else 0. */
    int bits, colors;
    const char* decoder;
    /* The shape of a pixel, width : height (ILBM's BMHD; 0 : 0 when the
     * file does not say, which means square). */
    int aspect_x, aspect_y;
    Info()
        : format(FMT_UNKNOWN), width(0), height(0), bits(0), colors(0), decoder(0), aspect_x(0),
          aspect_y(0)
    {
    }
};

struct DecodeOptions {
    Backend backend;
    /* Nonzero: the image may come out smaller, down to this many pixels
     * on its longer side, where the decoder can do that for free
     * (JPEG's DCT scaling). */
    int reduce_to;
    /* The file is a camera raw by its name (raw_name): most are TIFFs
     * inside, and their first image is a small preview. */
    bool raw;
    DecodeOptions() : backend(BACKEND_ANY), reduce_to(0), raw(false) {}
};

/* Decode a whole file held in memory. On failure 'err' says why. */
bool decode(const unsigned char* d, size_t n, Image* out, Info* info, char* err,
            size_t errlen, const DecodeOptions& opt = DecodeOptions());

/* The format, size, bits and colours from the file's header, without
 * decoding it (a file browser's image properties). 'n' may be just the
 * start of the file: 64 KB is enough for every format but a JPEG with a
 * large preview or a TIFF whose directory is at its end. False if the
 * header is not there or not sane; *info then has what was found. */
bool probe(const unsigned char* d, size_t n, Info* info);

/* A palette: up to 256 entries of R G B A (alpha not premultiplied;
 * PNG's tRNS and GIF's transparent index become an entry's alpha). */
struct Palette {
    int n;
    unsigned char c[256][4];
    Palette() : n(0) {}
};

/* A colour range, DPaint's (ILBM's CRNG): the entries low to high,
 * cycled at 'rate' when active (16384 is 60 steps a second, ILBM's
 * unit), downwards when reverse. */
struct Range {
    int low, high, rate;
    bool active, reverse;
    Range() : low(0), high(0), rate(0), active(false), reverse(false) {}
};

const int k_max_ranges = 16;

/* Pixels as palette indices: w * h bytes, rows from the top, each less
 * than pal.n. Not copyable; take() moves. */
class Indexed {
public:
    Indexed();
    ~Indexed();
    bool alloc(int w, int h);   /* zeroed; false if too big or out of memory */
    void clear();               /* the pixels, the palette and the ranges */
    void take(Indexed& o);
    bool empty() const { return !px; }
    unsigned char* row(int y) const { return px + (size_t)y * (size_t)w; }
    /* The colours as RGBA. */
    bool to_rgba(Image* out) const;

    int w, h;
    unsigned char* px;
    Palette pal;
    int nranges;
    Range ranges[k_max_ranges];

private:
    Indexed(const Indexed&);
    Indexed& operator=(const Indexed&);
};

/* A picture as its file holds it: palette indices (idx) when the file
 * has a palette and at most 8 bits a pixel, else RGBA (rgba). One of
 * the two is filled. */
struct Picture {
    Indexed idx;
    Image rgba;
    bool indexed() const { return !idx.empty(); }
    void clear()
    {
        idx.clear();
        rgba.clear();
    }
};

/* Decode a file held in memory, keeping its palette: PNG, GIF, BMP,
 * TIFF, XPM (up to 256 colours), ILBM and PCX with one come out
 * indexed. reduce_to is ignored. */
bool decode_picture(const unsigned char* d, size_t n, Picture* out, Info* info, char* err,
                    size_t errlen, const DecodeOptions& opt = DecodeOptions());

/* Writing. What each format can hold: */
enum {
    CAN_INDEXED = 1,        /* palette indices, written as such */
    CAN_RGB = 2,            /* more than 256 colours */
    CAN_ALPHA = 4,          /* alpha of every level */
    CAN_MASK = 8            /* transparent or not: GIF's index, XPM's None, ILBM's mask */
};
/* CAN_* of format f in this build; 0: ti cannot write it. */
int encode_caps(Format f);
/* The usual name's extension ("png", "iff", ...). */
const char* format_ext(Format f);
/* The format by a name's extension; FMT_UNKNOWN if none. */
Format format_of_name(const char* name);

struct EncodeOptions {
    int quality;                /* JPEG: 1 to 100 */
    bool compress;              /* where it is optional: SGI's RLE, TIFF's LZW */
    unsigned long bg;           /* 0xRRGGBB under alpha the format cannot hold */
    const char* const* text;    /* PNG tEXt: key, value, ..., 0 */
    int aspect_x, aspect_y;     /* ILBM: the pixel's shape (Info's); 0 square */
    EncodeOptions() : quality(90), compress(true), bg(0xffffff), text(0), aspect_x(0), aspect_y(0)
    {
    }
};

/* The picture as a file of format f, in memory (malloc'd, the caller
 * frees). An indexed picture goes as RGB to formats without palettes; an
 * RGBA one to formats with nothing but palettes only if it has at most
 * 256 colours (exact_palette). Alpha a format cannot hold: over bg where
 * it has none, at 128 where it has a mask. On failure 'err' says why. */
bool encode(Format f, const Picture& pic, const EncodeOptions& opt, unsigned char** out,
            size_t* len, char* err, size_t errlen);

/* An RGBA image's colours as a palette and indices, if it has at most
 * 256 (colours that differ only under alpha 0 count as one). */
bool exact_palette(const Image& im, Indexed* out);

/* Colour reduction (quant.cpp). Wu's quantizer: init(), add() every
 * colour (opaque ones; weight: how many pixels), then build() makes a
 * palette of at most n opaque entries, the colours themselves if there
 * are no more than n. build() spends the histogram. */
struct QuantBox;
class Quantizer {
public:
    Quantizer();
    ~Quantizer();
    bool init();                /* false if out of memory */
    void add(int r, int g, int b, double weight = 1);
    int build(int n, Palette* out);
    /* The last build() gave the colours themselves (they all fit). */
    bool exact() const { return exact_built_; }

private:
    Quantizer(const Quantizer&);
    Quantizer& operator=(const Quantizer&);
    double variance(const QuantBox& c) const;
    double maximize(const QuantBox& c, int dir, int first, int last, int* cut, double wr,
                    double wg, double wb, double ww) const;
    bool split(QuantBox& a, QuantBox* b) const;

    enum { k_slots = 1024 };
    double *wt_, *mr_, *mg_, *mb_, *m2_;
    unsigned long slot_[k_slots], exact_[256];
    int nexact_;
    bool many_, exact_built_;
};

/* The nearest opaque entry of a palette to a colour (by RGB distance):
 * the palette's own colours exactly, others through a cache of 6 bits a
 * channel. */
class Nearest {
public:
    Nearest();
    ~Nearest();
    bool init(const Palette& p);    /* false if out of memory or no entries */
    int find(int r, int g, int b);

private:
    Nearest(const Nearest&);
    Nearest& operator=(const Nearest&);
    int search(int r, int g, int b) const;

    int n_;
    unsigned char c_[256][3], idx_[256];
    unsigned long exact_[512];
    unsigned char exact_idx_[512];
    short* cache_;
};

enum Dither {
    DITHER_NONE,
    DITHER_ORDERED,             /* Bayer 8 x 8 */
    DITHER_FS                   /* Floyd-Steinberg, serpentine */
};

/* RGBA rows to a palette's indices, with a dither: row() takes the rows
 * in order from the top (y counts them). Pixels of alpha below 128 come
 * out clear (cover 0, index 0), others cover 255. */
class Remapper {
public:
    Remapper();
    ~Remapper();
    bool init(const Palette& p, int dither, int width);
    void row(const unsigned char* rgba, int y, unsigned char* index, unsigned char* cover);

private:
    Remapper(const Remapper&);
    Remapper& operator=(const Remapper&);

    Nearest near_;
    Palette pal_;
    int dither_, w_, amount_;
    int* err_;
};

/* Camera raw files (CR2, CR3, NEF, ARW, RAF, RW2, ORF, DNG, ...) are
 * decoded by libraw, in ti_raw.o (raw.cpp), which only the programs that
 * want it link, with RAW_LIBS: raw_init() makes decode() use it. Without
 * TTR_HAVE_RAW the functions are there and do nothing. A reduced decode
 * is the camera's own preview when it is large enough, else libraw's
 * half-size development; a full one is the full development (seconds).
 * Images come out upright: libraw turns them, so the caller does not. */
struct Exif;
void raw_init();
/* By the name's extension. */
bool raw_name(const char* name);
/* "libraw 0.22.1", or 0: no raw decoder (none built, or no raw_init). */
const char* raw_decoder();
/* A local raw file's size, bits and EXIF from its headers alone (libraw
 * reads what it needs). orientation is 0: images come out upright. */
bool raw_probe_file(const char* path, Info* info, Exif* exif);
/* The EXIF of a raw held in memory, the same way. */
bool raw_exif(const unsigned char* d, size_t n, Exif* exif);

/* EXIF: what a camera wrote. Strings are "" and numbers 0 when absent. */
struct Exif {
    bool present;
    char make[64], model[64], lens[96], software[64], artist[64], copyright[96];
    char description[128];
    char date[24];          /* "2001:07:04 12:31:05", the original's if there */
    int orientation;        /* 1 to 8 (TIFF's), 0 if none */
    double exposure;        /* seconds */
    double fnumber, focal, bias;
    bool has_bias;
    int focal35, iso;
    int flash;              /* the Flash tag, -1 if none; bit 0: it fired */
    bool has_gps, has_altitude;
    double latitude, longitude, altitude;   /* degrees (south, west negative), metres */
    Exif();
};

/* EXIF from a JPEG's APP1, a PNG's eXIf chunk or a TIFF's directory, in
 * the bytes given (a JPEG's first 64 KB nearly always hold it). */
bool read_exif(const unsigned char* d, size_t n, Exif* out);
/* The image turned upright for EXIF orientation o (2 to 8); false for 1,
 * 0 or out of memory (then use the image as it is). */
bool orient(const Image& in, int o, Image* out);
/* "1/125s f/5.6 ISO 200 35mm (52mm)", or "". */
void exif_summary(const Exif& x, char* out, size_t len);

/* RGBA as a PNG in memory (malloc'd, the caller frees), with tEXt
 * chunks from 'text': key, value, key, value, ..., 0. */
bool encode_png(const Image& im, const char* const* text, unsigned char** out, size_t* len);
/* A tEXt chunk's value from a PNG in memory (before its image data). */
bool png_text(const unsigned char* d, size_t n, const char* key, char* value, size_t len);
/* Makes encode_png's tables; set_lock() calls it, before threads start. */
void encode_init();

/* For programs that decode in several threads: a lock ti holds around
 * the decoders that keep global state (libtiff's error handlers, the XPM
 * colour names' first load). Call it once, before the threads start; it
 * also fills ti's lazily made strings (the decoder names). */
void set_lock(void (*lock)(void* ctx), void (*unlock)(void* ctx), void* ctx);

/* zlib data (RFC 1950) into out, which it must fill exactly. */
bool inflate(const unsigned char* in, size_t n, unsigned char* out, size_t out_n);
/* n bytes as zlib data: malloc'd (free() it), its length in *out_n; 0
 * if out of memory. */
unsigned char* deflate(const unsigned char* in, size_t n, size_t* out_n);

/* Scale to w x h: an area average when shrinking, nearest pixel when
 * growing. */
bool scale(const Image& in, int w, int h, Image* out);
/* The largest w x h that fits in max_w x max_h at the image's aspect,
 * where a pixel of the target is 'aspect' (width / height) as wide as it
 * is tall. Never larger than the image unless 'grow'. */
void fit(int iw, int ih, int max_w, int max_h, double aspect, bool grow, int* w, int* h);
/* Put the image over a solid 0xRRGGBB background; alpha becomes 255. */
void flatten(Image* im, unsigned long bg);

} /* namespace ti */

#endif
