/*
 * test_parse.c - unit tests for parse_line and extract_redirects (src/parse.c).
 *
 * Calls parse_line directly with tricky inputs and checks the return value,
 * every word, the NULL at the end, and that nothing is written past the slots
 * it was given. Built and run by `make test` (and under Valgrind by `make valgrind`).
 */

#include <stdio.h>  /* printf, snprintf */
#include <string.h> /* strcmp, strcat */

#include "../src/parse.h" /* path relative to this file */

#define BUF_SIZE 1024 /* big enough for every test line, including 65 words */

static int passed = 0; /* static data: counters for the whole run */
static int failed = 0;

/* A unique address to fill unused argv slots with, so we can see whether
   parse_line wrote past the slots it was given. static: lives the whole run. */
static char sentinel_byte;
#define SENTINEL (&sentinel_byte)

static void report(const char *name, int ok, const char *why)
{
    if (ok) {
        printf("PASS  %s\n", name);
        passed++;
    } else {
        printf("FAIL  %s: %s\n", name, why);
        failed++;
    }
}

/*
 * Parse `input` with an argv of `slots` slots and compare with what we expect.
 * want_n:     expected return value.
 * want_words: expected words (only checked when want_n < slots, i.e. success).
 */
static void check(const char *name, const char *input, int slots,
                  int want_n, const char *const want_words[])
{
    /* stack: a writable copy of the input. parse_line writes '\0' into the
       line, and a string literal like "ls -l" is read-only: passing it
       directly would crash. */
    char buf[BUF_SIZE];
    int len = snprintf(buf, sizeof buf, "%s", input);
    if (len < 0 || len >= (int)sizeof buf) {
        report(name, 0, "test input too long for BUF_SIZE");
        return;
    }

    /* stack: always the full size; only the first `slots` are given to parse_line.
       Fill every slot with SENTINEL first. */
    char *argv[MAX_ARGS + 1];
    for (int i = 0; i < MAX_ARGS + 1; i++) {
        argv[i] = SENTINEL;
    }

    int n = parse_line(buf, argv, slots);

    if (n != want_n) {
        char why[64];
        snprintf(why, sizeof why, "returned %d, expected %d", n, want_n);
        report(name, 0, why);
        return;
    }

    /* Nothing may be written past the slots parse_line was given. */
    for (int i = slots; i < MAX_ARGS + 1; i++) {
        if (argv[i] != SENTINEL) {
            report(name, 0, "wrote past the end of the slots it was given");
            return;
        }
    }

    if (n == slots) { /* too many words: argv must not be used, nothing else to check */
        report(name, 1, NULL);
        return;
    }

    for (int i = 0; i < n; i++) {
        /* Every word must point inside buf: borrowed, not copied. */
        if (argv[i] < buf || argv[i] >= buf + sizeof buf) {
            report(name, 0, "a word does not point into the line's buffer");
            return;
        }
        if (strcmp(argv[i], want_words[i]) != 0) {
            report(name, 0, "a word is wrong");
            return;
        }
    }
    if (argv[n] != NULL) {
        report(name, 0, "the list does not end with NULL");
        return;
    }
    report(name, 1, NULL);
}

/* Builds "w w w ... w" with `count` words into buf (stack memory of the caller). */
static void make_words(char *buf, int count)
{
    buf[0] = '\0';
    for (int i = 0; i < count; i++) {
        strcat(buf, "w ");
    }
}

/* The words are cut in place: argv[0] is the buffer itself, and the
   separator after "ls" became '\0'. */
static void test_in_place(void)
{
    char buf[] = "ls -l"; /* stack array: a writable copy of the literal */
    char *argv[MAX_ARGS + 1];

    int n = parse_line(buf, argv, MAX_ARGS + 1);

    report("in place: argv[0] is the buffer, the space became '\\0'",
           n == 2 && argv[0] == buf && buf[2] == '\0' && argv[1] == buf + 3,
           "words were not cut in place");
}

/*
 * Runs parse_line then extract_redirects on `input` and compares the result.
 * want_res:   expected enum redirect_result.
 * want_words: expected remaining words (checked only for REDIR_OK), NULL-ended list.
 * want_in / want_out: expected file names, or NULL for "none" (checked only for REDIR_OK).
 */
static void check_redirect(const char *name, const char *input, enum redirect_result want_res,
                           const char *const want_words[], const char *want_in,
                           const char *want_out)
{
    char buf[BUF_SIZE]; /* stack: writable copy of the input */
    snprintf(buf, sizeof buf, "%s", input);

    char *argv[MAX_ARGS + 1];
    char *in = SENTINEL; /* must be overwritten (with NULL or a name) */
    char *out = SENTINEL;

    parse_line(buf, argv, MAX_ARGS + 1);
    enum redirect_result res = extract_redirects(argv, &in, &out);

    if (res != want_res) {
        report(name, 0, "wrong result code");
        return;
    }
    if (res != REDIR_OK) {
        report(name, 1, NULL);
        return;
    }
    int i = 0;
    for (; want_words[i] != NULL; i++) {
        if (argv[i] == NULL || strcmp(argv[i], want_words[i]) != 0) {
            report(name, 0, "a remaining word is wrong");
            return;
        }
    }
    if (argv[i] != NULL) {
        report(name, 0, "argv has extra words or is not NULL-terminated where expected");
        return;
    }
    if ((want_in == NULL) != (in == NULL) || (in != NULL && strcmp(in, want_in) != 0)) {
        report(name, 0, "wrong input file");
        return;
    }
    if ((want_out == NULL) != (out == NULL) || (out != NULL && strcmp(out, want_out) != 0)) {
        report(name, 0, "wrong output file");
        return;
    }
    report(name, 1, NULL);
}

/* split_pipe on `input`: expected result, left words, right words (NULL-ended lists). */
static void check_pipe(const char *name, const char *input, enum pipe_result want,
                       const char *const want_left[], const char *const want_right[])
{
    char buf[BUF_SIZE];
    snprintf(buf, sizeof buf, "%s", input);
    char *argv[MAX_ARGS + 1];
    char **right = NULL;

    parse_line(buf, argv, MAX_ARGS + 1);
    enum pipe_result res = split_pipe(argv, &right);

    if (res != want) {
        report(name, 0, "wrong result code");
        return;
    }
    if (res == PIPE_OK) {
        for (int i = 0; ; i++) {
            if ((argv[i] == NULL) != (want_left[i] == NULL) ||
                (argv[i] != NULL && strcmp(argv[i], want_left[i]) != 0)) {
                report(name, 0, "left side is wrong");
                return;
            }
            if (argv[i] == NULL) break;
        }
        for (int i = 0; ; i++) {
            if (right == NULL || (right[i] == NULL) != (want_right[i] == NULL) ||
                (right[i] != NULL && strcmp(right[i], want_right[i]) != 0)) {
                report(name, 0, "right side is wrong");
                return;
            }
            if (right[i] == NULL) break;
        }
    } else if (res == PIPE_NONE && right != NULL) {
        report(name, 0, "right was set without a pipe");
        return;
    }
    report(name, 1, NULL);
}

int main(void)
{
    const int S = MAX_ARGS + 1; /* the usual number of slots: 65 */

    check("one word", "ls", S, 1, (const char *const[]){"ls"});
    check("normal command", "ls -l /tmp", S, 3, (const char *const[]){"ls", "-l", "/tmp"});
    check("leading, repeated and trailing spaces", "  ls   -l  ", S, 2,
          (const char *const[]){"ls", "-l"});
    check("tab as separator", "ls\t-l", S, 2, (const char *const[]){"ls", "-l"});
    check("mix of spaces and tabs", "ls \t  \t-l", S, 2, (const char *const[]){"ls", "-l"});
    check("empty line", "", S, 0, NULL);
    check("only spaces", "     ", S, 0, NULL);
    check("only tabs", "\t\t", S, 0, NULL);
    check("small array (3 slots), 2 words fit", "a b", 3, 2, (const char *const[]){"a", "b"});
    check("small array (3 slots), 3 words is too many", "a b c", 3, 3, NULL);
    check("quotes are ordinary characters (v1)", "echo \"a b\"", S, 3,
          (const char *const[]){"echo", "\"a", "b\""});

    /* The limit: exactly 64 words fit; 65 is too many. */
    char line[BUF_SIZE]; /* stack */
    const char *ws[MAX_ARGS];
    for (int i = 0; i < MAX_ARGS; i++) {
        ws[i] = "w";
    }
    make_words(line, MAX_ARGS);
    check("exactly 64 words (the limit)", line, S, MAX_ARGS, ws);
    make_words(line, MAX_ARGS + 1);
    check("65 words is too many", line, S, S, NULL);

    test_in_place();

    /* ---- extract_redirects ---- */
    check_redirect("no redirection", "ls -l", REDIR_OK, (const char *const[]){"ls", "-l", NULL}, NULL, NULL);
    check_redirect("output only", "ls > out.txt", REDIR_OK, (const char *const[]){"ls", NULL}, NULL, "out.txt");
    check_redirect("input only", "wc -l < in.txt", REDIR_OK, (const char *const[]){"wc", "-l", NULL}, "in.txt", NULL);
    check_redirect("both", "sort < a > b", REDIR_OK, (const char *const[]){"sort", NULL}, "a", "b");
    check_redirect("both, other order", "sort > b < a", REDIR_OK, (const char *const[]){"sort", NULL}, "a", "b");
    check_redirect("redirection in the middle", "echo hi > f there", REDIR_OK,
                   (const char *const[]){"echo", "hi", "there", NULL}, NULL, "f");
    check_redirect("redirection before the command", "> f echo hi", REDIR_OK,
                   (const char *const[]){"echo", "hi", NULL}, NULL, "f");
    check_redirect("missing file at the end", "ls >", REDIR_MISSING_FILE, NULL, NULL, NULL);
    check_redirect("missing file, next word is an operator", "ls > < f", REDIR_MISSING_FILE, NULL, NULL, NULL);
    check_redirect("missing input file", "cat <", REDIR_MISSING_FILE, NULL, NULL, NULL);
    check_redirect("two outputs", "ls > a > b", REDIR_DUPLICATE, NULL, NULL, NULL);
    check_redirect("two inputs", "cat < a < b", REDIR_DUPLICATE, NULL, NULL, NULL);
    check_redirect("no command", "> out", REDIR_NO_COMMAND, NULL, NULL, NULL);
    check_redirect("no command, both operators", "< a > b", REDIR_NO_COMMAND, NULL, NULL, NULL);
    check_redirect("operators must be separate words (no split of 'ls>out')", "ls>out", REDIR_OK,
                   (const char *const[]){"ls>out", NULL}, NULL, NULL);

    /* ---- split_pipe ---- */
    check_pipe("no pipe", "ls -l", PIPE_NONE, NULL, NULL);
    check_pipe("one pipe", "ls -l | grep c", PIPE_OK,
               (const char *const[]){"ls", "-l", NULL}, (const char *const[]){"grep", "c", NULL});
    check_pipe("one word each side", "a | b", PIPE_OK,
               (const char *const[]){"a", NULL}, (const char *const[]){"b", NULL});
    check_pipe("redirection words stay with their side", "cat < in | sort > out", PIPE_OK,
               (const char *const[]){"cat", "<", "in", NULL},
               (const char *const[]){"sort", ">", "out", NULL});
    check_pipe("bar first", "| cat", PIPE_EMPTY_SIDE, NULL, NULL);
    check_pipe("bar last", "ls |", PIPE_EMPTY_SIDE, NULL, NULL);
    check_pipe("only a bar", "|", PIPE_EMPTY_SIDE, NULL, NULL);
    check_pipe("two bars", "a | b | c", PIPE_TOO_MANY, NULL, NULL);
    check_pipe("two bars in a row", "a | | b", PIPE_TOO_MANY, NULL, NULL);
    check_pipe("bar must be a separate word", "a|b", PIPE_NONE, NULL, NULL);

    printf("\nparse tests: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
