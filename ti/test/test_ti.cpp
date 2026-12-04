/* Tests for ti: every fixture through every decoder the build has (the
 * system library's and the built-in one must agree), scaling, and the
 * terminal encodings. Run from the source tree's top; the fixtures come
 * from tools/make-ti-fixtures.sh. */
#include "../term.h"
#include "../ti.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_failures;

#define CHECK(c) check((c), __FILE__, __LINE__, #c)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

static unsigned char* read_file(const char* name, size_t* n)
{
    char path[300];
    sprintf(path, "ti/test/data/%s", name);
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned char* d = (unsigned char*)malloc(1 << 20);
    *n = d ? fread(d, 1, 1 << 20, f) : 0;
    fclose(f);
    return d;
}

/* The fixtures' patterns (tools/make-ti-fixtures.sh). */
enum Kind { K_RGB, K_RGBA, K_GREY, K_PAL, K_BLACK };

static void expected(Kind k, int x, int y, int* px)
{
    if (k == K_GREY) {
        px[0] = px[1] = px[2] = x * 30 + y * 12;
    } else if (k == K_BLACK) {
        px[0] = px[1] = px[2] = 0;
    } else {
        px[0] = x * 36;
        px[1] = y * 60;
        px[2] = 255 - x * 20 - y * 10;
    }
    px[3] = k == K_RGBA ? 255 - (x + y) * 20 : k == K_PAL && x == 0 && y == 0 ? 0 : 255;
}

struct Fixture {
    const char* file;
    ti::Format format;
    Kind kind;
    int tolerance;
    int bits;           /* probe(): bits a pixel; colours > 0 if indexed */
    bool indexed;
};

static const Fixture k_fixtures[] = {
    { "rgb.png", ti::FMT_PNG, K_RGB, 0, 24, false },
    { "rgba.png", ti::FMT_PNG, K_RGBA, 0, 32, false },
    { "grey.png", ti::FMT_PNG, K_GREY, 0, 8, false },
    { "pal.png", ti::FMT_PNG, K_PAL, 8, 8, true },
    { "blank16.png", ti::FMT_PNG, K_BLACK, 0, 16, false },
    { "rgb_interlaced.png", ti::FMT_PNG, K_RGB, 0, 8, true },     /* magick wrote a palette */
    { "rgb.jpg", ti::FMT_JPEG, K_RGB, 16, 24, false },
    { "rgb_progressive.jpg", ti::FMT_JPEG, K_RGB, 16, 24, false },
    { "grey.jpg", ti::FMT_JPEG, K_GREY, 12, 8, false },
    { "cmyk.jpg", ti::FMT_JPEG, K_RGB, 24, 32, false },
    { "pal.gif", ti::FMT_GIF, K_PAL, 8, 0, true },
    { "pal_interlaced.gif", ti::FMT_GIF, K_PAL, 8, 0, true },
    { "rgb.tif", ti::FMT_TIFF, K_RGB, 0, 24, false },
    { "rgb_msb.tif", ti::FMT_TIFF, K_RGB, 0, 24, false },
    { "rgba_lzw.tif", ti::FMT_TIFF, K_RGBA, 4, 32, false },  /* premultiplied by libtiff */
    { "rgb.bmp", ti::FMT_BMP, K_RGB, 0, 24, false },
    { "rgb.ppm", ti::FMT_PNM, K_RGB, 0, 24, false },
    { "grey.pgm", ti::FMT_PNM, K_GREY, 0, 8, false },
    { "rgb.sgi", ti::FMT_SGI, K_RGB, 0, 24, false },
    { "rgba_rle.sgi", ti::FMT_SGI, K_RGBA, 0, 32, false },
    { "pal.xpm", ti::FMT_XPM, K_PAL, 0, 6, true },
    { "exif.jpg", ti::FMT_JPEG, K_RGB, 16, 24, false },
    /* netpbm's and ImageMagick's (tools/make-ti-fixtures.sh). */
    { "pal.iff", ti::FMT_ILBM, K_PAL, 0, 6, true },
    { "rgb24.iff", ti::FMT_ILBM, K_RGB, 0, 24, false },
    { "pal.pcx", ti::FMT_PCX, K_RGB, 0, 8, true },
    { "rgb.pcx", ti::FMT_PCX, K_RGB, 0, 24, false },
    { "pal.bmp", ti::FMT_BMP, K_RGB, 0, 8, true },
    { "pal_rle8.bmp", ti::FMT_BMP, K_RGB, 0, 8, true },
    { "pal.tif", ti::FMT_TIFF, K_RGB, 0, 8, true },
};
static const int k_nfixtures = (int)(sizeof(k_fixtures) / sizeof(k_fixtures[0]));

static int g_decoded;

static bool matches(const ti::Image& im, Kind k, int tol, const char* what)
{
    if (im.w != 7 || im.h != 5) {
        printf("%s: %dx%d\n", what, im.w, im.h);
        return false;
    }
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 7; x++) {
            int e[4];
            expected(k, x, y, e);
            const unsigned char* p = im.row(y) + x * 4;
            /* A transparent pixel's colour does not matter. */
            int n = e[3] == 0 ? 3 : 0;
            for (int c = n; c < 4; c++) {
                int d = (int)p[c] - e[c];
                if (d < -tol || d > tol) {
                    printf("%s: pixel %d,%d channel %d is %d, not %d\n", what, x, y, c, p[c], e[c]);
                    return false;
                }
            }
        }
    return true;
}

static void test_decoders()
{
    for (size_t i = 0; i < sizeof(k_fixtures) / sizeof(k_fixtures[0]); i++) {
        const Fixture& f = k_fixtures[i];
        size_t n = 0;
        unsigned char* d = read_file(f.file, &n);
        CHECK(d && n > 0);
        if (!d)
            continue;
        CHECK(ti::sniff(d, n) == f.format);
        ti::Image both[2];
        for (int b = 0; b < 2; b++) {
            ti::DecodeOptions o;
            o.backend = b ? ti::BACKEND_BUILTIN : ti::BACKEND_SYSTEM;
            if (!ti::decoder_name(f.format, o.backend))
                continue;
            char err[200], what[200];
            ti::Info info;
            bool ok = ti::decode(d, n, &both[b], &info, err, sizeof(err), o);
            sprintf(what, "%s with %s", f.file, ti::decoder_name(f.format, o.backend));
            if (!ok)
                printf("%s: %s\n", what, err);
            CHECK(ok);
            CHECK(info.format == f.format && info.width == 7 && info.height == 5);
            /* ti reads paletted BMPs itself (stb_image has no RLE). */
            const char* want = f.format == ti::FMT_BMP && f.indexed
                                   ? "ti"
                                   : ti::decoder_name(f.format, o.backend);
            CHECK(info.decoder && strcmp(info.decoder, want) == 0);
            CHECK(matches(both[b], f.kind, f.tolerance, what));
            g_decoded++;
        }
        /* The two decoders agree (JPEG within rounding). */
        if (!both[0].empty() && !both[1].empty()) {
            int worst = 0;
            for (size_t k = 0; k < 7 * 5 * 4; k++) {
                int dd = (int)both[0].rgba[k] - both[1].rgba[k];
                if (dd < 0)
                    dd = -dd;
                if (dd > worst && !(f.kind == K_PAL && k < 3))
                    worst = dd;
            }
            CHECK(worst <= (f.format == ti::FMT_JPEG ? 8 : 0));
        }
        free(d);
    }
    /* Every fixture was decoded at least once. */
    CHECK(g_decoded >= (int)(sizeof(k_fixtures) / sizeof(k_fixtures[0])));
}

static void test_damage()
{
    size_t n;
    unsigned char* d = read_file("short.png", &n);
    CHECK(d != 0);
    for (int b = 1; d && b < 3; b++) {
        ti::DecodeOptions o;
        o.backend = (ti::Backend)b;
        if (!ti::decoder_name(ti::FMT_PNG, o.backend))
            continue;
        ti::Image im;
        char err[200];
        CHECK(!ti::decode(d, n, &im, 0, err, sizeof(err), o));
        CHECK(err[0] && im.empty());
    }
    free(d);
    ti::Image im;
    char err[200];
    const unsigned char text[] = "hello, world\n";
    CHECK(ti::sniff(text, sizeof(text) - 1) == ti::FMT_UNKNOWN);
    CHECK(!ti::decode(text, sizeof(text) - 1, &im, 0, err, sizeof(err)));
    CHECK(strstr(err, "Not an image") != 0);
    d = read_file("wide.tif", &n);
    if (d && ti::decoder_name(ti::FMT_TIFF, ti::BACKEND_SYSTEM)) {
        CHECK(ti::decode(d, n, &im, 0, err, sizeof(err)));
        CHECK(im.w == 3000 && im.h == 2 && im.rgba[0] == 10 && im.rgba[5998 * 4 + 2] == 30);
    }
    free(d);
    /* A header claiming a huge SGI image. */
    unsigned char hdr[512];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x01;
    hdr[1] = 0xda;
    hdr[3] = 1;
    hdr[5] = 3;
    hdr[6] = hdr[8] = 0xff;
    hdr[11] = 3;
    CHECK(!ti::decode(hdr, sizeof(hdr), &im, 0, err, sizeof(err)));
    CHECK(strstr(err, "too big") != 0 || strstr(err, "cut short") != 0);
}

/* Every fixture cut at every length, and with bytes changed: decoders
 * may fail but never crash (the sanitizer build shows reads past the
 * end). */
/* TI_TEST_DUMP=path: each damaged input is written there before it is
 * decoded, to find the one a library crashes on. */
static void dump(const unsigned char* d, size_t n)
{
    const char* p = getenv("TI_TEST_DUMP");
    FILE* f = p ? fopen(p, "wb") : 0;
    if (f) {
        fwrite(d, 1, n, f);
        fclose(f);
    }
}

static void test_robust()
{
    unsigned long seed = 12345;
    int decoded = 0;
    for (size_t i = 0; i < sizeof(k_fixtures) / sizeof(k_fixtures[0]); i++) {
        size_t n;
        unsigned char* d = read_file(k_fixtures[i].file, &n);
        if (!d)
            continue;
        unsigned char* m = (unsigned char*)malloc(n);
        /* decode_picture's own readers, the same way. */
        for (size_t len = 0; len < n; len += len < 64 ? 1 : n / 97 + 1) {
            unsigned char* cut = (unsigned char*)malloc(len ? len : 1);
            memcpy(cut, d, len);
            ti::Picture pic;
            char err[200];
            dump(cut, len);
            if (ti::decode_picture(cut, len, &pic, 0, err, sizeof(err)))
                CHECK(pic.indexed() == pic.rgba.empty());
            free(cut);
        }
        for (int k = 0; k < 100; k++) {
            memcpy(m, d, n);
            for (int j = 0; j < 3; j++) {
                seed = seed * 1103515245UL + 12345UL;
                size_t at = (size_t)((seed >> 8) % n);
                m[at] = (unsigned char)(seed >> 20);
            }
            ti::Picture pic;
            char err[200];
            dump(m, n);
            if (ti::decode_picture(m, n, &pic, 0, err, sizeof(err)) && pic.indexed())
                for (size_t q = 0; q < (size_t)pic.idx.w * pic.idx.h; q++)
                    if (pic.idx.px[q] >= pic.idx.pal.n) {
                        CHECK(!"an index past the palette");
                        break;
                    }
        }
        for (int b = 1; b < 3; b++) {
            ti::DecodeOptions o;
            o.backend = (ti::Backend)b;
            if (!ti::decoder_name(k_fixtures[i].format, o.backend))
                continue;
            char err[200];
            if (getenv("TI_TEST_VERBOSE"))
                fprintf(stderr, "robust: %s with %s\n", k_fixtures[i].file,
                        ti::decoder_name(k_fixtures[i].format, o.backend));
            /* Every length through the headers, then a sample (the
             * emulated IRIX machine is slow). */
            for (size_t len = 0; len < n; len += len < 64 ? 1 : n / 97 + 1) {
                /* A copy of just that length, so overreads are caught. */
                unsigned char* cut = (unsigned char*)malloc(len ? len : 1);
                memcpy(cut, d, len);
                ti::Image im;
                dump(cut, len);
                if (ti::decode(cut, len, &im, 0, err, sizeof(err), o))
                    decoded++;
                free(cut);
            }
            for (int k = 0; k < 100; k++) {
                memcpy(m, d, n);
                for (int j = 0; j < 3; j++) {
                    seed = seed * 1103515245UL + 12345UL;
                    size_t at = (size_t)((seed >> 8) % n);
                    m[at] = (unsigned char)(seed >> 20);
                }
                ti::Image im;
                dump(m, n);
                ti::decode(m, n, &im, 0, err, sizeof(err), o);
            }
        }
        free(m);
        free(d);
    }
    CHECK(decoded >= 0);
}

/* probe() gives what decode() gives, from the header alone; the start
 * of a file is enough, and a cut header is no crash. */
static void test_probe()
{
    for (int i = 0; i < k_nfixtures; i++) {
        const Fixture& f = k_fixtures[i];
        size_t n = 0;
        unsigned char* d = read_file(f.file, &n);
        if (!d)
            continue;
        ti::Info in;
        bool ok = ti::probe(d, n, &in);
        if (!ok || in.width != 7 || in.height != 5 || (f.bits && in.bits != f.bits) ||
            (in.colors > 0) != f.indexed)
            printf("probe %s: ok %d, %d x %d, %d bits, %d colours\n", f.file, ok, in.width,
                   in.height, in.bits, in.colors);
        CHECK(ok && in.format == f.format && in.width == 7 && in.height == 5);
        CHECK(f.bits ? in.bits == f.bits : in.bits > 0 && in.bits <= 8);
        CHECK((in.colors > 0) == f.indexed);
        if (f.format == ti::FMT_XPM)
            CHECK(in.colors == 35);
        /* decode() reports the same. */
        ti::Image im;
        ti::Info di;
        char err[200];
        if (ti::decode(d, n, &im, &di, err, sizeof(err)))
            CHECK(di.bits == in.bits && di.colors == in.colors);
        for (size_t len = 0; len < n && len < 600; len++) {
            unsigned char* cut = (unsigned char*)malloc(len ? len : 1);
            memcpy(cut, d, len);
            ti::probe(cut, len, &in);
            free(cut);
        }
        free(d);
    }
}

/* XPM colours: names (from rgb.txt or the built-in ones), grayN, None,
 * the best visual key, a value of two words. */
static void test_xpm()
{
    static const char x[] =
        "/* XPM */\n"
        "static char * t[] = {\n"
        "\"5 1 5 1\",\n"
        "\"r c red\",\n"
        "\"g m white g4 #000 c gray50\",\n"
        "\"l s face c light gray m black\",\n"
        "\"n c None\",\n"
        "\"h c #fFf\",\n"
        "/* a comment between the strings */\n"
        "\"rglnh\"};\n";
    ti::Image im;
    ti::Info in;
    char err[200];
    CHECK(ti::sniff((const unsigned char*)x, sizeof(x) - 1) == ti::FMT_XPM);
    bool ok = ti::decode((const unsigned char*)x, sizeof(x) - 1, &im, &in, err, sizeof(err));
    if (!ok)
        printf("xpm: %s\n", err);
    CHECK(ok && im.w == 5 && im.h == 1);
    if (!ok)
        return;
    const unsigned char* p = im.rgba;
    CHECK(p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255);
    CHECK(p[4] == 127 && p[5] == 127 && p[6] == 127);
    CHECK(p[8] == 211 && p[9] == 211 && p[10] == 211);
    CHECK(p[15] == 0);
    CHECK(p[16] == 255 && p[17] == 255 && p[18] == 255 && p[19] == 255);
    /* A row short of pixels. */
    static const char bad[] = "/* XPM */ \"2 2 1 1\", \"a c red\", \"aa\", \"a\"";
    CHECK(!ti::decode((const unsigned char*)bad, sizeof(bad) - 1, &im, 0, err, sizeof(err)));
    CHECK(strstr(err, "row 2") != 0);
}

/* EXIF from a camera-like JPEG (tools/make-ti-fixtures.sh), orientation,
 * and files without it. */
static void test_exif()
{
    size_t n = 0;
    unsigned char* d = read_file("exif.jpg", &n);
    ti::Exif x;
    CHECK(d && ti::read_exif(d, n, &x));
    CHECK(x.present && strcmp(x.make, "TestCam") == 0 && strcmp(x.model, "Model 7") == 0);
    CHECK(x.orientation == 6 && x.iso == 200 && x.focal35 == 52 && x.flash == 1);
    CHECK(x.exposure > 0.0079 && x.exposure < 0.0081 && x.fnumber > 5.59 && x.fnumber < 5.61);
    CHECK(x.focal > 34.9 && x.focal < 35.1 && x.has_bias && x.bias < -0.33 && x.bias > -0.34);
    CHECK(strcmp(x.date, "2001:07:04 12:31:05") == 0 && strcmp(x.lens, "Lens 35mm") == 0);
    CHECK(x.has_gps && x.latitude > 60.17 && x.latitude < 60.18 && x.longitude < -24.93 &&
          x.longitude > -24.94);
    char sum[100];
    ti::exif_summary(x, sum, sizeof(sum));
    CHECK(strcmp(sum, "1/125s f/5.6 ISO 200 35mm (52mm)") == 0);
    /* Cut anywhere: no crash, maybe less. */
    for (size_t len = 0; d && len < n && len < 700; len++)
        ti::read_exif(d, len, &x);
    ti::Image im, up;
    char err[200];
    CHECK(d && ti::decode(d, n, &im, 0, err, sizeof(err)));
    /* 6: turned clockwise; the top left goes to the top right. */
    CHECK(ti::orient(im, 6, &up) && up.w == 5 && up.h == 7);
    CHECK(memcmp(up.row(0) + 4 * 4, im.row(0), 4) == 0);
    CHECK(memcmp(up.row(6) + 0 * 4, im.row(4) + 6 * 4, 4) == 0);
    /* 3 twice is the image again; 1 is nothing to do. */
    ti::Image back;
    CHECK(ti::orient(im, 3, &up) && ti::orient(up, 3, &back));
    CHECK(memcmp(back.rgba, im.rgba, (size_t)im.w * im.h * 4) == 0);
    CHECK(!ti::orient(im, 1, &up));
    free(d);
    d = read_file("rgb.png", &n);
    CHECK(d && !ti::read_exif(d, n, &x) && !x.present && x.orientation == 0);
    free(d);
    d = read_file("rgb.tif", &n);
    CHECK(d && ti::read_exif(d, n, &x) && x.orientation <= 1);
    free(d);
}

/* encode_png: what it writes decodes to the same pixels, with its text. */
static void test_encode()
{
    size_t n = 0;
    unsigned char* d = read_file("rgba.png", &n);
    ti::Image im, back;
    char err[200];
    CHECK(d && ti::decode(d, n, &im, 0, err, sizeof(err)));
    free(d);
    static const char* const text[] = { "Thumb::URI", "file:///tmp/a%20b.png", "Thumb::MTime",
                                        "1234567890", 0 };
    unsigned char* png = 0;
    size_t len = 0;
    CHECK(ti::encode_png(im, text, &png, &len));
    char v[100];
    CHECK(png && ti::png_text(png, len, "Thumb::URI", v, sizeof(v)) &&
          strcmp(v, "file:///tmp/a%20b.png") == 0);
    CHECK(ti::png_text(png, len, "Thumb::MTime", v, sizeof(v)) && strcmp(v, "1234567890") == 0);
    CHECK(!ti::png_text(png, len, "Thumb::Size", v, sizeof(v)));
    ti::Info in;
    CHECK(ti::decode(png, len, &back, &in, err, sizeof(err)));
    CHECK(back.w == im.w && back.h == im.h &&
          memcmp(back.rgba, im.rgba, (size_t)im.w * im.h * 4) == 0);
    free(png);
}

/* Decoding in several threads at once gives what one thread gives. */
struct ThreadRun {
    int failures;
};

static unsigned char* g_files[64];
static size_t g_sizes[64];
static ti::Image g_single[2][64];  /* [0] the default decoder, [1] the built-in one */

static void* decode_all(void* arg)
{
    ThreadRun* r = (ThreadRun*)arg;
    for (int round = 0; round < 10; round++)
        for (int i = 0; i < k_nfixtures; i++) {
            int b = round & 1;
            const ti::Image& want = g_single[b][i];
            if (want.empty())
                continue;
            ti::DecodeOptions o;
            o.backend = b ? ti::BACKEND_BUILTIN : ti::BACKEND_ANY;
            ti::Image im;
            ti::Info in;
            char err[200];
            bool ok = ti::decode(g_files[i], g_sizes[i], &im, &in, err, sizeof(err), o);
            if (!ok || im.w != want.w || im.h != want.h ||
                memcmp(im.rgba, want.rgba, (size_t)im.w * im.h * 4) != 0)
                r->failures++;
            ti::probe(g_files[i], g_sizes[i], &in);
        }
    return 0;
}

static pthread_mutex_t g_ti_lock = PTHREAD_MUTEX_INITIALIZER;

static void lock_fn(void*)
{
    pthread_mutex_lock(&g_ti_lock);
}

static void unlock_fn(void*)
{
    pthread_mutex_unlock(&g_ti_lock);
}

static void test_threads()
{
    ti::set_lock(lock_fn, unlock_fn, 0);
    for (int i = 0; i < k_nfixtures; i++) {
        g_files[i] = read_file(k_fixtures[i].file, &g_sizes[i]);
        for (int b = 0; g_files[i] && b < 2; b++) {
            ti::DecodeOptions o;
            o.backend = b ? ti::BACKEND_BUILTIN : ti::BACKEND_ANY;
            char err[200];
            if (ti::decoder_name(k_fixtures[i].format, o.backend))
                ti::decode(g_files[i], g_sizes[i], &g_single[b][i], 0, err, sizeof(err), o);
        }
    }
    enum { N = 4 };
    pthread_t t[N];
    ThreadRun run[N];
    int started = 0;
    for (int i = 0; i < N; i++) {
        run[i].failures = 0;
        if (pthread_create(&t[i], 0, decode_all, &run[i]) == 0)
            started++;
        else
            break;
    }
    CHECK(started == N);
    int failures = 0;
    for (int i = 0; i < started; i++) {
        pthread_join(t[i], 0);
        failures += run[i].failures;
    }
    CHECK(failures == 0);
    for (int i = 0; i < k_nfixtures; i++)
        free(g_files[i]);
    ti::set_lock(0, 0, 0);
}

static void test_scale()
{
    ti::Image a;
    CHECK(a.alloc(2, 2));
    memset(a.rgba, 0, 16);
    /* White opaque, black opaque, and two transparent red ones. */
    unsigned char px[16] = { 255, 255, 255, 255, 0, 0, 0, 255, 255, 0, 0, 0, 255, 0, 0, 0 };
    memcpy(a.rgba, px, 16);
    ti::Image b;
    CHECK(ti::scale(a, 1, 1, &b));
    CHECK(b.rgba[0] == 127 && b.rgba[1] == 127 && b.rgba[2] == 127 && b.rgba[3] == 127);
    CHECK(ti::scale(a, 4, 4, &b));
    CHECK(b.w == 4 && memcmp(b.row(0), px, 4) == 0 && memcmp(b.row(0) + 4, px, 4) == 0);
    ti::flatten(&a, 0x0000ffUL);
    CHECK(a.rgba[8] == 0 && a.rgba[9] == 0 && a.rgba[10] == 255 && a.rgba[11] == 255);
    int w, h;
    ti::fit(1000, 500, 80, 40, 1.0, false, &w, &h);
    CHECK(w == 80 && h == 40);
    ti::fit(1000, 500, 80, 80, 1.0, false, &w, &h);
    CHECK(w == 80 && h == 40);
    /* Cells half as wide as tall: twice as many columns. */
    ti::fit(100, 100, 200, 50, 0.5, true, &w, &h);
    CHECK(w == 100 && h == 50);
    ti::fit(10, 10, 200, 50, 1.0, false, &w, &h);
    CHECK(w == 10 && h == 10);
    ti::Image big;
    CHECK(!big.alloc(1 << 14, 1 << 14));
}

static bool starts(const ti::Bytes& b, const char* s)
{
    return b.n >= strlen(s) && memcmp(b.d, s, strlen(s)) == 0;
}

static bool ends(const ti::Bytes& b, const char* s)
{
    size_t l = strlen(s);
    return b.n >= l && memcmp(b.d + b.n - l, s, l) == 0;
}

static bool contains(const ti::Bytes& b, const char* s)
{
    size_t l = strlen(s);
    for (size_t i = 0; i + l <= b.n; i++)
        if (memcmp(b.d + i, s, l) == 0)
            return true;
    return false;
}

static void test_encoders()
{
    size_t n;
    unsigned char* d = read_file("rgba.png", &n);
    ti::Image im;
    char err[200];
    CHECK(d && ti::decode(d, n, &im, 0, err, sizeof(err)));
    free(d);

    ti::Bytes k;
    ti::encode_kitty(im, 4, 2, 9, &k);
    CHECK(starts(k, "\033_Ga=T,f=32,s=7,v=5,c=4,r=2,i=9,q=2,C=1,m=0;"));
    CHECK(ends(k, "\033\\"));
    /* 140 bytes: 188 of base64. */
    CHECK(k.n == strlen("\033_Ga=T,f=32,s=7,v=5,c=4,r=2,i=9,q=2,C=1,m=0;") + 188 + 2);
    k.clear();
    ti::encode_kitty(im, 0, 0, 9, &k);
    CHECK(starts(k, "\033_Ga=T,f=32,s=7,v=5,i=9,q=2,C=1,m=0;"));
    k.clear();
    ti::encode_kitty(im, 4, 0, 9, &k);
    CHECK(starts(k, "\033_Ga=T,f=32,s=7,v=5,c=4,i=9,q=2,C=1,m=0;"));
    k.clear();
    ti::encode_kitty(im, 4, 2, 9, &k);
    ti::Image wide;
    CHECK(ti::scale(im, 70, 50, &wide));
    k.clear();
    ti::encode_kitty(wide, 4, 2, 9, &k);
    CHECK(starts(k, "\033_Ga=T,f=32,s=70,v=50,c=4,r=2,i=9,q=2,C=1,m=1;"));
    CHECK(contains(k, "\033\\\033_Gm=1;") && contains(k, "\033\\\033_Gm=0;"));
    k.clear();
    ti::kitty_delete(9, &k);
    CHECK(k.n == strlen("\033_Ga=d,d=I,i=9,q=2\033\\") && starts(k, "\033_Ga=d,d=I,i=9,q=2\033\\"));

    ti::Image flat;
    CHECK(ti::scale(im, 7, 5, &flat));
    ti::flatten(&flat, 0);
    ti::Bytes s;
    ti::encode_sixel(flat, &s);
    CHECK(starts(s, "\033P0;1;0q\"1;1;7;5#"));
    CHECK(s.n < 1200);
    CHECK(ends(s, "-\033\\"));
    /* One band of six rows: a single '-'. */
    size_t dashes = 0;
    for (size_t i = 0; i < s.n; i++)
        if (s.d[i] == '-')
            dashes++;
    CHECK(dashes == 1);

    /* The PNG ti writes reads back the same, with either decoder. */
    ti::Bytes p;
    ti::encode_png(im, &p);
    CHECK(!p.failed && starts(p, "\x89PNG\r\n\x1a\n"));
    for (int b = 1; b < 3; b++) {
        ti::DecodeOptions o;
        o.backend = (ti::Backend)b;
        if (!ti::decoder_name(ti::FMT_PNG, o.backend))
            continue;
        ti::Image back;
        CHECK(ti::decode((const unsigned char*)p.d, p.n, &back, 0, err, sizeof(err), o));
        CHECK(back.w == 7 && back.h == 5 && memcmp(back.rgba, im.rgba, 7 * 5 * 4) == 0);
    }
    /* Bigger than one stored block. */
    ti::Image large;
    CHECK(ti::scale(im, 300, 200, &large));
    p.clear();
    ti::encode_png(large, &p);
    ti::Image back;
    CHECK(ti::decode((const unsigned char*)p.d, p.n, &back, 0, err, sizeof(err)));
    CHECK(back.w == 300 && memcmp(back.rgba, large.rgba, 300 * 200 * 4) == 0);

    ti::Bytes it;
    ti::encode_iterm(im, 4, 2, &it);
    CHECK(starts(it, "\033]1337;File=inline=1;size="));
    CHECK(contains(it, ";width=4;height=2;preserveAspectRatio=1:iVBORw0KGgo"));
    CHECK(ends(it, "\a"));
}

static void test_protocols()
{
    CHECK(ti::protocol_from_setting("sixel") == ti::PROTO_SIXEL);
    CHECK(ti::protocol_from_setting("off") == ti::PROTO_OFF);
    CHECK(strcmp(ti::protocol_name(ti::PROTO_ITERM), "iterm") == 0);
    static char tmux[] = "TMUX=/tmp/tmux-1/default";
    static char kitty[] = "KITTY_WINDOW_ID=1";
    putenv(kitty);
    putenv(tmux);
    CHECK(ti::protocol_from_setting("auto") == ti::PROTO_BLOCKS);
    static char notmux[] = "TMUX";
    putenv(notmux);         /* glibc and IRIX: removes it */
    if (!getenv("TMUX"))
        CHECK(ti::detect_protocol() == ti::PROTO_KITTY);
}

/* Raw files: their marks and names. This test links no raw decoder
 * (ti_raw.o), so they are known and refused. */
static void test_raw()
{
    static const unsigned char cr2[16] = { 'I', 'I', '*', 0, 16, 0, 0, 0, 'C', 'R', 2, 0 };
    static const unsigned char orf[16] = { 'I', 'I', 'R', 'O', 8, 0, 0, 0 };
    static const unsigned char rw2[16] = { 'I', 'I', 'U', 0, 8, 0, 0, 0 };
    static const unsigned char cr3[16] = { 0, 0, 0, 24, 'f', 't', 'y', 'p', 'c', 'r', 'x', ' ' };
    static const unsigned char tif[16] = { 'M', 'M', 0, '*', 0, 0, 0, 8 };
    CHECK(ti::sniff(cr2, 16) == ti::FMT_RAW);
    CHECK(ti::sniff(orf, 16) == ti::FMT_RAW);
    CHECK(ti::sniff(rw2, 16) == ti::FMT_RAW);
    CHECK(ti::sniff(cr3, 16) == ti::FMT_RAW);
    CHECK(ti::sniff((const unsigned char*)"FUJIFILMCCD-RAW 0201", 20) == ti::FMT_RAW);
    CHECK(ti::sniff(tif, 16) == ti::FMT_TIFF);   /* a NEF looks like this too */
    CHECK(ti::raw_name("/a/IMG_0001.CR2") && ti::raw_name("b.nef") && ti::raw_name("c.Dng"));
    CHECK(!ti::raw_name("d.jpg") && !ti::raw_name("nef") && !ti::raw_name("/x.nef/y"));
    CHECK(ti::raw_decoder() == 0 && ti::decoder_name(ti::FMT_RAW) == 0);
    ti::Image im;
    ti::Info info;
    char err[200];
    ti::DecodeOptions o;
    o.raw = true;
    CHECK(!ti::decode(tif, 16, &im, &info, err, sizeof(err), o) && info.format == ti::FMT_RAW &&
          strstr(err, "RAW") != 0);
    CHECK(strcmp(ti::format_name(ti::FMT_RAW), "RAW") == 0);
}

/* The pixels of two RGBA images of one size: the largest difference,
 * ignoring the colour of pixels transparent in both; -1 if the sizes
 * differ. */
static int differ(const ti::Image& a, const ti::Image& b)
{
    if (a.w != b.w || a.h != b.h || a.empty())
        return -1;
    int worst = 0;
    for (size_t i = 0; i < (size_t)a.w * a.h; i++) {
        const unsigned char* p = a.rgba + i * 4;
        const unsigned char* q = b.rgba + i * 4;
        for (int c = p[3] == 0 && q[3] == 0 ? 3 : 0; c < 4; c++) {
            int d = p[c] - q[c];
            if (d < 0)
                d = -d;
            if (d > worst)
                worst = d;
        }
    }
    return worst;
}

static bool decode_file(const char* name, ti::Image* im)
{
    size_t n = 0;
    unsigned char* d = read_file(name, &n);
    char err[200];
    bool ok = d && ti::decode(d, n, im, 0, err, sizeof(err));
    if (d && !ok)
        printf("%s: %s\n", name, err);
    free(d);
    return ok;
}

/* decode_picture(): paletted files come as indices whose colours are
 * what decode() gives (for GIF, giflib's or stb_image's decoder against
 * ti's own), the rest as RGBA; and the files only ti reads. */
static void test_pictures()
{
    static const struct {
        const char* file;
        bool indexed;
        int colors;     /* the palette's entries, 0 to skip */
    } k_files[] = {
        { "pal.png", true, 0 },       { "pal.gif", true, 0 },        { "pal_interlaced.gif", true, 0 },
        { "pal.xpm", true, 35 },      { "rgb_interlaced.png", true, 0 }, { "pal.iff", true, 64 },
        { "pal.pcx", true, 256 },     { "pal.bmp", true, 0 },        { "pal_rle8.bmp", true, 0 },
        { "pal.tif", true, 256 },     { "pal16.pcx", true, 16 },     { "pal16p.pcx", true, 16 },
        { "pal4.bmp", true, 16 },     { "mask16.iff", true, 17 },    { "rgb.png", false, 0 },
        { "rgba.png", false, 0 },     { "rgb.jpg", false, 0 },       { "rgb24.iff", false, 0 },
        { "rgb.pcx", false, 0 },      { "rgb.bmp", false, 0 },       { "rgb.sgi", false, 0 },
        { "ham6.iff", false, 0 },     { "ham8.iff", false, 0 },
    };
    for (size_t i = 0; i < sizeof(k_files) / sizeof(k_files[0]); i++) {
        size_t n = 0;
        unsigned char* d = read_file(k_files[i].file, &n);
        CHECK(d != 0);
        if (!d)
            continue;
        ti::Picture pic;
        ti::Info info;
        char err[200];
        bool ok = ti::decode_picture(d, n, &pic, &info, err, sizeof(err));
        if (!ok || pic.indexed() != k_files[i].indexed)
            printf("decode_picture %s: ok %d, indexed %d: %s\n", k_files[i].file, ok,
                   pic.indexed(), ok ? "" : err);
        CHECK(ok && pic.indexed() == k_files[i].indexed);
        ti::Image plain, mine;
        CHECK(ti::decode(d, n, &plain, 0, err, sizeof(err)));
        if (pic.indexed()) {
            CHECK(pic.idx.w == 7 && pic.idx.h == 5);
            if (k_files[i].colors)
                CHECK(pic.idx.pal.n == k_files[i].colors);
            for (size_t k = 0; k < 35; k++)
                CHECK(pic.idx.px[k] < pic.idx.pal.n);
            CHECK(pic.idx.to_rgba(&mine));
        } else {
            mine.take(pic.rgba);
        }
        int dd = differ(mine, plain);
        if (dd != 0)
            printf("decode_picture %s: differs from decode() by %d\n", k_files[i].file, dd);
        CHECK(dd == 0);
        free(d);
    }
    /* The 16-colour files are q16.ppm; the masked one has (0, 0) clear. */
    ti::Image q16;
    CHECK(decode_file("q16.ppm", &q16));
    static const char* const k_q16[] = { "pal16.pcx", "pal16p.pcx", "pal4.bmp", "mask16.iff" };
    for (int i = 0; i < 4; i++) {
        ti::Image im;
        CHECK(decode_file(k_q16[i], &im));
        if (i == 3) {
            CHECK(im.rgba[3] == 0 && im.rgba[7] == 255);
            im.rgba[3] = 255;
            memcpy(im.rgba, q16.rgba, 3);
        }
        int dd = differ(im, q16);
        if (dd)
            printf("%s: differs from q16.ppm by %d\n", k_q16[i], dd);
        CHECK(dd == 0);
    }
    /* HAM: as netpbm's ilbmtoppm shows it. */
    for (int i = 0; i < 2; i++) {
        ti::Image im, ref;
        CHECK(decode_file(i ? "ham8.iff" : "ham6.iff", &im));
        CHECK(decode_file(i ? "ham8_ref.ppm" : "ham6_ref.ppm", &ref));
        int dd = differ(im, ref);
        if (dd)
            printf("ham%d: differs from ilbmtoppm by %d\n", i ? 8 : 6, dd);
        CHECK(dd == 0);
    }
    /* ILBM's aspect reaches Info. */
    size_t n;
    unsigned char* d = read_file("pal.iff", &n);
    ti::Picture pic;
    ti::Info info;
    char err[200];
    CHECK(d && ti::decode_picture(d, n, &pic, &info, err, sizeof(err)));
    CHECK(info.aspect_x == 10 && info.aspect_y == 10 && info.format == ti::FMT_ILBM);
    free(d);
}

/* A test picture: 7 x 5 indexed, entry 0 transparent (pixel 0, 0), or
 * RGBA with alpha everywhere. */
static void make_indexed(ti::Picture* p, int colors)
{
    p->clear();
    p->idx.alloc(7, 5);
    p->idx.pal.n = colors;
    for (int i = 0; i < colors; i++) {
        p->idx.pal.c[i][0] = (unsigned char)(i * 37);
        p->idx.pal.c[i][1] = (unsigned char)(255 - i * 11);
        p->idx.pal.c[i][2] = (unsigned char)(i * i);
        p->idx.pal.c[i][3] = i == 0 ? 0 : 255;
    }
    for (int k = 0; k < 35; k++)
        p->idx.px[k] = (unsigned char)(k == 0 ? 0 : 1 + k * 7 % (colors - 1));
}

/* Through every writer: what comes back through decode_picture() and
 * through decode() (the system libraries where there are) is what went
 * in, as far as the format holds it. */
static void test_writers()
{
    static const ti::Format k_formats[] = { ti::FMT_PNG, ti::FMT_GIF, ti::FMT_ILBM, ti::FMT_PCX,
                                            ti::FMT_BMP, ti::FMT_JPEG, ti::FMT_SGI, ti::FMT_XPM,
                                            ti::FMT_TIFF, ti::FMT_PNM };
    ti::Image rgba;
    CHECK(decode_file("rgba.png", &rgba));
    for (size_t fi = 0; fi < sizeof(k_formats) / sizeof(k_formats[0]); fi++) {
        ti::Format f = k_formats[fi];
        int caps = ti::encode_caps(f);
        if (!caps)
            continue;
        for (int kind = 0; kind < 3; kind++) {
            /* 0: 20 colours, 1: 200 colours, 2: RGBA. */
            ti::Picture in;
            if (kind < 2) {
                make_indexed(&in, kind ? 200 : 20);
            } else {
                in.rgba.alloc(7, 5);
                memcpy(in.rgba.rgba, rgba.rgba, 7 * 5 * 4);
            }
            ti::Image want;
            if (kind < 2)
                in.idx.to_rgba(&want);
            else
                want.take(in.rgba), in.rgba.alloc(7, 5),
                    memcpy(in.rgba.rgba, want.rgba, 7 * 5 * 4);
            ti::EncodeOptions o;
            o.quality = 95;
            unsigned char* data = 0;
            size_t len = 0;
            char err[200], what[100];
            sprintf(what, "%s %s", ti::format_name(f),
                    kind == 0 ? "20 colours" : kind == 1 ? "200 colours" : "RGBA");
            bool ok = ti::encode(f, in, o, &data, &len, err, sizeof(err));
            if (kind == 2 && !(caps & ti::CAN_RGB)) {
                /* rgba.png has 35 colours, but alpha in 35 levels:
                 * indexed formats take it only with exact_palette, which
                 * keeps the alpha... and the writer thresholds it. */
                if (!ok)
                    printf("%s: %s\n", what, err);
                CHECK(ok);
            } else {
                if (!ok)
                    printf("%s: %s\n", what, err);
                CHECK(ok);
            }
            if (!ok)
                continue;
            CHECK(ti::sniff(data, len) == f);
            /* What the format keeps of the input. */
            ti::Image expect;
            expect.alloc(7, 5);
            memcpy(expect.rgba, want.rgba, 7 * 5 * 4);
            for (int k = 0; k < 35; k++) {
                unsigned char* p = expect.rgba + k * 4;
                if (!(caps & ti::CAN_ALPHA) && (caps & ti::CAN_MASK)) {
                    p[3] = p[3] < 128 ? 0 : 255;
                } else if (!(caps & ti::CAN_ALPHA)) {
                    /* Over the default white. */
                    for (int c = 0; c < 3; c++)
                        p[c] = (unsigned char)((p[c] * p[3] + 255 * (255 - p[3]) + 127) / 255);
                    p[3] = 255;
                }
            }
            /* JPEG: 7 x 5 of unrelated colours lose much to chroma
             * subsampling; only the RGBA picture, which is smooth, is
             * compared, loosely. TIFF: libtiff premultiplies alpha, and
             * ti undoes it, within rounding (4 with libtiff 3.4). */
            int tol = f == ti::FMT_JPEG ? (kind == 2 ? 60 : 255)
                    : f == ti::FMT_TIFF && kind == 2 ? 4 : 0;
            ti::Picture back;
            ti::Info info;
            ok = ti::decode_picture(data, len, &back, &info, err, sizeof(err));
            if (!ok)
                printf("%s: read back: %s\n", what, err);
            CHECK(ok);
            ti::Image got;
            if (back.indexed())
                back.idx.to_rgba(&got);
            else
                got.take(back.rgba);
            int dd = differ(got, expect);
            if (dd < 0 || dd > tol)
                printf("%s: decode_picture differs by %d\n", what, dd);
            CHECK(dd >= 0 && dd <= tol);
            /* Indexed in, indexed out, where the format has palettes. */
            if (kind < 2 && (caps & ti::CAN_INDEXED) && f != ti::FMT_BMP && f != ti::FMT_TIFF)
                CHECK(back.indexed());
            ti::Image sys;
            ok = ti::decode(data, len, &sys, 0, err, sizeof(err));
            if (!ok)
                printf("%s: decode: %s\n", what, err);
            CHECK(ok);
            dd = differ(sys, expect);
            if (dd < 0 || dd > tol)
                printf("%s: decode differs by %d\n", what, dd);
            CHECK(dd >= 0 && dd <= tol);
            free(data);
        }
    }

    /* More than 256 colours to GIF: refused, with why. */
    {
        ti::Picture p;
        p.rgba.alloc(20, 20);
        for (int k = 0; k < 400; k++) {
            p.rgba.rgba[k * 4] = (unsigned char)k;
            p.rgba.rgba[k * 4 + 1] = (unsigned char)(k >> 8);
            p.rgba.rgba[k * 4 + 2] = 0;
            p.rgba.rgba[k * 4 + 3] = 255;
        }
        unsigned char* data = 0;
        size_t len = 0;
        char err[200];
        ti::EncodeOptions o;
        CHECK(!ti::encode(ti::FMT_GIF, p, o, &data, &len, err, sizeof(err)));
        CHECK(strstr(err, "256") != 0 && data == 0);
    }

    /* LZW over a large noisy picture, past its 4096 codes: ti's reader,
     * and giflib's or stb_image's. */
    {
        ti::Picture p;
        p.idx.alloc(300, 200);
        p.idx.pal.n = 256;
        for (int i = 0; i < 256; i++) {
            p.idx.pal.c[i][0] = (unsigned char)i;
            p.idx.pal.c[i][1] = (unsigned char)(i * 7);
            p.idx.pal.c[i][2] = (unsigned char)(i * 13);
            p.idx.pal.c[i][3] = 255;
        }
        unsigned long seed = 99;
        for (int k = 0; k < 300 * 200; k++) {
            seed = seed * 1103515245UL + 12345UL;
            /* Runs and noise, so codes both grow long and run out. */
            p.idx.px[k] = (unsigned char)(k % 300 < 150 ? (seed >> 16) & 255 : (k / 300) & 7);
        }
        for (int bits = 8; bits >= 1; bits -= 3) {
            /* 256, 32 and 4 colours: every code size. */
            int nc = 1 << bits;
            p.idx.pal.n = nc;
            for (int k = 0; k < 300 * 200; k++)
                p.idx.px[k] = (unsigned char)(p.idx.px[k] % nc);
            unsigned char* data = 0;
            size_t len = 0;
            char err[200];
            ti::EncodeOptions o;
            CHECK(ti::encode(ti::FMT_GIF, p, o, &data, &len, err, sizeof(err)));
            ti::Picture back;
            CHECK(ti::decode_picture(data, len, &back, 0, err, sizeof(err)));
            CHECK(back.indexed() && back.idx.w == 300 && back.idx.h == 200 &&
                  memcmp(back.idx.px, p.idx.px, 300 * 200) == 0);
            ti::Image sys, want;
            CHECK(ti::decode(data, len, &sys, 0, err, sizeof(err)));
            p.idx.to_rgba(&want);
            CHECK(differ(sys, want) == 0);
            free(data);
        }
    }

    /* ILBM keeps the ranges and the aspect; PNG the text. */
    {
        ti::Picture p;
        make_indexed(&p, 32);
        p.idx.nranges = 2;
        p.idx.ranges[0].low = 4;
        p.idx.ranges[0].high = 9;
        p.idx.ranges[0].rate = 8192;
        p.idx.ranges[0].active = true;
        p.idx.ranges[1].low = 20;
        p.idx.ranges[1].high = 31;
        p.idx.ranges[1].rate = 100;
        p.idx.ranges[1].reverse = true;
        ti::EncodeOptions o;
        o.aspect_x = 10;
        o.aspect_y = 11;
        unsigned char* data = 0;
        size_t len = 0;
        char err[200];
        CHECK(ti::encode(ti::FMT_ILBM, p, o, &data, &len, err, sizeof(err)));
        ti::Picture back;
        ti::Info info;
        CHECK(ti::decode_picture(data, len, &back, &info, err, sizeof(err)));
        CHECK(info.aspect_x == 10 && info.aspect_y == 11);
        CHECK(back.idx.nranges == 2 && back.idx.ranges[0].low == 4 &&
              back.idx.ranges[0].high == 9 && back.idx.ranges[0].rate == 8192 &&
              back.idx.ranges[0].active && !back.idx.ranges[0].reverse &&
              back.idx.ranges[1].low == 20 && back.idx.ranges[1].high == 31 &&
              !back.idx.ranges[1].active && back.idx.ranges[1].reverse);
        CHECK(back.idx.pal.n == 32 && back.idx.pal.c[0][3] == 0);
        free(data);
        static const char* const text[] = { "ttrp:grid", "16x16+0+0 gap 0x0", 0 };
        o.text = text;
        CHECK(ti::encode(ti::FMT_PNG, p, o, &data, &len, err, sizeof(err)));
        char v[64];
        CHECK(ti::png_text(data, len, "ttrp:grid", v, sizeof(v)) &&
              strcmp(v, "16x16+0+0 gap 0x0") == 0);
        free(data);
    }

    /* Names. */
    CHECK(ti::format_of_name("/a/b.LBM") == ti::FMT_ILBM);
    CHECK(ti::format_of_name("x.pcx") == ti::FMT_PCX);
    CHECK(ti::format_of_name("x.tar.gz") == ti::FMT_UNKNOWN);
    CHECK(ti::format_of_name("dir.png/x") == ti::FMT_UNKNOWN);
    CHECK(strcmp(ti::format_ext(ti::FMT_ILBM), "iff") == 0);
}

/* Colour reduction: Wu's quantizer, the nearest entry, the dithers. */
static void test_quant()
{
    ti::Quantizer q;
    ti::Palette pal;
    /* Few colours come out as they are. */
    CHECK(q.init());
    for (int i = 0; i < 100; i++)
        q.add((i % 5) * 50, 7, 200, 1);
    CHECK(q.build(16, &pal) == 5 && q.exact());
    bool found = false;
    for (int k = 0; k < pal.n; k++)
        found = found || (pal.c[k][0] == 150 && pal.c[k][1] == 7 && pal.c[k][2] == 200);
    CHECK(found);
    /* Two clusters, two colours: one in each. */
    CHECK(q.init());
    for (int i = 0; i < 1000; i++) {
        q.add(240 + i % 10, i % 7, i % 5, 1);
        q.add(i % 9, i % 6, 230 + i % 20, 1);
    }
    CHECK(q.build(2, &pal) == 2 && !q.exact());
    int red = pal.c[0][0] > pal.c[0][2] ? 0 : 1;
    CHECK(pal.c[red][0] > 235 && pal.c[red][2] < 10);
    CHECK(pal.c[1 - red][2] > 225 && pal.c[1 - red][0] < 10);
    /* A smooth field into 16: every pixel near an entry. */
    CHECK(q.init());
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            q.add(x * 4, y * 4, 128, 1);
    CHECK(q.build(16, &pal) == 16);
    ti::Nearest nr;
    CHECK(nr.init(pal));
    long err = 0;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const unsigned char* e = pal.c[nr.find(x * 4, y * 4, 128)];
            err += abs(e[0] - x * 4) + abs(e[1] - y * 4) + abs(e[2] - 128);
        }
    CHECK(err / 4096 < 40);
    /* The nearest entry; the transparent entry is not one. */
    ti::Palette p3;
    p3.n = 4;
    const unsigned char cols[4][4] = {
        { 0, 0, 0, 0 }, { 0, 0, 0, 255 }, { 255, 255, 255, 255 }, { 255, 0, 0, 255 }
    };
    memcpy(p3.c, cols, sizeof(cols));
    CHECK(nr.init(p3));
    CHECK(nr.find(0, 0, 0) == 1);
    CHECK(nr.find(250, 10, 10) == 3);
    CHECK(nr.find(200, 200, 190) == 2);
    CHECK(nr.find(255, 0, 0) == 3);
    /* Remapping a row: clear pixels, and the dithers' mix of a grey. */
    unsigned char row[16 * 4], idx[16], cov[16];
    for (int x = 0; x < 16; x++) {
        row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = 128;
        row[x * 4 + 3] = x == 3 ? 0 : 255;
    }
    ti::Palette bw;
    bw.n = 2;
    memcpy(bw.c, cols[1], 8);
    for (int d = ti::DITHER_NONE; d <= ti::DITHER_FS; d++) {
        ti::Remapper rm;
        CHECK(rm.init(bw, d, 16));
        int white = 0, n = 0;
        for (int y = 0; y < 8; y++) {
            rm.row(row, y, idx, cov);
            CHECK(cov[3] == 0 && cov[4] == 255);
            for (int x = 0; x < 16; x++)
                if (cov[x]) {
                    white += idx[x];
                    n++;
                }
        }
        if (d == ti::DITHER_NONE)
            CHECK(white == n);
        else
            CHECK(white > n * 4 / 10 && white < n * 6 / 10);
    }
}

int main()
{
    test_quant();
    test_decoders();
    test_probe();
    test_xpm();
    test_encode();
    test_exif();
    test_threads();
    test_damage();
    test_robust();
    test_scale();
    test_encoders();
    test_protocols();
    test_raw();
    test_pictures();
    test_writers();
    printf("ti: %d checks, %d failures (decoders: PNG %s, JPEG %s, GIF %s, TIFF %s)\n", g_checks,
           g_failures, ti::decoder_name(ti::FMT_PNG), ti::decoder_name(ti::FMT_JPEG),
           ti::decoder_name(ti::FMT_GIF),
           ti::decoder_name(ti::FMT_TIFF) ? ti::decoder_name(ti::FMT_TIFF) : "none");
    return g_failures ? 1 : 0;
}
