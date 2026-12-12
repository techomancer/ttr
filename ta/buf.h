/*
 * ta/buf.h - a growable string of bytes, and an array of pointers. ta
 * uses nothing of ttr's outside its own directory, so ttra builds
 * without X and without src/core.
 */
#ifndef TA_BUF_H
#define TA_BUF_H

#include <stddef.h>

namespace ta {

/* Bytes with a length; always followed by a NUL, so c_str() is a C
 * string as long as no NUL was appended. Running out of memory ends the
 * program. */
class Buf {
public:
    Buf();
    Buf(const char* z);
    Buf(const Buf& o);
    ~Buf();
    Buf& operator=(const Buf& o);

    const char* c_str() const { return p_ ? p_ : ""; }
    char* data() { return p_; }
    size_t size() const { return n_; }
    bool empty() const { return n_ == 0; }

    void clear() { truncate(0); }
    void truncate(size_t n);
    /* Drop the first n bytes. */
    void erase_front(size_t n);
    void set(const char* z);
    void append(const char* s, size_t n);
    void append(const char* z);
    void push(char c) { append(&c, 1); }
    /* printf onto the end. */
    void appendf(const char* fmt, ...);
    bool equals(const char* z) const;

private:
    void reserve(size_t n);

    char* p_;
    size_t n_, cap_;
};

/* Pointers in order; the owner deletes what they point to. */
class PtrArray {
public:
    PtrArray() : p_(0), n_(0), cap_(0) {}
    ~PtrArray();
    int size() const { return n_; }
    void* at(int i) const { return p_[i]; }
    void set(int i, void* v) { p_[i] = v; }
    void add(void* v);
    void truncate(int n) { n_ = n; }
    /* Take out the pointer at i; the ones after it move up. */
    void remove(int i);

private:
    void** p_;
    int n_, cap_;

    PtrArray(const PtrArray&);
    PtrArray& operator=(const PtrArray&);
};

} /* namespace ta */

#endif
