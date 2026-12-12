#!/usr/bin/env bash
#
# run_tests.sh - automated tests for myshell.
#
# Each test pipes some input into the shell, then compares what the shell
# printed (stdout and stderr together) and its exit status with what we expect.
#
# Usage:   bash tests/run_tests.sh [path-to-shell]      (default: ./myshell)
# RUNNER:  optional command to run the shell under, e.g. valgrind (see `make valgrind`).

set -u   # using a variable that was never set is an error, not an empty string

SHELL_BIN=${1:-./myshell}
RUNNER=${RUNNER:-}
passed=0
failed=0

# Hang guard: a pipe bug can make the shell wait forever. macOS has no
# `timeout`, so a background timer ends the whole run after 120 seconds.
# It checks once a second that the script is still alive, so it ends soon after
# the script does (a plain `sleep 120` would outlive it and keep the output open).
script_pid=$$
( for _ in $(seq 120); do sleep 1; kill -0 "$script_pid" 2>/dev/null || exit 0; done
  echo "FAIL  tests timed out (a command hung?)"; kill "$script_pid" ) &

# check NAME INPUT EXPECTED_OUTPUT EXPECTED_STATUS
check() {
    local name=$1 input=$2 expected=$3 expected_status=$4
    local actual status

    # Pipe the input into the shell and capture everything it prints.
    # $RUNNER is unquoted on purpose: "valgrind -q ..." must split into words.
    actual=$(printf '%s' "$input" | $RUNNER "$SHELL_BIN" 2>&1)
    status=$?   # exit status of the last command in the pipe: the shell

    if [[ $actual == "$expected" && $status -eq $expected_status ]]; then
        echo "PASS  $name"
        passed=$((passed + 1))
    else
        echo "FAIL  $name"
        echo "      expected status $expected_status, output: [$expected]"
        echo "      actual   status $status, output: [$actual]"
        failed=$((failed + 1))
    fi
}

# ---- Module 1: prompt loop ----
# Input is piped, so no prompt is ever printed, and the shell exits with
# status 0 at end of input. Commands run since Module 3, so lines use echo:
# it prints its arguments back, which shows exactly what the shell read.
long_word=$(printf '%*s' 10000 '' | tr ' ' x)   # one 10000-letter word

check "empty input exits 0"              ""                    ""      0
check "no prompt when piped"             $'echo hello\n'       "hello" 0
check "empty lines"                      $'\n\n\n'             ""      0
check "last line without newline"        $'echo a\necho b'     $'a\nb' 0
# The long word is an argument, not the command name: no PATH search with it,
# so the output is the same on macOS and Linux.
check "long line (getline must grow the buffer)" \
      "echo $long_word"$'\n'                                   "$long_word" 0

# ---- Module 2: parse ----
# The parser itself is unit-tested in tests/test_parse.c. Here we check what
# the user sees: blank lines are ignored, and too many words gives an error
# on stderr while the shell keeps running.
words63=$(printf 'w %.0s' {1..63})   # "w w w ... " with 63 words
words65=$(printf 'w %.0s' {1..65})
too_many="myshell: too many arguments (max 64)"

check "line of spaces and tabs is ignored"   $' \t  \t \n'                ""          0
# echo + 63 words = 64 words, the limit. echo prints the 63 w's back.
check "64 words is accepted"                 "echo $words63"$'\n'         "${words63% }" 0
check "65 words gives an error"              "$words65"$'\n'              "$too_many" 0
check "shell keeps running after the error"  "$words65"$'\n'"$words65"$'\n' \
      "$too_many"$'\n'"$too_many"                                                     0

# ---- Module 3: run external commands ----
# Only commands whose output is the same on every machine (ls -l is checked
# by hand). Error texts are the same on macOS and Linux.
check "runs a program with an argument"   $'echo hello\n'          "hello"  0
check "arguments reach the program"       $'ls -d /\n'             "/"      0
check "full path: no PATH search"         $'/bin/echo hi\n'        "hi"     0
check "command not found, shell keeps running" \
      $'nosuchcmd\necho still here\n' \
      $'myshell: nosuchcmd: No such file or directory\nstill here'          0
check "not executable (a directory)"      $'/etc\n' \
      "myshell: /etc: Permission denied"                                    0
check "failing command doesn't stop the shell" \
      $'false\necho after\n'                                    "after"     0

# ---- Module 4: built-ins cd and exit ----
# pwd is an external program, so it shows whether the shell's own directory
# really changed. /tmp is a symlink to /private/tmp on macOS, so its expected
# text is asked from the system (pwd -P = the real path) instead of hard-coded.
tmp_real=$(cd /tmp && pwd -P)

check "exit stops the shell"                $'echo a\nexit\necho b\n'    "a"   0
check "exit as the last line"               $'exit'                      ""    0
check "exit with an argument is an error and the shell keeps running" \
      $'exit now\necho still here\n' \
      $'myshell: exit: too many arguments\nstill here'                         0
check "cd changes the shell's directory"    $'cd /\npwd\n'               "/"   0
check "cd /tmp"                             $'cd /tmp\npwd\n'            "$tmp_real" 0
check "cd persists across several commands" $'cd /\ncd /tmp\npwd\n'      "$tmp_real" 0
HOME=/ check "cd with no argument goes to HOME" $'cd /tmp\ncd\npwd\n'     "/"   0
saved_home=$HOME
unset HOME
check "cd with HOME unset: error, directory unchanged" \
      $'cd /\ncd\npwd\n'  $'myshell: cd: HOME not set\n/'                      0
HOME=$saved_home
check "cd to a missing directory: error with the path" \
      $'cd /no/such/dir\necho still here\n' \
      $'myshell: cd: /no/such/dir: No such file or directory\nstill here'      0
check "cd to a file: not a directory"       $'cd /etc/passwd\n' \
      "myshell: cd: /etc/passwd: Not a directory"                              0
check "cd with two arguments: error, directory unchanged" \
      $'cd /\ncd /tmp /usr\npwd\n' $'myshell: cd: too many arguments\n/'       0
check "a name that only starts with cd is not the built-in" \
      $'cdx\n'  "myshell: cdx: No such file or directory"                      0

# ---- Module 5: redirection ----
# Files live in a fresh temp directory that is removed when the script ends.
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

check "> writes the output to a file"      "echo hi > $T/a"$'\n'"cat $T/a"$'\n'     "hi"  0
check "> prints nothing on the terminal"   "echo hi > $T/b"$'\n'                     ""    0
check "> empties an existing file"         "echo long line here > $T/c"$'\n'"echo x > $T/c"$'\n'"cat $T/c"$'\n' "x" 0
# tr, not wc: wc pads its number with spaces on macOS but not on Linux.
check "< reads the input from a file"      "echo one two three > $T/d"$'\n'"tr a-z A-Z < $T/d"$'\n' \
      "ONE TWO THREE"                                                                  0
check "< and > together"                   "echo b a > $T/e"$'\n'"cat < $T/e > $T/f"$'\n'"cat $T/f"$'\n' "b a" 0
check "> before the command"               "> $T/g echo hi"$'\n'"cat $T/g"$'\n'      "hi"  0
check "> in the middle of the arguments"   "echo a > $T/h b"$'\n'"cat $T/h"$'\n'     "a b" 0
check "stderr is not redirected by >"      "ls /no/such/file > $T/i"$'\n'"cat $T/i"$'\n' \
      "$(ls /no/such/file 2>&1 >/dev/null)"                                            0
check "the shell's own stdout is unchanged afterwards" \
      "echo one > $T/j"$'\n'"echo two"$'\n'                                           "two" 0
check "< missing file: error, shell keeps running" \
      "cat < $T/none"$'\n'"echo still here"$'\n' \
      "myshell: $T/none: No such file or directory"$'\n'"still here"                  0
check "> unwritable path: error, shell keeps running" \
      $'echo x > /no/such/dir/f\necho still here\n' \
      $'myshell: /no/such/dir/f: No such file or directory\nstill here'                0
check "missing file name"                  $'ls >\n'     "myshell: missing file name after < or >" 0
check "two outputs"                        $'ls > a > b\n' "myshell: more than one < or > in a command" 0
check "no command"                         $'> out\n'    "myshell: no command before the redirection" 0
check "redirecting a built-in is refused"  "cd / > $T/k"$'\n' \
      "myshell: cd: redirection is not supported for built-ins"                        0
check "refused built-in redirect creates no file" \
      "cd / > $T/l"$'\n'"ls $T/l"$'\n' \
      "myshell: cd: redirection is not supported for built-ins"$'\n'"$(ls "$T/l" 2>&1)" 0

# ---- Module 6: one pipe ----
check "pipe: echo into cat"                $'echo hi | cat\n'                      "hi"   0
check "pipe: data flows through two programs" $'echo one two three | tr a-z A-Z\n'  "ONE TWO THREE" 0
check "pipe: sort"                         $'printf b\\na\\n | sort\n'          $'a\nb' 0
check "pipe: grep finds a line"            $'printf ab\\ncd\\n | grep c\n'       "cd"   0
check "pipe: > on the right side"          "echo piped | cat > $T/p1"$'\n'"cat $T/p1"$'\n' "piped" 0
check "pipe: < on the left side"           "echo from file > $T/p2"$'\n'"cat < $T/p2 | tr a-z A-Z"$'\n' "FROM FILE" 0
check "pipe: < left and > right"           "echo abc > $T/p3"$'\n'"cat < $T/p3 | tr a-z A-Z > $T/p4"$'\n'"cat $T/p4"$'\n' "ABC" 0
check "pipe: writer is stopped when the reader quits (SIGPIPE)" $'yes | head -1\n'  "y"    0
# The shell may be started with SIGPIPE ignored (CI runners do that); its children must still get the default.
trap '' PIPE   # from here on the shell is started with SIGPIPE ignored, as on CI
check "pipe: SIGPIPE ignored when the shell starts is reset for children" \
      $'yes | head -1\n'                                                              "y"    0
trap - PIPE
check "pipe: reader sees end-of-file (no hang)" $'echo x | cat\necho after\n'     $'x\nafter' 0
check "pipe: left command not found"       $'nosuchcmd | cat\necho after\n' \
      $'myshell: nosuchcmd: No such file or directory\nafter'                              0
check "pipe: right command not found"      $'echo hi | nosuchcmd\necho after\n' \
      $'myshell: nosuchcmd: No such file or directory\nafter'                              0
check "pipe: several in a row (no leaked descriptors)" \
      $'echo a | cat\necho b | cat\necho c | cat\n'                                      $'a\nb\nc' 0
check "pipe: missing left command"         $'| cat\n'    "myshell: missing command next to |" 0
check "pipe: missing right command"        $'ls |\n'     "myshell: missing command next to |" 0
check "pipe: two pipes are refused"        $'a | b | c\n' "myshell: only one | is supported"  0
check "pipe: > on the left side is refused" "echo hi > $T/p5 | cat"$'\n' \
      "myshell: output of the left side goes to the pipe, input of the right side comes from it" 0
check "pipe: < on the right side is refused" "echo hi | cat < $T/p5"$'\n' \
      "myshell: output of the left side goes to the pipe, input of the right side comes from it" 0
check "pipe: built-ins are refused"        $'cd / | cat\n' "myshell: built-ins can't be used in a pipeline" 0
check "pipe: shell keeps running after a refused line" $'a | b | c\necho ok\n' \
      $'myshell: only one | is supported\nok'                                              0

# ---- Module 7: Ctrl+C ----
# A terminal sends SIGINT to the whole foreground process group. To imitate it
# without a terminal, the shell is started as a background job of a script with
# job control on (set -m), which gives it its own process group, and the signal
# is sent to that group: kill -INT -- -PGID.
# sigint_test NAME FIRST_COMMAND WAIT_FOR_CHILD(0/1)
#   Sends "echo ready", FIRST_COMMAND, SIGINT, "echo alive". The shell must
#   survive, FIRST_COMMAND must end early, and the output must be exactly
#   ready, the newline printed by the handler, alive.
sigint_test() {
    local name=$1 cmd=$2 wait_child=$3 count=${4:-1}
    local fifo="$T/sigfifo.$$" out="$T/sigout.$$" pid start elapsed

    rm -f "$fifo" "$out"
    mkfifo "$fifo"
    exec 3<>"$fifo"            # keep a writer open so the shell doesn't see EOF yet

    set -m                     # job control: the background job gets its own process group
    $RUNNER "$SHELL_BIN" <"$fifo" >"$out" 2>&1 3>&- &   # 3>&-: the shell must not inherit our writer
    pid=$!
    set +m

    start=$SECONDS
    printf 'echo ready\n%s\n' "$cmd" >&3
    # Wait (at most 10 s) until the shell printed "ready" and, if asked, the child runs.
    for _ in $(seq 100); do
        if grep -q ready "$out" 2>/dev/null &&
           { [[ $wait_child -eq 0 ]] || pgrep -g "$pid" -x sleep >/dev/null; }; then
            break
        fi
        sleep 0.1
    done
    local newlines="" i
    for ((i = 0; i < count; i++)); do
        kill -INT -- "-$pid"   # what Ctrl+C does: SIGINT to the whole group
        sleep 0.3              # apart, so two signals are not merged into one
        newlines+=$'\n'       # the handler prints one newline per signal
    done
    printf 'echo alive\n' >&3
    exec 3>&-                  # close our writer: the shell sees EOF and exits
    wait "$pid"
    local status=$?
    elapsed=$((SECONDS - start))

    local actual
    actual=$(cat "$out")
    if [[ $actual == "ready"$'\n'"$newlines""alive" && $status -eq 0 && $elapsed -lt 8 ]]; then
        echo "PASS  $name"
        passed=$((passed + 1))
    else
        echo "FAIL  $name"
        echo "      expected status 0, under 8 s, output: [ready, empty line, alive]"
        echo "      actual   status $status, ${elapsed}s, output: [$actual]"
        failed=$((failed + 1))
    fi
    rm -f "$fifo" "$out"
}

sigint_test "Ctrl+C kills the running command, the shell survives" "sleep 30" 1
sigint_test "Ctrl+C at an idle prompt does not kill the shell"      "" 0
sigint_test "Ctrl+C kills both sides of a pipeline"                  "sleep 30 | cat" 1

# ---- Module 8: everything together ----
check "a combined session: cd, redirect, pipe" \
      "cd $T"$'\n'"printf banana\\napple\\n > fruit"$'\n'"cat < fruit | tr a-z A-Z > upper"$'\n'"cat upper"$'\n' \
      $'BANANA\nAPPLE'                                                                       0
check "pipeline output goes into a file, then back through a pipe" \
      "printf b\\na\\n | sort > $T/sorted"$'\n'"cat < $T/sorted | cat"$'\n'                $'a\nb' 0

# ---- Permissions, large data, repeated signals ----
umask 022   # so the permissions of a new file are the same on every machine
printf 'echo x > %s\n' "$T/perm" | $RUNNER "$SHELL_BIN" >/dev/null 2>&1
perms=$(ls -l "$T/perm" | cut -c1-10)
if [[ $perms == "-rw-r--r--" ]]; then
    echo "PASS  a file created by > has permissions 0644"
    passed=$((passed + 1))
else
    echo "FAIL  a file created by > has permissions 0644 (got [$perms])"
    failed=$((failed + 1))
fi

echo secret > "$T/locked"
chmod 000 "$T/locked"
if [[ -r "$T/locked" ]]; then   # root can read any file (e.g. inside Docker)
    echo "SKIP  < on an unreadable file (running as a user who can read it anyway)"
else
    check "< on an unreadable file: error, shell keeps running" \
          "cat < $T/locked"$'\n'"echo still here"$'\n' \
          "myshell: $T/locked: Permission denied"$'\n'"still here"                 0
fi

# 1,000,000 bytes is far more than a pipe holds, so the writer has to wait for the reader.
check "pipe: more data than the pipe buffer holds" \
      $'head -c 1000000 /dev/zero | wc -c\n'  "$(head -c 1000000 /dev/zero | wc -c)"  0

sigint_test "Ctrl+C several times in a row: the shell survives every one" "" 0 3

echo
echo "$passed passed, $failed failed"
[[ $failed -eq 0 ]]   # the script's exit status: 0 only if every test passed
