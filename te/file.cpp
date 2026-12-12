#include "file.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace te {

namespace {

void put_utf8(char* out, size_t* o, unsigned long c)
{
    if (c < 0x80) {
        out[(*o)++] = (char)c;
    } else if (c < 0x800) {
        out[(*o)++] = (char)(0xc0 | (c >> 6));
        out[(*o)++] = (char)(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        out[(*o)++] = (char)(0xe0 | (c >> 12));
        out[(*o)++] = (char)(0x80 | ((c >> 6) & 0x3f));
        out[(*o)++] = (char)(0x80 | (c & 0x3f));
    } else {
        out[(*o)++] = (char)(0xf0 | (c >> 18));
        out[(*o)++] = (char)(0x80 | ((c >> 12) & 0x3f));
        out[(*o)++] = (char)(0x80 | ((c >> 6) & 0x3f));
        out[(*o)++] = (char)(0x80 | (c & 0x3f));
    }
}

/* UTF-16 (after its mark) to UTF-8, malloc'd; a lone surrogate or an odd
 * last byte becomes U+FFFD. */
char* from_utf16(const unsigned char* s, size_t n, bool big, size_t* out_n)
{
    char* out = (char*)malloc(n / 2 * 3 + 4);
    size_t i = 0, o = 0;
    if (!out)
        return 0;
    while (i + 1 < n) {
        unsigned long c = big ? (unsigned long)(s[i] << 8 | s[i + 1])
                              : (unsigned long)(s[i + 1] << 8 | s[i]);
        i += 2;
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < n) {
            unsigned long d = big ? (unsigned long)(s[i] << 8 | s[i + 1])
                                  : (unsigned long)(s[i + 1] << 8 | s[i]);
            if (d >= 0xdc00 && d < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
                i += 2;
            } else {
                c = 0xfffd;
            }
        } else if (c >= 0xd800 && c < 0xe000) {
            c = 0xfffd;
        }
        put_utf8(out, &o, c);
    }
    if (i < n)
        put_utf8(out, &o, 0xfffd);
    out[o] = 0;
    *out_n = o;
    return out;
}

/* UTF-8 to UTF-16 with its mark, malloc'd; a byte that is not UTF-8
 * becomes U+FFFD. */
char* to_utf16(const char* t, size_t n, bool big, size_t* out_n)
{
    unsigned char* out = (unsigned char*)malloc(n * 2 + 4);
    const unsigned char* s = (const unsigned char*)t;
    size_t i = 0, o = 0;
    int k;
    if (!out)
        return 0;
    unsigned long units[2];
    out[o++] = big ? 0xfe : 0xff;  /* the byte order mark */
    out[o++] = big ? 0xff : 0xfe;
    while (i < n) {
        unsigned long c = s[i];
        int more = c < 0x80 ? 0 : c >= 0xf0 && c < 0xf8 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : -1;
        if (more < 0 || i + (size_t)more >= n) {
            c = 0xfffd;
            i++;
        } else {
            if (more)
                c &= 0x3fUL >> more;
            for (k = 1; k <= more; k++) {
                if ((s[i + k] & 0xc0) != 0x80)
                    break;
                c = (c << 6) | (s[i + k] & 0x3f);
            }
            if (k <= more) {
                c = 0xfffd;
                i++;
            } else {
                i += (size_t)more + 1;
            }
        }
        int nu = 1;
        if (c >= 0x10000) {
            units[0] = 0xd800 + ((c - 0x10000) >> 10);
            units[1] = 0xdc00 + ((c - 0x10000) & 0x3ff);
            nu = 2;
        } else {
            units[0] = c;
        }
        for (k = 0; k < nu; k++, o += 2) {
            out[o] = (unsigned char)(big ? units[k] >> 8 : units[k] & 0xff);
            out[o + 1] = (unsigned char)(big ? units[k] & 0xff : units[k] >> 8);
        }
    }
    *out_n = o;
    return (char*)out;
}

} /* namespace */

int read_file(const char* path, char** data, size_t* n, time_t* mtime)
{
    *data = 0;
    *n = 0;
    if (mtime)
        *mtime = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return errno;
    struct stat st;
    size_t cap = 65536, len = 0;
    if (fstat(fd, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            close(fd);
            return EISDIR;
        }
        if (mtime)
            *mtime = st.st_mtime;
        if (S_ISREG(st.st_mode))
            cap = (size_t)st.st_size + 1;
    }
    char* buf = (char*)malloc(cap + 1);
    int err = 0;
    while (buf) {
        if (len == cap) {
            char* nb = (char*)realloc(buf, cap * 2 + 1);
            if (!nb) {
                err = ENOMEM;
                break;
            }
            buf = nb;
            cap *= 2;
        }
        ssize_t r = read(fd, buf + len, cap - len);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0) {
            if (r < 0)
                err = errno;
            break;
        }
        len += (size_t)r;
    }
    close(fd);
    if (!buf)
        return ENOMEM;
    if (err) {
        free(buf);
        return err;
    }
    buf[len] = 0;
    *data = buf;
    *n = len;
    return 0;
}

bool looks_binary(const char* data, size_t n)
{
    const unsigned char* u = (const unsigned char*)data;
    if (n >= 2 && ((u[0] == 0xff && u[1] == 0xfe) || (u[0] == 0xfe && u[1] == 0xff)))
        return false;
    return memchr(data, 0, n < 8000 ? n : 8000) != 0;
}

int load_file(Document& doc, const char* path, time_t* mtime)
{
    char* buf;
    size_t len;
    int err = read_file(path, &buf, &len, mtime);
    doc.set_encoding(Document::UTF8);
    if (err) {
        doc.set_text("", 0);
        return err;
    }
    const unsigned char* u = (const unsigned char*)buf;
    if (len >= 3 && u[0] == 0xef && u[1] == 0xbb && u[2] == 0xbf) {
        memmove(buf, buf + 3, len - 3 + 1);
        len -= 3;
        doc.set_encoding(Document::UTF8_BOM);
    } else if (len >= 2 && ((u[0] == 0xff && u[1] == 0xfe) || (u[0] == 0xfe && u[1] == 0xff))) {
        bool big = u[0] == 0xfe;
        size_t n8;
        char* t = from_utf16(u + 2, len - 2, big, &n8);
        if (!t) {
            free(buf);
            doc.set_text("", 0);
            return ENOMEM;
        }
        free(buf);
        buf = t;
        len = n8;
        doc.set_encoding(big ? Document::UTF16BE : Document::UTF16LE);
    }
    doc.adopt_text(buf, len);
    return 0;
}

int save_file(Document& doc, const char* path, time_t* mtime)
{
    size_t n;
    char* t = doc.text(&n);
    if (!t)
        return ENOMEM;
    if (doc.encoding() == Document::UTF16LE || doc.encoding() == Document::UTF16BE) {
        size_t n16;
        char* t16 = to_utf16(t, n, doc.encoding() == Document::UTF16BE, &n16);
        free(t);
        if (!t16)
            return ENOMEM;
        t = t16;
        n = n16;
    }
    bool bom = doc.encoding() == Document::UTF8_BOM;
    struct stat st, lst;
    bool exists = stat(path, &st) == 0;
    bool link = lstat(path, &lst) == 0 && S_ISLNK(lst.st_mode);
    char tmp[2100];
    bool direct = link || strlen(path) > 2000;
    if (!direct)
        sprintf(tmp, "%s.te-%ld", path, (long)getpid());
    FILE* f = fopen(direct ? path : tmp, "wb");
    if (!f && !direct) {
        /* No right to make files in the directory: write in place. */
        direct = true;
        f = fopen(path, "wb");
    }
    if (!f) {
        int e = errno;
        free(t);
        return e;
    }
    int err = 0;
    if (bom && fwrite("\xef\xbb\xbf", 1, 3, f) != 3)
        err = errno ? errno : EIO;
    if (n && !err && fwrite(t, 1, n, f) != n)
        err = errno ? errno : EIO;
    if (fflush(f) != 0 && !err)
        err = errno ? errno : EIO;
    if (fclose(f) != 0 && !err)
        err = errno ? errno : EIO;
    free(t);
    if (!direct) {
        if (!err && exists)
            chmod(tmp, st.st_mode & 07777);
        if (!err && rename(tmp, path) != 0)
            err = errno;
        if (err)
            unlink(tmp);
    }
    if (!err) {
        if (mtime)
            *mtime = stat(path, &st) == 0 ? st.st_mtime : 0;
        doc.mark_saved();
    }
    return err;
}

} /* namespace te */
