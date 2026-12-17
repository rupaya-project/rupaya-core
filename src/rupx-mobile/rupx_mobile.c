/* The mobile bridge: rupx-cli's code with its output captured in memory, and rupxd on a thread. */
#define _POSIX_C_SOURCE 200809L
#include "rupx_mobile.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mine.h"
#include "node.h"

static pthread_mutex_t call_lock = PTHREAD_MUTEX_INITIALIZER;

char *rupx_call(int argc, const char *const *argv, const char *passphrase) {
    char *out = NULL, **args;
    size_t len = 0;
    int i, code;
    FILE *f;
    if (argc < 0 || !(args = calloc((size_t)argc + 2, sizeof *args))) return NULL;
    args[0] = (char *)"rupx-cli";
    for (i = 0; i < argc; i++) args[i + 1] = (char *)argv[i]; /* rupx_cli_main does not write to argv */
    pthread_mutex_lock(&call_lock);
    if (!(f = open_memstream(&out, &len))) {
        pthread_mutex_unlock(&call_lock);
        free(args);
        return NULL;
    }
    rupx_out = f;
    rupx_cli_passphrase = passphrase;
    code = rupx_cli_main(argc + 1, args);
    rupx_cli_passphrase = NULL;
    rupx_out = NULL;
    fclose(f);
    pthread_mutex_unlock(&call_lock);
    free(args);
    if (out && len == 0 && code != 0) {
        free(out);
        if (!(out = malloc(48))) return NULL;
        snprintf(out, 48, "{\"error\":\"FAILED\",\"exit\":%d}\n", code);
    }
    return out;
}

static pthread_t node_thread;
static pthread_mutex_t node_lock = PTHREAD_MUTEX_INITIALIZER;
static int node_state; /* 0 never started or joined, 1 running, 2 returned */
static int node_code;
static char **node_args;
static int node_argc;

static void *node_main(void *arg) {
    int code;
    (void)arg;
    code = rupxd_main(node_argc, node_args);
    pthread_mutex_lock(&node_lock);
    node_code = code;
    node_state = 2;
    pthread_mutex_unlock(&node_lock);
    return NULL;
}

static void free_args(void) {
    int i;
    for (i = 0; node_args && i < node_argc; i++) free(node_args[i]);
    free(node_args);
    node_args = NULL;
    node_argc = 0;
}

int rupx_node_start(int argc, const char *const *argv) {
    int i, ok = 1;
    pthread_mutex_lock(&node_lock);
    if (node_state == 1) { pthread_mutex_unlock(&node_lock); return -1; }
    if (node_state == 2) { pthread_join(node_thread, NULL); node_state = 0; }
    free_args();
    if (argc < 0 || !(node_args = calloc((size_t)argc + 2, sizeof *node_args))) ok = 0;
    for (i = 0; ok && i <= argc; i++) ok = (node_args[i] = strdup(i ? argv[i - 1] : "rupxd")) != NULL;
    node_argc = ok ? argc + 1 : i; /* free_args frees exactly what was copied */
    if (!ok || pthread_create(&node_thread, NULL, node_main, NULL) != 0) {
        free_args();
        pthread_mutex_unlock(&node_lock);
        return -1;
    }
    node_state = 1;
    pthread_mutex_unlock(&node_lock);
    return 0;
}

int rupx_node_running(int *code) {
    int running;
    pthread_mutex_lock(&node_lock);
    running = node_state == 1;
    if (node_state == 2) {
        pthread_join(node_thread, NULL);
        node_state = 0;
    }
    if (code) *code = node_code;
    pthread_mutex_unlock(&node_lock);
    return running;
}
