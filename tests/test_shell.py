"""End-to-end tests: pipe input into the shell, check its output and exit status."""
import os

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
