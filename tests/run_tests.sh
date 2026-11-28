#!/usr/bin/env bash
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"
SHELL_BIN="$ROOT_DIR/bin/os-shell"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

if [ -t 1 ]; then
    GREEN='\033[1;32m'
    RED='\033[1;31m'
    CYAN='\033[1;36m'
    RESET='\033[0m'
else
    GREEN=''
    RED=''
    CYAN=''
    RESET=''
fi

pass_count=0
fail_count=0
total_count=0

if [ ! -x "$SHELL_BIN" ]; then
    echo "Error: $SHELL_BIN not found or not executable. Run 'make' first." >&2
    exit 1
fi

run_expect_contains() {
    local category="$1" name="$2" input="$3" expected="$4"
    total_count=$((total_count + 1))
    local out
    out="$(printf '%s\n' "$input" | timeout 8 "$SHELL_BIN" 2>&1)"
    if printf '%s' "$out" | grep -qF -- "$expected"; then
        printf "${GREEN}[PASS]${RESET} (%s) %s\n" "$category" "$name"
        pass_count=$((pass_count + 1))
    else
        printf "${RED}[FAIL]${RESET} (%s) %s\n" "$category" "$name"
        printf "  Expected substring: %q\n" "$expected"
        printf "  Actual output:      %q\n" "$out"
        fail_count=$((fail_count + 1))
    fi
}

run_expect_not_contains() {
    local category="$1" name="$2" input="$3" forbidden="$4"
    total_count=$((total_count + 1))
    local out
    out="$(printf '%s\n' "$input" | timeout 8 "$SHELL_BIN" 2>&1)"
    if printf '%s' "$out" | grep -qF -- "$forbidden"; then
        printf "${RED}[FAIL]${RESET} (%s) %s\n" "$category" "$name"
        printf "  Forbidden substring: %q\n" "$forbidden"
        printf "  Actual output:       %q\n" "$out"
        fail_count=$((fail_count + 1))
    else
        printf "${GREEN}[PASS]${RESET} (%s) %s\n" "$category" "$name"
        pass_count=$((pass_count + 1))
    fi
}

run_expect_rc_nonzero() {
    local category="$1" name="$2" cmd="$3"
    total_count=$((total_count + 1))
    timeout 8 "$SHELL_BIN" -c "$cmd" >/dev/null 2>&1
    local rc=$?
    if [ "$rc" -ne 0 ]; then
        printf "${GREEN}[PASS]${RESET} (%s) %s (rc=%d)\n" "$category" "$name" "$rc"
        pass_count=$((pass_count + 1))
    else
        printf "${RED}[FAIL]${RESET} (%s) %s (expected non-zero rc, got 0)\n" "$category" "$name"
        fail_count=$((fail_count + 1))
    fi
}

printf "${CYAN}=== os-shell Automated Test Suite ===${RESET}\n\n"

# ---------------------------------------------------------------------------
# 1. NORMAL TEST CASES
# ---------------------------------------------------------------------------
run_expect_contains "Normal" "Basic echo command" \
    'echo hello os-shell' 'hello os-shell'

run_expect_contains "Normal" "cd and pwd builtins" \
    $'cd /tmp\npwd' '/tmp'

run_expect_contains "Normal" "mkdir builtin creates directory" \
    "mkdir -p $TMP_DIR/a/b && test -d $TMP_DIR/a/b && echo MKDIR_OK" 'MKDIR_OK'

run_expect_contains "Normal" "Non-interactive -c flag" \
    "$(cat <<EOF
$("$SHELL_BIN" -c 'echo FLAG_C_OK')
EOF
)" 'FLAG_C_OK'

# Verify -c directly
total_count=$((total_count + 1))
c_out="$("$SHELL_BIN" -c 'echo DIRECT_C_OK' 2>&1)"
if [ "$c_out" = "DIRECT_C_OK" ]; then
    printf "${GREEN}[PASS]${RESET} (%s) %s\n" "Normal" "Direct -c execution mode"
    pass_count=$((pass_count + 1))
else
    printf "${RED}[FAIL]${RESET} (%s) %s (got %q)\n" "Normal" "Direct -c execution mode" "$c_out"
    fail_count=$((fail_count + 1))
fi

run_expect_contains "Normal" "Single pipe (echo | tr)" \
    'echo hello | tr a-z A-Z' 'HELLO'

run_expect_contains "Normal" "3-stage pipe (printf | sort | uniq)" \
    $'printf "b\\na\\nb\\nc\\n" | sort | uniq | wc -l' '3'

run_expect_contains "Normal" "Output redirect (>)" \
    "echo redir_one > $TMP_DIR/r1.txt && cat $TMP_DIR/r1.txt" 'redir_one'

run_expect_contains "Normal" "Append redirect (>>)" \
    "echo line1 > $TMP_DIR/r2.txt && echo line2 >> $TMP_DIR/r2.txt && cat $TMP_DIR/r2.txt" $'line1\nline2'

run_expect_contains "Normal" "Input redirect (<)" \
    "echo input_ok > $TMP_DIR/r3.txt && cat < $TMP_DIR/r3.txt" 'input_ok'

run_expect_contains "Normal" "Logical && and || operators" \
    'true && echo AND_OK; false || echo OR_OK' $'AND_OK\nOR_OK'

run_expect_not_contains "Normal" "Logical && short-circuits on failure" \
    'false && echo SHOULD_NOT_RUN' 'SHOULD_NOT_RUN'

run_expect_contains "Normal" "Variable expansion & \$?" \
    $'setenv CAPSTONE os2026\necho $CAPSTONE\nfalse\necho status=$?' $'os2026\nstatus=1'

run_expect_contains "Normal" "Single quotes preserve literal \$" \
    'echo '\''$HOME'\''' '$HOME'

run_expect_contains "Normal" "Background job (sleep 1 &) returns promptly" \
    $'sleep 1 &\necho BG_IMMEDIATE\njobs' 'BG_IMMEDIATE'

run_expect_contains "Normal" "ptree renders /proc hierarchy" \
    $'sleep 1 &\nptree' 'os-shell'

total_count=$((total_count + 1))
cpu_out="$(timeout 8 "$SHELL_BIN" -c 'limit --cpu 1 sh -c "while :; do :; done"' 2>&1)"
cpu_rc=$?
if [ "$cpu_rc" -eq 152 ] && printf '%s' "$cpu_out" | grep -qF -- 'signal 24'; then
    printf "${GREEN}[PASS]${RESET} (%s) %s (rc=%d)\n" "Normal" "limit --cpu kills infinite CPU loop via SIGXCPU" "$cpu_rc"
    pass_count=$((pass_count + 1))
else
    printf "${RED}[FAIL]${RESET} (%s) %s (rc=%d, out=%q)\n" "Normal" "limit --cpu kills infinite CPU loop via SIGXCPU" "$cpu_rc" "$cpu_out"
    fail_count=$((fail_count + 1))
fi

run_expect_rc_nonzero "Normal" "limit --mem enforces RLIMIT_AS memory cap" \
    'limit --mem 8 dd if=/dev/zero of=/dev/null bs=16M count=1'

run_expect_contains "Normal" "Profiler output telemetry bar" \
    $'profile on\n/bin/true' '[exit: 0 | wall:'

# ---------------------------------------------------------------------------
# 2. BOUNDARY TEST CASES
# ---------------------------------------------------------------------------
run_expect_contains "Boundary" "Empty and whitespace-only lines ignored cleanly" \
    $'\n   \n\t\t\necho AFTER_EMPTY' 'AFTER_EMPTY'

pipe10='echo boundary_10 | cat | cat | cat | cat | cat | cat | cat | cat | cat | cat'
run_expect_contains "Boundary" "10 chained pipes" \
    "$pipe10" 'boundary_10'

# 70 arguments (> 64)
args70="echo"
for i in $(seq 1 70); do
    args70="$args70 arg$i"
done
run_expect_contains "Boundary" "64+ arguments (70 args)" \
    "$args70" 'arg70'

# 2048+ char command line
long_payload="$(python3 -c 'print("x" * 2100)' 2>/dev/null || printf 'x%.0s' $(seq 1 2100))"
run_expect_contains "Boundary" "Long command line (2100+ chars)" \
    "echo $long_payload | wc -c" '2101'

# 0-byte file redirect
run_expect_contains "Boundary" "0-byte file redirect" \
    "printf '' > $TMP_DIR/zero.bin && test -f $TMP_DIR/zero.bin && wc -c < $TMP_DIR/zero.bin" '0'

# 15 rapid background jobs -> 0 zombies
total_count=$((total_count + 1))
zombie_script=""
for i in $(seq 1 15); do
    zombie_script="${zombie_script}/bin/true &"$'\n'
done
zombie_script="${zombie_script}sleep 0.3"$'\n'"ptree"$'\n'"exit 0"$'\n'
zombie_out="$(printf '%s' "$zombie_script" | timeout 10 "$SHELL_BIN" 2>&1)"
if printf '%s' "$zombie_out" | grep -q 'os-shell' && ! printf '%s' "$zombie_out" | grep -q 'state Z'; then
    printf "${GREEN}[PASS]${RESET} (%s) %s\n" "Boundary" "15 rapid background jobs leave 0 zombie (Z) processes"
    pass_count=$((pass_count + 1))
else
    printf "${RED}[FAIL]${RESET} (%s) %s\n" "Boundary" "15 rapid background jobs leave 0 zombie (Z) processes"
    printf "  ptree output:\n%s\n" "$zombie_out"
    fail_count=$((fail_count + 1))
fi

# ---------------------------------------------------------------------------
# 3. INVALID INPUT TEST CASES
# ---------------------------------------------------------------------------
run_expect_contains "Invalid" "Unknown command prints command not found" \
    'definitely_unknown_cmd_xyz_999' 'command not found'

run_expect_contains "Invalid" "Unclosed double quote reports syntax error" \
    'echo "unclosed' 'syntax error'

run_expect_contains "Invalid" "Unclosed single quote reports syntax error" \
    "echo 'unclosed" 'syntax error'

run_expect_contains "Invalid" "Trailing dangling pipe (ls |)" \
    'ls |' 'syntax error'

run_expect_contains "Invalid" "Leading dangling pipe (| ls)" \
    '| ls' 'syntax error'

run_expect_contains "Invalid" "Missing redirect target (cat >)" \
    'cat >' 'syntax error'

run_expect_contains "Invalid" "Invalid cd path reports error" \
    'cd /nonexistent_os_shell_dir_xyz' 'No such file or directory'

run_expect_contains "Invalid" "Bad limit flags rejected" \
    'limit --bogus 5 ls' 'unknown option'

run_expect_contains "Invalid" "Negative limit --cpu value rejected" \
    'limit --cpu -3 ls' 'positive integer'

echo
printf "${CYAN}Summary:${RESET} ${GREEN}%d passed${RESET}, ${RED}%d failed${RESET}, %d total\n" \
    "$pass_count" "$fail_count" "$total_count"

[ "$fail_count" -eq 0 ]
