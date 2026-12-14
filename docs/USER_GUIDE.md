# Shiori User Guide

Shiori is a local-first command-line scratchpad and task tracker. It stores notes and todos as ordinary Markdown files in a directory you control.

This guide covers installation, configuration, every current workflow, and the on-disk formats. For the project overview and build status, see the [README](../README.md). Existing users moving from 0.1.0 should read the [upgrade guide](UPGRADING.md) before running 0.2.0 against their workspace.

## Contents

- [Installation](#installation)
- [Initialization and configuration](#initialization-and-configuration)
  - [Command aliases](#command-aliases)
  - [Configuration file syntax](#configuration-file-syntax)
- [Hooks and automation](#hooks-and-automation)
- [Command overview](#command-overview)
- [Managing notes](#managing-notes)
- [Capture sessions](#capture-sessions)
- [Organizing notes with topics](#organizing-notes-with-topics)
- [Finding notes and todos by tag](#finding-notes-and-todos-by-tag)
- [Managing todos](#managing-todos)
- [Daily dashboard](#daily-dashboard)
- [PowerShell completion](#powershell-completion)
- [Interactive console](#interactive-console)
- [Debugging](#debugging)
- [Version information](#version-information)
- [Migrating an existing notes file](#migrating-an-existing-notes-file)
- [Data storage and safety](#data-storage-and-safety)
- [Using Shiori with Obsidian](#using-shiori-with-obsidian)

## Installation

### Download the standalone executable

Download `shiori-0.2.0-windows-x64.zip` and
`shiori-0.2.0-windows-x64.zip.sha256` from the
[0.2.0 release](https://github.com/lycis/shiori/releases/tag/0.2.0).

Verify the archive in PowerShell:

```powershell
(Get-FileHash .\shiori-0.2.0-windows-x64.zip -Algorithm SHA256).Hash.ToLower()
Get-Content .\shiori-0.2.0-windows-x64.zip.sha256
```

The hashes must match. Extract the archive, then verify the executable:

```console
.\shiori.exe version
```

The release executable statically links the C runtime. It does not require a separate Visual C++ Redistributable or third-party DLLs; it only uses DLLs provided by Windows.

Development builds from successful GitHub Actions runs also publish a
`shiori-windows-x64` artifact. Those builds track `main`; use the versioned
release archive for normal installation.

### Build from source

You need:

- a C23-capable compiler
- GNU Make
- currently, a Windows development environment with Clang

Build a debug executable:

```console
make
```

Build an optimized release executable:

```console
make release
```

Remove build output:

```console
make clean
```

### Put Shiori on your PATH

You can run `shiori.exe` directly from the project directory or copy it to a directory on your user `PATH`, such as:

```text
C:\Tools\shiori\
```

After adding that directory to `PATH`, this should work from any terminal:

```console
shiori help
```

## Initialization and configuration

Initialize Shiori in the current directory:

```console
shiori init
```

This creates a `.shiori` file similar to:

```text
# Initialized: ...
version: 1
base_dir: C:\path\to\your\notes
color: true
storage:
  notes: NOTES.md
  todo: TODOS.md
```

By default, `base_dir` is the directory where you ran `shiori init`. Shiori stores `NOTES.md` and `TODOS.md` there. The `color` setting defaults to `true` when it is omitted, so existing configurations keep colored interactive output.

`storage.notes` and `storage.todo` may independently name files below
`base_dir`, including files in an existing relative subdirectory. Absolute
paths, empty values, `.` or `..` components, duplicate paths, and conflicts
with Shiori's `.tmp` and `.bak` rewrite files are rejected. On Windows, path
comparison is case-insensitive. The extension is not restricted, although the
files contain Markdown regardless of their names. Existing configurations that
omit these settings continue to use `NOTES.md` and `TODOS.md`. The legacy
top-level keys `notes_filename` and `todo_filename` remain accepted, but must
not be combined with their corresponding nested keys. Shiori prints a
deprecation warning when either legacy key is loaded.

To intentionally recreate an existing local configuration:

```console
shiori init --reinit
```

Show the loaded configuration:

```console
shiori config show
```

Shiori searches for `.shiori` in this order:

1. the current working directory
2. the user's home directory

A project-specific configuration therefore takes precedence over a user-level fallback.

### Command aliases

The `aliases` map gives frequently used built-in commands shorter or more
memorable names:

```text
aliases:
  tasks: todo list
  done: todo list --done
  remember: 'add "Remember this"'
```

Command aliases are available on the 0.3.0 development trunk, not in the 0.2.0
release. Invoke an alias like any other top-level command. Arguments supplied at
invocation time are appended after the fixed arguments in its expansion.
For example, `shiori tasks --topic work` runs `shiori todo list --topic work`.
Alias expansions support
single- and double-quoted arguments and backslash escaping. Aliases may target
other aliases; recursive chains are rejected with the complete cycle path.

Built-in command names always take precedence and cannot be overridden by an
alias. An alias must ultimately resolve to a built-in command; external command
plugins are not supported. Alias values are command arguments, not shell code,
and are never evaluated by a command shell. `shiori config show` displays all
configured aliases.

Only the first word is expanded. Subcommand names and ordinary arguments are
not aliases. Each hop prepends its fixed arguments before the existing arguments.
An unknown final target reports `Unknown command`. Cycles and invalid expansions
do not execute a command or a hook. Hooks receive the expanded command and
arguments under the target command's normal [hook rules](HOOKS.md#hook-execution-model).

Aliases use the current-directory configuration or the home-directory fallback;
the files are not merged. Direct `init`, `help`, and `version` still work without
configuration. Invoking them through an alias requires valid configuration to
discover the alias. Put global options before the alias, as in
`shiori --no-color tasks`.

The configuration parser first decodes the scalar value. Alias tokenization then
splits that string at unquoted whitespace. Single or double quotes group text
into one argument and are removed. An unmatched quote fails when expanded.
A backslash escapes the next character, even inside single quotes. Two
backslashes produce one literal backslash; a final backslash remains literal.
For example, this adds the text `C:\Notes`:

```text
aliases:
  pathnote: 'add C:\\Notes'
```

Outer single quotes preserve both backslashes for alias tokenization. Outer
double quotes require another level of configuration escaping. Pipes, redirects,
variable expansion, and command substitution are not evaluated. Arguments
supplied by your shell retain their boundaries and UTF-8 text without reparsing.

The implementation applies these limits:

- At most 32 aliases per configuration.
- Names of at most 63 bytes, using the configuration key grammar.
- Decoded expansion strings of at most 2,047 bytes.
- At most 64 tokens in each expansion, including the target command.
- At most 64 arguments after the final command name, including fixed and supplied arguments.

Each alias must be a direct child of `aliases` with a non-empty string value.
Boolean, integer, whitespace-only, and nested-map values are rejected when
configuration is loaded. Duplicate names are configuration errors. Empty targets
after tokenization, malformed quoting, excessive token counts, and cycles fail
when expanded. To configure no aliases, omit the map rather than leaving a bare
`aliases:` line.

The interactive console includes configured aliases in top-level completion.
When an alias resolves to a built-in command group, its built-in subcommands are
also offered; for example, an alias for `todo` completes `todo` subcommands.
The generated PowerShell completion script does not offer configured aliases,
but you can still invoke them by typing their names.

### Configuration file syntax

The `.shiori` format is intentionally YAML-like, but it is not YAML. It supports
scalar `key: value` entries and nested maps. Nested keys are indented farther
than their parent; no particular indentation width is required, but siblings
must begin in the same column:

```text
hooks:
    after_command: hooks\after_command.bat
```

Indentation must use spaces, not tabs. Blank lines and lines whose first
non-space character is `#` are ignored. Inline comments are not supported, so
`#` in a value is preserved as text.

Keys begin with an ASCII letter or underscore and may then contain ASCII
letters, digits, underscores, and hyphens. A key without a value introduces a
non-empty nested map. Dots are not permitted in keys because Shiori internally
addresses nested values with paths such as `hooks.after_command`.

Values may be unquoted strings, signed base-10 integers, lowercase `true` or
`false`, single-quoted strings, or double-quoted strings. Use `''` for a single
quote inside a single-quoted string. Double-quoted strings recognize `\"`,
`\\`, `\n`, `\r`, and `\t`; other escapes are errors. Single quotes are often
the clearest choice for a quoted Windows path because backslashes remain
literal. Use `""` when an explicitly empty string is needed.

Duplicate keys, inconsistent indentation, empty maps, unknown Shiori settings,
and malformed quoted values are errors. YAML lists, flow maps, anchors, tags,
multiline scalars, and document directives are not supported. Quote a value if
it begins with syntax such as `[`, `{`, `|`, `>`, `&`, `*`, or `!` and is
intended as ordinary text.

## Hooks and automation

Shiori can run a local script after a command, making it possible to trigger backups, version-control workflows, notifications, or other personal automation.

Configure the current `after_command` hook in `.shiori` with a path relative to `base_dir`:

```text
version: 1
base_dir: C:\Users\you\Notes
hooks:
  after_command: hooks\after_command.bat
```

The hook runs synchronously after recognized commands and receives command information through environment variables. Hook scripts are executable code, so only configure scripts you trust.

`shiori config show` displays the configured hook path under `hooks`, or `(not configured)` when it is disabled.

See the dedicated **[Shiori Hooks Guide](HOOKS.md)** for the complete lifecycle, environment variables, platform support, examples, failure behavior, and current limitations.

## Command overview

```text
shiori [options] <command> [options] [subcommand] ...
```

### Global options

| Option | Description |
|---|---|
| `--debug` | Show debug and plumbing output. |
| `--no-color` | Disable ANSI color sequences. |

### Color output

Shiori colors output when the destination is an interactive terminal and color is enabled in `.shiori`:

```text
color: true
```

Set `color: false` to disable ANSI color sequences for commands that use that configuration. You can also disable color for an individual invocation:

```console
shiori --no-color today
```

Shiori honors the [`NO_COLOR`](https://no-color.org/) convention. A present, non-empty `NO_COLOR` environment variable disables color; an empty value is ignored. Output redirected to a file or pipe is always emitted without ANSI color sequences. Standard output and standard error are detected independently.

The precedence from strongest to weakest is:

1. `--no-color` or a non-empty `NO_COLOR`
2. output redirection
3. `color: false` in `.shiori`
4. colored interactive output by default

No-color output retains Unicode symbols and layout; it removes ANSI styling only.

### Commands

| Command | Description |
|---|---|
| `init` | Initialize a new `.shiori` configuration. |
| `add` | Add a note to today's section (short form of `note add`). |
| `note` | Add, inspect, retopic, and remove notes by ID. |
| `capture` | Start an interactive session for capturing notes and todos. |
| `topic` | Show notes and todos for a topic or list topic statistics. |
| `tag` | Find notes and todos containing all specified tags. |
| `todo` | Add, list, update, and remove todos. |
| `today` | Show notes and active todos in a daily dashboard. |
| `config` | Show the loaded configuration. |
| `console` | Start interactive console mode. |
| `util` | Run workspace migrations and generate shell completion. |
| `help` | Show command help. |
| `version` | Display version and build information. |

## Managing notes

Every new note receives a stable ID in `YYYYMMDD-NNNN` form. Shiori prints this ID after capture and displays it in the daily dashboard, topic views, and tag results. Use it with the note-management commands described below.

### Adding notes

Add a thought without opening an editor:

```console
shiori add remember to review the architecture diagram
```

`note add` is an equivalent, more explicit form:

```console
shiori note add remember to review the architecture diagram
```

If today's section already exists in `NOTES.md`, Shiori adds the note to that block. Otherwise it creates the section:

```markdown
# 2026-08-22
* remember to review the architecture diagram <!-- shiori:id=20260822-0001 -->
* investigate SQLite later, but probably do not need it <!-- shiori:id=20260822-0002 -->

# 2026-08-21
* rename the project <!-- shiori:id=20260821-0001 -->
```

Notes are stored as Markdown bullet points using `*`; the HTML comment holds Shiori's stable ID without affecting normal Markdown rendering.

Use `shiori add --help` for the built-in reference.

### Inspecting a note

Show a note's creation date, topic, tags, and text:

```console
shiori note show 20260822-0001
```

### Changing a note's topic

Assign a different topic while preserving the note's ID, text, tags, and date:

```console
shiori note retopic 20260822-0001 architecture
```

Remove its topic with the special value `none`:

```console
shiori note retopic 20260822-0001 none
```

### Removing a note

Remove a note from the active log by ID:

```console
shiori note remove 20260822-0001
```

Run `shiori note help` for the complete built-in note reference.

## Capture sessions

Use `capture` when you want to collect several thoughts without invoking Shiori separately for every item:

```console
shiori capture
```

Shiori opens a focused prompt. Enter an ordinary line to add it as a note, or begin the line with `!` to add it as a todo:

```text
~> summarize the customer interview
~> ! send the follow-up email
~> ! --due tomorrow prepare the proposal
~> /done
```

The session writes each item immediately. Todos accept the same `--due` or `-d` date option as `todo add`:

```text
~> ! -d 2026-08-20 publish the release notes
~> ! --due today verify the build
```

Due-date values may be `YYYY-MM-DD`, `today`, `yesterday`, or `tomorrow`.

### Capture notes under a topic

Assign every note in the session to one topic with `--topic` or `-t`:

```console
shiori capture --topic Rail4Climate
shiori capture -t Rail4Climate
```

The prompt shows the active topic:

```text
~Rail4Climate> discuss pilot scope
~Rail4Climate> collect stakeholder feedback
~Rail4Climate> ! --due tomorrow schedule the workshop
~Rail4Climate> /done
```

The session topic applies to both captured notes and todos. Todos also retain their entered text and optional due date.

End the session with any of:

```text
/done
/exit
/quit
```

Press Escape to cancel the capture session cleanly. Press Ctrl+C to interrupt Shiori immediately; the process restores the original terminal mode and exits with status `130`.

Blank lines are ignored, and an empty `!` todo is rejected without ending the session. Use `shiori capture --help` for the built-in reference.

## Organizing notes with topics

Assign one topic to a note with `--topic` or its `-t` shorthand:

```console
shiori add --topic Rail4Climate discuss pilot scope
shiori add -t Rail4Climate review the proposal
```

Shiori keeps the topic in the note as a metadata tag while showing the readable topic name in terminal views:

```markdown
# 2026-08-22
* discuss pilot scope #shiori/topic/Rail4Climate <!-- shiori:id=20260822-0001 -->
* review the proposal #shiori/topic/Rail4Climate <!-- shiori:id=20260822-0002 -->
```

Show all notes and todos assigned to a topic. Notes are grouped under their daily headings, and todos include their status and due date when present:

```console
shiori topic Rail4Climate
```

List every topic with its total usage and separate note and todo counts:

```console
shiori topic --list
shiori topic -l
```

The daily dashboard displays a note's topic beside its text. Topic names are currently single values without spaces.

Use `shiori topic --help` for the built-in reference.

## Finding notes and todos by tag

Tags are ordinary `#name` tokens in note or todo text. Unlike a topic, which is structured note metadata assigned with `--topic`, tags can be added freely and are shared by notes and todos.

Add tags as part of the captured text. Quote them in PowerShell because an unquoted `#` begins a comment:

```console
shiori add record the architecture decision "#decision" "#backend"
shiori todo add follow up with the team "#backend"
```

Search both `NOTES.md` and `TODOS.md` by writing tag names without the leading `#`:

```console
shiori tag backend
```

The result groups matching notes under their dates and then lists matching todos with status, ID, and due date when present. Todos of every status are included.

Specify multiple tags to require all of them:

```console
shiori tag decision backend
```

Matching uses complete tags, so searching for `work` does not match `#workshop`.

List every tag used by notes and todos:

```console
shiori tag --list
shiori tag -l
```

The list is sorted alphabetically and shows the total number of matching items,
with separate note and todo counts. Repeating the same tag within one note or todo
counts once for that item. Shiori's internal `#shiori/...` metadata is excluded.

Use `shiori tag --help` for the built-in reference. The `todo list --tag` filters remain useful when you only want todos and want to combine tags with todo status filters.

## Managing todos

Todos live in `TODOS.md`. Add one with:

```console
shiori todo add prepare release notes "#work"
shiori todo add --topic releases prepare release notes
```

Each todo receives a stable numeric ID, a creation date, and an initial status of open. Assign a topic with `--topic` or `-t`; topic names use the same encoding and display rules as note topics. Shiori prints the assigned ID after creation; use it for status changes, rewrites, and removal.

Quote tags when using PowerShell because an unquoted `#` starts a comment.

### Show one todo

Display the complete details of one todo by its stable ID:

```console
shiori todo show 1
```

The command prints stable, labeled fields for the ID, status, text, creation date,
due date, and tags. A todo without a due date or tags prints `none` for that field.
Tags are listed without the leading `#`. The command is read-only and returns a
nonzero exit code when the ID is missing, malformed, or unknown. Interactive output
uses the todo status icon and semantic colors; redirected output keeps the icons but
omits ANSI color sequences so it remains suitable for scripts.

### Todo priorities (0.3.0)

Todos optionally carry `high`, `medium`, or `low` priority. The default `none`
means no priority; it is distinct from `low`.

```console
shiori todo add --priority high --due tomorrow Ship release
shiori todo rewrite 0 -p medium
shiori todo rewrite 0 --priority none
shiori todo list --priority high --tag work --open
shiori todo list -p none
```

`-p` is the short form of `--priority`. Specify it only once per command.
Priority changes can be combined with text and due-date changes; omitting the
option preserves the existing priority. Priority filters combine with status,
tag, and date filters. Lists keep their existing file order.

Todo rows display `[high]`, `[medium]`, or `[low]` in list, today, topic, and tag
views. Detailed `todo show` output always includes `Priority`, including `none`.

In capture mode, enter `! --priority high --due tomorrow Ship release`.
Console and capture completion suggest priority options and values.

Storage uses an optional `#shiori/priority/high` (or `medium`/`low`) metadata tag
after the ID and creation metadata. No tag is written for `none`; todos without
one remain valid. Invalid or duplicate priority tags cause a read error so a
rewrite cannot silently lose priority metadata. Internal metadata is excluded
from ordinary tag queries.

### Due dates

Add an optional due date with `--due` or `-d`. The date may be an ISO date or one of `today`, `tomorrow`, and `yesterday`:

```console
shiori todo add --due 2026-08-20 prepare release notes
shiori todo add -d tomorrow verify the Windows artifact
```

`shiori todo list` shows the creation date for every task, its topic when assigned, and an additional due date for tasks that have one. `todo show` includes the topic in its detailed view.

### Change status

Use the task ID to move it through its lifecycle:

```console
shiori todo start 1
shiori todo done 1
shiori todo reopen 1
shiori todo cancel 1
shiori todo defer 1
```

- `start` moves a task to in progress.
- `done` marks a task as completed.
- `reopen` returns a task to open.
- `cancel` marks a task as cancelled.
- `defer` suspends a task until it is started, completed, reopened, or cancelled.

Every command may move a todo from any different status. Requesting the status a
todo already has is rejected without rewriting `TODOS.md`.

### List and filter

By default, the list contains open, in-progress, and deferred todos. Completed
and cancelled todos are hidden:

```console
shiori todo list
```

Filter by status:

```console
shiori todo list --open
shiori todo list --in-progress
shiori todo list --done
shiori todo list --cancelled
shiori todo list --deferred
shiori todo list --all
```

Explicit status switches replace the default selection. Multiple status switches combine.

Filter by tags contained in the todo text:

```console
shiori todo list --tag work
shiori todo list --tag work --tag urgent
shiori todo list --done --tag work
```

`--tag` may be repeated. A todo must contain every selected tag to match.

Filter by due date:

```console
shiori todo list --overdue
shiori todo list --due-today
shiori todo list --due-this-week
shiori todo list --no-due-date
```

`--overdue` means due before today, while `--due-today` matches today exactly.
`--due-this-week` uses a fixed Monday-through-Sunday calendar week, regardless of
the system locale. The four date switches are mutually exclusive. A selected date
filter is combined with status and every `--tag` filter using AND semantics; for
example, `todo list --done --overdue --tag work` shows completed, overdue todos
that contain `#work`. Without a date switch, todos are not filtered by due date.

### Rewrite and remove

Change a todo's text while preserving its ID, status, creation date, and due date:

```console
shiori todo rewrite 1 prepare final release notes
```

Set or change only the due date, change text and due date together, or remove the due date with `none`:

```console
shiori todo rewrite 1 --due tomorrow
shiori todo rewrite 1 prepare final release notes --due 2026-08-20
shiori todo rewrite 1 --due none
```

Permanently remove one todo:

```console
shiori todo remove 1
```

Remove all completed todos by first previewing the number affected and then confirming:

```console
shiori todo prune
shiori todo prune --force
```

By default, pruning preserves the IDs of remaining todos and the next ID counter.
Add `--renumber` to assign consecutive IDs starting at `0` in file order after
removing completed todos. The next added todo receives the next consecutive ID.
This also compacts IDs after individual removals, even when no completed todos
remain. Existing references to changed IDs will need updating.

```console
shiori todo prune --renumber
shiori todo prune --force --renumber
```

Without `--force`, this previews the number of removals and ID changes without
saving them. After saving, Shiori reports each changed ID.

Run `shiori todo --help` or `shiori todo list --help` for the built-in command reference.

## Daily dashboard

Show today's notes and current active todos in a styled terminal dashboard:

```console
shiori today
```

Select another day with an ISO date or relative selector:

```console
shiori today --date 2026-08-12
shiori today --date yesterday
shiori today --date tomorrow
shiori today --date today
```

The **Notes** section follows the selected date and displays assigned topics. Active todos are grouped relative to the selected dashboard date:

- **Overdue** contains unfinished todos due before the selected date.
- **Due Today** contains unfinished todos due on the selected date, or an “all clear” message when empty.
- **Deferred** contains suspended todos regardless of their due date.
- **In Progress** and **Open** contain the remaining active todos.

Completed and cancelled todos are not shown in the dashboard. Deferred todos do
not appear as due or overdue until moved to another status. Assigned todo topics
appear beside their task text in every dashboard section.

Use `shiori today --help` for the built-in reference.

## PowerShell completion

Shiori can generate native PowerShell completion from its command registry, including nested `note`, `todo`, and `util` subcommands.

Load completion for the current PowerShell session:

```powershell
shiori util completion powershell | Out-String | Invoke-Expression
```

Or write the generated script to a file that you can load from your PowerShell profile:

```powershell
shiori util completion powershell > shiori-completion.ps1
. .\shiori-completion.ps1
```

The alias `pwsh` is also accepted as the shell argument. The generated script is written to standard output.

The script completes built-in commands only. Configured
[command aliases](#command-aliases) work when typed but are not offered.

## Interactive console

Keep Shiori open while capturing several thoughts:

```console
shiori console
```

The interactive prompt accepts Shiori commands directly:

```text
shiori 🦊> add remember to fix the parser
shiori 🦊> config show
shiori 🦊> exit
```

Enter `exit` or `quit` to leave console mode.

Press Escape to cancel the console session cleanly. Press Ctrl+C to interrupt Shiori immediately; the process restores the original terminal mode and exits with status `130`.

As you type a command, Shiori displays matching suggestions in color. Press Tab to accept a single match; when several commands match, Tab expands the input to their longest shared prefix. Console completion includes built-in commands, configured aliases, and `exit` and `quit`.

Alias expansions use the [alias quoting rules](#command-aliases). The entered
console line still splits on spaces and tabs without quote grouping. Bare `exit`
and `quit` leave the console rather than invoking aliases with those names.

When several suggestions are visible, press Down to select the first suggestion or
Up to select the last. Continue with Up or Down to move through the list; selection
wraps at either end without changing the text you have edited. Press Tab or Enter to
accept the selected suggestion. Enter accepts the suggestion without running the
command, so press Enter again when you are ready to submit it. Typing, deleting, or
moving the cursor clears the selection. When no suggestions are visible, Up and Down
continue to navigate command history.

Capture mode uses the same UTF-8-aware input renderer and suggests its slash commands (`/done`, `/exit`, and `/quit`).

Input remains on one terminal row. When a command grows wider than the available space, Shiori scrolls the line horizontally to keep the editing cursor visible. `Home` reveals the beginning, `End` reveals the end, and the arrow keys move through the complete input rather than only the visible portion. Resizing the terminal recalculates the visible portion without changing the command.

Interactive input accepts at most 1,023 UTF-8 bytes. Once that limit is reached, additional characters are ignored while the existing command remains available for editing or submission.

## Debugging

Enable diagnostic output with the global `--debug` option:

```console
shiori --debug add something is behaving strangely
```

Debug output includes internal operations such as file lookup, heading detection, temporary-file handling, and backup replacement. It is intended for development and troubleshooting.

## Version information

```console
shiori version
```

The output includes Shiori's version, compiler, platform, architecture, and detected C standard:

```text
shiori 0.2.0
compiler: clang 22.1.8
platform: windows x86_64
c standard: C23
```

## Migrating an existing notes file

The current `NOTES.md` format is version 1. Older files without front matter or stable note IDs are treated as version 0 and produce a warning when read.

Upgrade the configured workspace with:

```console
shiori util migrate
```

Migration adds version front matter and assigns IDs to notes that do not already have one. Existing IDs, topics, text, dates, and ordering are preserved. The migration is idempotent, so running it again on an up-to-date file makes no further changes.

Review the retained `NOTES.md.bak` recovery copy after migration before removing it.

For backup steps, verification, failure recovery, and all compatibility changes
when moving from 0.1.0, see the [upgrade guide](UPGRADING.md).

## Data storage and safety

Shiori avoids proprietary storage. Markdown remains the source of truth.

### Notes

`NOTES.md` uses versioned front matter followed by chronological daily sections:

```markdown
---
version: 1
---

# 2026-08-22
* note <!-- shiori:id=20260822-0001 -->
* another note #shiori/topic/example <!-- shiori:id=20260822-0002 -->
```

The note ID combines the creation date with a per-day sequence. Topic metadata and IDs remain ordinary Markdown text, while the ID comment stays hidden in rendered output.

When changing `NOTES.md`, Shiori:

1. opens `NOTES.md`
2. writes a modified copy to `NOTES.md.tmp`
3. creates `NOTES.md.bak` from the previous complete file
4. replaces the source with the updated file
5. reads the result back and validates the expected note count

If replacement or validation fails, Shiori attempts to restore the original. After a successful change, `NOTES.md.bak` is deliberately retained as a recovery copy and replaced by the previous complete file on the next change.

Shiori-managed note files accept front matter, `# YYYY-MM-DD` headings, and `* ` note items. Operations that rewrite the complete file, such as `note retopic`, `note remove`, and migration, refuse unexpected content rather than silently discarding manually added Markdown.

### Todos

`TODOS.md` uses Markdown task-list syntax plus Shiori metadata tags:

```markdown
---
version: 1
last_id: 4
---

* [ ] prepare release notes #work #shiori/id/1 #shiori/created/2026-08-12 #shiori/due/2026-08-20
* [/] verify the Windows build #shiori/id/2 #shiori/created/2026-08-12 #shiori/due/2026-08-13
* [x] update screenshots #shiori/id/3 #shiori/created/2026-08-11
```

Checkbox markers represent open (`[ ]`), in progress (`[/]`), done (`[x]`),
cancelled (`[-]`), and deferred (`[>]`). Existing lowercase and uppercase done
markers remain accepted. The optional `#shiori/due/YYYY-MM-DD` tag stores a due
date. The front matter maintains the next stable ID. Todo rewrites also use
temporary and backup files, but unlike note rewrites they remove the backup after
a successful replacement.

## Using Shiori with Obsidian

Set `base_dir` to a directory inside your Obsidian vault:

```text
version: 1
base_dir: C:\Users\you\Documents\Obsidian\MyVault
```

Shiori maintains `NOTES.md` and `TODOS.md` inside that directory. Both are ordinary Markdown, so Obsidian requires no plugin or special integration.

---

Return to the [Shiori README](../README.md).

### Todo lifecycle dates

Starting a todo records its first known start date. Completing it records its
current completion date. These are local calendar dates in `YYYY-MM-DD` format,
independent of the creation and due dates.

| Command | Start date | Completion date |
|---|---|---|
| `todo add` | Unset | Unset |
| `todo start <id>` | Today if unset, otherwise preserved | Cleared |
| `todo done <id>` | Preserved, including unset | Today |
| `todo reopen <id>` | Preserved | Cleared |
| `todo cancel <id>` | Preserved | Cleared |
| `todo defer <id>` | Preserved | Cleared |
| `todo rewrite` | Preserved | Preserved |

Repeating the current status returns an error without changing the file or dates.
Completing directly without starting does not invent a start date. Completing
again after reopening records a new completion date. The fields summarize the
first start and current completion; they do not retain transition history.
Status commands accept exactly one ID. Explicit lifecycle dates are not supported.

`todo show` displays `Started:` and `Completed:`, using `none` for unknown dates.
`todo list` includes labeled lifecycle dates when present. Existing creation and
due date output and filtering retain their meaning.

The optional version 1 Markdown tags are `#shiori/started/YYYY-MM-DD` and
`#shiori/completed/YYYY-MM-DD`. Existing todos without these tags remain readable,
including in-progress and completed todos. Unknown dates are never backfilled.
Malformed or duplicate lifecycle dates, completion before a known start, and
completion dates on statuses other than DONE are rejected when reading storage.
Older Shiori binaries may discard these new tags when rewriting a todo file.

### Inline Markdown in notes and todos

Note and todo text is rendered with basic inline Markdown in lists, detail views,
the daily dashboard, topic and tag results, and todo confirmations. Use `*italic*`
or `_italic_`, `**bold**` or `__bold__`, and backticks for inline code. Bold and
italic can be nested. Backslash escapes keep punctuation literal, and unmatched
formatting markers remain visible.

Markdown links such as `[label](https://example.com)` display a colored label and
its destination. Bare HTTP and HTTPS URLs are colored too. Links do not launch a
browser. Tags such as `#work` and `#work/project` are highlighted within the text.
Headings and the command interface retain their existing formatting.

Rendering only changes terminal presentation. Stored Markdown remains unchanged.
With `--no-color`, `color: false`, `NO_COLOR`, or redirected output, text keeps its
original Markdown markers and contains no generated terminal styles.
