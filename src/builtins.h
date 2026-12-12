/*
 * builtins.h - commands the shell runs itself, without forking (Module 4).
 *
 * The public part of the built-ins: what main.c needs to know.
 * The code itself is in builtins.c.
 */

#ifndef BUILTINS_H
#define BUILTINS_H

/* What run_builtin tells main about the command it was given. */
enum builtin_result {
    EXTERNAL,   /* not a built-in: main must fork and exec it (run_command) */
    KEEP_GOING, /* a built-in that is handled (even if it printed an error): show the next prompt */
    QUIT        /* the user asked to leave the shell: main must break out of its loop */
};

/*
 * Checks whether argv[0] is a built-in ("cd" or "exit") and, if so, runs it
 * inside the shell process itself. No fork: the shell's own state must change.
 *
 * argv: the command's words, ending with NULL (as parse_line fills it).
 *       Must hold at least one word. Only read, never changed or freed.
 *
 * Returns:
 *   EXTERNAL    argv[0] is not a built-in; nothing was done
 *   KEEP_GOING  the built-in was handled; any error was already printed on stderr
 *   QUIT        "exit" was typed correctly; main must stop the loop
 */
enum builtin_result run_builtin(char *argv[]);

/* 1 if name is a built-in ("cd" or "exit"), 0 otherwise. Only reads name. */
int is_builtin(const char *name);

#endif /* BUILTINS_H */
