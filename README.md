# os-shell — Mini Linux Shell with Kernel Resource Profiler, `setrlimit` Sandbox & `/proc` Tree Visualizer

**os-shell** is a pure C11 (zero external libraries) POSIX/Linux command interpreter built directly on raw system calls (`fork`, `execvp`, `pipe`, `dup2`, `open`, `close`, `wait4`, `waitpid`, `setrlimit`, `sigaction`, `termios`, and `/proc` parsing). Designed as a complete Operating Systems Capstone Project (Project #16: Mini Linux Shell).

---

## Key Features

- **Pipeline & Redirection Engine (`src/executor.c`)**: Arbitrary-length command pipelines (`|`) using an $O(1)$ open file-descriptor sliding-pipe design, input/output/append redirection (`<`, `>`, `>>`), and logical chaining (`&&`, `||`, `;`).
- **Live Kernel Resource Profiler (`src/profiler.c`)**: Wraps every foreground pipeline and `limit` execution with `clock_gettime(CLOCK_MONOTONIC)` and `wait4(..., &rusage)`, emitting a dimmed kernel telemetry bar:
  ```text
  [exit: 0 | wall: 4.2ms | user: 1.1ms | sys: 0.8ms | ctx: 3 | pf: 42]
  ```
  Toggle live via `profile on` / `profile off`.
- **Kernel Resource Sandbox (`limit` built-in)**: Enforces `setrlimit(RLIMIT_CPU, ...)` and `setrlimit(RLIMIT_AS, ...)` in the forked child prior to `execvp()`, allowing the Linux kernel to terminate runaway CPU/memory hogs via `SIGXCPU` / `SIGKILL`.
- **Direct `/proc` Process Tree (`ptree` built-in, `src/proc_tree.c`)**: Parses `/proc/[pid]/stat` and `/proc/[pid]/comm` directly in C (no shelling out to `ps` or `pstree`) to render an ASCII hierarchy rooted at the shell PID or a specified PID.
- **Zero-Zombie Job Control (`src/jobs.c`)**: Process-group isolation (`setpgid`, `tcsetpgrp`), `SIGINT`/`SIGTSTP` forwarding, `jobs`/`fg`/`bg` control, and immediate `SIGCHLD` reaping (`waitpid(-1, &status, WNOHANG)`) inside an async-signal-safe ring buffer.
- **Table-Driven Built-in Registry (`src/builtins.c`)**: Clean `{ name, fn, help_text }` table (`cd`, `pwd`, `echo`, `mkdir`, `history`, `jobs`, `fg`, `bg`, `ptree`, `limit`, `profile`, `setenv`, `unsetenv`, `env`, `which`, `help`, `exit`) enabling 5-line additions during live viva demonstrations.
- **Raw `termios` Line Editor (`src/terminal.c`)**: Interactive Up/Down arrow history, cursor editing, `Backspace`, `Ctrl+C` line clear, and `Tab` completion for built-ins and directory entries, with automatic `getline()` fallback for piped/scripted stdin and `-c "<cmd>"` mode.

---

## Project Structure

```text
capstone-2/
├── Makefile
├── README.md
├── include/
│   └── shell.h
├── src/
│   ├── main.c         # REPL, -c mode, ANSI prompt, signal setup
│   ├── parser.c       # Tokenizer, quotes/escapes, syntax checks, $VAR/$?
│   ├── executor.c     # pipe/fork/dup2/execvp/wait4 pipeline runner
│   ├── builtins.c     # Table-driven built-ins + limit sandbox
│   ├── jobs.c         # Job table, SIGCHLD reaping, fg/bg control
│   ├── profiler.c     # clock_gettime + wait4 rusage telemetry
│   ├── proc_tree.c    # Direct /proc/[pid]/stat + comm ASCII tree
│   └── terminal.c     # Raw termios editor, Tab completion, getline fallback
├── tests/
│   ├── run_tests.sh   # 34 automated Normal/Boundary/Invalid tests
│   └── test_cases.md  # Documented test matrix
├── benchmarks/
│   ├── bench.sh       # 100-run benchmark: os-shell vs sh vs bash
│   ├── plot_metrics.py# Dark-themed matplotlib chart generator
│   └── results.csv    # Measured benchmark output
└── docs/
    ├── ARCHITECTURE.md
    ├── REPORT.md
    └── screenshots/   # Generated benchmark PNG charts
```

---

## Build & Run

Compile in Linux / WSL2 Ubuntu with zero warnings (`-std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror`):

```bash
make          # Build release binary -> bin/os-shell
make debug    # Build with -g -fsanitize=address,undefined
make test     # Run automated test suite (34 tests)
make bench    # Run 100-iteration benchmarks & generate PNG charts
make clean    # Remove build/ and bin/
```

Interactive and scripted usage:

```bash
./bin/os-shell                          # Interactive REPL with ANSI prompt & profiler
./bin/os-shell -c "echo hi | tr a-z A-Z" # Non-interactive command execution
echo "ptree" | ./bin/os-shell           # Piped stdin execution
```

### Live Demo Commands

```bash
user@os-shell:~/capstone-2$ sleep 20 &
user@os-shell:~/capstone-2$ ptree
user@os-shell:~/capstone-2$ limit --cpu 1 sh -c "while :; do :; done"
user@os-shell:~/capstone-2$ profile on
user@os-shell:~/capstone-2$ printf "c\na\nb\n" | sort | uniq
```

---

## Benchmark Summary (100 Iterations Each, WSL2 Ubuntu)

Measured via [benchmarks/bench.sh](file:///c:/Users/krish/Downloads/capstone-2/benchmarks/bench.sh) (`results` in [benchmarks/results.csv](file:///c:/Users/krish/Downloads/capstone-2/benchmarks/results.csv)):

| Shell | Spawn Latency (`/bin/true` x100) | Peak RSS Footprint | 50 MB 3-Stage Pipe (`dd \| cat \| wc -c`) | Pipeline Throughput |
|---|---:|---:|---:|---:|
| **`os-shell`** | 12.984 ms | **1,683.3 KB** | **125.172 ms** | **399.5 MB/s** |
| `sh` (`dash`) | **4.290 ms** | 1,886.2 KB | 138.760 ms | 360.3 MB/s |
| `bash` | 7.433 ms | 3,590.0 KB | 140.978 ms | 354.7 MB/s |

![Benchmark Dashboard](docs/screenshots/summary_dashboard.png)

## Test Results

- **Release (`-O2`)**: **34 / 34 passed** (19 Normal, 6 Boundary, 9 Invalid).
- **ASan + UBSan (`make debug`, `detect_leaks=1`)**: **34 / 34 passed**, 0 memory leaks, 0 undefined behavior reports.
