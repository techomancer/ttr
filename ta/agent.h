/*
 * ta/agent.h - the loop: a prompt goes to the model, the model answers
 * or calls tools, the tools' results go back, until the model is done.
 * Permissions and compaction are here too. See ta/DESIGN.md sections 5
 * and 6.
 */
#ifndef TA_AGENT_H
#define TA_AGENT_H

#include "provider.h"
#include "session.h"
#include "tools.h"

namespace ta {

enum Mode {
    MODE_ASK,       /* edits and commands ask first */
    MODE_AUTO,      /* edits and commands inside the directory do not ask */
    MODE_READ       /* no edits and no commands */
};

enum Decision { ALLOW_ONCE, ALLOW_ALWAYS, REJECT, CANCEL_TURN };

enum StopReason {
    STOP_END_TURN,
    STOP_MAX_TOKENS,
    STOP_MAX_REQUESTS,
    STOP_CANCELLED,
    STOP_ERROR
};

/* What the agent tells, and asks, whoever runs it: ttra's terminal, or a
 * host through the protocol. */
class AgentHost {
public:
    virtual ~AgentHost() {}
    virtual void text(const char* s, size_t n) = 0;
    virtual void thinking(const char*, size_t) {}
    /* A tool call is about to run (allowed already), and has run. */
    virtual void tool_started(const ToolCall&, ToolKind, const Prepared&) {}
    virtual void tool_finished(const ToolCall&, const Prepared&, bool /*ok*/,
                               const Buf& /*result*/) {}
    /* May this call run? Called only when the rules say to ask. */
    virtual Decision ask(const ToolCall& call, ToolKind kind, const Prepared& p) = 0;
    /* Something the user should know ("compacting"). */
    virtual void notice(const char*) {}
    /* Tokens the conversation takes, of how many the model has; size is
     * 0 if unknown. */
    virtual void usage(long /*used*/, long /*size*/) {}
};

/* A call repeated with the same result this many times gets a note in
 * its result telling the model to change course. */
const int k_repeats_noted = 3;

/* Text that looks like a tool call the server did not take as one: the
 * markers of the common templates, or JSON with a tool's name and its
 * arguments. */
bool looks_like_tool_call(const char* text, size_t n, const Registry& tools);

class Agent {
public:
    Agent(Provider* provider, Registry* tools, ToolCtx* ctx, AgentHost* host);
    ~Agent();

    Mode mode;
    int max_requests;       /* to the model, in one turn */
    long context_size;      /* tokens; 0: unknown, never compact by itself */
    /* The turn is given up when this fires (the same one the transport
     * and the commands watch). May be null. */
    Interrupter* interrupter;

    Transcript& transcript() { return t_; }
    /* Messages are appended to it as they are made. May be null. */
    void set_session(Session* s) { session_ = s; }
    /* Begin a conversation: the system prompt for the context's
     * directory, and nothing else. */
    void start();
    /* Tokens the last request took; -1 before the first. */
    long used() const { return used_; }

    /* One turn. */
    StopReason prompt(const char* text, Buf* err);
    /* Replace the conversation by the model's summary of it. */
    bool compact(Buf* err);

private:
    class Forward;

    bool interrupted();
    void add(Message* m);
    /* Runs one call; the result message is added. False: the turn is
     * cancelled. */
    bool run_call(const ToolCall& call);
    bool allowed(const ToolCall& call, Tool* tool, const Prepared& p, Buf* refusal,
                 bool* cancel);
    /* How many times this turn the call has been made and got this
     * result, this one counted. */
    int repeats(const ToolCall& call, const json::Value* args, const Buf& result);
    void forget_repeats();
    /* The tools the model is offered in this mode: in MODE_READ only
     * those that look. *defs stays valid until the next call. */
    int offered(const ToolDef** defs);
    /* The summary as a request of its own: the conversation as text, no
     * tools. */
    bool summary_apart(Reply* reply);

    Provider* provider_;
    Registry* tools_;
    ToolCtx* ctx_;
    AgentHost* host_;
    Session* session_;
    Transcript t_;
    long used_;
    bool always_edits_;
    Buf always_commands_;   /* first words, each between newlines */
    PtrArray seen_;         /* this turn's calls and results (Seen) */
    ToolDef* offer_;        /* offered()'s */
    /* The model would not write the summary in the conversation (it
     * called tools instead): ask for it apart from now on. */
    bool summary_apart_;

    Agent(const Agent&);
    Agent& operator=(const Agent&);
};

/* The system prompt for a session in cwd: what the agent is, the system
 * and the directory, and the directory's AGENTS.md if it has one. */
void build_system_prompt(const char* cwd, Buf* out);

} /* namespace ta */

#endif
