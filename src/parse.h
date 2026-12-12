/*
 * parse.h - split a command line into words.
 *
 * The public part of the parser: what main.c (and the unit tests) need to know.
 * The code itself is in parse.c.
 */

#ifndef PARSE_H
#define PARSE_H

/* Most words one command line may have. An argv array needs MAX_ARGS + 1
   slots: one per word plus the NULL that ends the list. */
#define MAX_ARGS 64

/*
 * Splits line into words, in place.
 *
 * Words are separated by any run of spaces and tabs. The separator after each
 * word is overwritten with '\0', so every word becomes its own string inside
 * line's buffer. No memory is allocated.
 *
 * line:  the line to split. It is modified.
 * argv:  array to fill with pointers to the words, followed by NULL.
 *        The pointers are borrowed: they point into line's buffer, so they are
 *        valid only as long as that buffer is, and must never be freed.
 * slots: number of elements in argv; must be at least 1 (room for the NULL).
 *        At most slots - 1 words fit.
 *
 * Returns:
 *   0               no words (empty line, or only spaces and tabs)
 *   1 .. slots - 1  number of words; argv[count] is NULL
 *   slots           too many words; argv must not be used
 */
int parse_line(char *line, char *argv[], int slots);

/* What extract_redirects found wrong, if anything. */
enum redirect_result {
    REDIR_OK,           /* argv is a clean command; in/out are set or NULL */
    REDIR_MISSING_FILE, /* "<" or ">" with no file name after it */
    REDIR_DUPLICATE,    /* two "<" or two ">" in one command */
    REDIR_NO_COMMAND    /* nothing left once the redirections are removed */
};

/*
 * Removes "<" file and ">" file from argv and reports the file names.
 *
 * The operators must be separate words ("ls > out", not "ls>out"). They may
 * appear anywhere after the command name or before it ("> out ls" is legal).
 * argv is compacted in place and stays NULL-terminated; no memory is allocated.
 *
 * argv: the words from parse_line, ending with NULL. Modified.
 * in:   set to the word after "<", or NULL if there was none.
 * out:  set to the word after ">", or NULL if there was none.
 *       Both are borrowed: they point into the same buffer as argv's words.
 *
 * Returns REDIR_OK, or an error code. After an error argv, in and out must not be used.
 */
enum redirect_result extract_redirects(char *argv[], char **in, char **out);

/* A short message for an error code, e.g. "missing file name after < or >".
   Points at a string literal (read-only data): never freed. */
const char *redirect_error(enum redirect_result r);

/* What split_pipe found. */
enum pipe_result {
    PIPE_NONE,       /* no "|" in the line: argv is one command, unchanged */
    PIPE_OK,         /* exactly one "|": argv is the left command, *right the right one */
    PIPE_EMPTY_SIDE, /* "|" at the start or end of the line, or nothing between two */
    PIPE_TOO_MANY    /* more than one "|" (not supported) */
};

/*
 * Splits argv at the "|" word, in place. The "|" slot is overwritten with
 * NULL, so argv now ends where the left command ends, and *right points at
 * the first word of the right command inside the same array (borrowed: no
 * memory is allocated or copied). "|" must be a separate word ("a | b").
 *
 * argv:  words from parse_line, ending with NULL. Modified only on PIPE_OK.
 * right: set only on PIPE_OK.
 */
enum pipe_result split_pipe(char *argv[], char ***right);

/* Message for PIPE_EMPTY_SIDE / PIPE_TOO_MANY (a string literal: never freed). */
const char *pipe_error(enum pipe_result r);

#endif /* PARSE_H */
