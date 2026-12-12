/*
 * ta/client.h - a host's side of the agent: starts ttra, speaks the
 * protocol with it, and turns what arrives into calls on the host's
 * handler. Nothing here blocks for longer than a write to a pipe: the
 * host gives fd() to its event loop (XtAppAddInput, a poll) and calls
 * readable() when there is something to read. What takes a person or
 * time (a permission, a command ending) is answered later through the
 * token the handler was given. See ta/DESIGN.md sections 3 and 7.
 */
#ifndef TA_CLIENT_H
#define TA_CLIENT_H

#include "rpc.h"

namespace ta {

/* A tool call as the agent describes it. In an update only what changed
 * is filled; the has_ flags say what that is. */
struct ToolCallInfo {
    Buf id;
    Buf title;
    Buf kind;           /* read, edit, search, execute, ... */
    Buf status;         /* pending, in_progress, completed, failed; "" if unchanged */
    Buf path;           /* the first location */
    long line;          /* 0: none */
    bool has_content;   /* the content below replaces what was shown */
    bool has_diff;
    Buf diff_path;
    bool diff_is_new;   /* no old text: a new file */
    Buf old_text, new_text;
    Buf text;           /* text content, joined */
    Buf terminal_id;    /* the host's terminal the call runs in */

    ToolCallInfo() : line(0), has_content(false), has_diff(false), diff_is_new(false) {}
};

struct PermissionOption {
    Buf id;
    Buf name;
    Buf kind;           /* allow_once, allow_always, reject_once, reject_always */
};

struct TerminalStatus {
    bool exited;        /* the command has ended */
    bool has_code;
    int code;
    Buf signal;         /* its name, if a signal ended it */
    TerminalStatus() : exited(false), has_code(false), code(0) {}
};

class ClientHandler {
public:
    virtual ~ClientHandler() {}

    /* The session is there; prompts can be sent. */
    virtual void agent_ready(const char* /*session_id*/, const char* /*mode*/) {}
    /* ttra could not be started or has ended; nothing more will come. */
    virtual void agent_gone(const char* why) = 0;

    virtual void agent_text(const char* s, size_t n) = 0;
    virtual void agent_thought(const char*, size_t) {}
    /* While a session is loaded: what the user had said. */
    virtual void user_text(const char*, size_t) {}
    virtual void tool_call(const ToolCallInfo& /*call*/, bool /*is_update*/) {}
    virtual void usage(long /*used*/, long /*size*/) {}
    virtual void mode_changed(const char*) {}
    /* The turn is over. stop is end_turn, max_tokens, max_turn_requests,
     * refusal or cancelled; on an error it is "" and error says what. */
    virtual void turn_ended(const char* stop, const char* error) = 0;

    /* May this call run? Answer now or later with
     * Client::answer_permission(token, ...). */
    virtual void permission(long token, const ToolCallInfo& call, const PermissionOption* options,
                            int count) = 0;

    /* Files, if the host offered them (CAP_FS_READ, CAP_FS_WRITE).
     * False: *err says why. */
    virtual bool read_text_file(const char* /*path*/, Buf* /*out*/, Buf* err)
    {
        err->set("not supported");
        return false;
    }
    virtual bool write_text_file(const char* /*path*/, const char* /*text*/, size_t /*n*/,
                                 Buf* err)
    {
        err->set("not supported");
        return false;
    }

    /* Terminals, if the host offered them (CAP_TERMINAL). create starts
     * a command and names its terminal in *id; output gives what it has
     * printed so far and whether it ended; wait asks to be told, through
     * Client::terminal_exited(token, ...), when it ends (at once, if it
     * already has); kill stops the command; release ends the terminal's
     * use by the agent. */
    virtual bool terminal_create(const char* /*command*/, const char* const* /*args*/,
                                 int /*nargs*/, const char* /*cwd*/, long /*byte_limit*/,
                                 Buf* /*id*/, Buf* err)
    {
        err->set("not supported");
        return false;
    }
    virtual void terminal_output(const char* /*id*/, Buf* /*out*/, bool* /*truncated*/,
                                 TerminalStatus* /*st*/) {}
    virtual void terminal_wait(long /*token*/, const char* /*id*/) {}
    virtual void terminal_kill(const char* /*id*/) {}
    virtual void terminal_release(const char* /*id*/) {}

    /* One of the host's own tools (Client::add_tool) is called. args is
     * the JSON object the model gave, call_id the tool call it is
     * shown as. Answer now or later with Client::tool_result(token,
     * ...); a cancel of the turn should end it soon and answer too.
     * False: no such tool (the client answers that). */
    virtual bool host_tool(long /*token*/, const char* /*name*/, const json::Value* /*args*/,
                           const char* /*call_id*/)
    {
        return false;
    }
};

/* Text sent along with a prompt (the selection): where it is from, as a
 * URI ("file:///a/b.c#L10-L20"), and the text. */
struct PromptText {
    const char* uri;
    const char* text;
    size_t n;
};

enum {
    CAP_FS_READ = 1,
    CAP_FS_WRITE = 2,
    CAP_TERMINAL = 4
};

class Client {
public:
    explicit Client(ClientHandler* h);
    ~Client();

    /* Start "program --acp" (program: a path, or a name looked up in
     * PATH) and open a session in cwd; or, with session_id, load that
     * one. env: "NAME=value" changes for the child, null-terminated, or
     * null. The handler's agent_ready() follows when the agent answers.
     * False: it could not be started. */
    bool start(const char* program, const char* cwd, unsigned caps, const char* const* env,
               const char* session_id, Buf* err);
    /* A tool of the host's for the model, offered to ttra at start():
     * a name (lower case, digits, _ and -), what it does, its
     * parameters as a JSON schema (an object; null: none), and its
     * kind: read, search, edit or execute, which decides when the user
     * is asked first. Calls come to ClientHandler::host_tool(). */
    void add_tool(const char* name, const char* description, const char* input_schema,
                  const char* kind);
    /* Close the pipes and end the process. */
    void stop();
    bool running() const { return pid_ > 0; }
    bool ready() const { return !session_.empty(); }
    bool in_turn() const { return prompt_id_ != 0; }
    const char* session_id() const { return session_.c_str(); }

    /* For the host's event loop. */
    int fd() const;
    void readable();

    /* A prompt: the text, files the user points at (absolute paths),
     * and text that goes with it. False if no session is ready or a
     * turn is running. */
    bool prompt(const char* text, const char* const* files, int nfiles,
                const PromptText* texts = 0, int ntexts = 0);
    void cancel();
    void set_mode(const char* mode);

    /* option_id null: the question was dismissed (the turn is being
     * cancelled). */
    void answer_permission(long token, const char* option_id);
    void terminal_exited(long token, const TerminalStatus& st);
    /* The answer to host_tool(): the text the model gets, and whether
     * the tool failed. */
    void tool_result(long token, bool failed, const char* text, size_t n);

private:
    void handle(const json::Value* m);
    void on_response(const json::Value* m);
    void on_update(const json::Value* params);
    void on_request(const json::Value* m);
    void gone(const char* why);
    /* An id of the agent's that an answer is still owed for. */
    long keep(const json::Value* id);
    json::Value* owed(long token);

    ClientHandler* h_;
    Rpc* rpc_;
    int pid_;
    int to_, from_;
    Buf cwd_, session_, load_id_;
    long init_id_, session_req_id_, prompt_id_;
    PtrArray owed_ids_;     /* json::Value*, by token; null once answered */
    json::Value* tools_;    /* the host's tools, an array; null if none */
    bool told_gone_;

    Client(const Client&);
    Client& operator=(const Client&);
};

} /* namespace ta */

#endif
