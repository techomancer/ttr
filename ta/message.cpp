#include "message.h"

namespace ta {

Message::Message(Role r) : role(r) {}

Message::~Message()
{
    int i;
    for (i = 0; i < calls_.size(); i++)
        delete (ToolCall*)calls_.at(i);
}

ToolCall* Message::add_call()
{
    ToolCall* c = new ToolCall();
    calls_.add(c);
    return c;
}

Transcript::~Transcript() { clear(); }

void Transcript::clear()
{
    int i;
    for (i = 0; i < msgs_.size(); i++)
        delete (Message*)msgs_.at(i);
    msgs_.truncate(0);
}

void Transcript::truncate(int n)
{
    int i;
    if (n < 0 || n >= msgs_.size())
        return;
    for (i = n; i < msgs_.size(); i++)
        delete (Message*)msgs_.at(i);
    msgs_.truncate(n);
}

Message* Transcript::add(Role r, const char* content)
{
    Message* m = new Message(r);
    m->content.append(content);
    return add(m);
}

Message* Transcript::add(Message* m)
{
    msgs_.add(m);
    return m;
}

} /* namespace ta */
