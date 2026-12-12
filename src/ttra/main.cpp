/*
 * ttra - ttr's agent (ta/DESIGN.md), in a terminal: a conversation with
 * a model that can read, search and change the files of the directory it
 * is started in, and run commands there. The protocol for hosts
 * (ttrcode) comes next.
 *
 *   ttra [options]              a conversation
 *   ttra [options] PROMPT...    one turn
 *   ttra --acp                  for a host, on stdin and stdout
 */
#include "../../ta/acp.h"
#include "../../ta/agent.h"
#include "../../ta/settings.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace {

/* Ctrl+C: a byte into a pipe. The model's connection, a running command
 * and the loop all watch its other end, and give the turn up. */
int g_interrupt[2] = { -1, -1 };

void on_sigint(int)
{
    char c = 1;
    int saved = errno;
    if (write(g_interrupt[1], &c, 1) < 0) {
        /* A full pipe has said it already. */
    }
    errno = saved;
}

bool drain_interrupt()
{
    char buf[64];
    bool any = false;
    while (read(g_interrupt[0], buf, sizeof(buf)) > 0)
        any = true;
    return any;
}

class Terminal : public ta::AgentHost {
public:
    bool show_thinking;
    bool can_ask;           /* there is a person to answer */
    bool in_text, in_thinking;
    bool started;           /* the running call's line is printed */
    bool quiet;             /* ... and so is why it will not run */
    long used, size;
    const char* cwd;

    Terminal() : show_thinking(false), can_ask(false), in_text(false), in_thinking(false),
                 started(false), quiet(false), used(-1), size(0), cwd("") {}

    /* Whatever was streaming ends its line before anything else prints. */
    void break_line()
    {
        if (in_text || in_thinking)
            fputc('\n', stdout);
        in_text = in_thinking = false;
        fflush(stdout);
    }
    virtual void text(const char* s, size_t n)
    {
        if (in_thinking)
            break_line();
        fwrite(s, 1, n, stdout);
        fflush(stdout);
        in_text = n ? s[n - 1] != '\n' : in_text;
    }
    virtual void thinking(const char* s, size_t n)
    {
        if (!show_thinking)
            return;
        if (!in_thinking) {
            break_line();
            fputs("[thinking] ", stdout);
        }
        fwrite(s, 1, n, stdout);
        fflush(stdout);
        in_thinking = true;
    }
    virtual void tool_started(const ta::ToolCall&, ta::ToolKind, const ta::Prepared& p)
    {
        break_line();
        printf("* %s\n", p.title.c_str());
        fflush(stdout);
        started = true;
    }
    virtual void tool_finished(const ta::ToolCall& call, const ta::Prepared& p, bool ok,
                               const ta::Buf& result)
    {
        bool was_started = started;
        bool was_quiet = quiet;
        started = quiet = false;
        if (ok || was_quiet)
            return;
        /* What went wrong, in a line; the model gets all of it. */
        break_line();
        if (!was_started)
            printf("* %s\n", p.title.empty() ? call.name.c_str() : p.title.c_str());
        printf("  ! %.*s\n", (int)strcspn(result.c_str(), "\n"), result.c_str());
        fflush(stdout);
    }
    virtual ta::Decision ask(const ta::ToolCall&, ta::ToolKind kind, const ta::Prepared& p)
    {
        char line[256];
        break_line();
        if (!can_ask) {
            printf("* %s\n  ! nobody to ask (--mode auto allows it)\n", p.title.c_str());
            quiet = true;
            return ta::REJECT;
        }
        printf("\n%s%s\n", p.title.c_str(),
               p.outside ? "   (outside the working directory)" : "");
        if (!p.preview.empty() && kind != ta::KIND_EXECUTE)
            fputs(p.preview.c_str(), stdout);
        for (;;) {
            const char* a = line;
            if (kind == ta::KIND_READ || kind == ta::KIND_SEARCH)
                fputs("Allow? [y]es, [n]o: ", stdout);
            else
                printf("Allow? [y]es, [a]lways %s, [n]o: ",
                       kind == ta::KIND_EDIT ? "for edits" : "for this command");
            fflush(stdout);
            if (!fgets(line, sizeof(line), stdin)) {
                /* Ctrl+C or the end of input: the turn is over. */
                clearerr(stdin);
                fputc('\n', stdout);
                return ta::CANCEL_TURN;
            }
            while (*a == ' ')
                a++;
            if (*a == 'y' || *a == 'Y')
                return ta::ALLOW_ONCE;
            if ((*a == 'a' || *a == 'A') && kind != ta::KIND_READ && kind != ta::KIND_SEARCH)
                return ta::ALLOW_ALWAYS;
            if (*a == 'n' || *a == 'N')
                return ta::REJECT;
        }
    }
    virtual void notice(const char* s)
    {
        break_line();
        printf("[%s]\n", s);
        fflush(stdout);
    }
    virtual void usage(long u, long s)
    {
        used = u;
        size = s;
    }
};

void command_output(void*, const char* s, size_t n)
{
    fwrite(s, 1, n, stdout);
    fflush(stdout);
}

int usage()
{
    fputs("usage: ttra [options] [PROMPT...]\n"
          "  With a prompt: one turn. Without: a conversation.\n"
          "  -c            continue this directory's last conversation\n"
          "  -e ENDPOINT   the model server, http://host:port/v1\n"
          "  -m MODEL      the model (default: the server's)\n"
          "  --mode MODE   ask (default): edits and commands ask first;\n"
          "                auto: they do not; read: there are none\n"
          "  -t            show the model's thinking\n"
          "  --acp         serve a host (an editor) with the Agent Client Protocol\n"
          "                on standard input and output\n"
          "  --models      list the server's models\n"
          "  --context     print the model's context size, in tokens\n"
          "Settings: ~/.config/ttra/settings (endpoint, model, apiKey, mode,\n"
          "contextSize, commandTimeout); $TTRA_ENDPOINT, $TTRA_MODEL.\n", stderr);
    return 2;
}

bool parse_mode(const char* s, ta::Mode* m)
{
    if (strcmp(s, "ask") == 0)
        *m = ta::MODE_ASK;
    else if (strcmp(s, "auto") == 0)
        *m = ta::MODE_AUTO;
    else if (strcmp(s, "read") == 0)
        *m = ta::MODE_READ;
    else
        return false;
    return true;
}

const char* mode_name(ta::Mode m)
{
    return m == ta::MODE_AUTO ? "auto" : m == ta::MODE_READ ? "read" : "ask";
}

/* Runs one turn and says how it ended, if not well. 0: the turn ended by
 * itself. */
int turn(ta::Agent& agent, Terminal& term, const char* text)
{
    ta::Buf err;
    ta::StopReason r;
    drain_interrupt();
    r = agent.prompt(text, &err);
    term.break_line();
    switch (r) {
    case ta::STOP_END_TURN:
        return 0;
    case ta::STOP_MAX_TOKENS:
        puts("[The answer was cut at the model's token limit.]");
        break;
    case ta::STOP_MAX_REQUESTS:
        printf("[Stopped after %d requests in one turn. Say \"go on\" to continue.]\n",
               agent.max_requests);
        break;
    case ta::STOP_CANCELLED:
        puts("[Cancelled.]");
        break;
    default:
        printf("[Error: %s]\n", err.c_str());
        break;
    }
    drain_interrupt();
    return 1;
}

void help()
{
    puts("  /new             a new conversation\n"
         "  /mode [MODE]     ask, auto or read\n"
         "  /compact         replace the conversation by a summary of it\n"
         "  /status          the model, the session, the context in use\n"
         "  /quit            (or Ctrl+D)\n"
         "  Ctrl+C stops the turn. A line ending in \\ continues on the next.");
}

} /* namespace */

int main(int argc, char** argv)
{
    ta::Settings settings;
    ta::Mode mode;
    bool list_models = false, show_context = false, resume = false, acp = false;
    ta::Buf prompt, err, cwd, sessions;
    ta::TcpTransport tcp;
    Terminal term;
    int i;

    settings.load();
    for (i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (strcmp(a, "-e") == 0 && i + 1 < argc)
            settings.endpoint.set(argv[++i]);
        else if (strcmp(a, "-m") == 0 && i + 1 < argc)
            settings.model.set(argv[++i]);
        else if (strcmp(a, "--mode") == 0 && i + 1 < argc)
            settings.mode.set(argv[++i]);
        else if (strcmp(a, "-c") == 0)
            resume = true;
        else if (strcmp(a, "-t") == 0)
            term.show_thinking = true;
        else if (strcmp(a, "--acp") == 0)
            acp = true;
        else if (strcmp(a, "--models") == 0)
            list_models = true;
        else if (strcmp(a, "--context") == 0)
            show_context = true;
        else if (a[0] == '-' && a[1])
            return usage();
        else {
            if (!prompt.empty())
                prompt.push(' ');
            prompt.append(a);
        }
    }
    if (!parse_mode(settings.mode.c_str(), &mode)) {
        fprintf(stderr, "ttra: no mode \"%s\": ask, auto or read\n", settings.mode.c_str());
        return 2;
    }

    /* For a host (ttrcode): the protocol on stdin and stdout, and nothing
     * else on them. */
    if (acp)
        return ta::acp_serve(settings, 0, 1);

    ta::OpenAIProvider provider(&tcp, settings.endpoint.c_str(), settings.model.c_str(),
                                settings.api_key.c_str());
    if (list_models) {
        ta::Buf out;
        if (!provider.models(&out, &err)) {
            fprintf(stderr, "ttra: %s\n", err.c_str());
            return 1;
        }
        fputs(out.c_str(), stdout);
        return 0;
    }
    if (show_context) {
        long n = provider.context_size();
        if (n <= 0) {
            fputs("ttra: the server does not say\n", stderr);
            return 1;
        }
        printf("%ld\n", n);
        return 0;
    }

    {
        char buf[4096];
        if (!getcwd(buf, sizeof(buf))) {
            perror("ttra: getcwd");
            return 1;
        }
        cwd.set(buf);
    }
    if (pipe(g_interrupt) != 0) {
        perror("ttra: pipe");
        return 1;
    }
    fcntl(g_interrupt[0], F_SETFL, O_NONBLOCK);
    fcntl(g_interrupt[1], F_SETFL, O_NONBLOCK);
    {
        /* Without SA_RESTART, so a read from the terminal ends too. */
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_sigint;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGINT, &sa, 0);
    }
    ta::FdInterrupter interrupter(g_interrupt[0]);
    tcp.set_interrupter(&interrupter);

    ta::LocalEnv env;
    ta::ToolCtx ctx;
    ta::Registry tools;
    ta::Session session;
    env.interrupter = &interrupter;
    env.on_output = command_output;
    ctx.env = &env;
    ctx.cwd = cwd;
    ctx.command_timeout = settings.command_timeout;
    ta::add_standard_tools(&tools);

    ta::Agent agent(&provider, &tools, &ctx, &term);
    agent.mode = mode;
    agent.interrupter = &interrupter;
    agent.context_size = settings.context_size > 0 ? settings.context_size
                                                   : provider.context_size();
    term.can_ask = isatty(0) && isatty(1);
    term.cwd = cwd.c_str();

    ta::config_path("sessions", &sessions);
    {
        ta::Buf path, old_cwd;
        if (resume && ta::Session::latest(sessions.c_str(), cwd.c_str(), &path)) {
            if (!session.load(path.c_str(), &agent.transcript(), &old_cwd, &err)) {
                fprintf(stderr, "ttra: %s\n", err.c_str());
                return 1;
            }
            agent.set_session(&session);
            if (prompt.empty())
                printf("[Continuing %s, %d messages.]\n", session.id(),
                       agent.transcript().size());
        } else {
            if (resume)
                fputs("ttra: no earlier conversation in this directory; a new one\n", stderr);
            if (!session.create(sessions.c_str(), cwd.c_str(), &err))
                fprintf(stderr, "ttra: the conversation will not be saved: %s\n", err.c_str());
            else
                agent.set_session(&session);
            agent.start();
        }
    }

    if (!prompt.empty())
        return turn(agent, term, prompt.c_str());

    if (!isatty(0)) {
        /* A prompt on standard input: all of it is one turn. */
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0)
            prompt.append(buf, n);
        if (prompt.empty())
            return usage();
        return turn(agent, term, prompt.c_str());
    }

    printf("ttra: %s at %s, mode %s. /help for commands.\n",
           settings.model.empty() ? "the server's model" : settings.model.c_str(),
           settings.endpoint.c_str(), mode_name(agent.mode));
    for (;;) {
        char line[4096];
        ta::Buf text;
        bool more = true;
        fputs("\n> ", stdout);
        fflush(stdout);
        while (more) {
            size_t n;
            more = false;
            if (!fgets(line, sizeof(line), stdin)) {
                if (drain_interrupt()) {
                    /* Ctrl+C at the prompt: the line is dropped. */
                    clearerr(stdin);
                    text.clear();
                    fputc('\n', stdout);
                    break;
                }
                fputc('\n', stdout);
                return 0;
            }
            n = strlen(line);
            if (n && line[n - 1] == '\n')
                line[--n] = 0;
            if (n && line[n - 1] == '\\') {
                line[n - 1] = '\n';
                more = true;
                fputs(". ", stdout);
                fflush(stdout);
            }
            text.append(line);
        }
        if (text.empty())
            continue;
        if (text.c_str()[0] == '/') {
            const char* c = text.c_str();
            if (strcmp(c, "/quit") == 0 || strcmp(c, "/exit") == 0) {
                return 0;
            } else if (strcmp(c, "/help") == 0) {
                help();
            } else if (strcmp(c, "/new") == 0) {
                session.close();
                agent.set_session(session.create(sessions.c_str(), cwd.c_str(), &err)
                                      ? &session : 0);
                agent.start();
                term.used = -1;
                puts("[A new conversation.]");
            } else if (strncmp(c, "/mode", 5) == 0 && (c[5] == 0 || c[5] == ' ')) {
                const char* m = c + 5;
                while (*m == ' ')
                    m++;
                if (*m && !parse_mode(m, &agent.mode))
                    puts("[The modes are ask, auto and read.]");
                else
                    printf("[Mode %s.]\n", mode_name(agent.mode));
            } else if (strcmp(c, "/compact") == 0) {
                drain_interrupt();
                if (agent.compact(&err))
                    puts("[Compacted.]");
                else
                    printf("[Not compacted: %s]\n", err.c_str());
            } else if (strcmp(c, "/status") == 0) {
                printf("  model    %s at %s\n",
                       settings.model.empty() ? "(the server's)" : settings.model.c_str(),
                       settings.endpoint.c_str());
                printf("  mode     %s\n", mode_name(agent.mode));
                printf("  session  %s\n", session.is_open() ? session.path() : "(not saved)");
                if (term.used >= 0 && agent.context_size > 0)
                    printf("  context  %ld of %ld tokens (%ld%%)\n", term.used,
                           agent.context_size, term.used * 100 / agent.context_size);
                else if (agent.context_size > 0)
                    printf("  context  %ld tokens\n", agent.context_size);
                else
                    puts("  context  size unknown (set contextSize); no automatic compaction");
            } else {
                puts("[No such command; /help lists them.]");
            }
            continue;
        }
        turn(agent, term, text.c_str());
    }
}
