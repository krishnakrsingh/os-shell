# Operating Systems Capstone Report: `os-shell`

**Project:** #16 — Mini Linux Shell with Kernel Resource Profiler, `setrlimit` Sandbox & `/proc` Process Tree Visualizer  
**Language & Toolchain:** Pure C11 (`gcc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror`), zero external libraries  
**Target Environment:** Linux / WSL2 Ubuntu (`gcc 15.2.0`, GNU Make `4.4.1`)

---

## 1. Problem Statement

Interactive UNIX shells bridge user space and the OS kernel by orchestrating process creation, inter-process communication, terminal ownership, signal delivery, and resource limits. Standard introductory shells demonstrate `fork()` and `exec()`, yet lack three capabilities critical to systems observability and fault containment:
1. Per-command **kernel execution telemetry** (CPU user/kernel time, wall latency, context switches, and page faults).
2. Per-command **resource sandboxing** to prevent runaway CPU or memory hogs from starving the host.
3. Direct inspection of the live **kernel process hierarchy** via `/proc` without invoking external utilities.

`os-shell` solves these problems in pure C11 using raw POSIX/Linux system calls while maintaining full compatibility with pipelines, I/O redirection, logical operators, background job control, and automated non-interactive testing.

---

## 2. Operating Systems Concepts Implemented

| OS Concept | Implementation in `os-shell` | Key System Calls / Interfaces |
|---|---|---|
| **Process Lifecycle** | Parent-child creation, image replacement, exit status decoding | `fork()`, `execvp()`, `wait4()`, `waitpid()`, `_exit()` |
| **Inter-Process Communication** | $N$-stage command pipelines with $O(1)$ open FDs | `pipe()`, `dup2()`, `close()` |
| **File Descriptor Management** | Input, truncate output, and append redirection | `open()`, `dup2()`, `close()` |
| **Signals & Zero-Zombie Reaping** | `SIGCHLD` async reaping ring buffer + `SIGINT`/`SIGTSTP` isolation | `sigaction()`, `sigprocmask()`, `waitpid(-1, ..., WNOHANG)` |
| **Job Control & Terminals** | Process groups, foreground tty ownership, raw terminal line editing | `setpgid()`, `tcsetpgrp()`, `kill()`, `tcgetattr()`, `tcsetattr()` |
| **Resource Accounting** | Monotonic wall clock and kernel `rusage` collection | `clock_gettime(CLOCK_MONOTONIC)`, `wait4()` (`struct rusage`) |
| **Resource Sandboxing** | Child CPU and virtual address space caps | `setrlimit(RLIMIT_CPU, ...)`, `setrlimit(RLIMIT_AS, ...)` |
| **Kernel `/proc` Filesystem** | Native ASCII process tree traversal without `ps`/`pstree` | `opendir("/proc")`, `readdir()`, `open()`, `read()` |

---

## 3. Architecture & Key Algorithms

The codebase is organized into eight cohesive C modules under `src/` with a shared header [include/shell.h](file:///c:/Users/krish/Downloads/capstone-2/include/shell.h). Detailed ASCII diagrams, data structures, and pseudocode are documented in [ARCHITECTURE.md](file:///c:/Users/krish/Downloads/capstone-2/docs/ARCHITECTURE.md).

Notable engineering decisions:
- **Sliding-Pipe FD Discipline**: Rather than pre-allocating $N-1$ pipe pairs simultaneously, `execute_pipeline_chain()` creates one pipe per stage boundary and closes `prev_read` and `cur_pipe[1]` immediately after `fork()`. Both parent and children hold at most 3 pipe FDs at any instant, allowing deep pipelines without exhausting `RLIMIT_NOFILE`.
- **Race-Free `SIGCHLD` & `wait4` Coordination**: Blocking `SIGCHLD` around foreground `fork()`..`wait4()` guarantees `wait4()` captures every foreground child's `struct rusage`, while `sigchld_handler()` asynchronously reaps background children via `waitpid(-1, &status, WNOHANG)` even when the shell is blocked in `read()`/`getline()`.
- **Table-Driven Built-ins**: `src/builtins.c` dispatches via a static `BuiltinEntry` table (`{ name, fn, help_text }`), keeping command lookup uniform and extensible.

---

## 4. Test Evidence (Normal, Boundary & Invalid Inputs)

All 34 automated test cases in [run_tests.sh](file:///c:/Users/krish/Downloads/capstone-2/tests/run_tests.sh) (cataloged in [test_cases.md](file:///c:/Users/krish/Downloads/capstone-2/tests/test_cases.md)) were executed under both:
- **Release build (`make`)**: `-O2 -Wall -Wextra -Werror` -> **34 passed, 0 failed, 34 total**.
- **Debug sanitizer build (`make debug`)**: `-g -O1 -fsanitize=address,undefined` with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1` -> **34 passed, 0 failed, 34 total**, **0 leaks**, **0 undefined behavior errors**.

### Coverage Breakdown

- **Normal (19 tests)**: Built-ins (`echo`, `cd`, `pwd`, `mkdir -p`, `setenv`), `-c` mode, single and 3-stage pipes, `<` / `>` / `>>` redirections, `&&` / `||` short-circuiting, `$VAR` and `$?` expansion, single-quote literal preservation, background `&`, `ptree`, `limit --cpu 1` killing an infinite loop via `SIGXCPU`, `limit --mem 8` enforcing `RLIMIT_AS` (`rc=139`), and `profile on` telemetry output.
- **Boundary (6 tests)**: Empty/whitespace lines, 10 chained pipes, 70 command arguments (`> 64`), 2,100+ character command line (`> 2048`), 0-byte file redirection, and 15 rapid background `/bin/true &` jobs verified via `ptree` to leave **0 zombie (`Z`) processes**.
- **Invalid Inputs (9 tests)**: Unknown command (`command not found`, exit `127`), unclosed single and double quotes, trailing (`ls |`) and leading (`| ls`) dangling pipes, missing redirect target (`cat >`), invalid `cd` directory, unknown `limit` flags, and negative `--cpu` values.

---

## 5. Benchmark Observations

Benchmarks were executed in WSL2 Ubuntu using [bench.sh](file:///c:/Users/krish/Downloads/capstone-2/benchmarks/bench.sh) for **100 iterations per metric** across `bin/os-shell`, `/bin/sh` (`dash`), and `/bin/bash`, with raw metrics stored in [benchmarks/results.csv](file:///c:/Users/krish/Downloads/capstone-2/benchmarks/results.csv):

| Shell | Spawn Latency (`/bin/true` x100) | Peak RSS Memory (KB) | 50 MB 3-Stage Pipe Time (ms) | 50 MB Pipe Throughput (MB/s) |
|---|---:|---:|---:|---:|
| **`os-shell`** | 12.984 | **1,683.3** | **125.172** | **399.5** |
| `sh` (`dash`) | **4.290** | 1,886.2 | 138.760 | 360.3 |
| `bash` | 7.433 | 3,590.0 | 140.978 | 354.7 |

![Latency and RSS Comparison](screenshots/latency_rss_comparison.png)
![Pipeline Throughput Comparison](screenshots/pipeline_throughput.png)

### Analysis

1. **Smallest Memory Footprint (53.1% smaller than `bash`)**: `os-shell` consumes **1,683.3 KB** peak RSS compared to `bash` (**3,590.0 KB**) and even improves on `dash` (**1,886.2 KB**) because it links against zero third-party libraries (such as GNU Readline/ncurses) and avoids heavy shell initialization state.
2. **Highest 3-Stage Pipeline Throughput (+12.6% over `bash`)**: On 100 runs of `dd if=/dev/zero bs=1M count=50 status=none | cat | wc -c`, `os-shell` achieved **399.5 MB/s** (`125.172 ms`), outperforming both `sh` (`360.3 MB/s`) and `bash` (`354.7 MB/s`) due to minimal per-stage setup overhead and direct sliding-pipe wiring.
3. **Spawn Latency Trade-off (`12.984 ms` vs `4.290 ms` in `sh`)**: For `-c "/bin/true"`, `dash` (`sh`) and `bash` apply a single-command tail-call optimization that replaces the shell process directly with `execve("/bin/true")` without an extra `fork()` + `wait4()`. `os-shell` intentionally preserves the `fork()` + `wait4()` path so `profile on` and job control remain uniform across all commands; additionally, `bin/os-shell` resided on the WSL2 DrvFS (`/mnt/c`) mount while `/bin/sh` and `/bin/bash` resided on native ext4.

---

## 6. Known Limitations

1. **No Glob Expansion or Command Substitution**: Wildcards (`*.c`), tilde expansion (`~/dir`) outside `cd`/prompt, and subshells (`$(cmd)`, `` `cmd` ``) are not yet implemented.
2. **No Scripting Control Flow**: Multi-line `if`/`for`/`while` shell scripting constructs and shell functions are out of scope for this interactive/pipeline shell.
3. **Single-Line Raw Editor**: The `termios` editor assumes commands fit cleanly on a single terminal row without multi-line wrapping calculation.
4. **Tail-Exec Optimization**: `-c "<single external cmd>"` always forks rather than tail-executing directly, prioritizing uniform `wait4` profiler instrumentation over minimal `-c` spawn latency.

---

## 7. Future Enhancements

1. **POSIX Globbing & Subshells**: Add `<glob.h>` filename expansion and `$(...)` command substitution via pipe-captured `fork()`.
2. **Tail-Exec Fast Path**: In `-c` non-profiled single-command mode, `execvp()` directly without `fork()` to match `dash` spawn latency.
3. **Persistent History & RC File**: Persist command history to `~/.os_shell_history` and source `~/.os_shellrc` on interactive startup.
4. **Extended `ptree` Metrics**: Display per-process RSS and CPU ticks from `/proc/[pid]/statm` and `/proc/[pid]/stat` alongside PID and state.
