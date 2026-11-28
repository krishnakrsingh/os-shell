<div align="center">

<img src="docs/screenshots/banner.svg" alt="os-shell Hero Banner" width="100%"/>

<br/><br/>

![Language](https://img.shields.io/badge/Language-C11-00599C?style=for-the-badge&logo=c&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Linux%20%2F%20POSIX-FCC624?style=for-the-badge&logo=linux&logoColor=black)
![Dependencies](https://img.shields.io/badge/Dependencies-Zero-3fb950?style=for-the-badge)
![Tests](https://img.shields.io/badge/Tests-34%2F34%20Passing-2ea44f?style=for-the-badge&logo=githubactions&logoColor=white)
![Sanitizers](https://img.shields.io/badge/ASan%20%2B%20UBSan-0%20Leaks%20%2F%200%20UB-2dd4bf?style=for-the-badge)
![Peak RSS](https://img.shields.io/badge/Peak%20RSS-1.68%20MB-38bdf8?style=for-the-badge)
![License](https://img.shields.io/badge/License-MIT-a78bfa?style=for-the-badge)

</div>

---

**os-shell** is a production-grade Mini Linux Shell written in pure C11 (`-Wall -Wextra -Werror`) using raw POSIX/Linux system calls with zero external libraries. Built as an Operating Systems Capstone Project (Project #16), it upgrades a classic UNIX shell with a **live `wait4`/`rusage` kernel profiler**, a **`setrlimit` CPU/memory sandbox**, a **direct `/proc` process tree visualizer**, and **async `SIGCHLD` zero-zombie reaping**.

---

## Live Terminal Demo

<div align="center">
  <img src="docs/screenshots/demo.svg" alt="os-shell Animated Terminal Demo" width="100%"/>
</div>

---

## Feature Highlights & Kernel Syscalls

| Feature | Module | Underlying Linux / POSIX Syscalls | Behavior |
|---|---|---|---|
| **Sliding-Pipe Engine** | [`src/executor.c`](src/executor.c) | `pipe()`, `fork()`, `dup2()`, `close()`, `execvp()` | Executes arbitrary-length `\|` chains using at most 3 open pipe FDs ($O(1)$ FD footprint). |
| **I/O Redirection & Logic** | [`src/parser.c`](src/parser.c), [`src/executor.c`](src/executor.c) | `open()`, `dup2()`, `getenv()` | Supports `<`, `>`, `>>`, `&&`, `\|\|`, `;`, quotes (`''`/`""`), `\` escapes, `$VAR`, `$?`. |
| **Live Kernel Profiler** | [`src/profiler.c`](src/profiler.c) | `clock_gettime(CLOCK_MONOTONIC)`, `wait4()` | Prints `[exit \| wall \| user \| sys \| ctx \| pf]` after every foreground command (`profile on\|off`). |
| **`setrlimit` Sandbox** | [`src/builtins.c`](src/builtins.c) | `fork()`, `setrlimit(RLIMIT_CPU, RLIMIT_AS)` | Caps CPU seconds (`SIGXCPU` / signal 24) and virtual address space (`RLIMIT_AS`) per command. |
| **Native `/proc` Tree** | [`src/proc_tree.c`](src/proc_tree.c) | `opendir("/proc")`, `readdir()`, `open()`, `read()` | Parses `/proc/[pid]/stat` & `/proc/[pid]/comm` directly in C (never shells out to `ps`/`pstree`). |
| **Zero-Zombie Job Control** | [`src/jobs.c`](src/jobs.c) | `sigaction()`, `sigprocmask()`, `waitpid(-1, WNOHANG)`, `setpgid()`, `tcsetpgrp()` | Reaps background children asynchronously via an async-signal-safe ring buffer; supports `jobs`, `fg`, `bg`. |
| **Raw `termios` Editor** | [`src/terminal.c`](src/terminal.c) | `tcgetattr()`, `tcsetattr()`, `read()`, `getline()` | Interactive history (`↑`/`↓`), `Backspace`, `Ctrl+C`, `Tab` completion, and non-TTY `getline()` fallback. |
| **Table-Driven Built-ins** | [`src/builtins.c`](src/builtins.c) | `chdir()`, `getcwd()`, `mkdir()`, `setenv()` | 17 built-ins registered in a `{ name, fn, help_text }` table for rapid live extensions. |

---

## Architecture

```mermaid
flowchart LR
    A["termios Raw Editor / getline()\n(src/terminal.c)"] --> B["Tokenizer & Validator\nquotes, |, <, >, >>, &&\n(src/parser.c)"]
    B --> C{"Standalone\nBuilt-in?"}
    C -- Yes --> D["Table-Driven Registry\ncd, ptree, limit, profile\n(src/builtins.c)"]
    C -- No --> E["Sliding-Pipe Executor\npipe() + fork() + dup2() + execvp()\n(src/executor.c)"]
    E --> F{"Background\n(&)?"}
    F -- No --> G["tcsetpgrp() + wait4(WUNTRACED)\n& clock_gettime Profiler\n(src/profiler.c)"]
    F -- Yes --> H["Job Table + SIGCHLD Ring\nwaitpid(-1, WNOHANG)\n(src/jobs.c)"]
```

> Deep-dive syscall diagrams, struct layouts, and pseudocode are documented in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## Benchmarks (100 Iterations Each, WSL2 Ubuntu)

Measured dynamically via [`benchmarks/bench.sh`](benchmarks/bench.sh) into [`benchmarks/results.csv`](benchmarks/results.csv) and plotted with [`benchmarks/plot_metrics.py`](benchmarks/plot_metrics.py):

| Shell | Spawn Latency (`/bin/true` x100) | Peak RSS Footprint | 50 MB 3-Stage Pipe (`dd \| cat \| wc -c`) | Pipeline Throughput |
|---|---:|---:|---:|---:|
| **`os-shell`** | 12.984 ms | **1,683.3 KB** | **125.172 ms** | **399.5 MB/s** |
| `sh` (`dash`) | **4.290 ms** | 1,886.2 KB | 138.760 ms | 360.3 MB/s |
| `bash` | 7.433 ms | 3,590.0 KB | 140.978 ms | 354.7 MB/s |

- **53.1% smaller memory footprint than `bash`** (`1,683.3 KB` vs `3,590.0 KB`) with zero third-party library overhead.
- **+12.6% higher 3-stage pipeline throughput than `bash`** (`399.5 MB/s` vs `354.7 MB/s`) via minimal per-stage setup and sliding-pipe wiring.

<div align="center">
  <img src="docs/screenshots/summary_dashboard.png" alt="os-shell Benchmark Dashboard" width="100%"/>
</div>

<details>
<summary><b>View Detailed Metric Charts (Latency/RSS &amp; Pipeline Throughput)</b></summary>
<br/>
<div align="center">
  <img src="docs/screenshots/latency_rss_comparison.png" alt="Latency and RSS Comparison" width="90%"/><br/><br/>
  <img src="docs/screenshots/pipeline_throughput.png" alt="Pipeline Throughput Comparison" width="70%"/>
</div>
</details>

---

## Interactive Reference & Guides

<details>
<summary><b>1. Full Built-in Command Reference (17 Table-Driven Built-ins)</b></summary>

| Built-in | Syntax | Description |
|---|---|---|
| `cd` | `cd [dir \| -]` | Change working directory; updates `PWD` and `OLDPWD`. |
| `pwd` | `pwd` | Print current working directory via `getcwd(3)`. |
| `echo` | `echo [-n] [args...]` | Print arguments with optional newline suppression. |
| `mkdir` | `mkdir [-p] <dir...>` | Create directories directly using `mkdir(2)`. |
| `history` | `history` | Print numbered interactive command history (up to 128 entries). |
| `jobs` | `jobs` | List active background (`Running`) and suspended (`Stopped`) jobs. |
| `fg` | `fg [%id]` | Bring a background/stopped job to foreground and hand over `tcsetpgrp()`. |
| `bg` | `bg [%id]` | Resume a stopped job in the background via `kill(-pgid, SIGCONT)`. |
| `ptree` | `ptree [pid]` | Render ASCII process hierarchy directly from `/proc/[pid]/stat` & `comm`. |
| `limit` | `limit [--cpu s] [--mem MB] <cmd...>` | Run command inside `RLIMIT_CPU` / `RLIMIT_AS` kernel sandbox. |
| `profile` | `profile [on\|off]` | Toggle the `clock_gettime` + `wait4` telemetry bar. |
| `setenv` | `setenv VAR=VAL \| VAR VAL` | Set or update an environment variable. |
| `unsetenv` | `unsetenv VAR` | Remove an environment variable. |
| `env` | `env` | Print current `environ` variables. |
| `which` | `which <cmd>` | Resolve built-in or `PATH` executable location. |
| `help` | `help` | Print all registered built-ins from `g_builtins[]`. |
| `exit` | `exit [code]` | Exit `os-shell` cleanly with optional exit code. |

</details>

<details>
<summary><b>2. Automated Test Suite Breakdown (34 / 34 Passing in Release &amp; ASan/UBSan)</b></summary>

Implemented in [`tests/run_tests.sh`](tests/run_tests.sh) and cataloged in [`tests/test_cases.md`](tests/test_cases.md):

- **Normal (19 tests)**: `echo`, `cd`/`pwd`, `mkdir -p`, `-c` mode (piped & direct), single pipe, 3-stage pipe, `>`, `>>`, `<`, `&&`/`||` short-circuiting, `$VAR`/`$?`, single-quote `$` preservation, background `&`, `ptree`, `limit --cpu 1` (`SIGXCPU`, `rc=152`), `limit --mem 8` (`RLIMIT_AS`, `rc=139`), and `profile on` output.
- **Boundary (6 tests)**: empty/whitespace lines, 10 chained pipes, 70 command arguments (`> 64`), 2,100+ char command line (`> 2048`), 0-byte file redirect, and 15 rapid background `/bin/true &` jobs verified via `ptree` to leave **0 zombie (`Z`) processes**.
- **Invalid Inputs (9 tests)**: unknown command (`127`), unclosed `"` and `'` quotes, trailing (`ls |`) & leading (`| ls`) pipes, missing redirect target (`cat >`), invalid `cd` path, unknown `limit` flags, and negative `--cpu` values.

</details>

<details>
<summary><b>3. Quick-Start Build, Debug (ASan), Test &amp; Benchmark Commands</b></summary>

```bash
# Release build (-std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror)
make

# Run 34-case automated test suite
make test

# Debug sanitizer build (-fsanitize=address,undefined) + leak check
make debug
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./tests/run_tests.sh

# Run 100-iteration benchmarks & regenerate PNG charts
make bench

# Interactive / Scripted invocation
./bin/os-shell
./bin/os-shell -c "profile on; ls -la | wc -l"
echo "ptree" | ./bin/os-shell
```

</details>

<details>
<summary><b>4. 60-Second Viva / Live Demo Script</b></summary>

```bash
# 1. Start interactive shell (ANSI prompt + profiler enabled by default)
./bin/os-shell

# 2. Show multi-stage pipe + live kernel telemetry bar
cat /etc/passwd | grep /bin | sort | wc -l

# 3. Spawn background jobs and visualize live /proc hierarchy (0 zombies)
sleep 15 &
sleep 15 &
ptree

# 4. Trigger kernel CPU sandbox (SIGXCPU signal 24, exit 152)
limit --cpu 1 python3 -c "while True: pass"

# 5. Demonstrate Tab completion, Up/Down history, and clean exit
exit
```

</details>

---

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — Execution flow, syscall lifecycle, data structures, and pseudocode.
- [`docs/REPORT.md`](docs/REPORT.md) — Full academic capstone report with OS concepts, test evidence, and benchmark analysis.
- [`tests/test_cases.md`](tests/test_cases.md) — Detailed 34-case Normal/Boundary/Invalid test matrix.
- [`LICENSE`](LICENSE) — MIT License.
