#include "rpc.h"

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

namespace ta {

Rpc::Rpc(int in_fd, int out_fd)
    : in_(in_fd), out_(out_fd), closed_(false), out_closed_(false), next_id_(1), queue_head_(0)
{
}

Rpc::~Rpc()
{
    int i;
    for (i = queue_head_; i < queue_.size(); i++)
        delete (json::Value*)queue_.at(i);
}

void Rpc::send(const Buf& line)
{
    const char* p = line.c_str();
    size_t n = line.size();
    while (n > 0 && !out_closed_) {
        long w = (long)write(out_, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN) {
                /* The other end is slow to read: wait for room. */
                struct pollfd pf;
                pf.fd = out_;
                pf.events = POLLOUT;
                pf.revents = 0;
                poll(&pf, 1, 1000);
                continue;
            }
            out_closed_ = true;
            return;
        }
        p += w;
        n -= (size_t)w;
    }
}

long Rpc::request(const char* method, json::Value* params)
{
    Buf line;
    long id = next_id_++;
    line.appendf("{\"jsonrpc\":\"2.0\",\"id\":%ld,\"method\":", id);
    json::quote(&line, method);
    line.append(",\"params\":");
    if (params)
        params->write(&line);
    else
        line.append("{}");
    line.append("}\n");
    delete params;
    send(line);
    return id;
}

void Rpc::notify(const char* method, json::Value* params)
{
    Buf line;
    line.append("{\"jsonrpc\":\"2.0\",\"method\":");
    json::quote(&line, method);
    line.append(",\"params\":");
    if (params)
        params->write(&line);
    else
        line.append("{}");
    line.append("}\n");
    delete params;
    send(line);
}

void Rpc::respond(const json::Value* id, json::Value* result)
{
    Buf line;
    line.append("{\"jsonrpc\":\"2.0\",\"id\":");
    if (id)
        id->write(&line);
    else
        line.append("null");
    line.append(",\"result\":");
    if (result)
        result->write(&line);
    else
        line.append("{}");
    line.append("}\n");
    delete result;
    send(line);
}

void Rpc::respond_error(const json::Value* id, int code, const char* message)
{
    Buf line;
    line.append("{\"jsonrpc\":\"2.0\",\"id\":");
    if (id)
        id->write(&line);
    else
        line.append("null");
    line.appendf(",\"error\":{\"code\":%d,\"message\":", code);
    json::quote(&line, message);
    line.append("}}\n");
    send(line);
}

bool Rpc::pump()
{
    for (;;) {
        struct pollfd pf;
        char tmp[8192];
        long n;
        const char* nl;
        if (closed_)
            return false;
        pf.fd = in_;
        pf.events = POLLIN;
        pf.revents = 0;
        if (poll(&pf, 1, 0) <= 0 || !pf.revents)
            return true;
        n = (long)read(in_, tmp, sizeof(tmp));
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (n <= 0) {
            closed_ = true;
            return false;
        }
        buf_.append(tmp, (size_t)n);
        while ((nl = (const char*)memchr(buf_.c_str(), '\n', buf_.size())) != 0) {
            size_t len = (size_t)(nl - buf_.c_str());
            json::Value* v = len ? json::parse(buf_.c_str(), len, 0) : 0;
            if (v && v->type == json::Value::T_OBJECT)
                queue_.add(v);
            else if (len) {
                /* Not a message: say so, as the protocol asks, and go on
                 * with the next line. */
                delete v;
                respond_error(0, RPC_PARSE_ERROR, "not a JSON-RPC message");
            }
            buf_.erase_front(len + 1);
        }
    }
}

json::Value* Rpc::take()
{
    json::Value* v;
    if (queue_head_ >= queue_.size()) {
        queue_.truncate(0);
        queue_head_ = 0;
        return 0;
    }
    v = (json::Value*)queue_.at(queue_head_++);
    return v;
}

json::Value* Rpc::wait(int timeout_ms)
{
    for (;;) {
        json::Value* v = take();
        struct pollfd pf;
        int rc;
        if (v)
            return v;
        if (closed_)
            return 0;
        pf.fd = in_;
        pf.events = POLLIN;
        pf.revents = 0;
        rc = poll(&pf, 1, timeout_ms);
        if (rc == 0)
            return 0;
        if (rc < 0 && errno != EINTR)
            return 0;
        pump();
    }
}

bool Rpc::is_request(const json::Value* m)
{
    return json::is_string(json::member(m, "method")) && json::member(m, "id") != 0;
}

bool Rpc::is_notification(const json::Value* m)
{
    return json::is_string(json::member(m, "method")) && json::member(m, "id") == 0;
}

bool Rpc::is_response(const json::Value* m)
{
    return json::member(m, "id") != 0 && json::member(m, "method") == 0;
}

} /* namespace ta */
