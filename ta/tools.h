/*
 * ta/tools.h - what the model can do: the six tools, the registry they
 * are in, and the environment they work through. In ttra alone that is
 * plain files and child processes (LocalEnv); under a host it is the
 * host's documents and terminal. See ta/DESIGN.md section 4.
 */
#ifndef TA_TOOLS_H
#define TA_TOOLS_H

#include "buf.h"
#include "json.h"
#include "provider.h"

namespace ta {

enum ToolKind { KIND_READ, KIND_SEARCH, KIND_EDIT, KIND_EXECUTE };

struct RunResult {
    Buf output;         /* stdout and stderr together, its middle cut if long */
    bool started;
    bool exited;        /* else: ended by a signal */
    int code;           /* the exit status, or the signal */
    bool timed_out;
    bool interrupted;
    Buf error;          /* !started */

    RunResult() : started(false), exited(false), code(0), timed_out(false),
                  interrupted(false) {}
};

/* Where files and commands are. Paths are absolute. */
class ToolEnv {
public:
    virtual ~ToolEnv() {}
    virtual bool read_file(const char* path, Buf* out, Buf* err) = 0;
    /* Creates the file, and the directories above it, if need be. */
    virtual bool write_file(const char* path, const char* s, size_t n, Buf* err) = 0;
    virtual void run(const char* command, const char* cwd, int timeout_s, RunResult* r) = 0;
};

/* This machine's files, and /bin/sh. */
class LocalEnv : public ToolEnv {
public:
    LocalEnv() : interrupter(0), on_output(0), on_output_arg(0) {}
    /* A command stops when this fires. May be null. */
    Interrupter* interrupter;
    /* A running command's output as it comes. */
    void (*on_output)(void* arg, const char* s, size_t n);
    void* on_output_arg;

    virtual bool read_file(const char* path, Buf* out, Buf* err);
    virtual bool write_file(const char* path, const char* s, size_t n, Buf* err);
    virtual void run(const char* command, const char* cwd, int timeout_s, RunResult* r);
};

struct ToolCtx {
    ToolEnv* env;
    Buf cwd;                /* the session's directory, absolute */
    int command_timeout;    /* seconds */
    /* The most one result of read or run may be, in bytes, so one
     * result cannot fill a small context; 0: the tools' own limits. */
    size_t result_bytes;

    ToolCtx() : env(0), command_timeout(120), result_bytes(0) {}
};

/* A call looked at before it runs: what to show the user, and for an
 * edit the change itself, worked out but not yet made. */
struct Prepared {
    bool failed;        /* the call cannot run; error says why */
    Buf error;
    Buf title;          /* one line: "Edit src/main.cpp" */
    Buf path;           /* the file or directory it is about, absolute */
    bool outside;       /* path is not under the session's directory */
    Buf command;        /* KIND_EXECUTE */
    bool has_diff;      /* KIND_EDIT: the file before and after */
    bool is_new;        /* ... which did not exist */
    Buf old_text, new_text;
    Buf preview;        /* the change for a person to read */
    long line;          /* where in path, 1-based; 0: nowhere in particular */

    Prepared() : failed(false), outside(false), has_diff(false), is_new(false), line(0) {}
};

class Tool {
public:
    virtual ~Tool() {}
    virtual const char* name() const = 0;
    virtual const char* description() const = 0;
    virtual const char* parameters() const = 0;     /* a JSON schema */
    virtual ToolKind kind() const = 0;
    virtual void prepare(const json::Value* args, ToolCtx& c, Prepared* p) = 0;
    /* Runs a call that prepare() did not fail. False: result is an
     * error message for the model. */
    virtual bool execute(const json::Value* args, ToolCtx& c, const Prepared& p,
                         Buf* result) = 0;
};

class Registry {
public:
    Registry() : defs_(0) {}
    ~Registry();
    /* t is owned from here on. */
    void add(Tool* t);
    int size() const { return tools_.size(); }
    Tool* at(int i) const { return (Tool*)tools_.at(i); }
    Tool* find(const char* name) const;
    /* For Provider::chat(). */
    const ToolDef* defs();

private:
    PtrArray tools_;
    ToolDef* defs_;

    Registry(const Registry&);
    Registry& operator=(const Registry&);
};

/* read, list, search, edit, write, run. */
void add_standard_tools(Registry* r);

/* path made absolute from cwd, with "." and ".." and doubled slashes
 * taken out (by the text alone; links are not followed). */
void resolve_path(const char* cwd, const char* path, Buf* out);
/* path, absolute and resolved, is dir or under it. */
bool path_under(const char* path, const char* dir);
/* path as a person would write it from dir. */
const char* relative_to(const char* path, const char* dir);

} /* namespace ta */

#endif
