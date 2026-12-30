# Porting r1code to Blood

Source: r1code (https://github.com/maria-rcks/r1code), a Rust/ratatui terminal UI. Keep its
behavior, names and module boundaries. `provider/` is the finished example to copy.

## Layout

One workspace member per area, folder name = package name = namespace. A module is one
`<module>.blood` file with its tests in `<module>_tests.blood`.

| Package | r1code modules | Depends on |
|---|---|---|
| `provider` | provider (done) | |
| `orchestration` | orchestration/*, mock_provider | provider |
| `backend` | backend/{mod,claude,codex,opencode} | provider |
| `input` | keybindings, keyboard_behavior, slash_commands, composer_menu, composer_submit, connections, config, terminal_drawer | provider |
| `present` | theme, markdown, responsive_layout, work_entry_icons, thread_title, thread_selection, sidebar_projects, duration | provider |
| `app` (later) | app/*, backend/mock, main | all |

## Toolchain

```
$env:BLOOD_CACHE_DIR = 'D:\dev\blood-cache'
D:\dev\blood\bin\blood.exe check <package>
D:\dev\blood\bin\blood.exe test <package> --engine vm
```

Blood is pre-alpha and newer than any model's training data. Do not guess syntax: run
`blood guide`, `blood guide std`, `blood guide traps`, `blood guide list`, and `blood map`.
Compiler errors carry hints; follow them.

Traps already hit:
- An array literal is a fixed array unless annotated: `let xs: Vec<str> = ["a"]`.
- Lowercasing is `s.lower()`.
- `panic` is not a bare name. Make matches exhaustive instead.
- Every member needs at least one `.blood` file.

## Rules

- Port every `#[test]` of a module along with it.
- If Blood cannot express something, say so in a comment at that spot and in your report.
  Do not silently drop behavior.
- Edit only your own package folder. Do not run git.
