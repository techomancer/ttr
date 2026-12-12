/*
 * ta/http.h - HTTP/1.1, as much as a model server needs: one request per
 * connection, a body with a length, in chunks or until the connection
 * closes, read whole or a line at a time (an event stream). The bytes go
 * through a Transport, so tests replay recordings and TLS can come later
 * without changes here. See ta/DESIGN.md section 2.
 */
#ifndef TA_HTTP_H
#define TA_HTTP_H

#include "buf.h"

namespace ta {

/* What read() returns besides a count. */
enum {
    IO_EOF = 0,
    IO_ERROR = -1,
    IO_INTERRUPTED = -2,    /* the interrupter fired */
    IO_TIMEOUT = -3
};

/* What can end a wait early: the user's Ctrl+C, the host's "cancel".
 * Whoever waits (for the model, for a command) polls fd() beside its own
 * descriptor and asks fired() whenever it wakes. */
class Interrupter {
public:
    virtual ~Interrupter() {}
    /* Readable when there may be something to know. */
    virtual int fd() const = 0;
    /* True once the wait should be given up. If fd() was readable and
     * this says no, it has read what was there. Never blocks. */
    virtual bool fired() = 0;
};

/* The plain kind: a descriptor (a pipe a signal handler writes to) that
 * means "stop" as soon as it has anything to read. */
class FdInterrupter : public Interrupter {
public:
    explicit FdInterrupter(int fd) : fd_(fd) {}
    virtual int fd() const { return fd_; }
    virtual bool fired();

private:
    int fd_;
};

class Transport {
public:
    virtual ~Transport() {}
    virtual bool connect(const char* host, int port, Buf* err) = 0;
    /* > 0: bytes read; otherwise one of the IO_ values. */
    virtual long read(char* buf, size_t n) = 0;
    virtual bool write(const char* buf, size_t n) = 0;
    virtual void close() = 0;
};

/* A TCP connection. Reads wait for the socket and, if one is set, for
 * the interrupter: when it fires, the read gives up with
 * IO_INTERRUPTED. */
class TcpTransport : public Transport {
public:
    TcpTransport();
    virtual ~TcpTransport();
    void set_interrupter(Interrupter* i) { interrupter_ = i; }
    /* How long a read may wait for the next byte; 0: forever. */
    void set_timeout_ms(int ms) { timeout_ms_ = ms; }

    virtual bool connect(const char* host, int port, Buf* err);
    virtual long read(char* buf, size_t n);
    virtual bool write(const char* buf, size_t n);
    virtual void close();

private:
    int fd_;
    Interrupter* interrupter_;
    int timeout_ms_;
};

/* "http://host[:port][/path]". The path has no trailing slash, and is
 * empty for none. */
struct Url {
    Buf host;
    int port;
    Buf path;

    Url() : port(80) {}
    bool parse(const char* url, Buf* err);
};

class Http {
public:
    explicit Http(Transport* t);
    ~Http();

    /* Connect, send, and read the status and the headers. method is
     * "GET" or "POST"; path follows base.path; headers are whole
     * "Name: value\r\n" lines or null; body may be null. False if no
     * response came; error() says why. A response with a status other
     * than 200 is still true. */
    bool request(const char* method, const Url& base, const char* path,
                 const char* headers, const char* body, size_t body_len);
    int status() const { return status_; }

    /* The body. read(): > 0 bytes, or an IO_ value (IO_EOF at its end).
     * read_line(): the next line without its line end; false at the end
     * or on an error (failed() tells them apart). */
    long read(char* buf, size_t n);
    bool read_line(Buf* line);
    bool read_all(Buf* out);

    bool failed() const { return fail_ != 0; }
    bool interrupted() const { return fail_ == IO_INTERRUPTED; }
    const char* error() const { return error_.c_str(); }
    void close();

private:
    enum Mode { M_LENGTH, M_CHUNKED, M_CLOSE, M_DONE };

    long fill();
    long decode(char* buf, size_t n);
    bool raw_line(Buf* line);
    bool set_fail(long code, const char* what);

    Transport* t_;
    Buf raw_;           /* received, not yet consumed */
    size_t head_;
    Buf body_;          /* decoded, not yet consumed (read_line) */
    size_t body_head_;
    int status_;
    Mode mode_;
    unsigned long left_;    /* of the body, or of the current chunk */
    long fail_;
    Buf error_;

    Http(const Http&);
    Http& operator=(const Http&);
};

} /* namespace ta */

#endif
