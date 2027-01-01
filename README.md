# b1code

**Run Codex, Claude and OpenCode from one terminal UI, with threads that survive a restart.** For
developers who use more than one coding-agent CLI and want their conversations in one place.

b1code is a rewrite of [t1code](https://github.com/maria-rcks/t1code) in
[Blood](https://github.com/anomalyco/blood), at an early stage. It starts the agent CLIs you already
have installed and logged in, and streams their output into threads grouped by project directory. In approval-required mode, a Claude or Codex action that needs approval
runs only after you press `y`.

![A Claude reply streaming into b1code](docs/media/streaming-reply.gif)

## Quickstart

You need Windows x86-64, plus:

- Blood 0.0.28
- The tools [Blood requires on Windows](https://github.com/anomalyco/blood/blob/v0.0.28/docs/windows-bootstrap.md):
  Clang 16 or newer with `lld-link.exe`, and Visual Studio Build Tools with the C++ desktop workload
  and a Windows 10 or 11 SDK. Tested here with Clang 23.1.7 and SDK 10.0.22621.0.
- For real turns: `codex`, `claude` or `opencode` installed as an `.exe`. An npm `.cmd` shim is not detected.

Build it, then try the offline mock, which starts no agent CLI (PowerShell):

```powershell
git clone https://github.com/syedukkashah/b1code.git
cd b1code
blood build app.main -o ./b1code.exe
$env:B1CODE_MOCK = "1"
./b1code.exe
```

Type a prompt and press Enter. Quit with Ctrl+C twice (if you have a draft, the first press only clears it).

> [!WARNING]
> **The default runtime mode is full access:** prompts go to the installed agent CLI, which can run
> commands and change files without asking. To be asked first, enter `/runtime approval-required`
> before your first prompt, or pick "Switch runtime mode" in the Ctrl+K palette.

To use your real CLIs, start b1code in the project you want to work on:

```powershell
$b1code = "$PWD/b1code.exe"
Remove-Item Env:B1CODE_MOCK
cd C:\path\to\your\project
& $b1code
```

## Features

- **Threads and projects.** Rename, archive, delete or mark unread from the right-click menu (`M` or
  `Del` in the sidebar). Select several threads with Ctrl+click, Shift+click, Shift+Up/Down or Space.
  Add a folder with `/project add <path>`, or clone one with `/clone <url|owner/repo> [folder]`.
- **Turns.** Several threads can run at once. Stop one with the stop button, Esc or `/stop`. A prompt
  sent during a turn waits for it. Drafts survive a restart.
- **Composer.** `@` completes files and folders of the project. Alt+V attaches a clipboard image, and so
  does pasting an image file's path. Codex and Claude accept images (8 per message, 10 MB each).
- **Mouse.** Click, scroll and right-click. To select text, most terminals need Shift held;
  `B1CODE_MOUSE=0` turns mouse capture off.
- **Code blocks** are highlighted for Python, JavaScript, TypeScript, Rust, Go, JSON, shell, TOML, YAML
  and Blood.
- **Providers** (sidebar, or `/settings`): turn a provider on or off, set its CLI path and config folder,
  add model ids, and pick effort and similar options. Add several named setups per provider, each with
  its own config folder and login.
- **Keybindings and connections views**: edit shortcuts (saved in `keybindings.json`), open that file in
  your editor, and manage server connections.
- **Project scripts**: save commands per project in the Scripts view, and run them in the terminal from
  there, from the command palette (Ctrl+K), or with a key bound to `script.<id>.run`. One can be marked to run in each
  new worktree. b1code never runs a script that a repository declares.
- **Open in Editor and Open Folder** for threads and projects, from the sidebar menu or the palette.
- **Settings, themes, archive and diagnostics** views, as in t1code. Replies appear when complete
  unless you turn on assistant streaming in Settings, which is t1code's default too.
- **Branches and worktrees** (under the composer): pick a branch, or start a thread in its own `git`
  worktree. Removing a worktree asks first, refuses with uncommitted or untracked files, keeps the branch,
  and deletes git-ignored files such as `.env`. Not available on a server connection.
- **Git actions** (the `git` button in the header, or "Git actions" in the palette): commit, push, pull
  and pull requests. Pushes are never forced and pulls only fast-forward. `/publish owner/repo` makes the
  repository on GitHub, GitLab, Azure DevOps or Bitbucket. Needs the host's own CLI, such as `gh`.
- **During a turn:** a collapsible tool log, answering the agent's questions, proposed plans with a plan
  panel, and formatted replies with tables and a copy button on code blocks. On Windows, if Codex's
  sandbox needs setup, accept the admin prompt it raises, or approved commands are reported as blocked.
- **Diff view** (`/diff` or Ctrl+D): what the thread or one turn changed, unified or split, with
  highlighted hunks.
- **T3 Code server** (`/connect`): use a server's projects and threads, stream turns, answer approvals and
  interrupt. `/disconnect` returns to local mode. Tested against t1code's server.

## What It Guarantees

- **Approvals fail closed** — in approval-required mode, `y` allows one action; `n`, Esc or quitting
  denies it. `y` is ignored until the end of the request has been on screen and the keyboard has
  rested for 0.4 s, so typing ahead approves nothing. Requests b1code cannot show are refused.
- **Shell commands and edits ask first in approval-required mode** — b1code adds `ask` rules for Claude's
  shell and file-editing tools, which win over your own allow rules, and starts Codex with the `untrusted` policy, which
  asks for every file change and every command Codex does not know to be a plain read.
- **Follow-ups continue the same agent session** — the provider's session ID is saved with the thread
  and passed back on the next prompt, also after a restart, as long as you stay on the same provider.
  If the CLI cannot resume it, the turn fails with an error and your next prompt starts a new session.
- **Damaged history is copied before repair** — b1code keeps the original as
  `events.jsonl.corrupt-<time>` and loads the lines it can read. If the copy fails, the file is left as it is.
- **Prompts never pass through a shell** — only `.exe` and `.com` programs are started, never `.cmd` shims.

![The approval prompt, waiting on a `mkdir` command](docs/media/approval-prompt.png)

## Scope and Non-Goals

> [!IMPORTANT]
> Blood is pre-alpha. b1code is made for Windows x86-64. OpenCode support has not been run against a
> real CLI.

- **Linux is not tested on the current code.** An earlier version, without the features added since
  (mouse, projects, images, settings, server connection), built on Ubuntu 24.04 with Clang 16.0.6 and
  passed its tests. Real agent CLIs have never been tried on Linux, and macOS has not been tried at all.
- **Approval mode is not a full sandbox.** Codex runs allowed actions in its workspace sandbox, so
  writes outside the project and network access still fail; b1code adds no sandbox for Claude. Tools of
  MCP servers follow the CLI's own settings. OpenCode cannot ask, so its turns fail in this mode.
- **It does not yet match t1code.** Missing: images shown inside the terminal (the preview opens the
  system's image viewer instead), and `git` actions on a server connection. This list may not be complete.
- **Git actions start at once.** As in t1code's terminal app, choosing Commit, Push or Create PR asks
  nothing first. Commit stages every change that is not ignored, and sends the diff to Codex for the
  message. GitLab, Azure DevOps and Bitbucket have not been tried against the real services.
- **Diffs need a `git` repository.** b1code snapshots the tree before and after each turn into
  `snapshots/` in the data folder, including untracked files that are not ignored. Your index, branches
  and stash are left alone. A running turn shows its changes when it ends. Snapshots are never deleted.
- **A server connection does less than local mode.** No images, provider questions, adding or archiving
  projects, `@` completion, terminal drawer or IPv6. The model list is b1code's own.
- **Server tokens are stored unencrypted** in `connections.json`. b1code warns before sending one over
  plain `ws://` to another machine. `wss://` uses Blood's TLS, which is unaudited and has not been tried.
- **Deleting hides, it does not erase.** A deleted thread's text stays in `events.jsonl` and its images
  stay in the data folder.
- **Some inherited commands do nothing yet.** The `/` menu lists `/help`, `/thread`, `/interaction`,
  `/implement-plan`, `/approve` and `/answer`, which are sent to the agent as
  ordinary prompts, and so is a misspelled `/runtime` value. `/plan` changes the label only and is not
  passed to the CLI.
- **Some symbols and emoji are lost on input** in terminals that send text as plain UTF-8
  (Alacritty-based ones, for example): typed or pasted `✓`, `€`, `→` and emoji vanish. Blood's
  `terminal` library drops them.
- **Over SSH, chords can lose modifiers** without kitty keyboard protocol support: Shift+Enter and
  Ctrl+Shift+M act as Enter and submit the draft.

## How It Works

```text
prompt -> provider adapter -> agent CLI (child process) -> JSON lines -> events -> UI + events.jsonl
```

| Mode | Codex | Claude | OpenCode |
|---|---|---|---|
| full-access | `codex exec --json` | `claude -p` | `opencode run --format json` |
| approval-required | `codex app-server` | `claude -p` with a stdio permission prompt | turn fails |

```text
app/            UI, keyboard, event loop, saved data, terminal drawer
backend/        CLI adapters, approvals, login detection
orchestration/  event-sourced projects and threads, offline mock replies
input/          keybindings, slash commands, data paths
present/        theme, markdown, layout
provider/       provider kinds, runtime modes, model lists
```

## Reference

### Environment variables

| Variable | Effect |
|---|---|
| `B1CODE_MOCK=1` | Use the offline mock instead of real CLIs |
| `B1CODE_HOME=<dir>` | Save data in this folder |
| `B1CODE_MOUSE=0` | Leave the mouse to the terminal |
| `B1CODE_DUMP=1` | Print one 120x40 frame using the mock |
| `B1CODE_HEADLESS=1` | Print one turn without the UI. **Uses the real CLI, with full access, unless you change it below or set `B1CODE_MOCK=1`** |
| `B1CODE_PROMPT=…` | Headless and dump: the prompt |
| `B1CODE_FOLLOW_UP=…` | Headless: send this second prompt in the same thread |
| `B1CODE_PROVIDER=…`, `B1CODE_MODEL=…` | Headless: provider (`codex`, `claude`, `opencode`) and model |
| `B1CODE_RUNTIME=approval-required` | Headless: nobody can answer, so every approval request is denied |

### Saved data

Projects and threads are saved as plain JSON lines in `events.jsonl` in `~/.b1` (on Linux
`~/.local/share/b1code`, or `$XDG_DATA_HOME/b1code`). `B1CODE_MOCK`, `B1CODE_DUMP` and
`B1CODE_HEADLESS` runs neither read nor write it. Several instances can share the file, but do not see
each other's changes until they restart. The same folder holds `settings.json`, `connections.json` and
attached images. If the data folder cannot be used, b1code starts empty and
says that the session is not saved.

### Provider logins and models

At startup b1code reads `claude auth status` and Codex `account/read`, and shows the plan next to the
provider, e.g. `Claude Pro`. It keeps only the login state and plan name. When at least one CLI is
installed, only installed providers are offered; with none, Codex and Claude answer from the offline
mock. Codex models come from your account (`model/list`); the Claude list is typed into
[`provider/provider.blood`](provider/provider.blood). For OpenCode, the model choice is not passed on.

### Terminal drawer

Ctrl+J opens a drawer with a real shell on a pseudo-terminal (`%ComSpec%` on Windows, `$SHELL` elsewhere)
in the thread's folder, so interactive programs, colours and resize work. Shells belong to their thread
and survive closing the drawer. Ctrl+N opens another, Ctrl+D splits (up to four panes), Ctrl+W closes.
Shift+PageUp and PageDown scroll back up to 5000 rows. Ctrl+C goes to the running program.

Output is not kept across restarts of b1code, and text is not rewrapped when a pane changes width. The
shells and their child processes end when b1code does (checked on Windows).

## Development

```powershell
blood check
blood test <package>   # app, backend, input, orchestration, present or provider
```

- [PORTING.md](PORTING.md): package layout, porting rules and Blood traps
- [AGENTS.md](AGENTS.md): instructions for coding agents
- Internals: [approvals](backend/approvals.blood), [saved data](app/persist.blood),
  [event loop](app/run.blood), [keybindings](input/keybindings.blood)

## Lineage and License

b1code rewrites [t1code](https://github.com/maria-rcks/t1code), the terminal version of
[T3 Code](https://github.com/pingdotgg/t3code), in Blood. Its code is ported from
[r1code](https://github.com/maria-rcks/r1code), maria-rcks's Rust rewrite of t1code. MIT,
Copyright (c) 2026 T3 Tools Inc.; see [LICENSE](LICENSE).
