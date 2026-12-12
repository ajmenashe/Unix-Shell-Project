/*
 * main.c - the shell's main loop.
 *
 * Shows a prompt, reads one line at a time, splits it into words and runs
 * the command. Exits cleanly at the end of input (Ctrl+D, or when piped
 * input runs out).
 */

#define _POSIX_C_SOURCE 200809L /* expose getline() and isatty() under -std=c11 */

#include <errno.h>  /* errno, EINTR */
#include <stdio.h>  /* getline, clearerr, fputs, fprintf, fflush, ferror, perror */
#include <stdlib.h> /* free, EXIT_SUCCESS, EXIT_FAILURE */
#include <unistd.h> /* isatty, STDIN_FILENO */

#include "builtins.h" /* run_builtin, is_builtin, enum builtin_result */
#include "exec.h"  /* run_command */
#include "signals.h" /* install_sigint_handler */
#include "parse.h" /* parse_line, extract_redirects, MAX_ARGS */

#define PROMPT "myshell> " /* string literal: read-only data, never freed */

int main(void)
{
    /* stack: the pointer variable. NULL = no heap buffer yet; getline
       allocates one and writes its address here through &line. */
    char *line = NULL;

    /* stack: size of the heap buffer in bytes (0 = none yet); getline updates it. */
    size_t cap = 0;

    /* stack: 1 if a person is typing at a terminal, 0 if input is piped or redirected. */
    int interactive = isatty(STDIN_FILENO);

    /* Ctrl+C must not kill the shell. Installed once; children undo it before exec. */
    if (install_sigint_handler() == -1) {
        return EXIT_FAILURE; /* error already printed; nothing allocated yet */
    }

    for (;;) {
        if (interactive) {
            fputs(PROMPT, stdout);
            /* The prompt has no '\n', so stdio would keep it in its buffer.
               fflush does the actual write() to the terminal; check it. */
            if (fflush(stdout) == EOF) {
                perror("myshell: fflush");
                free(line); /* free on every exit path */
                return EXIT_FAILURE;
            }
        }

        /* heap: first call mallocs the buffer; later calls reuse it, or
           realloc it bigger (it may move). Owned by main, freed after the loop. */
        errno = 0; /* getline sets errno only on a real error; clear any old value
                      (e.g. EINTR left by waitpid) so EOF is not mistaken for Ctrl+C */
        ssize_t len = getline(&line, &cap, stdin);

        if (len == -1) {
            if (errno == EINTR) {
                /* Ctrl+C while waiting for input. The handler already printed
                   a newline. Clear the stream's error flag, or every later
                   getline would fail at once, and show the prompt again. */
                clearerr(stdin);
                continue;
            }
            if (ferror(stdin)) { /* a real read error, not end of input */
                perror("myshell: getline");
                free(line);
                return EXIT_FAILURE;
            }
            /* End of input: Ctrl+D, or the piped input ran out. */
            if (interactive) {
                fputs("\n", stdout); /* so the terminal's own prompt starts on a new line */
            }
            break;
        }

        /* Strip the newline in place: writes '\0' into the heap buffer, no new memory.
           The last line of a file may have no '\n', so check before removing it. */
        if (len > 0 && line[len - 1] == '\n') {
            line[len - 1] = '\0';
        }

        /* stack (main's frame): one slot per word plus the NULL at the end.
           Filled with borrowed pointers into line's heap buffer: never freed,
           and only valid until the next getline reuses the buffer. */
        char *argv[MAX_ARGS + 1];

        int n = parse_line(line, argv, MAX_ARGS + 1);

        if (n == MAX_ARGS + 1) { /* too many words: argv must not be used */
            fprintf(stderr, "myshell: too many arguments (max %d)\n", MAX_ARGS);
            continue; /* ignore this line, show the prompt again */
        }
        if (n == 0) { /* empty line, or only spaces and tabs */
            continue;
        }

        /* A line with "|" is a pipeline: cut argv in two at the bar. stack:
           `right` is a borrowed pointer into argv (or NULL for no pipe). */
        char **right = NULL;
        enum pipe_result pr = split_pipe(argv, &right);
        if (pr == PIPE_EMPTY_SIDE || pr == PIPE_TOO_MANY) {
            fprintf(stderr, "myshell: %s\n", pipe_error(pr));
            continue;
        }

        /* Pull "< file" and "> file" out of argv. stack: two pointers, filled
           with borrowed pointers into the line buffer (or NULL). */
        char *in = NULL;
        char *out = NULL;
        enum redirect_result rr = extract_redirects(argv, &in, &out);
        if (rr != REDIR_OK) {
            fprintf(stderr, "myshell: %s\n", redirect_error(rr));
            continue;
        }

        if (pr == PIPE_OK) {
            /* Right side: its "> file" is allowed, its "< file" is not (its
               input is the pipe). The left side's ">" is likewise not allowed. */
            char *rin = NULL;
            char *rout = NULL;
            rr = extract_redirects(right, &rin, &rout);
            if (rr != REDIR_OK) {
                fprintf(stderr, "myshell: %s\n", redirect_error(rr));
                continue;
            }
            if (out != NULL || rin != NULL) {
                fprintf(stderr, "myshell: output of the left side goes to the pipe, "
                                "input of the right side comes from it\n");
                continue;
            }
            if (is_builtin(argv[0]) || is_builtin(right[0])) {
                fprintf(stderr, "myshell: built-ins can't be used in a pipeline\n");
                continue;
            }
            (void)run_pipeline(argv, in, right, rout);
            continue;
        }

        /* A built-in runs inside the shell, so redirecting it would mean
           changing the shell's own descriptors. Not supported: say so. */
        if ((in != NULL || out != NULL) && is_builtin(argv[0])) {
            fprintf(stderr, "myshell: %s: redirection is not supported for built-ins\n", argv[0]);
            continue;
        }

        /* Built-ins run inside the shell itself, before any fork. stack: result
           is one small enum value, gone at the end of this loop pass. */
        enum builtin_result result = run_builtin(argv);

        if (result == QUIT) { /* "exit": leave the loop; free(line) is below it */
            break;
        } else if (result == KEEP_GOING) { /* a built-in ran (maybe with an error): next prompt */
            continue;
        }
        /* result == EXTERNAL: not a built-in, so fall through and fork. */

        /* Run the program argv[0] with the arguments in argv, and wait for it.
           argv is passed as the address of its first slot: run_command
           only reads it. Errors were already printed by run_command, and
           version 1 has no $?, so the returned status isn't used yet. */
        (void)run_command(argv, in, out);
    }

    free(line); /* the one free for the one heap buffer */
    return EXIT_SUCCESS;
}
