/*
 * ta/json.h - JSON: a reader into a tree of values, and writing. No
 * fixed limits on sizes; text is UTF-8, and \uXXXX escapes are decoded
 * (surrogate pairs too). See ta/DESIGN.md section 9.
 */
#ifndef TA_JSON_H
#define TA_JSON_H

#include "buf.h"

namespace ta {
namespace json {

class Value {
public:
    enum Type { T_NULL, T_BOOL, T_NUMBER, T_STRING, T_ARRAY, T_OBJECT };

    explicit Value(Type t = T_NULL);
    ~Value();

    Type type;
    bool boolean;
    double number;
    Buf string;

    /* Arrays and objects. */
    int size() const { return items_.size(); }
    const Value* at(int i) const;
    const char* key(int i) const;
    /* The member named name, or null. */
    const Value* get(const char* name) const;

    /* Building: the value is owned from here on, and returned. */
    Value* add(Value* v);
    Value* put(const char* name, Value* v);
    Value* put(const char* name, const char* text);
    Value* put(const char* name, long n);
    Value* put(const char* name, bool b);

    /* As JSON on one line: no newline is ever written, which the
     * protocol's framing needs. */
    void write(Buf* out) const;

private:
    PtrArray items_;
    PtrArray keys_;     /* char*, for objects */

    Value(const Value&);
    Value& operator=(const Value&);
};

Value* new_string(const char* s);
Value* new_string(const char* s, size_t n);
Value* new_number(double d);
Value* new_bool(bool b);

/* The whole of s[0..n) as one value; null, and why in *err, if it is not
 * JSON. The caller deletes the result. */
Value* parse(const char* s, size_t n, Buf* err);

/* Looking into what was parsed. Each takes null and a value of the wrong
 * type and then gives the default, so a chain needs no checks:
 * text(member(member(v, "a"), "b")). */
const Value* member(const Value* v, const char* name);
const Value* item(const Value* v, int i);
int count(const Value* v);
const char* text(const Value* v, const char* dflt = "");
long integer(const Value* v, long dflt = 0);
bool truth(const Value* v, bool dflt = false);
bool is_string(const Value* v);

/* s as a JSON string with its quotes, onto out. Bytes that are not valid
 * UTF-8 become U+FFFD, so the result is always valid JSON. */
void quote(Buf* out, const char* s, size_t n);
void quote(Buf* out, const char* z);

} /* namespace json */
} /* namespace ta */

#endif
