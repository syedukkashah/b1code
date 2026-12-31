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

| Variable | Effect |
|---|---|
| `B1CODE_MOCK=1` | Use the offline mock instead of real CLIs |
| `B1CODE_HEADLESS=1` | Print one turn without the UI |
| `B1CODE_DUMP=1` | Print one frame using the mock |

## Test

```powershell
blood check
blood test <package>
```

## Terminal drawer

Ctrl+J opens a drawer that runs one command line at a time in `cmd.exe` (Windows only), starting in
the thread's project directory. `cd` lasts between commands; `set` does not. Up, Down, PageUp,
PageDown, Home and End scroll. Ctrl+C stops the running command and its child processes.

It is not a full terminal: interactive programs (editors, REPLs, password prompts, pagers) are not
supported. They get no input.

## Not done yet

- Approval prompts
- Resuming a provider session between prompts
- Saving threads to disk
- Real `codex`, `claude` and `opencode` turns have not been tested
- Over SSH, without kitty keyboard protocol support, chords can lose modifiers: Shift+Enter and
  Ctrl+Shift+M act as Enter and submit the draft

## Provider logins

At startup b1code reads `claude auth status` and Codex `account/read` and shows the plan next to the provider, e.g. `Claude Pro`. Only the login state and plan name are kept. Only providers whose CLI is installed are offered. Codex models come from the account (`model/list`); the Claude list is typed into `provider/provider.blood`.

`B1CODE_RUNTIME=approval-required` applies to headless mode (`B1CODE_HEADLESS=1`).
