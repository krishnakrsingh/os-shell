# os-shell 🐚

> **Capstone Project #16 — Mini Linux Shell**  
> Operating Systems | B.Tech CSE | 2024–25

A **production-grade, pure C11 POSIX shell** built entirely on raw Linux system calls — no external libraries, no shortcuts. Implements a complete interactive REPL with pipes, I/O redirection, job control, and four showstopper OS-level upgrades: a live kernel resource profiler, a `setrlimit` sandbox, a direct `/proc` process-tree visualizer, and a viva-ready table-driven built-in registry.

---

## 👥 Team

| Name | Roll Number | Contribution |
|------|-------------|-------------|
| **Krishna Kumar Singh** | 2401410003 | Core shell architecture, parser, pipeline executor, job control, terminal line editor |
| **Shashank Kumar** | 2401410007 | Kernel resource profiler (`profiler.c`), `setrlimit` sandbox (`limit` built-in), CI/CD pipeline |
| **Gaurav** | 2401410049 | `/proc` process-tree visualizer (`proc_tree.c`), built-in registry, test suite & benchmarks |

---

## ✨ Features

### Core Shell
- **Interactive REPL** with color ANSI prompt (`user@os-shell:cwd$`)
- **Non-interactive mode** via `-c "<cmd>"` for scripting and testing
- **Tokenizer & Parser** supporting:
  - Single/double quotes and escape characters
  - Arbitrary chained pipes (`cmd1 | cmd2 | cmd3 | ...`)
  - I/O redirection (`<`, `>`, `>>`)
  - Background execution (`&`)
  - Strict syntax error validation (unclosed quotes, dangling pipes, missing redirect targets)
- **Pipeline Executor** using raw `pipe()`, `fork()`, `dup2()`, `execvp()`, `wait4()` — all unused FDs properly closed in both parent and child
- **Zero zombie processes** — `SIGCHLD` handler with `waitpid(-1, WNOHANG)` reaps all children
- **Signal safety** — `SIGINT` / `SIGTSTP` forwarded to child process groups; Ctrl+C / Ctrl+Z never kill the shell

### Built-in Commands
| Command | Description |
|---------|-------------|
| `cd [dir]` | Change directory (supports `~` and `-`) |
| `pwd` | Print working directory |
| `echo [args]` | Print arguments |
| `mkdir <dir>` | Create directory |
| `exit [code]` | Exit shell with optional code |
| `history` | Show command history |
| `jobs` | List background/stopped jobs |
| `fg [%n]` | Bring job to foreground |
| `bg [%n]` | Resume stopped job in background |
| `help` | Show all built-ins with descriptions |
| `profile on\|off` | Toggle live kernel profiler |
| `ptree [pid]` | Display `/proc` process tree |
| `limit --cpu <s> --mem <MB> <cmd>` | Run command in kernel sandbox |

### OS Upgrade 1 — Live Kernel Resource Profiler
After every foreground command, prints a dimmed one-line telemetry bar using `clock_gettime(CLOCK_MONOTONIC)` and `wait4()` with `struct rusage`:

```
[exit: 0 | wall: 4.2ms | user: 1.1ms | sys: 0.8ms | ctx: 3 | pf: 42]
```

Toggle with `profile on` / `profile off`. Disabled by default in non-interactive (`-c`) mode.

### OS Upgrade 2 — `setrlimit` Kernel Sandbox
```bash
limit --cpu 2 --mem 128 python3 my_script.py
```
Applies `setrlimit(RLIMIT_CPU, ...)` and `setrlimit(RLIMIT_AS, ...)` in the forked child **before** `execvp()`. The kernel delivers `SIGXCPU` (signal 24, exit 152) when CPU time is exceeded — no polling, no shell-side kill.

### OS Upgrade 3 — Direct `/proc` Process Tree
```bash
ptree        # tree rooted at the shell PID
ptree 1234   # tree rooted at any PID
```
Reads `/proc/[pid]/stat` and `/proc/[pid]/comm` directly in C (zero shelling out to `ps` or `pstree`) and renders an ASCII parent-child hierarchy:

```
1234 bash
├── 5678 os-shell
│   ├── 5679 cat
│   └── 5680 grep
└── 5681 vim
```

### OS Upgrade 4 — Table-Driven Built-in Registry
Built-ins are declared as a `static struct { const char *name; int (*fn)(char **); const char *help; }` array — adding a new built-in during a live viva takes exactly **5 lines**.

### Interactive Line Editor
Raw `termios` mode with:
- ↑ / ↓ arrow key history navigation
- Backspace / Delete
- Ctrl+C clears current line (doesn't exit)
- Tab completion for built-ins and files in the current directory

---

## 🏗️ Architecture

```
capstone-2/
├── Makefile
├── LICENSE
├── include/
│   └── shell.h          # All shared types, structs, extern declarations
└── src/
    ├── main.c           # REPL loop, signal init, -c mode, piped stdin
    ├── parser.c         # Tokenizer, quote/escape handling, syntax validation
    ├── executor.c       # Pipeline engine: pipe(), fork(), dup2(), execvp(), wait4()
    ├── builtins.c       # Table-driven built-in registry + all built-in implementations
    ├── jobs.c           # Job table, SIGCHLD handler, fg/bg, zero-zombie guarantee
    ├── profiler.c       # wall/user/sys time, ctx switches, page faults via rusage
    ├── proc_tree.c      # /proc reader, ASCII tree renderer for ptree built-in
    └── terminal.c       # Raw termios line editor, arrow history, tab completion
```

---

## 🚀 Build & Run

### Prerequisites
- Linux / WSL2 Ubuntu
- `gcc` ≥ 9 with C11 support (`-std=c11 -D_GNU_SOURCE`)
- No external libraries required

### Build

```bash
# Release build (optimized, -O2)
make

# Debug build (ASan + UBSan)
make debug
```

### Run

```bash
# Interactive mode
./bin/os-shell

# Non-interactive (scripting / testing)
./bin/os-shell -c "cat /etc/passwd | grep /bin | sort | wc -l"

# Piped stdin
echo "echo hello | tr a-z A-Z" | ./bin/os-shell
```

---

## 🧪 Testing

```bash
make test
```

Runs `tests/run_tests.sh` — **34 automated test cases** covering:
- Pipe chaining (1–5 stages)
- I/O redirection (`<`, `>`, `>>`)
- Background jobs and job control
- All built-ins
- Error handling (bad commands, unclosed quotes, missing targets)
- `ptree` output validation
- `limit --cpu` SIGXCPU delivery (exit code 152)
- ASan/UBSan clean (via `make debug`)

---

## 📊 Benchmarks

```bash
make bench
```

Runs `benchmarks/bench.sh` — 100-run average across `os-shell`, `sh`, and `bash`:

| Shell | Spawn Latency | Peak RSS | Pipe Throughput |
|-------|--------------|----------|-----------------|
| **os-shell** | 12.98 ms | **1.68 MB** | **399.5 MB/s** |
| sh | 4.29 ms | 1.89 MB | 360.3 MB/s |
| bash | 7.43 ms | 3.59 MB | 354.7 MB/s |

> `os-shell` uses **53% less memory** than bash and delivers the **highest pipe throughput**.

---

## 🔬 System Calls Used

| Syscall | Purpose |
|---------|---------|
| `fork()` | Spawn child processes |
| `execvp()` | Execute external commands |
| `pipe()` | Create inter-process pipes |
| `dup2()` | Redirect stdin/stdout |
| `wait4()` | Reap children + collect `rusage` |
| `waitpid(-1, WNOHANG)` | Non-blocking zombie reaping in SIGCHLD |
| `setrlimit()` | Apply CPU/memory resource limits |
| `open()` / `close()` | File-based I/O redirection |
| `kill()` | Forward signals to process groups |
| `tcsetpgrp()` | Transfer terminal control |
| `clock_gettime()` | High-resolution wall-clock timing |
| `read("/proc/[pid]/stat")` | Direct kernel process metadata |
| `tcgetattr()` / `tcsetattr()` | Raw `termios` line editor |

---

## 🛡️ Memory Safety

Built and tested with AddressSanitizer + UndefinedBehaviorSanitizer:

```bash
make debug
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
./tests/run_tests.sh
```

Result: **0 memory leaks, 0 UB errors** across all 34 test cases.

---

## ⚙️ GitHub Actions CI

Two jobs run on every push and pull request to `main`:

| Job | Command | Checks |
|-----|---------|--------|
| **Build & Test** | `make && make test` | Zero warnings (`-Wall -Wextra -Werror`), 34/34 tests pass |
| **ASan/UBSan** | `make debug && ./tests/run_tests.sh` | Zero memory leaks, zero undefined behavior |

---

## 📋 Capstone Compliance

This project fulfils all requirements of **Project #16: Mini Linux Shell** from the Operating Systems Capstone specification:

| Requirement | Status |
|-------------|--------|
| Process creation with `fork()` + `execvp()` | ✅ |
| Pipeline execution with `pipe()` + `dup2()` | ✅ |
| I/O redirection (`<`, `>`, `>>`) | ✅ |
| Background job execution (`&`) | ✅ |
| Job control (`jobs`, `fg`, `bg`) | ✅ |
| Signal handling (`SIGCHLD`, `SIGINT`, `SIGTSTP`) | ✅ |
| Zero zombie processes | ✅ |
| Built-in commands | ✅ (12 built-ins) |
| Live kernel resource profiler | ✅ (`profiler.c`) |
| `setrlimit` sandbox | ✅ (`limit` built-in) |
| `/proc` process tree (no `ps`/`pstree`) | ✅ (`proc_tree.c`) |
| Pure C11, zero external libraries | ✅ |
| Automated test suite | ✅ (34 tests) |
| CI/CD pipeline | ✅ (GitHub Actions) |

---

## 📄 License

MIT © 2025 — Krishna Kumar Singh, Shashank Kumar, Gaurav  
See [LICENSE](LICENSE) for details.
