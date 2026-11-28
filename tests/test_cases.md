# os-shell Test Cases Matrix

Automated Normal, Boundary, and Invalid input test cases implemented in [run_tests.sh](file:///c:/Users/krish/Downloads/capstone-2/tests/run_tests.sh). Verified under both `-O2` release build and `-fsanitize=address,undefined` (`make debug`, `detect_leaks=1`).

## 1. Normal Test Cases (19 checks)

| ID | Category | Test Case | Command / Input | Expected Behavior | Status |
|---|---|---|---|---|---|
| N-01 | Normal | Basic `echo` command | `echo hello os-shell` | Prints `hello os-shell` with exit code `0` | PASS |
| N-02 | Normal | `cd` and `pwd` built-ins | `cd /tmp` then `pwd` | Changes parent CWD to `/tmp` and prints `/tmp` | PASS |
| N-03 | Normal | `mkdir -p` built-in | `mkdir -p <tmp>/a/b` | Creates nested directories via `mkdir(2)` | PASS |
| N-04 | Normal | Non-interactive `-c` flag (piped check) | `os-shell -c 'echo FLAG_C_OK'` | Executes command string and exits `0` | PASS |
| N-05 | Normal | Direct `-c` execution mode | `os-shell -c 'echo DIRECT_C_OK'` | Exact stdout equals `DIRECT_C_OK` | PASS |
| N-06 | Normal | Single pipe | `echo hello \| tr a-z A-Z` | Outputs `HELLO` via `pipe()` + `dup2()` | PASS |
| N-07 | Normal | 3-stage pipeline | `printf "b\na\nb\nc\n" \| sort \| uniq \| wc -l` | Outputs `3` | PASS |
| N-08 | Normal | Output redirect (`>`) | `echo redir_one > file` | Creates/truncates file with `redir_one` | PASS |
| N-09 | Normal | Append redirect (`>>`) | `echo line1 > f && echo line2 >> f` | Appends `line2` below `line1` | PASS |
| N-10 | Normal | Input redirect (`<`) | `cat < file` | Reads file content onto `stdin` | PASS |
| N-11 | Normal | Logical `&&` and `\|\|` | `true && echo AND_OK; false \|\| echo OR_OK` | Prints both `AND_OK` and `OR_OK` | PASS |
| N-12 | Normal | `&&` short-circuit | `false && echo SHOULD_NOT_RUN` | Skips second pipeline when first fails | PASS |
| N-13 | Normal | Env & `$?` expansion | `setenv CAPSTONE os2026; echo $CAPSTONE; false; echo status=$?` | Prints `os2026` and `status=1` | PASS |
| N-14 | Normal | Single quotes literal `$` | `echo '$HOME'` | Prints literal `$HOME` without expansion | PASS |
| N-15 | Normal | Background job (`&`) | `sleep 1 &` then `echo BG_IMMEDIATE` | Returns to prompt immediately; tracks job | PASS |
| N-16 | Normal | `/proc` process tree | `sleep 1 &` then `ptree` | Renders ASCII process hierarchy rooted at `os-shell` | PASS |
| N-17 | Normal | CPU sandbox (`limit --cpu`) | `limit --cpu 1 sh -c "while :; do :; done"` | Kernel sends `SIGXCPU` (signal 24, `rc=152`); reports killed by signal 24 | PASS |
| N-18 | Normal | Memory sandbox (`limit --mem`) | `limit --mem 8 dd if=/dev/zero of=/dev/null bs=16M count=1` | Fails allocation under `RLIMIT_AS` (`rc=139`) | PASS |
| N-19 | Normal | Live kernel profiler | `profile on` then `/bin/true` | Emits `[exit: 0 \| wall: ... \| user: ... \| sys: ... \| ctx: ... \| pf: ...]` | PASS |

## 2. Boundary Test Cases (6 checks)

| ID | Category | Test Case | Command / Input | Expected Behavior | Status |
|---|---|---|---|---|---|
| B-01 | Boundary | Empty / whitespace lines | `\n`, spaces, tabs, then `echo AFTER_EMPTY` | Ignores blank lines without error and continues | PASS |
| B-02 | Boundary | 10 chained pipes | `echo boundary_10 \| cat \| ... (x10)` | All pipe FDs closed properly; outputs `boundary_10` | PASS |
| B-03 | Boundary | 64+ arguments | `echo arg1 arg2 ... arg70` | Parses and prints all 70 arguments cleanly | PASS |
| B-04 | Boundary | Long command line | `echo <2100 x chars> \| wc -c` | Handles >2048-char line and outputs `2101` | PASS |
| B-05 | Boundary | 0-byte file redirect | `printf '' > zero.bin && wc -c < zero.bin` | Creates 0-byte file and outputs `0` | PASS |
| B-06 | Boundary | 15 rapid background jobs | 15x `/bin/true &` + `sleep 0.3` + `ptree` | `SIGCHLD` reaps all children; `0` zombie (`Z`) processes | PASS |

## 3. Invalid Input Test Cases (9 checks)

| ID | Category | Test Case | Command / Input | Expected Behavior | Status |
|---|---|---|---|---|---|
| I-01 | Invalid | Unknown command | `definitely_unknown_cmd_xyz_999` | Reports `command not found` and sets exit `127` | PASS |
| I-02 | Invalid | Unclosed double quote | `echo "unclosed` | Reports `syntax error: unclosed double quote` | PASS |
| I-03 | Invalid | Unclosed single quote | `echo 'unclosed` | Reports `syntax error: unclosed single quote` | PASS |
| I-04 | Invalid | Trailing dangling pipe | `ls \|` | Reports `syntax error: expected command after '\|'` | PASS |
| I-05 | Invalid | Leading dangling pipe | `\| ls` | Reports `syntax error near '\|'` | PASS |
| I-06 | Invalid | Missing redirect target | `cat >` | Reports `syntax error: expected filename after redirection` | PASS |
| I-07 | Invalid | Invalid `cd` path | `cd /nonexistent_os_shell_dir_xyz` | Prints `No such file or directory` and returns `1` | PASS |
| I-08 | Invalid | Unknown `limit` flag | `limit --bogus 5 ls` | Reports `unknown option` and returns `1` | PASS |
| I-09 | Invalid | Invalid `limit` value | `limit --cpu -3 ls` | Rejects negative integer and returns `1` | PASS |

**Total:** 34 passed, 0 failed, 34 total (Release `-O2` and Debug ASan/UBSan).
