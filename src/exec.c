/*
 * exec.c - run an external program (Module 3).
 *
 * fork makes a copy of the shell; the copy (the child) turns into the
 * program with execvp; the shell (the parent) waits for it with waitpid.
 */

#define _POSIX_C_SOURCE 200809L /* expose the POSIX functions under -std=c11 */

#include <errno.h>     /* errno */
#include <signal.h>    /* signal, SIGPIPE, SIG_DFL */
#include <signal.h>    /* signal, SIGPIPE, SIG_DFL */
#include <fcntl.h>     /* open, O_RDONLY, O_WRONLY, O_CREAT, O_TRUNC */
#include <stdio.h>     /* perror, fprintf */
#include <string.h>    /* strerror */
#include <sys/stat.h>  /* mode_t (the permission bits for a new file) */
#include <sys/types.h> /* pid_t */
#include <sys/wait.h>  /* waitpid, WIFEXITED, WEXITSTATUS, WIFSIGNALED, WTERMSIG */
#include <unistd.h>    /* fork, execvp, _exit, dup2, close */

#include "exec.h"
#include "signals.h" /* restore_sigint_default */

/*
 * waitpid that survives Ctrl+C. When SIGINT reaches the shell while it waits,
 * the handler runs and waitpid returns -1 with errno == EINTR; the child may
 * not have finished, so just wait again. Returns like waitpid.
 */
static pid_t wait_for(pid_t pid, int *status)
{
    pid_t r;
    do {
        r = waitpid(pid, status, 0);
    } while (r == -1 && errno == EINTR);
    return r;
}

/*
 * Puts SIGPIPE back to its default action (terminate) in a child.
 *
 * A process inherits "ignored" signals from whoever started it (CI runners
 * and some launchers start programs with SIGPIPE ignored). With SIGPIPE
 * ignored, `yes | head -1` would not end quietly: yes would get EPIPE from
 * write and print "Broken pipe". Programs expect the default, so every child
 * gets it before exec. Returns 0, or -1 after printing an error.
 */
static int restore_sigpipe_default(void)
{
    if (signal(SIGPIPE, SIG_DFL) == SIG_ERR) {
        fprintf(stderr, "myshell: signal: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

/*
 * Makes file descriptor `target` (0 = stdin, 1 = stdout) refer to `path`.
 * Called only in the child. Returns 0 on success, -1 after printing an error.
 *
 * flags/mode go to open(): how to open the file, and the permissions if it is created.
 */
static int redirect(const char *path, int flags, mode_t mode, int target)
{
    /* open returns the lowest free descriptor (3 or higher while 0, 1, 2 are in use),
       or -1 with errno set. stack: fd is just an int; the kernel owns the open file. */
    int fd = open(path, flags, mode);
    if (fd == -1) {
        fprintf(stderr, "myshell: %s: %s\n", path, strerror(errno));
        return -1;
    }

    /* dup2(fd, target): close `target` if open, then make `target` another
       name for the same open file as fd. After this, whatever the program
       reads from stdin / writes to stdout goes to the file. */
    if (dup2(fd, target) == -1) {
        fprintf(stderr, "myshell: dup2: %s\n", strerror(errno));
        close(fd);
        return -1;
    }

    /* fd and target now both refer to the file. Close the extra name, or the
       program would inherit an open descriptor it knows nothing about.
       If fd already equals target (open reused slot 0 or 1) dup2 did nothing,
       and closing would undo the redirection. */
    if (fd != target && close(fd) == -1) {
        fprintf(stderr, "myshell: close: %s\n", strerror(errno));
        return -1;
    }
    return 0;
}

int run_command(char *argv[], const char *in, const char *out)
{
    /* stack: the child's PID, as fork returns it to the parent.
       After fork this variable exists twice, once in each process, with a
       different value in each: 0 in the child, the child's PID in the parent. */
    pid_t pid = fork();

    if (pid == -1) { /* no child was created; errno says why */
        perror("myshell: fork");
        return -1; /* the shell failed; back to the prompt */
    }

    if (pid == 0) {
        /* CHILD: a copy of the shell. Replace it with the program.
           On success execvp never returns: this process's whole memory
           (stack, heap with its copy of line, globals, code) is replaced
           by the program's. The argument strings are copied by the kernel
           first, so borrowed pointers into line's buffer are fine here. */

        /* The shell's SIGINT handler must not run in the child: Ctrl+C has
           to kill the program. Programs also expect the default SIGPIPE. */
        if (restore_sigint_default() == -1 || restore_sigpipe_default() == -1) {
            _exit(1);
        }

        /* Redirections happen here, in the child, before exec: the shell's own
           stdin/stdout stay untouched, and the open files survive exec because
           file descriptors are part of the process, not of the program. */
        if (in != NULL && redirect(in, O_RDONLY, 0, STDIN_FILENO) == -1) {
            _exit(1); /* error already printed; don't run the program */
        }
        /* 0644: owner read+write, others read (the umask may remove more). */
        if (out != NULL && redirect(out, O_WRONLY | O_CREAT | O_TRUNC, 0644, STDOUT_FILENO) == -1) {
            _exit(1);
        }

        execvp(argv[0], argv);

        /* Only reached if execvp failed (it returned -1 and set errno).
           stderr is unbuffered: the message is written right away. */
        fprintf(stderr, "myshell: %s: %s\n", argv[0], strerror(errno));

        /* _exit, not exit: don't flush the stdio buffers copied from the
           parent (they would be written twice) and never return into
           main's loop (that would make two shells). The kernel frees all
           of the child's memory, its copy of line included. */
        _exit(127); /* 127 = command not found / could not be run */
    }

    /* PARENT: wait until that child has finished. This also reaps it, so
       it doesn't stay a zombie. */
    int status; /* stack: waitpid writes how the child ended into it */

    if (wait_for(pid, &status) == -1) {
        perror("myshell: waitpid");
        return -1; /* the shell failed; back to the prompt */
    }

    if (WIFEXITED(status)) { /* ended normally: exit/_exit or return from main */
        return WEXITSTATUS(status); /* its exit code, 0 .. 255 */
    }
    if (WIFSIGNALED(status)) { /* killed by a signal, e.g. SIGINT from Ctrl+C */
        return 128 + WTERMSIG(status);
    }
    /* With options 0, waitpid only reports a child that exited or was
       killed, so this line is never reached. The compiler still needs a
       return here. */
    return -1;
}

/* Turns a waitpid status into run_command's return value. */
static int decode_status(int status)
{
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

/*
 * Forks one side of a pipeline. Returns the child's PID, or -1 (error printed).
 *
 * fds:      both ends of the pipe, fds[0] = read end, fds[1] = write end.
 * use_read: 1 if this child's stdin is the pipe (right side), 0 if its stdout
 *           is the pipe (left side).
 * in/out:   optional files, as for run_command.
 */
static pid_t start_side(char *argv[], const char *in, const char *out,
                        const int fds[2], int use_read)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("myshell: fork");
        return -1;
    }
    if (pid != 0) {
        return pid; /* PARENT: nothing more to do for this side */
    }

    /* CHILD. Ctrl+C must kill this program, not run the shell's handler;
       programs also expect the default SIGPIPE action. */
    if (restore_sigint_default() == -1 || restore_sigpipe_default() == -1) {
        _exit(1);
    }

    /* Make descriptor 0 or 1 the pipe end... */
    int end = use_read ? fds[0] : fds[1];
    int target = use_read ? STDIN_FILENO : STDOUT_FILENO;
    if (dup2(end, target) == -1) {
        fprintf(stderr, "myshell: dup2: %s\n", strerror(errno));
        _exit(1);
    }
    /* ...then close BOTH original ends: target now holds the one we need.
       A leftover write end in any process keeps the reader from ever seeing
       end-of-file; a leftover read end keeps the writer from getting SIGPIPE. */
    if (close(fds[0]) == -1 || close(fds[1]) == -1) {
        fprintf(stderr, "myshell: close: %s\n", strerror(errno));
        _exit(1);
    }

    if (in != NULL && redirect(in, O_RDONLY, 0, STDIN_FILENO) == -1) {
        _exit(1);
    }
    if (out != NULL && redirect(out, O_WRONLY | O_CREAT | O_TRUNC, 0644, STDOUT_FILENO) == -1) {
        _exit(1);
    }

    execvp(argv[0], argv);
    fprintf(stderr, "myshell: %s: %s\n", argv[0], strerror(errno));
    _exit(127);
}

int run_pipeline(char *left[], const char *in, char *right[], const char *out)
{
    /* stack: two descriptor numbers; the pipe itself lives in the kernel. */
    int fds[2];
    if (pipe(fds) == -1) {
        perror("myshell: pipe");
        return -1;
    }

    pid_t left_pid = start_side(left, in, NULL, fds, 0);
    pid_t right_pid = (left_pid == -1) ? -1 : start_side(right, NULL, out, fds, 1);

    /* The shell must close both ends too: it holds copies from pipe(). */
    int close_failed = 0;
    if (close(fds[0]) == -1 || close(fds[1]) == -1) {
        perror("myshell: close");
        close_failed = 1;
    }

    /* Wait for every child that was started, so none stays a zombie. */
    int result = -1;
    int status;
    if (left_pid != -1 && wait_for(left_pid, &status) == -1) {
        perror("myshell: waitpid");
    }
    if (right_pid != -1) {
        if (wait_for(right_pid, &status) == -1) {
            perror("myshell: waitpid");
        } else {
            result = decode_status(status);
        }
    }
    return close_failed ? -1 : result;
}
