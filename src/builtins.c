/*
 * builtins.c - commands the shell runs itself, without forking (Module 4).
 *
 * "exit" and "cd".
 */

#define _POSIX_C_SOURCE 200809L /* expose chdir() under -std=c11 */

#include <errno.h>  /* errno */
#include <stdio.h>  /* fprintf, stderr */
#include <stdlib.h> /* getenv */
#include <string.h> /* strcmp, strerror */
#include <unistd.h> /* chdir */

#include "builtins.h" /* enum builtin_result, run_builtin */

int is_builtin(const char *name)
{
    return strcmp(name, "cd") == 0 || strcmp(name, "exit") == 0;
}

enum builtin_result run_builtin(char *argv[])
{
    /* argv[0] is borrowed from main's line buffer (heap); "exit" is a string
       literal (read-only data). strcmp only reads both: returns 0 when equal. */
    if (strcmp(argv[0], "exit") == 0) {
        /* "exit" takes no arguments: any word after it is an error. The shell
           must not quit on a mistake, so report it and keep going. */
        if (argv[1] != NULL) {
            fprintf(stderr, "myshell: exit: too many arguments\n");
            return KEEP_GOING;
        }
        return QUIT; /* main breaks out of its loop and does the one free(line) */
    }

    if (strcmp(argv[0], "cd") == 0) {
        /* argv[1] is the directory, argv[2] would be an extra word. */
        if (argv[1] != NULL && argv[2] != NULL) {
            fprintf(stderr, "myshell: cd: too many arguments\n");
            return KEEP_GOING;
        }

        /* borrowed: points either into main's line buffer (argv[1]) or into
           the environment block the OS gave the process (getenv). Never freed. */
        const char *path = argv[1];
        if (path == NULL) { /* "cd" alone: go home */
            path = getenv("HOME"); /* NULL if HOME is not set */
            if (path == NULL) {
                fprintf(stderr, "myshell: cd: HOME not set\n");
                return KEEP_GOING; /* never pass NULL to chdir */
            }
        }

        /* chdir changes the working directory of THIS process: that is why
           cd cannot be an external program. Returns 0, or -1 with errno set. */
        if (chdir(path) == -1) {
            /* save nothing else between chdir and here: fprintf could change errno */
            fprintf(stderr, "myshell: cd: %s: %s\n", path, strerror(errno));
        }
        return KEEP_GOING; /* handled, whether it worked or printed an error */
    }

    /* Not a built-in we know: main will fork and exec it. */
    return EXTERNAL;
}
