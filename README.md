# b1code

A terminal UI for coding agents (Codex, Claude, OpenCode), written in
[Blood](https://github.com/anomalyco/blood).

Lineage: [T3 Code](https://github.com/pingdotgg/t3code) →
[t1code](https://github.com/maria-rcks/t1code) →
[r1code](https://github.com/maria-rcks/r1code) (Rust) → b1code. MIT, see [LICENSE](LICENSE).

> Early. Blood is pre-alpha, and b1code has only been built on Windows x86-64.

## Requirements

- Blood 0.0.28
- Clang 16+ and Visual Studio Build Tools with the Windows SDK
- At least one of the `codex`, `claude` or `opencode` CLIs as a `.exe`, or use the offline mock

## Build and run

```powershell
blood build app.main -o ./b1code.exe
./b1code.exe
```

**Prompts go to the installed agent CLI, and the default runtime mode is full access:** the agent
can run commands and change files without asking. Set `B1CODE_MOCK=1` to stay offline.

In approval-required mode (`/runtime approval-required`, or "Switch runtime mode" in the Ctrl+K
palette) Claude and Codex ask first: `y` allows one action, `n` or Esc denies it. Codex runs allowed
actions in its workspace sandbox, so writes outside the project and network access still fail. Tools
of MCP servers follow the CLI's own settings. OpenCode cannot ask, so its turns fail in this mode.

| Variable | Effect |
|---|---|
| `B1CODE_MOCK=1` | Use the offline mock instead of real CLIs |
| `B1CODE_HEADLESS=1` | Print one turn without the UI |
| `B1CODE_FOLLOW_UP=…` | Headless: send this second prompt in the same thread |
| `B1CODE_DUMP=1` | Print one frame using the mock |

## Test

```powershell
blood check
blood test <package>
```

## Saved data

Projects and threads are saved in `events.jsonl` in `~/.b1` (on Linux `~/.local/share/b1code`, or
`$XDG_DATA_HOME/b1code`). Set `B1CODE_HOME` to use another folder. If the file is damaged, b1code keeps a
copy named `events.jsonl.corrupt-<time>` and loads what it can read. `B1CODE_MOCK`, `B1CODE_DUMP` and
`B1CODE_HEADLESS` runs neither read nor write it.

## Terminal drawer

Ctrl+J opens a drawer that runs one command line at a time in `cmd.exe` (Windows only), starting in
the thread's project directory. `cd` lasts between commands; `set` does not. Up, Down, PageUp,
PageDown, Home and End scroll. Ctrl+C stops the running command and its child processes.

It is not a full terminal: interactive programs (editors, REPLs, password prompts, pagers) are not
supported. They get no input.

## Not done yet

- OpenCode has not been run against a real CLI
- Over SSH, without kitty keyboard protocol support, chords can lose modifiers: Shift+Enter and
  Ctrl+Shift+M act as Enter and submit the draft

## Provider logins

At startup b1code reads `claude auth status` and Codex `account/read` and shows the plan next to the provider, e.g. `Claude Pro`. Only the login state and plan name are kept. Only providers whose CLI is installed are offered. Codex models come from the account (`model/list`); the Claude list is typed into `provider/provider.blood`.

`B1CODE_RUNTIME=approval-required` applies to headless mode (`B1CODE_HEADLESS=1`).
