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
