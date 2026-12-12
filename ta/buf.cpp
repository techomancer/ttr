#include "buf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ta {

static void* grow(void* p, size_t bytes)
{
    void* q = realloc(p, bytes);
    if (!q) {
        fputs("ta: out of memory\n", stderr);
        abort();
    }
    return q;
}

Buf::Buf() : p_(0), n_(0), cap_(0) {}

Buf::Buf(const char* z) : p_(0), n_(0), cap_(0) { append(z); }

Buf::Buf(const Buf& o) : p_(0), n_(0), cap_(0) { append(o.c_str(), o.n_); }

Buf::~Buf() { free(p_); }

Buf& Buf::operator=(const Buf& o)
{
    if (this != &o) {
        truncate(0);
        append(o.c_str(), o.n_);
    }
    return *this;
}

void Buf::reserve(size_t n)
{
    size_t cap;
    if (n + 1 <= cap_)
        return;
    cap = cap_ ? cap_ : 32;
    while (cap < n + 1)
        cap *= 2;
    p_ = (char*)grow(p_, cap);
    cap_ = cap;
}

void Buf::truncate(size_t n)
{
    if (n < n_) {
        n_ = n;
        p_[n_] = 0;
    }
}

void Buf::erase_front(size_t n)
{
    if (n >= n_) {
        truncate(0);
        return;
    }
    memmove(p_, p_ + n, n_ - n);
    n_ -= n;
    p_[n_] = 0;
}

void Buf::set(const char* z)
{
    /* z may be our own text (b.set(b.c_str() + 2)). */
    if (z && p_ && z >= p_ && z <= p_ + n_) {
        erase_front((size_t)(z - p_));
        truncate(strlen(p_));
        return;
    }
    truncate(0);
    append(z);
}

void Buf::append(const char* s, size_t n)
{
    if (!n)
        return;
    reserve(n_ + n);
    memcpy(p_ + n_, s, n);
    n_ += n;
    p_[n_] = 0;
}

void Buf::append(const char* z)
{
    if (z)
        append(z, strlen(z));
}

void Buf::appendf(const char* fmt, ...)
{
    /* IRIX's vsnprintf returns -1 when the text does not fit, C99's the
     * length it needs: grow until it fits either way. */
    size_t room = 256;
    for (;;) {
        va_list ap;
        int r;
        reserve(n_ + room);
        va_start(ap, fmt);
        r = vsnprintf(p_ + n_, room + 1, fmt, ap);
        va_end(ap);
        if (r >= 0 && (size_t)r <= room) {
            n_ += (size_t)r;
            p_[n_] = 0;
            return;
        }
        room = r > 0 ? (size_t)r : room * 2;
        p_[n_] = 0;
    }
}

bool Buf::equals(const char* z) const
{
    size_t n = strlen(z);
    return n == n_ && memcmp(c_str(), z, n) == 0;
}

PtrArray::~PtrArray() { free(p_); }

void PtrArray::remove(int i)
{
    if (i < 0 || i >= n_)
        return;
    memmove(p_ + i, p_ + i + 1, (size_t)(n_ - i - 1) * sizeof(void*));
    n_--;
}

void PtrArray::add(void* v)
{
    if (n_ == cap_) {
        cap_ = cap_ ? cap_ * 2 : 8;
        p_ = (void**)grow(p_, cap_ * sizeof(void*));
    }
    p_[n_++] = v;
}

} /* namespace ta */
