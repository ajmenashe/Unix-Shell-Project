/*
 * parse.c - split a command line into words, in place.
 * The contract (arguments, return values, memory) is described in parse.h.
 */

#include "parse.h"

#include <stddef.h> /* NULL */
#include <string.h> /* strcmp */

/* 1 if c separates words (space or tab), 0 otherwise.
   static: private to this file; no other file can call it. */
static int is_separator(char c)
{
    return c == ' ' || c == '\t';
}

int parse_line(char *line, char *argv[], int slots)
{
    int count = 0;  /* stack: words found so far */
    char *p = line; /* stack: scanning position; borrowed, points into line's buffer */

    for (;;) {
        /* Skip every separator before the next word
           (this also handles leading and trailing spaces). */
        while (is_separator(*p)) {
            p++;
        }

        if (*p == '\0') { /* end of the line: no more words */
            break;
        }

        /* There is another word. Only slots - 1 words fit: the last slot is for NULL. */
        if (count == slots - 1) {
            return slots; /* too many words; argv must not be used */
        }

        argv[count] = p; /* borrowed: the word starts here, inside line's buffer */
        count++;

        /* Walk to the end of the word. */
        while (*p != '\0' && !is_separator(*p)) {
            p++;
        }

        if (*p == '\0') { /* the word was the last thing on the line */
            break;
        }

        *p = '\0'; /* cut: overwrite the separator, so the word ends here */
        p++;       /* continue scanning after the cut */
    }

    argv[count] = NULL; /* end the list */
    return count;
}

/* 1 if word is the redirection operator "<" or ">". */
static int is_redirect(const char *word)
{
    return strcmp(word, "<") == 0 || strcmp(word, ">") == 0;
}

enum redirect_result extract_redirects(char *argv[], char **in, char **out)
{
    *in = NULL;  /* writes through the caller's pointers: their stack variables */
    *out = NULL;

    int w = 0; /* stack: next free slot in the cleaned-up argv (write position) */

    /* r is the read position. argv[r] is always at or ahead of argv[w],
       so writing argv[w] never destroys a word we haven't read yet. */
    for (int r = 0; argv[r] != NULL; ) {
        if (!is_redirect(argv[r])) {
            argv[w++] = argv[r++]; /* a normal word: keep it */
            continue;
        }

        char *file = argv[r + 1]; /* safe: argv[r] is not NULL, so slot r + 1 exists */
        if (file == NULL || is_redirect(file)) {
            return REDIR_MISSING_FILE; /* "ls >" or "ls > <" */
        }

        /* argv[r][0] is '<' or '>'; pick which of the caller's variables to fill. */
        char **target = (argv[r][0] == '<') ? in : out;
        if (*target != NULL) {
            return REDIR_DUPLICATE; /* this direction was already given */
        }
        *target = file; /* borrowed: points into the line buffer */
        r += 2;         /* skip the operator and the file name */
    }

    argv[w] = NULL; /* re-end the (shorter) list */

    if (w == 0) {
        return REDIR_NO_COMMAND; /* e.g. "> out" */
    }
    return REDIR_OK;
}

const char *redirect_error(enum redirect_result r)
{
    switch (r) {
    case REDIR_MISSING_FILE: return "missing file name after < or >";
    case REDIR_DUPLICATE:    return "more than one < or > in a command";
    case REDIR_NO_COMMAND:   return "no command before the redirection";
    case REDIR_OK:           break;
    }
    return "ok";
}

enum pipe_result split_pipe(char *argv[], char ***right)
{
    int bar = -1; /* stack: index of the "|" word, or -1 if none seen yet */

    for (int i = 0; argv[i] != NULL; i++) {
        if (strcmp(argv[i], "|") != 0) {
            continue;
        }
        if (bar != -1) {
            return PIPE_TOO_MANY; /* a second "|" */
        }
        bar = i;
    }

    if (bar == -1) {
        return PIPE_NONE;
    }
    /* Nothing before the bar, or nothing after it (the slot after is NULL). */
    if (bar == 0 || argv[bar + 1] == NULL) {
        return PIPE_EMPTY_SIDE;
    }

    argv[bar] = NULL;      /* the left command now ends here */
    *right = &argv[bar + 1]; /* borrowed: address of a slot inside the caller's array */
    return PIPE_OK;
}

const char *pipe_error(enum pipe_result r)
{
    switch (r) {
    case PIPE_EMPTY_SIDE: return "missing command next to |";
    case PIPE_TOO_MANY:   return "only one | is supported";
    case PIPE_NONE:
    case PIPE_OK:         break;
    }
    return "ok";
}
