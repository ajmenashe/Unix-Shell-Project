# Unix Shell Project

A minimal Unix command interpreter (a small bash) written in C for Linux.

## What it does
- Prompt loop; reads a line, splits it into words (up to 64, spaces and tabs); exits cleanly on Ctrl+D
- Runs external programs as child processes (`fork`, `execvp`, `waitpid`)
- Built-in commands `cd` and `exit`, run inside the shell itself (`chdir` must change the shell's own directory)
- I/O redirection with `>` and `<` (`open`, `dup2`): the child sets up the file, then `exec`s
- One pipe: `cmd1 | cmd2` (`pipe`, `dup2`, every unused end closed, wait for both)
- Ctrl+C stops the running command, not the shell (`sigaction`, `EINTR`; children restore the default action before `exec`)

## Source layout
| File | What it does |
|---|---|
| `src/main.c` | the prompt loop: read a line, parse, dispatch |
| `src/parse.c` | `parse_line` (words), `extract_redirects` (`<` `>`), `split_pipe` (`|`); all in place, no allocation |
| `src/builtins.c` | `cd`, `exit` |
| `src/exec.c` | `run_command`, `run_pipeline`; fork/exec/wait, redirection, pipe plumbing |
| `src/signals.c` | SIGINT handler and restore-default for children |

`docs/memory.md` lists every buffer: where it lives, who owns it, where it is freed.

## Build and run
Needs a C compiler (gcc or clang) and make. The tests also need Python 3 with pytest
(`requirements-dev.txt`). Valgrind is optional (Linux only).

```bash
make              # build ./myshell (gcc -std=c11 -Wall -Wextra -Werror)
./myshell         # start the shell; Ctrl+D to exit
make test         # run the automated tests
make valgrind     # run the same tests under Valgrind (Linux): any leak or memory error fails
make asan         # rebuild with AddressSanitizer + UBSan and run the tests
make clean        # remove build output
```

If your Python doesn't allow installing packages system-wide (Homebrew on macOS), use a virtual environment:

```bash
python3 -m venv .venv
.venv/bin/pip install -r requirements-dev.txt
make test PYTHON=.venv/bin/python
```

## Tests
`make test` runs two kinds of tests (111 in total):
- **39 unit tests** (`tests/test_parse.c`) call the parser directly with tricky inputs
- **72 shell tests** (pytest, `tests/test_shell.py`) pipe input into `./myshell` and compare its output and exit status;
  they cover redirection, pipes, built-ins, and Ctrl+C (SIGINT is sent to the shell's process group, as a terminal does)

All of them also run under Valgrind and under AddressSanitizer + UBSan, on Linux in CI.
The code is about 700 lines of C in `src/*.c` (880 with headers).

## Known limitations
- **No quotes.** Quote characters are ordinary characters: `echo "a  b"` becomes
  the words `echo`, `"a`, `b"`, and the extra space inside the quotes is lost.
- **At most 64 words** per line; a longer line prints
  `myshell: too many arguments (max 64)` and is ignored.
- **Only `cd` and `exit` are built in.** `cd` takes at most one directory
  (no argument: `$HOME`); there is no `cd -`, no `~` expansion and no `$PWD` update.
  `exit` takes no status argument and always leaves with status 0.
- **Redirection** needs `<` and `>` as separate words (`ls > out`, not `ls>out`),
  at most one of each per command, and is refused for the built-ins. There is no
  `>>` and no `2>`.
- **One pipe only**, with `|` as a separate word. `<` is allowed only on the left
  side and `>` only on the right. Built-ins can't be used in a pipeline.
- **Ctrl+C** only handles `SIGINT`; there is no job control, so Ctrl+Z is not handled.
- **The exit status isn't kept.** There is no `$?`.

## Development environment
Developed on macOS and built and tested on Linux in an Ubuntu 24.04 Docker container:

```bash
make docker-build   # build the Ubuntu image (gcc, make, valgrind, pytest)
make docker-shell   # open a shell in Ubuntu with this repo at /work
make docker-test    # clean build + tests + Valgrind inside Ubuntu
```

GitHub Actions builds and tests every push on `ubuntu-latest`, including the Valgrind and sanitizer runs.

## Sample session
```
myshell> echo hello
hello
myshell> ls -d /
/
myshell> nosuchcmd
myshell: nosuchcmd: No such file or directory
myshell> /etc
myshell: /etc: Permission denied
myshell> echo hello > /tmp/greeting
myshell> cat < /tmp/greeting
hello
myshell> ls /etc | grep passwd
passwd
myshell> sleep 10
^C
myshell> cd /tmp
myshell> pwd
/tmp
myshell> cd /nonexistent
myshell: cd: /nonexistent: No such file or directory
myshell> exit
```

## How I used AI tools
Built with Claude Code as a pair programmer and tutor. I made logic decisions, Claude
wrote the code, and I manually went over it. I required tests for each feature, decided
what they cover, and manually verified the test results on Ubuntu and in CI.
