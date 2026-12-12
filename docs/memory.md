# Memory map

Where everything in the shell lives, who owns it, and when it is freed.
Updated in the same commit as the code that changes it.

## The regions of a running process
```
high addresses
+---------------------------+
| stack                     |  local variables of each function call;
|   (grows down)            |  freed automatically when the function returns
|            |              |
|            v              |
|                           |
|            ^              |
|            |              |
|   (grows up)              |
| heap                      |  malloc / realloc / getline / strdup;
|                           |  lives until free() (or the process ends)
+---------------------------+
| static / global data      |  globals and `static` variables; whole program
+---------------------------+
| read-only data            |  string literals ("myshell> "); never freed
+---------------------------+
| code (text)               |  the compiled machine instructions
+---------------------------+
low addresses
```
Plus: **borrowed** pointers point into memory someone else owns and are never freed
through that pointer.

`fork` gives the child a copy of all of these. `exec` throws the child's copy away and
loads the new program. When a process ends, the OS takes back all its memory.

## Allocations and important buffers

| Name | Region | Size | Owner | Lifetime | Freed where |
|---|---|---|---|---|---|
| `line` (the pointer variable) | stack (`main`) | 8 bytes | `main` | while `main` runs | automatic |
| buffer that `line` points to | heap | `cap` bytes, grows with long lines | `main` (allocated by `getline`) | from the first `getline` until the end of `main` | `free(line)` after the loop, and before each `return EXIT_FAILURE` |
| `cap`, `len`, `interactive` | stack (`main`) | 8 / 8 / 4 bytes | `main` | while `main` runs (`len`: one loop pass) | automatic |
| `argv` array (`MAX_ARGS + 1` slots) | stack (`main`, inside the loop) | 65 × 8 = 520 bytes | `main` | one loop pass; its contents are valid only until the next `getline` | automatic |
| `argv[0]`, `argv[1]`, ... | borrowed: point into `line`'s heap buffer | 8 bytes each (just addresses) | nobody (`main` owns the buffer they point into) | until the next `getline` reuses the buffer | **never** freed: freeing them would free the line buffer or an address `malloc` never returned |
| the words' characters | heap, inside `line`'s buffer (separators overwritten with `'\0'`) | no extra memory | `main` | same as the buffer | with the buffer, by `free(line)` |
| `count`, `p` in `parse_line` | stack (`parse_line`) | 4 / 8 bytes | `parse_line` | one call | automatic, when `parse_line` returns |
| `n` | stack (`main`, inside the loop) | 4 bytes | `main` | one loop pass | automatic |
| `argv` parameter of `run_command` | stack (`run_command`) | 8 bytes (a `char **`: the address of `main`'s `argv[0]` slot) | `run_command` | one call | automatic, when `run_command` returns; only reads `main`'s array, never frees anything |
| `pid` in `run_command` | stack (`run_command`) | 4 bytes (`pid_t`) | `run_command` | one call; after `fork` it exists in both processes (0 in the child, the child's PID in the parent) | automatic |
| `status` in `run_command` | stack (`run_command`, parent only) | 4 bytes | `run_command` | one call; filled in by `waitpid` | automatic; the returned number is a copy |
| the child's copy of everything (stacks, `line`'s heap buffer, globals, file descriptor table) | a separate process made by `fork` | same as the parent's | the child process | from `fork` until `execvp` replaces it, or `_exit(127)` | never by `free`: `execvp` discards it all, or the kernel frees it all when the child ends |
| `result` | stack (`main`, inside the loop) | 4 bytes (`enum builtin_result`: `EXTERNAL`, `KEEP_GOING` or `QUIT`) | `main` | one loop pass | automatic |
| `argv` parameter of `run_builtin` | stack (`run_builtin`) | 8 bytes (a `char **`: the address of `main`'s `argv[0]` slot) | `run_builtin` | one call | automatic; only reads `main`'s array, never frees anything |
| `path` in `run_builtin` (`cd`) | stack (`run_builtin`) | 8 bytes (a `const char *`) | `run_builtin` | one call | automatic. **Borrowed**: points into `line`'s heap buffer (`cd dir`) or into the environment block the OS gave the process (`getenv("HOME")`); never freed |
| `"exit"`, `"cd"`, `"HOME"` and the error-message strings | read-only data | a few bytes each | the program | whole program | never |
| (no new heap) | - | - | - | - | The built-ins allocate nothing: `exit` leaves through `main`'s `break` to the one `free(line)`; `cd` calls `chdir` in the shell process itself (no fork, so no child copy) |
| `in`, `out` (in `main`) | stack (`main`, inside the loop) | 8 bytes each (`char *`) | `main` | one loop pass | automatic. **Borrowed**: NULL, or point into `line`'s heap buffer (the file-name words); never freed |
| `rr` | stack (`main`, inside the loop) | 4 bytes (`enum redirect_result`) | `main` | one loop pass | automatic |
| `w`, `r`, `target`, `file` in `extract_redirects` | stack (`extract_redirects`) | 4 / 4 / 8 / 8 bytes | `extract_redirects` | one call | automatic. `file` and `target` are borrowed pointers (into `line`'s buffer / into `main`'s `in` and `out` variables); the function compacts `main`'s `argv` array in place and allocates nothing |
| `in`, `out` parameters of `run_command` | stack (`run_command`) | 8 bytes each (`const char *`) | `run_command` | one call | automatic; borrowed from `main`, only read |
| `fd` in `redirect` (child only) | stack (`redirect`) + one kernel file-table entry | 4 bytes (an `int` index into the descriptor table) | the child process | from `open` to `close(fd)`; the open file itself stays as descriptor 0 or 1 until the program ends | `close(fd)` after `dup2`. The kernel closes everything when the child ends. The shell's own descriptor table is never changed: `open`/`dup2` run only in the child |
| the child's descriptor table | kernel, per process | 0 = stdin, 1 = stdout, 2 = stderr, plus any redirected file | the child | copied by `fork`; after `dup2(fd, 0 or 1)` slot 0/1 points at the file; survives `execvp` | closed by the kernel when the child ends |
| redirection error strings | read-only data | a few bytes each | the program | whole program | never (`redirect_error` returns pointers to literals) |
| `right`, `pr` (in `main`) | stack (`main`, inside the loop) | 8 / 4 bytes | `main` | one loop pass | automatic. `right` is **borrowed**: the address of a slot inside `main`'s `argv` array (or NULL); never freed. `split_pipe` overwrites the `"|"` slot with NULL, so one array holds both commands; no allocation |
| `rin`, `rout` (in `main`, pipeline only) | stack | 8 bytes each | `main` | one loop pass | automatic; borrowed pointers into `line`'s buffer |
| `fds[2]` in `run_pipeline` | stack (`run_pipeline`) + a kernel pipe buffer | 8 bytes (two `int` descriptor numbers); the pipe buffer is kernel memory (about 64 KiB on Linux) | `run_pipeline` (the shell) | from `pipe` until both ends are closed | `close(fds[0])`, `close(fds[1])` in the shell right after both forks; each child closes both after `dup2`; the kernel frees the pipe when every end is closed |
| `left_pid`, `right_pid`, `status` | stack (`run_pipeline`) | 4 bytes each | `run_pipeline` | one call | automatic; both children are reaped with `waitpid` |
| the children's copies (pipeline) | two processes made by `fork` | same as the shell's | the children | until `execvp` replaces them or `_exit` | never by `free`; they inherit the pipe ends, which is why each must `close` both |
| `sa` in `set_sigint` | stack (`set_sigint`) | one `struct sigaction` | `set_sigint` | one call; the kernel copies it during `sigaction`, so it may die right after | automatic |
| the SIGINT disposition | kernel, per process (not a variable) | - | the shell process | set once at start; **inherited by `fork`**; `restore_sigint_default` resets it in each child before `exec` | no free: it is a setting. `exec` would reset a handler anyway (the handler's code is gone), but the child runs the shell's code between `fork` and `exec` |
| `saved_errno`, `r` in `on_sigint` | stack (the signal handler's frame, pushed on top of whatever was running) | 4 / 8 bytes | the handler | one signal delivery | automatic. The handler allocates nothing and calls only `write` (async-signal-safe) |
| `"\n"` written by the handler | read-only data | 2 bytes | the program | whole program | never |
| `errno` (reset before each `getline`) | thread-local static data (libc) | 4 bytes | libc | whole program | never; `main` sets it to 0 so a stale `EINTR` from `waitpid` is not mistaken for Ctrl+C at EOF |
| `"myshell> "` (`PROMPT`) | read-only data | 10 bytes | the program | whole program | never |
| `stdin` / `stdout` and their buffers | libc | managed by libc | libc | whole program | by libc at exit; never by us |
| (whole shell) | - | - | - | - | The whole shell has one heap allocation, `line` (from `getline`), freed once before `main` returns; everything else is stack, read-only data, or kernel state (descriptors, pipe buffer, signal dispositions) |
