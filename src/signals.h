/*
 * signals.h - Ctrl+C handling (Module 7).
 *
 * The terminal sends SIGINT to every process in the foreground process group:
 * the shell and the command it is running. The command should die; the shell
 * should survive and show a new prompt.
 */

#ifndef SIGNALS_H
#define SIGNALS_H

/*
 * Makes the shell handle SIGINT instead of dying from it.
 *
 * The handler only writes a newline (so the next prompt starts on a fresh
 * line). It is installed WITHOUT SA_RESTART, so a blocked read (getline) is
 * interrupted and returns -1 with errno == EINTR; main treats that as
 * "show the prompt again", not as an error.
 *
 * Returns 0 on success, -1 (after printing an error) if sigaction failed.
 */
int install_sigint_handler(void);

/*
 * Puts SIGINT back to its default action (terminate). Called in a child right
 * before exec: the shell's handler must not be inherited, because after exec
 * the handler's code would no longer exist. (A handler is reset to the default
 * by exec on its own, but resetting early closes the gap between fork and
 * exec, where the child still runs the shell's code.)
 *
 * Returns 0 on success, -1 (after printing an error) if sigaction failed.
 */
int restore_sigint_default(void);

#endif /* SIGNALS_H */
