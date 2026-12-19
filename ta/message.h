/*
 * ta/message.h - what a conversation with a model is made of: messages
 * from the system, the user, the model and the tools, kept the way the
 * model API has them. See ta/DESIGN.md section 2.
 */
#ifndef TA_MESSAGE_H
#define TA_MESSAGE_H

#include "buf.h"

namespace ta {

enum Role { ROLE_SYSTEM, ROLE_USER, ROLE_ASSISTANT, ROLE_TOOL };

/* One call of a tool, as the model made it. */
struct ToolCall {
    Buf id;
    Buf name;
    Buf args;       /* the arguments: JSON text, an object */
};

class Message {
public:
    explicit Message(Role r = ROLE_USER);
    ~Message();

    Role role;
    Buf content;
    Buf thinking;       /* the model's; shown, and sent back (ChatOptions) */
    Buf tool_call_id;   /* ROLE_TOOL: the call this is the result of */

    /* ROLE_ASSISTANT: the calls it made. */
    int call_count() const { return calls_.size(); }
    ToolCall& call(int i) const { return *(ToolCall*)calls_.at(i); }
    ToolCall* add_call();

private:
    PtrArray calls_;

    Message(const Message&);
    Message& operator=(const Message&);
};

class Transcript {
public:
    Transcript() {}
    ~Transcript();

    int size() const { return msgs_.size(); }
    Message& at(int i) const { return *(Message*)msgs_.at(i); }
    Message* add(Role r, const char* content);
    /* m is owned from here on. */
    Message* add(Message* m);
    void clear();
    /* Drop the messages from n on. */
    void truncate(int n);

private:
    PtrArray msgs_;

    Transcript(const Transcript&);
    Transcript& operator=(const Transcript&);
};

} /* namespace ta */

#endif
