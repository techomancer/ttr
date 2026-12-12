/*
 * ta/rpc.h - JSON-RPC 2.0, one message per line, over two descriptors:
 * what the Agent Client Protocol is carried by. Both ends use it: ttra
 * on its stdin and stdout, a host on the pipes to its ttra. See
 * ta/DESIGN.md section 3.
 */
#ifndef TA_RPC_H
#define TA_RPC_H

#include "json.h"

namespace ta {

/* JSON-RPC's error codes, and the protocol's. */
enum {
    RPC_PARSE_ERROR = -32700,
    RPC_INVALID_REQUEST = -32600,
    RPC_METHOD_NOT_FOUND = -32601,
    RPC_INVALID_PARAMS = -32602,
    RPC_INTERNAL_ERROR = -32603,
    RPC_NOT_FOUND = -32002
};

class Rpc {
public:
    /* The descriptors are the caller's to close. */
    Rpc(int in_fd, int out_fd);
    ~Rpc();

    int in_fd() const { return in_; }
    bool closed() const { return closed_; }

    /* Sending. params and result are owned from here on; null params
     * means an empty object. request() returns the id it used. */
    long request(const char* method, json::Value* params);
    void notify(const char* method, json::Value* params);
    void respond(const json::Value* id, json::Value* result);
    void respond_error(const json::Value* id, int code, const char* message);

    /* Receiving. pump() reads what is there without blocking and queues
     * every whole message; false once the other end is gone. take()
     * gives the oldest queued message (the caller deletes it), or null.
     * wait() blocks for one, up to timeout_ms (-1: forever). */
    bool pump();
    json::Value* take();
    json::Value* wait(int timeout_ms);

    /* What kind of message it is. */
    static bool is_request(const json::Value* m);       /* has a method and an id */
    static bool is_notification(const json::Value* m);  /* a method, no id */
    static bool is_response(const json::Value* m);      /* an id, no method */

private:
    void send(const Buf& line);

    int in_, out_;
    bool closed_;       /* nothing more will come in */
    bool out_closed_;   /* nothing more can go out */
    long next_id_;
    Buf buf_;
    PtrArray queue_;
    int queue_head_;

    Rpc(const Rpc&);
    Rpc& operator=(const Rpc&);
};

} /* namespace ta */

#endif
