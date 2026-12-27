// SPDX-License-Identifier: GPL-2.0-only
// The program behind KOOKABURRA when it is installed as a tinkerglass mod. The other programs come packed in one file (assets/programs.kpk, made by mod/pack.py), because a version that is only
// being tried has to be small. This unpacks them into a folder of their own, runs mod.sh there, waits for it and deletes the folder again. What has to stay (the VTX's ID, the settings) is in the mod's data folder.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// ---- LZMA, the .lzma format of xz, into one block of memory ----
typedef uint16_t prob;
typedef struct { const uint8_t *p, *end; uint32_t range, code; int bad; } rc;
static void norm(rc *r) { if (r->range < 1u << 24) { r->range <<= 8; if (r->p >= r->end) { r->bad = 1; r->code <<= 8; } else r->code = r->code << 8 | *r->p++; } }
static int bit(rc *r, prob *m) {
  norm(r); const uint32_t b = (r->range >> 11) * *m;
  if (r->code < b) { r->range = b; *m = (prob)(*m + ((2048 - *m) >> 5)); return 0; }
  r->range -= b; r->code -= b; *m = (prob)(*m - (*m >> 5)); return 1;
}
static uint32_t tree(rc *r, prob *m, int n) { uint32_t k = 1; for (int i = 0; i < n; i++) k = k << 1 | (uint32_t)bit(r, m + k); return k - (1u << n); }
static uint32_t back(rc *r, prob *m, int n) { uint32_t k = 1, v = 0; for (int i = 0; i < n; i++) { const uint32_t b = (uint32_t)bit(r, m + k); k = k << 1 | b; v |= b << i; } return v; }
typedef struct { prob one, two, low[16][8], mid[16][8], high[256]; } lens;
static uint32_t len(rc *r, lens *l, int ps) { if (!bit(r, &l->one)) return 2 + tree(r, l->low[ps], 3); if (!bit(r, &l->two)) return 10 + tree(r, l->mid[ps], 3); return 18 + tree(r, l->high, 8); }
typedef struct { prob match[12][16], rep[12], rep0[12], rep1[12], rep2[12], long0[12][16], slot[4][64], dist[128], align[16]; lens ln, rl; } model;

static int unlzma(const uint8_t *in, size_t n, uint8_t *out, size_t want) {      // 0: all of it is there
  if (n < 18 || in[0] >= 225) return -1;
  int d = in[0]; const int lc = d % 9; d /= 9; const int lp = d % 5, pb = d / 5; if (pb > 4) return -1;
  rc r = { in + 14, in + n, 0xffffffffu, 0, 0 }; for (int i = 0; i < 4; i++) r.code = r.code << 8 | *r.p++;
  const size_t nl = (size_t)0x300 << (lc + lp); model *m = malloc(sizeof *m); prob *lit = malloc(nl * sizeof *lit); if (!m || !lit) { free(m); free(lit); return -1; }
  for (size_t i = 0; i < sizeof *m / sizeof(prob); i++) ((prob *)(void *)m)[i] = 1024;
  for (size_t i = 0; i < nl; i++) lit[i] = 1024;
  size_t at = 0; uint32_t rep[4] = { 0, 0, 0, 0 }; int s = 0;
  while (at < want && !r.bad) {
    const int ps = (int)(at & ((1u << pb) - 1));
    if (!bit(&r, &m->match[s][ps])) {
      prob *q = lit + (size_t)0x300 * (((at & ((1u << lp) - 1)) << lc) + (size_t)((at ? out[at - 1] : 0) >> (8 - lc))); uint32_t k = 1;
      if (s >= 7) { if (rep[0] >= at) break; uint32_t w = out[at - rep[0] - 1]; do { const uint32_t mb = w >> 7 & 1, b = (uint32_t)bit(&r, q + ((1 + mb) << 8) + k); w <<= 1; k = k << 1 | b; if (mb != b) break; } while (k < 0x100); }
      while (k < 0x100) k = k << 1 | (uint32_t)bit(&r, q + k);
      out[at++] = (uint8_t)k; s = s < 4 ? 0 : s < 10 ? s - 3 : s - 6; continue;
    }
    uint32_t l;
    if (!bit(&r, &m->rep[s])) {
      rep[3] = rep[2]; rep[2] = rep[1]; rep[1] = rep[0]; l = len(&r, &m->ln, ps); s = s < 7 ? 7 : 10;
      const uint32_t slot = tree(&r, m->slot[l - 2 < 4 ? l - 2 : 3], 6);
      if (slot < 4) rep[0] = slot;
      else {
        const int nb = (int)(slot >> 1) - 1; uint32_t v = (2 | (slot & 1)) << nb;
        if (slot < 14) v += back(&r, m->dist + v - slot, nb);
        else { uint32_t w = 0; for (int i = 0; i < nb - 4; i++) { norm(&r); r.range >>= 1; const uint32_t b = r.code >= r.range; if (b) r.code -= r.range; w = w << 1 | b; } v += w << 4; v += back(&r, m->align, 4); }
        if (v == 0xffffffffu) break;
        rep[0] = v;
      }
    } else {
      if (!bit(&r, &m->rep0[s])) { if (!bit(&r, &m->long0[s][ps])) { if (rep[0] >= at) break; out[at] = out[at - rep[0] - 1]; at++; s = s < 7 ? 9 : 11; continue; } }
      else { uint32_t t; if (!bit(&r, &m->rep1[s])) t = rep[1]; else { if (!bit(&r, &m->rep2[s])) t = rep[2]; else { t = rep[3]; rep[3] = rep[2]; } rep[2] = rep[1]; } rep[1] = rep[0]; rep[0] = t; }
      l = len(&r, &m->rl, ps); s = s < 7 ? 8 : 11;
    }
    if (rep[0] >= at || l > want - at) break;
    for (; l; l--, at++) out[at] = out[at - rep[0] - 1];
  }
  free(m); free(lit); return at == want && !r.bad ? 0 : -1;
}

// ---- the packed file: "KOOKAPK1", size, crc32, then .lzma of: count, count times { name[32], size, mode }, and the contents ----
static uint32_t crc(const uint8_t *p, size_t n) { uint32_t c = ~0u; while (n--) { c ^= *p++; for (int i = 0; i < 8; i++) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); } return ~c; }
static uint32_t u32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int put(const char *dir, const char *name, const uint8_t *p, size_t n, unsigned mode) {
  char t[300], f[300]; snprintf(f, sizeof f, "%s/%s", dir, name); snprintf(t, sizeof t, "%s/%s.new", dir, name); const int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (fd < 0) return -1;
  while (n) { const ssize_t w = write(fd, p, n); if (w < 0 && errno == EINTR) continue; if (w <= 0) { close(fd); unlink(t); return -1; } p += w; n -= (size_t)w; }
  const int bad = fchmod(fd, (mode_t)mode); if (close(fd) || bad || rename(t, f)) { unlink(t); return -1; } return 0;
}
static const char *unpack(const char *pack, const char *dir, char *id) {      // NULL: done
  const char *why = "the mod's file cannot be read"; uint8_t *in = NULL, *raw = NULL; struct stat st; const int fd = open(pack, O_RDONLY | O_CLOEXEC); if (fd < 0) return why;
  if (fstat(fd, &st) || st.st_size < 40 || st.st_size > 32 << 20 || !(in = malloc((size_t)st.st_size))) goto end;
  for (size_t at = 0; at < (size_t)st.st_size;) { const ssize_t r = read(fd, in + at, (size_t)st.st_size - at); if (r < 0 && errno == EINTR) continue; if (r <= 0) goto end; at += (size_t)r; }
  why = "the mod's file is damaged"; const uint32_t n = u32(in + 8); if (memcmp(in, "KOOKAPK1", 8) || n < 4 || n > 64 << 20) goto end;
  if (!(raw = malloc(n))) { why = "not enough memory to unpack"; goto end; }
  if (unlzma(in + 16, (size_t)st.st_size - 16, raw, n) || crc(raw, n) != u32(in + 12)) goto end;
  snprintf(id, 9, "%08x", (unsigned)u32(in + 12));
  const uint32_t files = u32(raw); if (files > 64 || 4 + 40 * (size_t)files > n) goto end;
  size_t at = 4 + 40 * (size_t)files;
  for (uint32_t i = 0; i < files; i++) {
    const uint8_t *h = raw + 4 + 40 * (size_t)i; const uint32_t z = u32(h + 32), mode = u32(h + 36); if (h[31] || !h[0] || h[0] == '.' || strchr((const char *)h, '/') || z > n - at || (mode & ~0777u)) goto end;
    if (put(dir, (const char *)h, raw + at, z, mode)) { why = "no room to unpack the programs"; goto end; } at += z;
  }
  why = at == n ? NULL : "the mod's file is damaged";
end: free(raw); free(in); close(fd); return why;
}

static pid_t child; static void pass(int s) { if (child > 0) kill(child, s); }
static int run(char *const v[]) { child = fork(); if (child < 0) return -1; if (!child) { execv(v[0], v); _exit(127); } int st; while (waitpid(child, &st, 0) < 0) if (errno != EINTR) return -1; child = 0; return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st); }
static int fail(const char *log, const char *why) { fprintf(stderr, "kookaburra: %s\n", why); FILE *f = fopen(log, "we"); if (f) { fprintf(f, "failed: %s\n", why); fclose(f); } return 1; }

int main(int argc, char **argv) {
  if (argc == 3 && !strcmp(argv[1], "unpack")) { char id[9]; const char *w = unpack(getenv("KOOKA_PACK") ? getenv("KOOKA_PACK") : "", argv[2], id); if (w) { fprintf(stderr, "%s\n", w); return 1; } puts(id); return 0; }
  const char *dir = getenv("KOOKA_APP"), *data = getenv("TG_DATA_DIR"), *runs = getenv("TG_RUN_DIR"), *sh = getenv("KOOKA_SH"); char self[256], pack[300], log[300], lock[300], id[9] = "";
  if (!dir || !*dir) dir = "/data/local/tmp/kooka-mod";
  if (!sh || !*sh) sh = "/system/bin/sh";
  if (!data || !*data || !runs || !*runs) { fprintf(stderr, "kookaburra: start this from tinkerglass's menu\n"); return 2; }
  if (strlen(dir) > 180 || strlen(data) > 180 || strlen(runs) > 180) return 2;
  mkdir(data, 0755); mkdir(runs, 0755); snprintf(log, sizeof log, "%s/session.log", runs);
  const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1); if (n <= 0) return fail(log, "the mod's folder is not known"); self[n] = 0;
  for (int i = 0; i < 2; i++) { char *q = strrchr(self, '/'); if (!q) return fail(log, "the mod's folder is not known"); *q = 0; }      // mods/kookaburra/bin/kookaburra
  if (getenv("KOOKA_PACK")) snprintf(pack, sizeof pack, "%s", getenv("KOOKA_PACK")); else snprintf(pack, sizeof pack, "%s/assets/programs.kpk", self);
  // One at a time. A second press waits for the first one to tidy up; a third one, or two in a row, is left out.
  struct stat st; snprintf(lock, sizeof lock, "%s/session.lock", runs); const int one = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (one < 0) return fail(log, "no room for the mod's files");
  if (flock(one, LOCK_EX | LOCK_NB)) {
    if (!fstat(one, &st) && time(NULL) - st.st_mtime < 5) return 0;
    snprintf(lock, sizeof lock, "%s/session.wait", runs); const int two = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (two < 0 || flock(two, LOCK_EX | LOCK_NB)) return 0;
    int i = 0; while (flock(one, LOCK_EX | LOCK_NB)) { if (++i > 180) return 0; usleep(250000); }
    close(two);
  }
  futimens(one, NULL);
  char *const del[] = { (char *)sh, (char *)"-c", (char *)"rm -rf \"$0\"", (char *)dir, NULL };
  if (!lstat(dir, &st)) run(del);      // left over from a power cut
  if (mkdir(dir, 0700)) return fail(log, "no room for the mod's files");
  struct sigaction a; memset(&a, 0, sizeof a); a.sa_handler = pass; sigaction(SIGTERM, &a, NULL); sigaction(SIGINT, &a, NULL); a.sa_handler = SIG_IGN; sigaction(SIGHUP, &a, NULL);
  const char *why = unpack(pack, dir, id); int r = 1;
  if (why) fail(log, why);
  else { char s[300]; snprintf(s, sizeof s, "%s/mod.sh", dir); setenv("KOOKA_KEEP", data, 1); setenv("KOOKA_LOGS", runs, 1); setenv("KOOKA_PACK_ID", id, 1); char *const v[] = { (char *)sh, s, NULL }; r = run(v); }
  run(del); return r;
}
