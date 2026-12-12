#include "json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ta {
namespace json {

/* ---- values -------------------------------------------------------------- */

Value::Value(Type t) : type(t), boolean(false), number(0) {}

Value::~Value()
{
    int i;
    for (i = 0; i < items_.size(); i++)
        delete (Value*)items_.at(i);
    for (i = 0; i < keys_.size(); i++)
        free(keys_.at(i));
}

const Value* Value::at(int i) const
{
    return i >= 0 && i < items_.size() ? (const Value*)items_.at(i) : 0;
}

const char* Value::key(int i) const
{
    return i >= 0 && i < keys_.size() ? (const char*)keys_.at(i) : "";
}

const Value* Value::get(const char* name) const
{
    int i;
    if (type != T_OBJECT)
        return 0;
    for (i = 0; i < keys_.size(); i++)
        if (strcmp((const char*)keys_.at(i), name) == 0)
            return (const Value*)items_.at(i);
    return 0;
}

Value* Value::add(Value* v)
{
    items_.add(v);
    return v;
}

Value* Value::put(const char* name, Value* v)
{
    size_t n = strlen(name) + 1;
    char* k = (char*)malloc(n);
    if (!k)
        abort();
    memcpy(k, name, n);
    keys_.add(k);
    items_.add(v);
    return v;
}

Value* Value::put(const char* name, const char* s) { return put(name, new_string(s)); }
Value* Value::put(const char* name, long n) { return put(name, new_number((double)n)); }
Value* Value::put(const char* name, bool b) { return put(name, new_bool(b)); }

Value* new_string(const char* s) { return new_string(s, s ? strlen(s) : 0); }

Value* new_string(const char* s, size_t n)
{
    Value* v = new Value(Value::T_STRING);
    v->string.append(s, n);
    return v;
}

Value* new_number(double d)
{
    Value* v = new Value(Value::T_NUMBER);
    v->number = d;
    return v;
}

Value* new_bool(bool b)
{
    Value* v = new Value(Value::T_BOOL);
    v->boolean = b;
    return v;
}

/* ---- writing ------------------------------------------------------------- */

/* The length of the UTF-8 sequence at s (n bytes left), or 0 if it is
 * not a valid one. */
static int utf8_len(const unsigned char* s, size_t n)
{
    int len, i;
    unsigned long cp;
    if (s[0] < 0x80)
        return 1;
    if (s[0] >= 0xc2 && s[0] <= 0xdf)
        len = 2;
    else if (s[0] >= 0xe0 && s[0] <= 0xef)
        len = 3;
    else if (s[0] >= 0xf0 && s[0] <= 0xf4)
        len = 4;
    else
        return 0;
    if ((size_t)len > n)
        return 0;
    cp = s[0] & (0xff >> (len + 1));
    for (i = 1; i < len; i++) {
        if ((s[i] & 0xc0) != 0x80)
            return 0;
        cp = (cp << 6) | (s[i] & 0x3f);
    }
    if (len == 3 && (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff)))
        return 0;
    if (len == 4 && (cp < 0x10000 || cp > 0x10ffff))
        return 0;
    return len;
}

void quote(Buf* out, const char* s, size_t n)
{
    const unsigned char* u = (const unsigned char*)s;
    size_t i = 0;
    out->push('"');
    while (i < n) {
        unsigned char c = u[i];
        if (c == '"' || c == '\\') {
            out->push('\\');
            out->push((char)c);
            i++;
        } else if (c == '\n') {
            out->append("\\n", 2);
            i++;
        } else if (c == '\t') {
            out->append("\\t", 2);
            i++;
        } else if (c == '\r') {
            out->append("\\r", 2);
            i++;
        } else if (c < 0x20 || c == 0x7f) {
            out->appendf("\\u%04x", (unsigned)c);
            i++;
        } else if (c < 0x80) {
            out->push((char)c);
            i++;
        } else {
            int len = utf8_len(u + i, n - i);
            if (len) {
                out->append(s + i, (size_t)len);
                i += (size_t)len;
            } else {
                out->append("\xef\xbf\xbd", 3);
                i++;
            }
        }
    }
    out->push('"');
}

void quote(Buf* out, const char* z) { quote(out, z, z ? strlen(z) : 0); }

void Value::write(Buf* out) const
{
    int i;
    switch (type) {
    case T_NULL:
        out->append("null");
        break;
    case T_BOOL:
        out->append(boolean ? "true" : "false");
        break;
    case T_NUMBER:
        if (number == floor(number) && fabs(number) < 1e15)
            out->appendf("%.0f", number);
        else
            out->appendf("%.17g", number);
        break;
    case T_STRING:
        quote(out, string.c_str(), string.size());
        break;
    case T_ARRAY:
        out->push('[');
        for (i = 0; i < size(); i++) {
            if (i)
                out->push(',');
            at(i)->write(out);
        }
        out->push(']');
        break;
    case T_OBJECT:
        out->push('{');
        for (i = 0; i < size(); i++) {
            if (i)
                out->push(',');
            quote(out, key(i));
            out->push(':');
            at(i)->write(out);
        }
        out->push('}');
        break;
    }
}

/* ---- reading ------------------------------------------------------------- */

namespace {

const int k_max_depth = 200;

struct Parser {
    const char* s;
    size_t n, i;
    const char* err;

    void skip()
    {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r'))
            i++;
    }
    bool fail(const char* what)
    {
        if (!err)
            err = what;
        return false;
    }
    bool literal(const char* word)
    {
        size_t len = strlen(word);
        if (n - i < len || memcmp(s + i, word, len) != 0)
            return fail("unknown word");
        i += len;
        return true;
    }
    static int hex(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    }
    bool hex4(unsigned long* cp)
    {
        int k;
        unsigned long v = 0;
        if (n - i < 4)
            return false;
        for (k = 0; k < 4; k++) {
            int h = hex(s[i + k]);
            if (h < 0)
                return false;
            v = (v << 4) | (unsigned long)h;
        }
        i += 4;
        *cp = v;
        return true;
    }
    static void utf8(Buf* out, unsigned long cp)
    {
        if (cp < 0x80) {
            out->push((char)cp);
        } else if (cp < 0x800) {
            out->push((char)(0xc0 | (cp >> 6)));
            out->push((char)(0x80 | (cp & 0x3f)));
        } else if (cp < 0x10000) {
            out->push((char)(0xe0 | (cp >> 12)));
            out->push((char)(0x80 | ((cp >> 6) & 0x3f)));
            out->push((char)(0x80 | (cp & 0x3f)));
        } else {
            out->push((char)(0xf0 | (cp >> 18)));
            out->push((char)(0x80 | ((cp >> 12) & 0x3f)));
            out->push((char)(0x80 | ((cp >> 6) & 0x3f)));
            out->push((char)(0x80 | (cp & 0x3f)));
        }
    }
    /* At the opening quote. */
    bool string(Buf* out)
    {
        i++;
        for (;;) {
            size_t start = i;
            while (i < n && s[i] != '"' && s[i] != '\\')
                i++;
            out->append(s + start, i - start);
            if (i >= n)
                return fail("unterminated string");
            if (s[i] == '"') {
                i++;
                return true;
            }
            i++;
            if (i >= n)
                return fail("unterminated string");
            switch (s[i++]) {
            case '"': out->push('"'); break;
            case '\\': out->push('\\'); break;
            case '/': out->push('/'); break;
            case 'b': out->push('\b'); break;
            case 'f': out->push('\f'); break;
            case 'n': out->push('\n'); break;
            case 'r': out->push('\r'); break;
            case 't': out->push('\t'); break;
            case 'u': {
                unsigned long cp, lo;
                if (!hex4(&cp))
                    return fail("bad \\u escape");
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    /* The first half of a pair; alone, it is U+FFFD. */
                    size_t save = i;
                    if (n - i >= 6 && s[i] == '\\' && s[i + 1] == 'u') {
                        i += 2;
                        if (hex4(&lo) && lo >= 0xdc00 && lo <= 0xdfff)
                            cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                        else {
                            i = save;
                            cp = 0xfffd;
                        }
                    } else {
                        cp = 0xfffd;
                    }
                } else if (cp >= 0xdc00 && cp <= 0xdfff) {
                    cp = 0xfffd;
                }
                utf8(out, cp);
                break;
            }
            default:
                return fail("bad escape");
            }
        }
    }
    Value* value(int depth)
    {
        Value* v;
        skip();
        if (i >= n) {
            fail("unexpected end");
            return 0;
        }
        if (depth > k_max_depth) {
            fail("nested too deeply");
            return 0;
        }
        switch (s[i]) {
        case '{':
            v = new Value(Value::T_OBJECT);
            i++;
            skip();
            if (i < n && s[i] == '}') {
                i++;
                return v;
            }
            for (;;) {
                Buf k;
                Value* m;
                skip();
                if (i >= n || s[i] != '"') {
                    fail("expected a name");
                    break;
                }
                if (!string(&k))
                    break;
                skip();
                if (i >= n || s[i] != ':') {
                    fail("expected ':'");
                    break;
                }
                i++;
                m = value(depth + 1);
                if (!m)
                    break;
                v->put(k.c_str(), m);
                skip();
                if (i < n && s[i] == ',') {
                    i++;
                    continue;
                }
                if (i < n && s[i] == '}') {
                    i++;
                    return v;
                }
                fail("expected ',' or '}'");
                break;
            }
            delete v;
            return 0;
        case '[':
            v = new Value(Value::T_ARRAY);
            i++;
            skip();
            if (i < n && s[i] == ']') {
                i++;
                return v;
            }
            for (;;) {
                Value* m = value(depth + 1);
                if (!m)
                    break;
                v->add(m);
                skip();
                if (i < n && s[i] == ',') {
                    i++;
                    continue;
                }
                if (i < n && s[i] == ']') {
                    i++;
                    return v;
                }
                fail("expected ',' or ']'");
                break;
            }
            delete v;
            return 0;
        case '"':
            v = new Value(Value::T_STRING);
            if (!string(&v->string)) {
                delete v;
                return 0;
            }
            return v;
        case 't':
            if (!literal("true"))
                return 0;
            return new_bool(true);
        case 'f':
            if (!literal("false"))
                return 0;
            return new_bool(false);
        case 'n':
            if (!literal("null"))
                return 0;
            return new Value(Value::T_NULL);
        default: {
            /* A number: copied out, since s need not end in a NUL. */
            char num[64];
            size_t k = 0;
            char* end;
            double d;
            while (i + k < n && k < sizeof(num) - 1 &&
                   (strchr("+-.eE", s[i + k]) || (s[i + k] >= '0' && s[i + k] <= '9')) &&
                   s[i + k] != 0) {
                num[k] = s[i + k];
                k++;
            }
            num[k] = 0;
            if (k == 0 || num[0] == '+' || num[0] == '.') {
                fail("unexpected character");
                return 0;
            }
            d = strtod(num, &end);
            if (*end) {
                fail("bad number");
                return 0;
            }
            i += k;
            return new_number(d);
        }
        }
    }
};

} /* namespace */

Value* parse(const char* s, size_t n, Buf* err)
{
    Parser p;
    Value* v;
    p.s = s;
    p.n = n;
    p.i = 0;
    p.err = 0;
    v = p.value(0);
    if (v) {
        p.skip();
        if (p.i != n) {
            p.fail("text after the value");
            delete v;
            v = 0;
        }
    }
    if (!v && err) {
        err->clear();
        err->appendf("%s at byte %lu", p.err ? p.err : "bad JSON", (unsigned long)p.i);
    }
    return v;
}

/* ---- looking ------------------------------------------------------------- */

const Value* member(const Value* v, const char* name) { return v ? v->get(name) : 0; }

const Value* item(const Value* v, int i)
{
    return v && v->type == Value::T_ARRAY ? v->at(i) : 0;
}

int count(const Value* v)
{
    return v && (v->type == Value::T_ARRAY || v->type == Value::T_OBJECT) ? v->size() : 0;
}

bool is_string(const Value* v) { return v && v->type == Value::T_STRING; }

const char* text(const Value* v, const char* dflt)
{
    return is_string(v) ? v->string.c_str() : dflt;
}

long integer(const Value* v, long dflt)
{
    return v && v->type == Value::T_NUMBER ? (long)v->number : dflt;
}

bool truth(const Value* v, bool dflt)
{
    return v && v->type == Value::T_BOOL ? v->boolean : dflt;
}

} /* namespace json */
} /* namespace ta */
