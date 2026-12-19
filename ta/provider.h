/*
 * ta/provider.h - talking to a model server: a transcript and the tools
 * go out, and the answer comes back a piece at a time. One
 * implementation for now, the OpenAI chat form that radiance,
 * llama-server and LM Studio all serve. See ta/DESIGN.md section 2.
 */
#ifndef TA_PROVIDER_H
#define TA_PROVIDER_H

#include "http.h"
#include "message.h"

namespace ta {

/* A tool as the model is told about it. */
struct ToolDef {
    const char* name;
    const char* description;
    const char* parameters;     /* a JSON schema, an object */
};

/* What a request asks of the model besides the transcript: sampling and
 * thinking. Unset numbers are not sent, so the server's own settings for
 * the model apply. See ta/DESIGN.md section 2. */
struct ChatOptions {
    bool has_temperature, has_top_p, has_top_k, has_min_p;
    double temperature, top_p, min_p;
    long top_k;
    Buf reasoning_effort;   /* "": not sent */
    bool send_thinking;     /* the model's thinking goes back with its messages */

    ChatOptions()
        : has_temperature(false), has_top_p(false), has_top_k(false), has_min_p(false),
          temperature(0), top_p(0), min_p(0), top_k(0), send_thinking(true) {}
};

/* The answer as it arrives. */
class Sink {
public:
    virtual ~Sink() {}
    virtual void text(const char* s, size_t n) = 0;
    virtual void thinking(const char*, size_t) {}
    /* The model began a tool call; its arguments are still coming. */
    virtual void tool_call_started(int /*index*/, const char* /*name*/) {}
};

enum Finish {
    FINISH_STOP,            /* the model is done */
    FINISH_TOOLS,           /* it wants its tool calls answered */
    FINISH_LENGTH,          /* it ran into the token limit */
    FINISH_INTERRUPTED,     /* the host's cancel */
    FINISH_ERROR
};

struct Reply {
    Message message;        /* the assistant's, complete */
    Finish finish;
    long prompt_tokens;     /* -1 where the server did not say */
    long completion_tokens;
    Buf error;              /* FINISH_ERROR */

    Reply() : message(ROLE_ASSISTANT), finish(FINISH_ERROR), prompt_tokens(-1),
              completion_tokens(-1) {}
};

class Provider {
public:
    virtual ~Provider() {}
    /* One request: the transcript and the tools out, the answer into
     * sink as it comes and whole into reply. False: reply->finish is
     * FINISH_ERROR or FINISH_INTERRUPTED. */
    virtual bool chat(const Transcript& t, const ToolDef* tools, int ntools,
                      Sink* sink, Reply* reply) = 0;
    /* The server's models, one name per line. */
    virtual bool models(Buf* out, Buf* err) = 0;
    /* The context of the model in use, in tokens; 0 if the server does
     * not say. */
    virtual long context_size() = 0;
};

/* The OpenAI chat form's answer, one event of the stream at a time.
 * Apart from the provider so tests feed it recordings. */
class ChatStream {
public:
    ChatStream(Sink* sink, Reply* reply);
    /* The text after "data:" of one event. False once the stream is over
     * (the "[DONE]" event) or broken (reply->error). */
    bool event(const char* data, size_t n);
    /* After the last event: settles reply->finish. */
    void end();

private:
    Sink* sink_;
    Reply* reply_;
    bool saw_finish_;
    bool failed_;
};

class OpenAIProvider : public Provider {
public:
    /* endpoint: "http://host:port/v1". model may be "" (the server's
     * own choice). The transport is the caller's and outlives this. */
    OpenAIProvider(Transport* t, const char* endpoint, const char* model, const char* api_key);

    virtual bool chat(const Transcript& t, const ToolDef* tools, int ntools,
                      Sink* sink, Reply* reply);
    virtual bool models(Buf* out, Buf* err);
    virtual long context_size();

    void set_options(const ChatOptions& o) { opt_ = o; }
    const ChatOptions& options() const { return opt_; }

    /* The request body chat() sends. */
    void build_request(const Transcript& t, const ToolDef* tools, int ntools, Buf* out) const;

private:
    bool get(const Url& base, const char* path, Buf* body, Buf* err);

    Transport* t_;
    Buf endpoint_, model_, auth_;
    ChatOptions opt_;
};

} /* namespace ta */

#endif
