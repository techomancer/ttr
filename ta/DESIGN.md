# ta: agents for ttr programs

ta puts a language model with tools into ttr's programs. ttrcode is the
first host and the one the design is measured against; ttrc, ttre and
ttrt can use the same pieces, and so can a plain terminal.

It has three parts:

| Part | What it is |
|---|---|
| `ta/` | the library: JSON, HTTP, the model API, the transcript, the tools, the agent loop, and both ends of the protocol |
| `ttra` | the agent, a program of its own. It talks to a host over its stdin and stdout, or to a person when started in a terminal |
| `ta/client.h` | what a host links: starts `ttra`, hands its file descriptor to the host's event loop, turns messages into calls |

The language and portability rules are the rest of ttr's: C++98 for
MIPSpro 7.4 and `g++ -std=c++98 -pedantic`, no STL, no exceptions, no
RTTI. Nothing here needs X: `ttra` and the library build without Motif.

The starting point is ddsh (`../ddsh`), which put an agent into dash on
the same two systems. Its HTTP and streaming logic, its tool registry and
its compaction carry over. What does not is listed in section 9.

---

## 1. Why a separate process

- ttrcode is one thread and one Xt loop, and its rule is that anything
  slow is a child process whose output arrives through the loop. A
  request to a model takes seconds to minutes.
- `ttra` can then be simple: it blocks on the model's socket and on its
  stdin together (`poll`), with no state machine spread over callbacks.
- A crash or a hang in the agent cannot take the editor's unsaved text
  with it.
- Every host gets the same agent, and `ttra` alone in a terminal is an
  agent for the shell, which is what ddsh was.
- The protocol between them is an existing one (section 3), so ttrcode
  can later run other agents and other editors can run `ttra`.

## 2. The model servers

The servers are local and speak plain HTTP: radiance (`~/gits/radiance`)
and llama.cpp's `llama-server`. There is no TLS in ta. The connection
goes through a small transport interface (connect, read, write, close),
so TLS can be added behind it without touching the rest.

Both servers offer the same calls, and ta uses only these:

| Call | Used for |
|---|---|
| `POST /v1/chat/completions`, `stream: true` | every turn |
| `GET /v1/models` | the model list in the settings |
| `GET /props`, then LM Studio's `GET /api/v0/models` | the context size; a setting overrides it, and is needed where the server does not say |

- **Streaming.** Server-sent events, one `data:` line per chunk.
  `stream_options: {include_usage: true}` gives the token counts in the
  last chunk.
- **Thinking.** Both put it in `delta.reasoning_content` (some servers
  in `reasoning`, or as parts: `{"type":"text"}` items, or Mistral's
  `{"type":"thinking"}` parts in `content`; ta takes them all). ta shows
  it, keeps it apart from the answer, and sends it back as the message's
  `reasoning_content`: the model's chat template decides whether the
  model sees it again (Qwen's keep it within a turn's tool calls,
  NemoChonk's keep all of it, most drop it). `sendThinking: false` leaves
  it out.
- **Sampling and reasoning effort** are not sent unless set (section 10),
  so the server's settings for the model apply. ta does not tell models
  apart and has no presets: what differs between models is the user's
  setting for that model, `model.NAME.key`, and nothing else.
- **A tool call written as text.** A server whose parser or template is
  behind the model leaves the call in `content`. ta runs nothing then
  and tells the user so, rather than guess at the call; the markers of
  the common templates (`<tool_call>`, `[TOOL_CALLS]`, ...) and JSON with
  a tool's name and arguments are what it looks for.
- **Tool calls** arrive as `delta.tool_calls`: an id and a name once,
  then the arguments in pieces. Any number per turn.
- **The transcript is sent back exactly as it was received**: assistant
  messages with their `tool_calls`, and each result as a `tool` message
  with its `tool_call_id`. ddsh rewrote both as plain text and lost the
  arguments.
- **The transcript only grows.** Both servers reuse the computed prefix
  of the last request, so nothing earlier in it is rewritten between
  compactions; a change at the top would cost the whole prompt again.
- **Limits come from the server**, not from fixed arrays: any length of
  line, of message and of argument.

The provider is one interface (`ta::Provider`: send a transcript and the
tools, get text, thinking, tool calls and usage as they arrive). The
OpenAI chat form is the first implementation. Anthropic's `/v1/messages`,
which both servers also serve, can be a second.

## 3. The protocol: a subset of ACP

Host and agent speak the Agent Client Protocol, version 1
(agentclientprotocol.com): JSON-RPC 2.0, one message per line, UTF-8,
on the agent's stdin and stdout. The agent's stderr is its log.

In ACP's words the host is the *client* and `ttra` the *agent*.

**From the host to ttra**

| Method | Notes |
|---|---|
| `initialize` | version 1. The host says what it can do: `fs.readTextFile`, `fs.writeTextFile`, `terminal`, and its own tools in `clientCapabilities._meta["ttr/tools"]` (section 4) |
| `session/new` | `cwd`; `mcpServers` is accepted and must be empty |
| `session/load` | a saved session again; ttra replays it as updates |
| `session/prompt` | text, `resource_link` and `resource` blocks (a file pointed at; text sent along, such as a selection, its URI `file:///path#L3-L9`); answered when the turn ends, with `end_turn`, `max_tokens`, `max_turn_requests`, `refusal` or `cancelled` |
| `session/cancel` | a notification; the turn ends with `cancelled` |
| `session/set_mode` | section 6 |

**From ttra to the host**

| Method | Notes |
|---|---|
| `session/update` | notifications: `agent_message_chunk`, `agent_thought_chunk`, `user_message_chunk` (replay), `tool_call`, `tool_call_update`, `usage_update`, `current_mode_update` |
| `session/request_permission` | before a tool that needs asking (section 6) |
| `fs/read_text_file`, `fs/write_text_file` | only if the host offered them |
| `terminal/create`, `output`, `wait_for_exit`, `kill`, `release` | only if the host offered them |
| `_ttr/tool` | a call of one of the host's tools: `sessionId`, `toolCallId`, `name`, `arguments`; answered as MCP's `tools/call` is, `content` (text blocks) and `isError` |

Tool calls carry ACP's `kind` (`read`, `edit`, `search`, `execute`, …),
`status`, `locations` (path and line, so the host can follow along) and
content: text, a `diff` (path, old text, new text) or a terminal.

How it is done:

- **One thread, and the host's messages can arrive at any moment**: while
  the model streams, while a command runs. Whoever waits in ttra polls
  the host's descriptor too (`ta::Interrupter`); what arrives is read and
  sorted: a `session/cancel` ends the wait, an answer is kept for whoever
  asked, a request waits its turn until the running one is done.
- **A tool call is announced once**: as `pending` with its diff when the
  user is asked, or as `in_progress` when the rules let it run; a call
  that never runs (refused by the rules, or wrong) is announced as
  `failed`. Its result is the last update's content; an update replaces
  the content, so a diff or a terminal is sent again with it.
- **A command** is `terminal/create` of `/bin/sh -c`, the terminal put
  into the call's content, `terminal/wait_for_exit` with the time limit,
  `terminal/kill` at the limit or a cancel, `terminal/output` for what
  the model gets, `terminal/release`.
- **A session's id** is its file's name; `session/load` replays the
  messages and the tool calls with their results.
- **`ta::Client`** is the other end for hosts: it starts ttra, opens or
  loads a session, and calls a `ClientHandler`. It never waits: a
  permission and a terminal's exit are answered later through a token.

Left out: authentication (no methods offered), MCP servers, images and
audio, plans, slash commands, subagents. A message or a field ta does not
know is ignored, as the protocol asks. What is our own (the host's tools)
uses the room the protocol leaves for it: a `_meta` field and a method
with the `_` prefix. Another ACP host never sees either.

## 4. The tools

Few, as in pi: a model that can read, edit, search and run commands can
do the rest with those.

| Tool | Kind | Does |
|---|---|---|
| `read` | read | a file, or a range of its lines, numbered |
| `list` | read | a directory |
| `search` | search | a regular expression over files under a directory, with a name pattern; returns `file:line: text` |
| `edit` | edit | replaces one exact piece of text in a file; the piece must occur once |
| `write` | edit | a whole file, new or replaced |
| `run` | execute | a command line by `/bin/sh -c`, with a time limit and no input; returns the exit status and the output, its middle cut out if it is long |

- **Where they run.** Each tool has an implementation in `ttra` on plain
  files and processes (`ta::LocalEnv`). When the host offered the
  matching capability, `read`, `edit` and `write` go through `fs/*` and
  `run` through `terminal/*`. The model sees the same six tools either
  way. `list` and `search` always look at the disk.
- **`run` in ttra itself** is `/bin/sh -c` in a process group of its
  own, its output on a pipe and its input `/dev/null`: no terminal, so
  programs print plain text and none can sit waiting for an answer. The
  group gets SIGTERM, then SIGKILL, at the time limit or when the turn
  is cancelled.
- **Through the host** a read sees unsaved text, an edit lands in the
  open document, and a command runs where the user can watch and stop it
  (section 7).
- **`edit` is computed in ttra**: it reads the file (through the host if
  it can), finds the one occurrence, and writes the result. The tool
  call's content is the `diff`, sent with the permission request and
  with the result. In a terminal ttra shows it as a unified diff (tv),
  two lines of context and at most 40 changed lines; so too a `write`
  that replaces a file.
- **A tool is registered, not wired in** (`ta::Tool`: name, description,
  parameters, kind, a function), as in ddsh. The schema the model gets is
  built from the registrations.
- **A host's own tools** (ttrcode's build, its debugger) come through
  the protocol, not by linking into `ttra`. The host lists them in
  `initialize`, each with a name, a description, an `inputSchema` and a
  kind (`ta::Client::add_tool`); every session opened after that offers
  them to the model next to the six, which win a clash of names. A call
  is a `_ttr/tool` request to the host, which answers when the tool is
  done, as late as it likes (`ClientHandler::host_tool`,
  `Client::tool_result`). The kind decides the asking as for the six: a
  `read` one never asks, an `execute` one asks unless the mode is
  `auto`, and "Always allow" covers that tool for the session. A cancel
  reaches the host as `session/cancel`; it stops the tool and answers,
  and ttra waits ten seconds for that answer before it gives up on it.
- Paths are absolute in the protocol. A relative path from the model is
  taken from the session's `cwd`.
- **Few tools, for every model.** Small models choose worse from a long
  list, so the six stay six and a host adds as few as it can (a tool with
  an action argument rather than several tools).
- **Going round in circles.** A call (its name and its arguments, as
  JSON written again) that gets the same result for the third time in a
  turn has a note added to that result: doing it again changes nothing,
  try another way or stop and say what is in the way. It is in the
  result, not a system message, so the transcript only grows and no
  template meets a system message in mid-conversation.

## 5. Sessions

- A session is a transcript and a working directory. `ttra` keeps each
  in a file of its own, one JSON message per line, appended as the turn
  goes, in `~/.config/ttra/sessions/`. `session/load` reads one
  back.
- **The system prompt** is short: what the agent is, the system it runs
  on (`uname`), the working directory, the tools' rules. `AGENTS.md`
  from the working directory, if there is one, follows it.
- **What the user is looking at** (the file, the selection) is the
  host's to say: it puts `resource_link` (the file) and `resource`
  (the selection's text) blocks into the prompt. ttra
  does not ask the editor what is open.
- **Compaction.** When the server's count of prompt tokens passes a
  share of the context size, ttra asks the model for a summary and
  starts a new transcript from it, as ddsh does. The file keeps the full
  history; only what is sent shrinks. The question is first put at the
  end of the conversation, so the server's computed prefix serves it.
  Some models (Inkling) go on with the work instead, calling tools even
  told not to, and with `tool_choice: none` write the call as text; then
  the summary is asked for apart, and for the rest of the session: a
  system prompt that says the one job is the summary, the conversation
  as text with long results cut, and no tools.
- **One result is at most an eighth of the context** (`read`'s lines
  and `run`'s output, at three bytes to a token, never under 8 KB and
  never over the tools' own limits): a whole file read must not fill a
  32k context. `read` says where to go on.
- **A turn has a bound** on requests to the model (`max_turn_requests`),
  so a model that loops stops.
- **Every call gets an answer**, whatever happens: a tool that does not
  exist, arguments that are not JSON, a refusal, a cancelled turn. A
  conversation with an unanswered call cannot be sent again.
- **Prompts in a row** (a turn that failed or was cancelled before its
  answer, then the next one) are sent as one user message; some models'
  templates insist on taking turns.
- **An answer that arrives as thinking only**, with no text and no call,
  is shown and kept as the answer. LM Studio does this with Qwen after a
  tool's result.

## 6. Permissions and modes

Rules, not a second model's opinion. (ddsh asked the model to grade each
call and let the call through when the grading failed.)

| Kind | Default |
|---|---|
| read, search | allowed inside the working directory; asks outside it |
| edit | asks, showing the diff |
| execute | asks, showing the command |

- The answer can be once or always. *Always* for a command means that
  command's first word, for this session, and only for command lines the
  shell would not take apart (no `;`, `|`, `&`, `$`, backquote,
  redirection); for edits, all edits in this session.
- Outside the working directory everything asks, reading included, in
  every mode.
- A request that cannot be shown (no host, no terminal) is refused.
- **Modes** (`session/set_mode`): `ask` — as in the table; `auto` — edits
  and commands inside the working directory without asking; `read` — no
  edits and no commands at all, for questions about code. In `read` the
  model is offered only the tools that look: offered `run`, a model
  tries it anyway, one refusal at a time.

## 7. In ttrcode

- **An Agent pane** in the dock areas like any other (ttrcode/DESIGN.md
  section 4.1): the mode, Stop and New at the top, then one terminal
  grid with the conversation and, under it, the request being typed.
  The grid is a `tt::TermPane` with no pty (`output_only`) that
  `ta::Renderer` writes into (section 8) through a `tl::Prompt`, which
  draws the input under the conversation and takes it away while more
  comes (tl/DESIGN.md section 7.1): the controls are Motif, the
  conversation and what is typed are text in cells, in one fixed-width
  font. A question goes over the input, its answers numbered; a digit
  answers. Enter sends, Shift+Enter is a new line, Up and Down bring
  back earlier requests, Esc cancels the turn. The pane starts `ttra`
  when it is first used.
- **Reading** (`fs/read_text_file`) answers from the open `te::Document`
  if there is one, so the model sees what the user sees, saved or not.
- **Writing** (`fs/write_text_file`) replaces the hunks of a line diff
  (tv) between the file's document and the new text, in one undo group: Ctrl+Z takes the agent's edit
  back. A file that is not open is opened first, in a tab behind the one
  in front, so that every change can be reviewed. The document is then
  saved: the agent's next command (a build) must see what it wrote, and
  the text it changed was the editor's anyway, unsaved changes included.
- **Review.** A document the agent writes keeps `base`, its text
  without the agent's changes, until they are all accepted or reverted;
  the changes are the hunks of a line diff (tv, through `te/diff.h`) from
  `base` to the text, recomputed when the text changes, and are marked
  in the gutter's last cell (added green, changed blue, taken out red).
  The user's own edits must not become the agent's, nor be lost to
  Revert: the document also keeps `last`, the text as the agent (or a
  review) left it, and an edit since then that lies outside every hunk
  of `base` -> `last` is made to `base` as well; one inside a hunk joins
  it. Undoing the agent's edit makes the text `base` again and the
  review ends. Accepting a hunk copies it into `base`; reverting copies
  `base`'s lines back into the text, as an undo step, and saves a
  document that had no unsaved changes, as the agent's write did. F8
  and Shift+F8 walk the hunks of every document, Ctrl+Shift+Enter and
  Ctrl+Shift+Backspace accept and revert the one at the caret, and the
  pane counts them and has Next, Accept All and Revert All.
- **Commands** (`terminal/create`) each run on a pty of their own in the
  Agent Commands pane (`tt::TermPane`): visible while they run, with a
  real exit status; the newest one is shown, and one the agent has
  released stays until the next. `terminal/kill` and Stop hang them up.
  Pagers are off (`PAGER=cat`, `GIT_PAGER=cat`). The user's own terminal
  and its shell are never typed into.
- **The build** is a tool of ttrcode's (section 4, `build`, kind
  `execute`): the agent's build is the user's F7, in the Build pane,
  with the same command, directory and saving. Its answer, when the
  build ends, is how it ended, the command, and the errors and warnings
  the Build pane found as `path:line:column: message` (60 at most); if
  it failed with none, the last 30 lines of output. A build already
  running is waited for and then started again; Stop stops the build
  too.
- **The debugger** is two tools of ttrcode's (`src/ttrcode/debugtool.cpp`).
  `debug` (kind `execute`) takes an action, `start`, `continue`,
  `step`, `step_into`, `step_out` or `stop`, that is the user's F5,
  Ctrl+Shift+F5, F10, F11, Shift+F11 or Shift+F5, run in the same
  windows; breakpoints of its own (`file:line`, relative to the
  workspace, or a function) go into td's session only, beside the
  user's; a program and arguments replace Debug > Settings'. Its answer
  is the status line's words (the breakpoint, the signal, the exit
  code), the call stack (16 frames), the variables of the frame shown
  (40) and the Program pane's text since the run began (its last 40
  lines). td runs the program inside an event loop of its own, so the
  run does not start inside the read callback, nor from a timeout (Xt
  destroys widgets at once outside an event, and the layout change is
  written for inside one, as F5 is): ttrcode sends itself a
  ClientMessage and runs it from the handler. One that has not stopped after `timeout` seconds (20) is
  interrupted, as Debug > Break does, and so is one the user stops.
  `debug_eval` (kind `read`) is QuickWatch: an expression in a frame,
  its value and type, and 32 members or elements.
- **Text.** The conversation is UTF-8 in tl's cells, drawn by TwGrid
  with its fallback fonts. ttrcode's Motif widgets draw iso8859-1 fonts
  with no locale set, so what they show (the question, the buttons, the
  request box) is Latin-1: what Latin-1 has stays, typographic
  punctuation becomes ASCII, the rest `?`.
- **Following.** A tool call's `locations` move the editor to the file
  and line being read or changed (opening it if needed; directories and
  searches are not followed), and after a write to the first hunk; a
  setting, off by default.
- **Context.** The prompt carries the file in front as a
  `resource_link`, and its selection, if any, as a `resource` with the
  text and `file:///path#L3-L9`; ttra gives the model "[Lines 3-9 of
  /path:]" and the text.
- **Settings** are ttrcode's own (Settings > Agent: the program, the
  endpoint and the model, passed as `TTRA_ENDPOINT` and `TTRA_MODEL`,
  and the starting mode); ttra's settings file is left alone.

What ttrcode has that other editors lack, the build and the debugger,
the model gets as the tools above.

## 8. In a terminal, and in ttrc and ttre

- **One renderer** (`ta::Renderer`, `ta/render.h`) turns the
  conversation into text for a terminal: the user's words, the answer as
  it streams, tool calls, diffs, questions, notices. It takes the
  events `ta::ClientHandler` gets (`ToolCallInfo` and all), writes UTF-8
  with ANSI colours (16 of them, so the terminal's palette decides) or
  plain text, and knows no width: the terminal wraps and, in tl,
  reflows. Of Markdown it does what reads well in a terminal while the
  text streams: a ```` ``` ```` line is dim and what follows it is code
  until the next; `#` lines are bold; `**bold**` and `` `code` `` lose
  their marks and keep their meaning. A tool call is a line, `* title`,
  its star coloured by kind; an edit's diff follows it once (tv's
  unified diff, two lines of context, 40 changed lines at most); a
  failure is a red `!` line. No full-screen interface: the terminal's
  own scrollback, selection and logging keep working, and so does a
  telnet session to IRIX.
- **Where it is used.** In ttrcode, the protocol's events go to it
  through `ta::Client` (section 7). `ttra` on a terminal is its own
  host and needs no protocol for that: the agent loop in the same
  process (`ta::AgentHost`) makes the same events, a `ToolCallInfo`
  from each call and its `Prepared`, and hands them to the renderer;
  no JSON, no second process, no thread. It reads prompts from the
  terminal, asks its permission questions there, and uses its own
  tools. `ttra --acp` is the protocol.
- ttrc and ttre draw with tu and have one loop over file descriptors;
  `ta::Client` gives them the descriptor and the same calls ttrcode
  gets. What each does with an agent is its own design.

## 9. The library

| File | Holds |
|---|---|
| `ta/json.h` | a reader (a tree of values, any size, `\uXXXX` decoded) and a writer |
| `ta/http.h` | HTTP/1.1 over the transport: POST and GET, chunked bodies, lines of an event stream |
| `ta/provider.h` | `Provider`, and the OpenAI chat implementation |
| `ta/message.h`, `ta/transcript.h` | the messages; their file, compaction |
| `ta/tools.h` | `Tool`, the registry, the six tools |
| `ta/agent.h` | the loop: prompt, stream, tool calls, results, again |
| `ta/rpc.h` | JSON-RPC lines both ways: requests, answers, notifications |
| `ta/client.h` | the host's side: spawn, descriptor, callbacks |
| `ta/render.h` | the conversation as terminal text (section 8) |

Each has tests under `ta/test/`. The provider's tests run against a
recorded stream, so they need no server; `ttra`'s run it against a small
fake server and a scripted host.

**From ddsh, and not:**

| ddsh | ta |
|---|---|
| HTTP client, chunked bodies, event lines | the same logic, on a transport interface |
| tool registry, schema built from it | the same |
| compaction from the server's token count | the same; the history stays on disk |
| jsmn with fixed token arrays, 8 KB lines, 4 tool calls, 128 messages | no fixed limits |
| tool calls and results stored as plain text | stored as the API has them |
| one global context, output straight to the tty | sessions; all output through the protocol |
| a model grades each call; a failed grading allows it | rules, and the user's answer |
| the shell tool is dash's own `evalstring` | `/bin/sh -c` on a pipe, or the host's terminal |
| C99 | C++98 |

## 10. Settings

`ttra` owns its settings, as every ttr program does:
`~/.config/ttra/settings` (or under `$XDG_CONFIG_HOME`), "name: value"
lines.

| Name | Default | |
|---|---|---|
| `endpoint` | `http://127.0.0.1:8000/v1` | the server |
| `model` | the server's first | |
| `apiKey` | none | sent as a bearer token if set; the file is made mode 0600 |
| `contextSize` | from `/props` | tokens |
| `mode` | `ask` | section 6 |
| `commandTimeout` | `120` | seconds |
| `temperature`, `topP`, `topK`, `minP` | not sent | sampling |
| `reasoningEffort` | not sent | `reasoning_effort` |
| `sendThinking` | `true` | section 2 |

`model.NAME.key` sets one of the last six for the model NAME alone (case
does not matter; NAME may have dots and slashes). With no `model` set,
NAME is matched against the server's first model.

A host shows and edits them through its own settings pages; ttrcode gets
an Agent page.

## 11. Milestones

1. **The wire.** Done: `ta/json`, `ta/http`, the provider; one prompt
   sent and the stream printed, on Linux and on IRIX, against LM Studio.
   radiance and llama-server are still to be tried.
2. **ttra in a terminal.** Done: the transcript, the six tools on plain
   files, the loop, permissions asked on the terminal, sessions on disk,
   compaction.
3. **The protocol.** Done: `ta/rpc`, `ttra --acp` (`ta/acp`),
   `ta::Client`, and a scripted host that runs the real ttra against a
   model played by a small HTTP server (`ta/test/test_acp.cpp`).
4. **ttrcode.** Done: the Agent pane, reading and writing through
   documents with undo, commands in Agent Commands, Settings > Agent
   (`src/ttrcode/agent.cpp`). Tried against LM Studio in Xephyr.
5. **Review.** Done: marked hunks with accept and revert (`te/diff.h`
   and `src/ttrcode/agent.cpp`), following, the selection sent with the
   prompt. Tried against LM Studio in Xephyr.
6. **More tools.** Host tools through the protocol and ttrcode's
   `build`: done (sections 4 and 7). Tried against LM Studio in Xephyr:
   build, fix, build again until clean. The debugger's `debug` and
   `debug_eval`: done (section 7).

## 12. Open

- What radiance's `/props` returns has not been read; the context size
  may need its setting there. (LM Studio has no `/props`, it answers it
  with status 200 and an error; its sizes are in `/api/v0/models`, which
  ta reads second.)
- Whether `write` through the host should replace only the changed lines
  (a diff in ttrcode) or ttra should send edits as ranges. ACP's
  `fs/write_text_file` carries the whole text, so the first is assumed.
