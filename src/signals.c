/*
 * signals.c - Ctrl+C handling (Module 7). See signals.h.
 */

#define _POSIX_C_SOURCE 200809L /* expose sigaction under -std=c11 */

#include <errno.h>   /* errno */
#include <signal.h>  /* sigaction, sigemptyset, SIGINT, SIG_DFL */
#include <stdio.h>   /* fprintf */
#include <string.h>  /* strerror, memset */
#include <unistd.h>  /* write, STDOUT_FILENO */

#include "signals.h"

/*
 * Runs when SIGINT arrives, interrupting whatever the shell was doing.
 * Only async-signal-safe functions may be called here: write is one,
 * printf and malloc are not (the shell might be inside them when the signal hits).
 */
static void on_sigint(int signo)
{
    (void)signo; /* always SIGINT */

    /* stack: one byte; the string literal is read-only data. errno is saved
       and restored because write may change it and the interrupted code may
       be about to read errno. The result is ignored: nothing useful to do
       about a failed write inside a handler. */
    int saved_errno = errno;
    ssize_t r = write(STDOUT_FILENO, "\n", 1);
    (void)r;
    errno = saved_errno;
}

/* Sets SIGINT's action to `handler` (a function or SIG_DFL), without SA_RESTART. */
static int set_sigint(void (*handler)(int))
{
    struct sigaction sa; /* stack: the kernel copies it, so it may die after the call */
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask); /* block no extra signals while the handler runs */
    sa.sa_flags = 0;          /* no SA_RESTART: interrupted reads return EINTR */

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        fprintf(stderr, "myshell: sigaction: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

int install_sigint_handler(void)
{
    return set_sigint(on_sigint);
}

int restore_sigint_default(void)
{
    return set_sigint(SIG_DFL);
}
