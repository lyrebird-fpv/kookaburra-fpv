#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# The menu row for the goggles (bionic, ARM64), without the NDK: no C library is linked in, the names are left to the goggles' libc.so and libdl.so.
# Every name it asks for has to be on the list below: functions that bionic has had since Android 9 or before, with the same meaning and layout as in the headers used here.
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; CC=aarch64-linux-gnu-gcc
LIBC="__errno mmap pread close closedir fcntl memcmp memcpy memset mprotect open opendir poll pthread_create pthread_detach read readdir pthread_cond_signal pthread_cond_wait pthread_mutex_lock pthread_mutex_unlock clock_gettime vsnprintf rename snprintf strcat strchr strcmp strlen strncmp strrchr getenv _exit unlink usleep write getpid"; LIBDL="dlopen dlsym dlvsym"
for l in libc:"$LIBC" libdl:"$LIBDL"; do n=${l%%:*}; for f in ${l#*:}; do echo "void $f(void) {}"; done >"$T/$n.c"; $CC -shared -nostdlib -fno-builtin -w -Wl,-soname,$n.so -o "$T/$n.so" "$T/$n.c"; done
one() {                                                  # OUT SOURCE: every name it takes from outside has to be on the lists
$CC -std=gnu11 -O2 -Wall -fPIC -fvisibility=hidden -fno-stack-protector -fno-asynchronous-unwind-tables -mno-outline-atomics -U_FORTIFY_SOURCE -D__errno_location=__errno -Ishim -shared -nostdlib \
  -Wl,-soname,$1 -Wl,-z,max-page-size=4096 -Wl,-z,defs -Wl,-z,relro,-z,now -Wl,--hash-style=both -Wl,--as-needed -Wl,-z,noexecstack -s -o "$1" "$2" -L"$T" -lc -ldl
aarch64-linux-gnu-readelf -Ws --dyn-syms "$1" | awk '$7=="UND" && $8!="" {print $8}' | sed 's/@.*//' | sort -u | while read -r s; do case " $LIBC $LIBDL " in *" $s "*) ;; *) echo "not on the list: $s"; exit 1;; esac; done
! aarch64-linux-gnu-readelf -d "$1" | grep -q TEXTREL; }
one kookaburra.so row.c; one wide.so wide.c
