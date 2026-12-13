"""Shared helpers for the shell tests. pytest loads this file by itself.

SHELL_BIN  the shell to test (default: ./myshell)
RUNNER     optional command to run the shell under, e.g. valgrind (see `make valgrind`)
"""
import os
import shlex
import signal
import subprocess

import pytest

# Absolute path: every test runs the shell from its own temporary directory.
SHELL_BIN = os.path.abspath(os.environ.get("SHELL_BIN", "./myshell"))
RUNNER = shlex.split(os.environ.get("RUNNER", ""))  # "valgrind -q" -> ["valgrind", "-q"]
TIMEOUT = 120  # seconds; a pipe bug can make the shell wait forever


@pytest.fixture
def run_shell(tmp_path):
    """Return a function that pipes text into the shell.

    It gives back (output, exit_status); output is stdout and stderr together.
    """
    def run(text, env=None, **popen_options):
        proc = subprocess.Popen(
            RUNNER + [SHELL_BIN],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            cwd=tmp_path,
            env=env,                 # None = inherit ours
            start_new_session=True,  # own process group: we can kill all of it
            **popen_options,         # anything extra a test needs, e.g. umask
        )
        try:
            output, _ = proc.communicate(text, timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            # Kill the shell AND its children; a stuck child would keep the output pipe open.
            os.killpg(proc.pid, signal.SIGKILL)
            proc.communicate()
            pytest.fail(f"shell did not finish in {TIMEOUT} s")
        return output, proc.returncode

    return run


@pytest.fixture
def start_shell(tmp_path):
    """Return a function that starts the shell and leaves it running.

    Unlike run_shell, the test writes to proc.stdin step by step. Output goes
    to a file, so the test can read it while the shell is still running.
    """
    started = []
    out_path = tmp_path / "output"

    def start():
        with out_path.open("w") as out:   # the shell gets its own copy of this fd
            proc = subprocess.Popen(
                RUNNER + [SHELL_BIN],
                stdin=subprocess.PIPE,
                stdout=out,
                stderr=subprocess.STDOUT,
                text=True,
                cwd=tmp_path,
                start_new_session=True,   # own process group, like a terminal job
            )
        started.append(proc)
        return proc, out_path

    yield start

    # Runs after the test, passed or failed: leave no processes behind.
    for proc in started:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass   # the whole group has already exited
        proc.wait()
