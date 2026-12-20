#define _POSIX_C_SOURCE 200809L
#include "rupx/pt.h"

#ifdef _WIN32
/* Windows has no fork/exec with inherited pipes; pluggable transports run on Linux and macOS only. */
#include <stdio.h>

#include "rupx/error.h"

int rupx_pt_launch(rupx_pt *pt, const char *exe, const char *method, const char *state_dir, char *socks_out,
                   size_t cap, int timeout_ms) {
    (void)exe; (void)method; (void)state_dir; (void)cap; (void)timeout_ms;
    pt->pid = -1;
    pt->stdin_fd = pt->stdout_fd = -1;
    if (cap) socks_out[0] = '\0';
    fprintf(stderr, "pluggable transports (-pt) are not available on Windows\n");
    return RUPX_ERR_IO;
}
void rupx_pt_drain(rupx_pt *pt) { (void)pt; }
void rupx_pt_stop(rupx_pt *pt) {
    pt->pid = -1;
    pt->stdin_fd = pt->stdout_fd = -1;
}
#else
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rupx/error.h"
#include "rupx/proxy.h"

int rupx_pt_launch(rupx_pt *pt, const char *exe, const char *method, const char *state_dir, char *socks_out,
                   size_t cap, int timeout_ms) {
    int in[2], out[2];
    char line[512], want[96];
    pt->pid = -1;
    pt->stdin_fd = pt->stdout_fd = -1;
    if (pipe(in) || pipe(out)) return RUPX_ERR_IO;
    if ((pt->pid = fork()) < 0) return RUPX_ERR_IO;
    if (pt->pid == 0) { /* child: PT 1.0 environment, then exec */
        dup2(in[0], 0);
        dup2(out[1], 1);
        close(in[1]);
        close(out[0]);
        setenv("TOR_PT_MANAGED_TRANSPORT_VER", "1", 1);
        setenv("TOR_PT_STATE_LOCATION", state_dir, 1);
        setenv("TOR_PT_CLIENT_TRANSPORTS", method, 1);
        setenv("TOR_PT_EXIT_ON_STDIN_CLOSE", "1", 1);
        execl(exe, exe, (char *)NULL);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    pt->stdin_fd = in[1];
    pt->stdout_fd = out[0];
    snprintf(want, sizeof want, "CMETHOD %s socks5 ", method);
    socks_out[0] = '\0';
    while (rupx_read_line(out[0], line, sizeof line, timeout_ms) >= 0) {
        if (strncmp(line, want, strlen(want)) == 0 && strlen(line + strlen(want)) < cap) {
            snprintf(socks_out, cap, "%s", line + strlen(want));
            socks_out[strcspn(socks_out, " ")] = '\0'; /* drop trailing ARGS=/OPT-ARGS= */
        } else if (strcmp(line, "CMETHODS DONE") == 0) {
            break;
        } else if (strncmp(line, "VERSION-ERROR", 13) == 0 || strncmp(line, "ENV-ERROR", 9) == 0 ||
                   strncmp(line, "CMETHOD-ERROR", 13) == 0) {
            break;
        }
    }
    fcntl(out[0], F_SETFL, fcntl(out[0], F_GETFL, 0) | O_NONBLOCK);
    if (!socks_out[0]) {
        rupx_pt_stop(pt);
        return RUPX_ERR_IO;
    }
    return RUPX_OK;
}

void rupx_pt_drain(rupx_pt *pt) {
    char buf[512];
    if (pt->stdout_fd >= 0)
        while (read(pt->stdout_fd, buf, sizeof buf) > 0) {
        }
}

void rupx_pt_stop(rupx_pt *pt) {
    if (pt->stdin_fd >= 0) close(pt->stdin_fd);
    if (pt->stdout_fd >= 0) close(pt->stdout_fd);
    if (pt->pid > 0) {
        kill(pt->pid, SIGTERM);
        waitpid(pt->pid, NULL, 0);
    }
    pt->pid = -1;
    pt->stdin_fd = pt->stdout_fd = -1;
}
#endif
