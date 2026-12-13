"""End-to-end tests: pipe input into the shell, check its output and exit status."""
import os
import signal
import stat
import subprocess
import time

import pytest

# ---- prompt loop ----
# Input is piped, so no prompt is printed, and the shell exits with status 0 at
# end of input. echo prints its arguments back, showing what the shell read.
LONG_WORD = "x" * 10000


@pytest.mark.parametrize("text, expected", [
    pytest.param("", "", id="empty input"),
    pytest.param("echo hello\n", "hello\n", id="no prompt when piped"),
    pytest.param("\n\n\n", "", id="empty lines"),
    pytest.param("echo a\necho b", "a\nb\n", id="last line without newline"),
    pytest.param(f"echo {LONG_WORD}\n", LONG_WORD + "\n", id="getline grows the buffer"),
])
def test_prompt_loop(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


# ---- parse ----
# The parser is unit-tested in test_parse.c. Here: what the user sees.
WORDS_63 = " ".join(["w"] * 63)
WORDS_65 = " ".join(["w"] * 65)
TOO_MANY = "myshell: too many arguments (max 64)\n"


@pytest.mark.parametrize("text, expected", [
    pytest.param(" \t  \t \n", "", id="spaces and tabs ignored"),
    # echo + 63 words = 64 words, the limit
    pytest.param(f"echo {WORDS_63}\n", WORDS_63 + "\n", id="64 words accepted"),
    pytest.param(f"{WORDS_65}\n", TOO_MANY, id="65 words is an error"),
    pytest.param(f"{WORDS_65}\n{WORDS_65}\n", TOO_MANY * 2,
                 id="shell keeps running after the error"),
])
def test_parse(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


# ---- run external commands ----
# Only commands whose output is the same on macOS and Linux.
@pytest.mark.parametrize("text, expected", [
    pytest.param("echo hello\n", "hello\n", id="program with an argument"),
    pytest.param("ls -d /\n", "/\n", id="arguments reach the program"),
    pytest.param("/bin/echo hi\n", "hi\n", id="full path, no PATH search"),
    pytest.param("nosuchcmd\necho still here\n",
                 "myshell: nosuchcmd: No such file or directory\nstill here\n",
                 id="command not found"),
    pytest.param("/etc\n", "myshell: /etc: Permission denied\n",
                 id="not executable (a directory)"),
    pytest.param("false\necho after\n", "after\n",
                 id="failing command doesn't stop the shell"),
])
def test_exec(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


# ---- built-ins: cd and exit ----
# pwd is an external program, so it shows whether the shell's own directory
# really changed. /tmp is a symlink on macOS, so ask for its real path.
TMP_REAL = os.path.realpath("/tmp")


@pytest.mark.parametrize("text, expected", [
    pytest.param("echo a\nexit\necho b\n", "a\n", id="exit stops the shell"),
    pytest.param("exit", "", id="exit as the last line"),
    pytest.param("exit now\necho still here\n",
                 "myshell: exit: too many arguments\nstill here\n",
                 id="exit with an argument is an error"),
    pytest.param("cd /\npwd\n", "/\n", id="cd changes the shell's directory"),
    pytest.param("cd /tmp\npwd\n", TMP_REAL + "\n", id="cd /tmp"),
    pytest.param("cd /\ncd /tmp\npwd\n", TMP_REAL + "\n",
                 id="cd persists across commands"),
    pytest.param("cd /no/such/dir\necho still here\n",
                 "myshell: cd: /no/such/dir: No such file or directory\nstill here\n",
                 id="cd to a missing directory"),
    pytest.param("cd /etc/passwd\n",
                 "myshell: cd: /etc/passwd: Not a directory\n", id="cd to a file"),
    pytest.param("cd /\ncd /tmp /usr\npwd\n",
                 "myshell: cd: too many arguments\n/\n", id="cd with two arguments"),
    pytest.param("cdx\n", "myshell: cdx: No such file or directory\n",
                 id="cdx is not the built-in"),
])
def test_builtins(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


def test_cd_without_argument_goes_home(run_shell):
    env = {**os.environ, "HOME": "/"}
    assert run_shell("cd /tmp\ncd\npwd\n", env=env) == ("/\n", 0)


def test_cd_with_home_unset(run_shell):
    env = {name: value for name, value in os.environ.items() if name != "HOME"}
    expected = "myshell: cd: HOME not set\n/\n"
    assert run_shell("cd /\ncd\npwd\n", env=env) == (expected, 0)


# ---- redirection ----
# The shell runs inside the test's own tmp_path, so plain file names are safe.
NO_BUILTIN_REDIRECT = "myshell: cd: redirection is not supported for built-ins\n"


@pytest.mark.parametrize("text, expected", [
    pytest.param("echo hi > a\ncat a\n", "hi\n", id="> writes to a file"),
    pytest.param("echo hi > a\n", "", id="> prints nothing on the terminal"),
    pytest.param("echo long line here > a\necho x > a\ncat a\n", "x\n",
                 id="> empties an existing file"),
    # tr, not wc: wc pads its number with spaces on macOS but not on Linux
    pytest.param("echo one two three > a\ntr a-z A-Z < a\n", "ONE TWO THREE\n",
                 id="< reads from a file"),
    pytest.param("echo b a > a\ncat < a > b\ncat b\n", "b a\n", id="< and > together"),
    pytest.param("> a echo hi\ncat a\n", "hi\n", id="> before the command"),
    pytest.param("echo a > f b\ncat f\n", "a b\n", id="> between arguments"),
    pytest.param("echo one > a\necho two\n", "two\n",
                 id="the shell's own stdout is unchanged"),
    pytest.param("cat < none\necho still here\n",
                 "myshell: none: No such file or directory\nstill here\n",
                 id="< missing file"),
    pytest.param("echo x > /no/such/dir/f\necho still here\n",
                 "myshell: /no/such/dir/f: No such file or directory\nstill here\n",
                 id="> unwritable path"),
    pytest.param("ls >\n", "myshell: missing file name after < or >\n",
                 id="missing file name"),
    pytest.param("ls > a > b\n", "myshell: more than one < or > in a command\n",
                 id="two outputs"),
    pytest.param("> out\n", "myshell: no command before the redirection\n",
                 id="no command"),
    pytest.param("cd / > a\n", NO_BUILTIN_REDIRECT, id="built-in is refused"),
])
def test_redirection(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


def test_stderr_is_not_redirected(run_shell):
    # The wording of ls errors differs between systems, so ask ls itself.
    ls_error = subprocess.run(["ls", "/no/such/file"], capture_output=True, text=True).stderr
    assert run_shell("ls /no/such/file > a\ncat a\n") == (ls_error, 0)


def test_refused_builtin_redirect_creates_no_file(run_shell, tmp_path):
    assert run_shell("cd / > a\n") == (NO_BUILTIN_REDIRECT, 0)
    assert not (tmp_path / "a").exists()


def test_new_file_has_mode_0644(run_shell, tmp_path):
    # umask fixed, so the result is the same on every machine
    assert run_shell("echo x > a\n", umask=0o022) == ("", 0)
    assert stat.S_IMODE((tmp_path / "a").stat().st_mode) == 0o644


def test_unreadable_input_file(run_shell, tmp_path):
    locked = tmp_path / "locked"
    locked.write_text("secret\n")
    locked.chmod(0o000)
    if os.access(locked, os.R_OK):  # root can read any file (e.g. inside Docker)
        pytest.skip("this user can read the file anyway")
    expected = "myshell: locked: Permission denied\nstill here\n"
    assert run_shell("cat < locked\necho still here\n") == (expected, 0)


# ---- one pipe ----
WRONG_SIDE = ("myshell: output of the left side goes to the pipe, "
              "input of the right side comes from it\n")
NOT_FOUND = "myshell: nosuchcmd: No such file or directory\n"
MISSING_COMMAND = "myshell: missing command next to |\n"
ONE_PIPE = "myshell: only one | is supported\n"


@pytest.mark.parametrize("text, expected", [
    pytest.param("echo hi | cat\n", "hi\n", id="echo into cat"),
    pytest.param("echo one two three | tr a-z A-Z\n", "ONE TWO THREE\n",
                 id="data flows through two programs"),
    # the doubled backslash sends a real backslash-n to printf
    pytest.param("printf b\\na\\n | sort\n", "a\nb\n", id="sort"),
    pytest.param("printf ab\\ncd\\n | grep c\n", "cd\n", id="grep finds a line"),
    pytest.param("echo piped | cat > a\ncat a\n", "piped\n", id="> on the right side"),
    pytest.param("echo from file > a\ncat < a | tr a-z A-Z\n", "FROM FILE\n",
                 id="< on the left side"),
    pytest.param("echo abc > a\ncat < a | tr a-z A-Z > b\ncat b\n", "ABC\n",
                 id="< left and > right"),
    pytest.param("yes | head -1\n", "y\n", id="writer stops when reader quits"),
    pytest.param("echo x | cat\necho after\n", "x\nafter\n",
                 id="reader sees end-of-file"),
    pytest.param("nosuchcmd | cat\necho after\n", NOT_FOUND + "after\n",
                 id="left command not found"),
    pytest.param("echo hi | nosuchcmd\necho after\n", NOT_FOUND + "after\n",
                 id="right command not found"),
    pytest.param("echo a | cat\necho b | cat\necho c | cat\n", "a\nb\nc\n",
                 id="several pipes in a row"),
    pytest.param("| cat\n", MISSING_COMMAND, id="missing left command"),
    pytest.param("ls |\n", MISSING_COMMAND, id="missing right command"),
    pytest.param("a | b | c\n", ONE_PIPE, id="two pipes are refused"),
    pytest.param("echo hi > a | cat\n", WRONG_SIDE, id="> on the left is refused"),
    pytest.param("echo hi | cat < a\n", WRONG_SIDE, id="< on the right is refused"),
    pytest.param("cd / | cat\n", "myshell: built-ins can't be used in a pipeline\n",
                 id="built-ins are refused"),
    pytest.param("a | b | c\necho ok\n", ONE_PIPE + "ok\n",
                 id="shell keeps running after a refused line"),
])
def test_pipe(run_shell, text, expected):
    assert run_shell(text) == (expected, 0)


def test_children_get_default_sigpipe(run_shell):
    # CI runners start programs with SIGPIPE ignored. Python ignores it too, and
    # restore_signals=False passes that on to the shell, which must reset it.
    assert run_shell("yes | head -1\n", restore_signals=False) == ("y\n", 0)


def test_pipe_with_more_data_than_the_buffer(run_shell):
    # wc pads its number on macOS, so ask the system for the expected text.
    expected = subprocess.run("head -c 1000000 /dev/zero | wc -c", shell=True,
                              capture_output=True, text=True).stdout
    assert run_shell("head -c 1000000 /dev/zero | wc -c\n") == (expected, 0)


# ---- everything together ----
def test_cd_redirect_and_pipe(run_shell, tmp_path):
    text = (f"cd {tmp_path}\n"
            "printf banana\\napple\\n > fruit\n"
            "cat < fruit | tr a-z A-Z > upper\n"
            "cat upper\n")
    assert run_shell(text) == ("BANANA\nAPPLE\n", 0)


def test_pipe_into_a_file_and_back(run_shell):
    text = "printf b\\na\\n | sort > sorted\ncat < sorted | cat\n"
    assert run_shell(text) == ("a\nb\n", 0)


# ---- Ctrl+C ----
# A terminal sends SIGINT to the whole foreground process group; killpg does the same.
def wait_until(condition, what, timeout=10):
    """Check condition() every 0.1 s until it is true, or fail the test."""
    deadline = time.monotonic() + timeout
    while not condition():
        if time.monotonic() > deadline:
            pytest.fail(f"timed out waiting for {what}")
        time.sleep(0.1)


def sleep_is_running(group):
    # pgrep exits 0 if it finds a process named exactly "sleep" in the group
    return subprocess.run(["pgrep", "-g", str(group), "-x", "sleep"],
                          capture_output=True).returncode == 0


@pytest.mark.parametrize("command, has_child, signals", [
    pytest.param("sleep 30", True, 1, id="kills the running command"),
    pytest.param("", False, 1, id="at an idle prompt"),
    pytest.param("sleep 30 | cat", True, 1, id="kills both sides of a pipeline"),
    pytest.param("", False, 3, id="several times in a row"),
])
def test_ctrl_c(start_shell, command, has_child, signals):
    proc, output = start_shell()
    start = time.monotonic()
    proc.stdin.write(f"echo ready\n{command}\n")
    proc.stdin.flush()
    wait_until(lambda: "ready" in output.read_text(), "the shell to start")
    if has_child:
        wait_until(lambda: sleep_is_running(proc.pid), "sleep to start")

    for _ in range(signals):
        os.killpg(proc.pid, signal.SIGINT)
        time.sleep(0.3)   # apart, so two signals are not merged into one

    proc.stdin.write("echo alive\n")
    proc.stdin.close()    # end of input: the shell exits
    assert proc.wait(timeout=10) == 0
    assert time.monotonic() - start < 8, "sleep was not interrupted"
    # the handler prints one newline per signal
    assert output.read_text() == "ready\n" + "\n" * signals + "alive\n"
