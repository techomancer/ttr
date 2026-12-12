/*
 * ta/session.h - a conversation on disk: one JSON object per line,
 * appended as the conversation goes, so a crash loses nothing that was
 * said. See ta/DESIGN.md section 5.
 */
#ifndef TA_SESSION_H
#define TA_SESSION_H

#include "message.h"

#include <stdio.h>

namespace ta {

class Session {
public:
    Session();
    ~Session();

    /* A new file in dir (made if missing), named for the time. */
    bool create(const char* dir, const char* cwd, Buf* err);
    /* An old one: its messages into t (what is sent to the model: after
     * a compaction, the summary and what followed), its directory into
     * cwd, and the file open to go on with. */
    bool load(const char* path, Transcript* t, Buf* cwd, Buf* err);
    void close();

    bool is_open() const { return f_ != 0; }
    const char* path() const { return path_.c_str(); }
    const char* id() const { return id_.c_str(); }

    void append(const Message& m);
    /* The transcript was replaced by this summary. */
    void append_compaction(const char* summary);

    /* The newest session in dir that was made in cwd, into path. */
    static bool latest(const char* dir, const char* cwd, Buf* path);

private:
    void write_line(const Buf& line);

    FILE* f_;
    Buf path_, id_;

    Session(const Session&);
    Session& operator=(const Session&);
};

/* The message that stands for everything before a compaction. */
Message* summary_message(const char* summary);

} /* namespace ta */

#endif
