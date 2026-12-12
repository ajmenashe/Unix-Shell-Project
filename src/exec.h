/*
 * exec.h - run an external program (Module 3).
 *
 * The public part of the executor: what main.c needs to know.
 * The code itself is in exec.c.
 */

#ifndef EXEC_H
#define EXEC_H

/*
 * Runs the program argv[0] with the arguments in argv, and waits for it.
 *
 * Creates a child process with fork. The child replaces itself with the
 * program using execvp, which searches the directories in PATH when argv[0]
 * has no '/'. The shell (the parent) waits until the child has finished.
 *
 * argv: the command's words, ending with NULL (as parse_line fills it).
 *       Must hold at least one word. Only read, never changed or freed.
 * in:   file to use as the command's standard input, or NULL to leave it alone.
 * out:  file to use as its standard output (created or emptied), or NULL.
 *       Both are borrowed strings, only read. The files are opened in the
 *       child, so the shell's own file descriptors never change.
 *
 * Returns:
 *   -1           the shell could not run or wait for the command (fork or
 *                waitpid failed); an error was already printed on stderr
 *   0 .. 255     the command's exit code (127: the program was not found
 *                or could not be started; 1: a redirection file could not be
 *                opened; an error was already printed in both cases)
 *   128 + N      the command was killed by signal N (e.g. 130 for Ctrl+C)
 */
int run_command(char *argv[], const char *in, const char *out);

/*
 * Runs "left | right" and waits for both.
 *
 * Creates a pipe (a kernel buffer with a read end and a write end) and two
 * children: left's standard output goes into the pipe, right's standard
 * input comes out of it. Both ends are closed in the shell and in both
 * children after the dup2 calls; otherwise right would never see end-of-file.
 *
 * left, right: words ending with NULL, as for run_command.
 * in:  file for left's standard input, or NULL.
 * out: file for right's standard output, or NULL.
 *
 * Returns the exit status of right (same encoding as run_command), or -1 if
 * the shell could not create the pipe or the processes.
 */
int run_pipeline(char *left[], const char *in, char *right[], const char *out);

#endif /* EXEC_H */
