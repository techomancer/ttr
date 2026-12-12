#include "http.h"

#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace ta {

bool FdInterrupter::fired()
{
    struct pollfd p;
    p.fd = fd_;
    p.events = POLLIN;
    p.revents = 0;
    return fd_ >= 0 && poll(&p, 1, 0) > 0 && p.revents;
}

/* ---- TCP ----------------------------------------------------------------- */

TcpTransport::TcpTransport() : fd_(-1), interrupter_(0), timeout_ms_(0) {}

TcpTransport::~TcpTransport() { close(); }

void TcpTransport::close()
{
    if (fd_ >= 0)
        ::close(fd_);
    fd_ = -1;
}

bool TcpTransport::connect(const char* host, int port, Buf* err)
{
    struct addrinfo hints;
    struct addrinfo* res = 0;
    struct addrinfo* ai;
    char portstr[16];
    int rc, saved = 0;

    close();
    /* A server that goes away must be an error from write(), not the end
     * of the program. */
    signal(SIGPIPE, SIG_IGN);

    sprintf(portstr, "%d", port);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    rc = getaddrinfo(host, portstr, &hints, &res);
    if (rc != 0) {
        if (err) {
            err->clear();
            err->appendf("%s: %s", host, gai_strerror(rc));
        }
        return false;
    }
    for (ai = res; ai; ai = ai->ai_next) {
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            saved = errno;
            continue;
        }
        if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            fd_ = fd;
            break;
        }
        saved = errno;
        ::close(fd);
    }
    freeaddrinfo(res);
    if (fd_ < 0) {
        if (err) {
            err->clear();
            err->appendf("%s:%d: %s", host, port, strerror(saved));
        }
        return false;
    }
    return true;
}

long TcpTransport::read(char* buf, size_t n)
{
    if (fd_ < 0)
        return IO_ERROR;
    for (;;) {
        struct pollfd p[2];
        int np = 1, rc;
        long got;
        p[0].fd = fd_;
        p[0].events = POLLIN;
        p[0].revents = 0;
        if (interrupter_ && interrupter_->fd() >= 0) {
            p[1].fd = interrupter_->fd();
            p[1].events = POLLIN;
            p[1].revents = 0;
            np = 2;
        }
        rc = poll(p, np, timeout_ms_ > 0 ? timeout_ms_ : -1);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            return IO_ERROR;
        }
        if (rc == 0)
            return IO_TIMEOUT;
        if (np == 2 && p[1].revents) {
            if (interrupter_->fired())
                return IO_INTERRUPTED;
            if (!p[0].revents)
                continue;
        }
        got = (long)::read(fd_, buf, n);
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN)
                continue;
            return IO_ERROR;
        }
        return got;
    }
}

bool TcpTransport::write(const char* buf, size_t n)
{
    while (n > 0) {
        long w = (long)::write(fd_, buf, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        buf += w;
        n -= (size_t)w;
    }
    return true;
}

/* ---- URLs ---------------------------------------------------------------- */

bool Url::parse(const char* url, Buf* err)
{
    const char* p = url;
    const char* end;
    const char* colon;
    host.clear();
    path.clear();
    port = 80;
    if (strncmp(p, "https://", 8) == 0) {
        if (err)
            err->set("https is not supported: ta has no TLS");
        return false;
    }
    if (strncmp(p, "http://", 7) == 0)
        p += 7;
    end = p + strcspn(p, "/");
    colon = (const char*)memchr(p, ':', (size_t)(end - p));
    if (colon) {
        host.append(p, (size_t)(colon - p));
        port = atoi(colon + 1);
    } else {
        host.append(p, (size_t)(end - p));
    }
    if (host.empty() || port <= 0 || port > 65535) {
        if (err) {
            err->clear();
            err->appendf("not a URL: %s", url);
        }
        return false;
    }
    path.append(end);
    while (path.size() && path.c_str()[path.size() - 1] == '/')
        path.truncate(path.size() - 1);
    return true;
}

/* ---- HTTP ---------------------------------------------------------------- */

Http::Http(Transport* t)
    : t_(t), head_(0), body_head_(0), status_(0), mode_(M_DONE), left_(0), fail_(0)
{
}

Http::~Http() { close(); }

void Http::close() { t_->close(); }

bool Http::set_fail(long code, const char* what)
{
    if (!fail_) {
        fail_ = code ? code : (long)IO_ERROR;
        if (code == IO_INTERRUPTED)
            error_.set("interrupted");
        else if (code == IO_TIMEOUT)
            error_.set("the server stopped answering");
        else
            error_.set(what);
    }
    return false;
}

/* More bytes into raw_. > 0, or an IO_ value. */
long Http::fill()
{
    char tmp[4096];
    long n;
    if (head_ > 0 && head_ == raw_.size()) {
        raw_.clear();
        head_ = 0;
    } else if (head_ > 65536) {
        raw_.erase_front(head_);
        head_ = 0;
    }
    n = t_->read(tmp, sizeof(tmp));
    if (n > 0)
        raw_.append(tmp, (size_t)n);
    return n;
}

/* One line of the response itself (status, headers, chunk sizes). */
bool Http::raw_line(Buf* line)
{
    line->clear();
    for (;;) {
        const char* p = raw_.c_str() + head_;
        size_t have = raw_.size() - head_;
        const char* nl = have ? (const char*)memchr(p, '\n', have) : 0;
        long n;
        if (nl) {
            size_t len = (size_t)(nl - p);
            head_ += len + 1;
            if (len && p[len - 1] == '\r')
                len--;
            line->append(p, len);
            return true;
        }
        n = fill();
        if (n <= 0)
            return set_fail(n, "the connection closed in the response's headers");
    }
}

static bool header_is(const Buf& line, const char* name, const char** value)
{
    size_t n = strlen(name);
    const char* s = line.c_str();
    size_t i;
    if (line.size() <= n || s[n] != ':')
        return false;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != name[i])
            return false;
    s += n + 1;
    while (*s == ' ' || *s == '\t')
        s++;
    *value = s;
    return true;
}

bool Http::request(const char* method, const Url& base, const char* path,
                   const char* headers, const char* body, size_t body_len)
{
    Buf req, line, err;
    bool have_length = false;

    raw_.clear();
    body_.clear();
    head_ = body_head_ = 0;
    status_ = 0;
    fail_ = 0;
    error_.clear();
    mode_ = M_DONE;

    if (!t_->connect(base.host.c_str(), base.port, &err))
        return set_fail(IO_ERROR, err.c_str());

    req.appendf("%s %s%s HTTP/1.1\r\n", method, base.path.c_str(), path);
    req.appendf("Host: %s:%d\r\n", base.host.c_str(), base.port);
    req.append("Connection: close\r\n");
    if (body) {
        req.append("Content-Type: application/json; charset=utf-8\r\n");
        req.appendf("Content-Length: %lu\r\n", (unsigned long)body_len);
    }
    if (headers)
        req.append(headers);
    req.append("\r\n");
    if (!t_->write(req.c_str(), req.size()) || (body && !t_->write(body, body_len)))
        return set_fail(IO_ERROR, "cannot send the request");

    if (!raw_line(&line))
        return false;
    if (sscanf(line.c_str(), "HTTP/%*s %d", &status_) != 1)
        return set_fail(IO_ERROR, "the answer is not HTTP");

    mode_ = M_CLOSE;
    left_ = 0;
    for (;;) {
        const char* v;
        if (!raw_line(&line))
            return false;
        if (line.empty())
            break;
        if (header_is(line, "transfer-encoding", &v)) {
            if (strstr(v, "chunked"))
                mode_ = M_CHUNKED;
        } else if (header_is(line, "content-length", &v)) {
            left_ = strtoul(v, 0, 10);
            have_length = true;
        }
    }
    if (mode_ == M_CLOSE && have_length)
        mode_ = left_ ? M_LENGTH : M_DONE;
    return true;
}

long Http::read(char* buf, size_t n)
{
    if (fail_)
        return fail_;
    /* What read_line() took from the connection but did not use. */
    if (body_head_ < body_.size()) {
        size_t have = body_.size() - body_head_;
        if (have > n)
            have = n;
        memcpy(buf, body_.c_str() + body_head_, have);
        body_head_ += have;
        return (long)have;
    }
    return decode(buf, n);
}

/* The next bytes of the body off the connection. */
long Http::decode(char* buf, size_t n)
{
    Buf line;
    if (fail_)
        return fail_;
    for (;;) {
        size_t have;
        long got;
        if (mode_ == M_DONE)
            return IO_EOF;
        if (mode_ == M_CHUNKED && left_ == 0) {
            /* The next chunk's size, in hex; 0 ends the body. */
            if (!raw_line(&line))
                return fail_;
            if (line.empty())
                continue;       /* the line end after a chunk's data */
            left_ = strtoul(line.c_str(), 0, 16);
            if (left_ == 0) {
                mode_ = M_DONE;
                return IO_EOF;
            }
        }
        have = raw_.size() - head_;
        if (have == 0) {
            got = fill();
            if (got == IO_EOF && mode_ == M_CLOSE) {
                mode_ = M_DONE;
                return IO_EOF;
            }
            if (got <= 0) {
                set_fail(got, "the connection closed before the answer's end");
                return fail_;
            }
            continue;
        }
        if (have > n)
            have = n;
        if (mode_ != M_CLOSE && have > left_)
            have = (size_t)left_;
        memcpy(buf, raw_.c_str() + head_, have);
        head_ += have;
        if (mode_ != M_CLOSE) {
            left_ -= have;
            if (mode_ == M_LENGTH && left_ == 0)
                mode_ = M_DONE;
        }
        return (long)have;
    }
}

bool Http::read_line(Buf* line)
{
    line->clear();
    for (;;) {
        const char* p = body_.c_str() + body_head_;
        size_t have = body_.size() - body_head_;
        const char* nl = have ? (const char*)memchr(p, '\n', have) : 0;
        char tmp[4096];
        long n;
        if (nl) {
            size_t len = (size_t)(nl - p);
            body_head_ += len + 1;
            if (len && p[len - 1] == '\r')
                len--;
            line->append(p, len);
            return true;
        }
        if (body_head_ > 0) {
            body_.erase_front(body_head_);
            body_head_ = 0;
        }
        n = decode(tmp, sizeof(tmp));
        if (n <= 0) {
            /* A last line without its line end. */
            if (n == IO_EOF && body_.size()) {
                line->append(body_.c_str(), body_.size());
                body_.clear();
                return true;
            }
            return false;
        }
        body_.append(tmp, (size_t)n);
    }
}

bool Http::read_all(Buf* out)
{
    char tmp[4096];
    long n;
    while ((n = read(tmp, sizeof(tmp))) > 0)
        out->append(tmp, (size_t)n);
    return n == IO_EOF;
}

} /* namespace ta */
