"""End-to-end tests: pipe input into the shell, check its output and exit status."""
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
