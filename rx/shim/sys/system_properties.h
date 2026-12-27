// SPDX-License-Identifier: AGPL-3.0-or-later
// Android's properties for a program that is not built with Android's own library: through getprop and setprop.
#pragma once
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define PROP_VALUE_MAX 92
static inline int __system_property_get(const char *name, char *value) {
    int p[2], st = 0; size_t n = 0; value[0] = 0; if (pipe(p)) return 0; const pid_t c = fork(); if (c < 0) { close(p[0]); close(p[1]); return 0; }
    if (!c) { dup2(p[1], 1); close(p[0]); close(p[1]); execl("/system/bin/getprop", "getprop", name, (char *)0); _exit(127); }
    close(p[1]); for (ssize_t k; n < PROP_VALUE_MAX - 1 && (k = read(p[0], value + n, PROP_VALUE_MAX - 1 - n)) > 0;) n += (size_t)k; close(p[0]); waitpid(c, &st, 0);
    while (n && (value[n - 1] == '\n' || value[n - 1] == '\r')) n--; value[n] = 0; return (int)n;
}
static inline int __system_property_set(const char *name, const char *value) {
    int st = 0; const pid_t c = fork(); if (c < 0) return -1; if (!c) { execl("/system/bin/setprop", "setprop", name, value, (char *)0); _exit(127); }
    return waitpid(c, &st, 0) == c && WIFEXITED(st) && !WEXITSTATUS(st) ? 0 : -1;
}
