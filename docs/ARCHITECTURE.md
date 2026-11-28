# os-shell Architecture & System Call Design

## 1. Execution Flow Diagram

```text
  +-------------------------------------------------------------------+
  |                        main.c (Shell REPL / -c)                   |
  |  isatty() ? read_input_tty() [termios] : read_input_plain()       |
  +---------------------------------+---------------------------------+
                                    | raw command line
                                    v
  +-------------------------------------------------------------------+
  |                      parser.c (Lexer & Parser)                    |
  |  tokenize() -> quotes ('', ""), \escapes, |, <, >, >>, &, &&, ||  |
  |  Strict validation: unclosed quotes, dangling pipes, bad redirs   |
  |  expand_pipeline() -> $VAR via getenv(), $? via g_last_status     |
  +---------------------------------+---------------------------------+
                                    | Pipeline** array
                                    v
  +-------------------------------------------------------------------+
  |                      executor.c (Pipeline Engine)                 |
  |                                                                   |
  |  Single standalone builtin? --YES--> builtins.c table lookup      |
  |           | NO                       (cd, exit, fg, bg, jobs,     |
  |           v                           ptree, limit, profile...)   |
  |  block_sigchld() + profiler_begin()                               |
  |  For i = 0 .. N-1:                                                |
  |    pipe(cur_pipe) if i < N-1                                      |
  |    fork() -----> CHILD:                                           |
  |                   restore_sigmask() + reset_child_signals()       |
  |                   setpgid(0, pgid)                                |
  |                   dup2(prev_read, STDIN), dup2(cur_pipe[1], STDOUT)|
  |                   close unused pipe FDs                           |
  |                   apply_redirections(<, >, >>) via open() + dup2()|
  |                   exec_command_in_child() -> builtin or execvp()  |
  |    PARENT: close(prev_read), close(cur_pipe[1]), prev_read=cur[0] |
  +---------------------------------+---------------------------------+
                                    |
          +-------------------------+-------------------------+
          | background (&)                                    | foreground
          v                                                   v
  job_add(JOB_RUNNING)                          tcsetpgrp(pgid), wait4(WUNTRACED)
  Return immediately                            accumulate rusage -> profiler_print()
  SIGCHLD -> waitpid(-1, WNOHANG)               tcsetpgrp(g_shell_pgid)
```

---

## 2. Core Data Structures (`include/shell.h`)

| Struct | Purpose | Key Fields |
|---|---|---|
| `Command` | Single pipeline stage | `argv`, `argc`, `infile`, `outfile`, `append` |
| `Pipeline` | Pipe chain + connector | `cmds`, `count`, `connector` (`0`=`/`/`;`, `1`=`&&`, `2`=`||`), `background` |
| `Job` | Background / stopped process group | `id`, `pgid`, `pid`, `command`, `state` (`JOB_RUNNING`/`JOB_STOPPED`), `active` |
| `BuiltinEntry` | Table-driven command registry | `name`, `int (*fn)(char **args)`, `help_text` |
| `ProfSample` | Per-command kernel telemetry | `t_start`, `t_end` (`CLOCK_MONOTONIC`), `ru_sum` (`struct rusage`), `exit_code` |
| `History` | Ring-shifted interactive history | `commands[128]`, `count`, `current` |

---

## 3. System Call Lifecycle

1. **Terminal Line Input (`src/terminal.c`)**:
   - Interactive TTY: `tcgetattr()` saves original `termios`, clears `ECHO | ICANON | ISIG | IXON`, reads raw bytes (`read(STDIN_FILENO, ...)`), handles ANSI escape sequences (`\033[A/B/C/D`), `opendir(".")` Tab completion, and restores `termios` via `tcsetattr(..., TCSAFLUSH, &orig)`.
   - Non-interactive / Pipe: `getline()` reads arbitrary-length lines cleanly.
2. **Process Creation & Wiring (`src/executor.c`)**:
   - Sliding pipe allocation keeps at most **3 pipe file descriptors** open in the parent regardless of pipeline length ($O(1)$ FD usage, preventing `EMFILE` on long chains).
   - Both parent and child invoke `setpgid()` to eliminate the classic POSIX job-control race before `tcsetpgrp()`.
   - Child calls `open()` (`O_RDONLY`, or `O_WRONLY | O_CREAT | O_TRUNC/O_APPEND` with `0644`) and `dup2()` to bind file redirections after pipe wiring.
3. **Kernel Profiling (`src/profiler.c`)**:
   - Captures `clock_gettime(CLOCK_MONOTONIC, &t_start)` before the fork loop.
   - Blocks `SIGCHLD` during foreground execution so `wait4(pid, &status, WUNTRACED, &ru)` never races with the background reaper and captures exact `ru_utime`, `ru_stime`, `ru_nvcsw + ru_nivcsw`, and `ru_minflt + ru_majflt`.
4. **Resource Sandbox (`limit` in `src/builtins.c`)**:
   - Forks a child, invokes `setrlimit(RLIMIT_CPU, ...)` and/or `setrlimit(RLIMIT_AS, ...)`, resets signal dispositions, and calls `execvp()`. When exceeded, the Linux kernel delivers `SIGXCPU` or fails `brk`/`mmap` allocations.
5. **Direct `/proc` Tree (`src/proc_tree.c`)**:
   - Iterates numeric directories in `/proc` via `opendir("/proc")` + `readdir()`, parses `pid`, `state`, and `ppid` after the last `')'` in `/proc/[pid]/stat`, reads `/proc/[pid]/comm`, sorts by PID, and recursively prints the ASCII hierarchy.

---

## 4. Pseudocode: Pipeline Execution & Zero-Zombie Reaping

### Pipeline Execution (`execute_pipeline_chain`)

```text
function execute_pipeline_chain(Pipeline p):
    if not p.background:
        profiler_begin(prof)
        block_sigchld(oldmask)
    prev_read = -1
    pgid = 0

    for i = 0 to p.count - 1:
        if i < p.count - 1: pipe(cur_pipe)
        pid = fork()
        if pid == 0:
            if not p.background: restore_sigmask(oldmask)
            reset_child_signals()
            setpgid(0, pgid == 0 ? getpid() : pgid)
            if prev_read != -1: dup2(prev_read, STDIN); close(prev_read)
            if cur_pipe[1] != -1: dup2(cur_pipe[1], STDOUT); close(cur_pipe[0]); close(cur_pipe[1])
            apply_redirections(p.cmds[i])
            exec_command_in_child(p.cmds[i])   // _exit(rc) or execvp()
        if pgid == 0: pgid = pid
        setpgid(pid, pgid)
        pids[i] = pid
        close_if_valid(prev_read); close_if_valid(cur_pipe[1])
        prev_read = cur_pipe[0]
    close_if_valid(prev_read)

    if p.background:
        job_add(pids[last], pgid, cmd0, JOB_RUNNING)
        return 0

    if interactive: tcsetpgrp(STDIN, pgid)
    for each pid in pids:
        wait4(pid, &status, WUNTRACED, &ru)
        profiler_accum_rusage(prof, &ru)
    if interactive: tcsetpgrp(STDIN, g_shell_pgid)
    restore_sigmask(oldmask)
    profiler_end(prof, last_status, any_stopped)
```

### Async-Signal-Safe Zero-Zombie Reaping (`src/jobs.c`)

```text
signal handler sigchld_handler(sig):
    saved_errno = errno
    while (pid = waitpid(-1, &status, WNOHANG)) > 0:
        push (pid, status) into lock-free fixed ring buffer g_reap_ring
    errno = saved_errno

function reap_background_jobs(announce):
    block_sigchld(oldmask)
    drain g_reap_ring -> remove matching Job entry (print Done if announce)
    while (pid = waitpid(-1, &status, WNOHANG)) > 0:
        remove matching Job entry
    restore_sigmask(oldmask)
```
