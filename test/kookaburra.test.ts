// SPDX-License-Identifier: AGPL-3.0-or-later
import assert from "node:assert/strict";
import { spawn, spawnSync } from "node:child_process";
import { mkdirSync, writeFileSync, readFileSync, copyFileSync, chmodSync, existsSync, readdirSync, readlinkSync } from "node:fs";
import { join } from "node:path";
import { TGD, describe, test, makeRoot, stage, sessions, session, tgd, exited, killUi, type Root } from "./tgd.fixture.ts";
const A = process.env.KOOKABURRA!;   // the folder of kooka-core; this file goes into tinkerglass's device/runtime/tgd/test
const run = (r: Root, a: string[]) => { const p = spawnSync(TGD, a, { env: r.env, encoding: "utf8" }); return { code: p.status, out: p.stdout + p.stderr }; };
const sleep = (ms: number) => new Promise((f) => setTimeout(f, ms));
function add(r: Root, id = "1234abcd", env = {}) {
  const d = join(r.dir, "tmp"); mkdirSync(d, { recursive: true }); mkdirSync(join(r.dir, "sbin"), { recursive: true });
  const put = (f: string, n: string) => { copyFileSync(join(A, f), join(d, n)); };
  put("menu/add.sh", "kooka-add.sh"); put("menu/start.sh", "kooka-start.sh"); put("wifi.sh", "kooka-wifi.sh"); put("bin/kooka-core-goggles", "kooka-core"); put("bin/kooka-rx", "kooka-rx"); for (const [f, n] of [["main-core", "kooka-main-core"], ["main-rx", "kooka-main-rx"], ["ap.bin", "kooka-ap.bin"], ["l1c-tx.bin", "kooka-l1c-tx.bin"]]) put("app/files/menu-" + f, n); put("menu/notes.bin", "kooka-notes.bin"); put("menu/font.bin", "kooka-font.bin"); put("menu/kookaburra.so", "kooka-row.so"); put("assets/tile.rgba", "kooka-tile.rgba"); put("menu/wide.so", "kooka-wide.so"); put("menu/launch.sh", "kooka-launch.sh"); put("menu/mod.json", "kooka-mod.json");
  writeFileSync(join(r.dir, "sbin/getprop"), "#!/bin/sh\necho ${FW:-38460}\n"); chmodSync(join(r.dir, "sbin/getprop"), 0o755);
  const p = spawnSync("mksh", [join(d, "kooka-add.sh"), id], { env: { ...r.env, KOOKA_DIR: d, KOOKA_TGD: TGD, KOOKA_WAIT: "15", PATH: join(r.dir, "sbin") + ":" + process.env.PATH, ...env }, encoding: "utf8" }); return { code: p.status, out: p.stdout + p.stderr };
}
const base = (pad = 0) => ["lib/loader.so", "core/display.so", "core/menu.so", "bin/tgd", "mods/open_ofdm/open_ofdm.so", "mods/open_ofdm/bin/open_ofdm_view", "mods/pcdisplay/bin/pcdisplay_bridge", "boot.rc", "manifests/open_ofdm.json", "manifests/pcdisplay.json"].map((path) => ({ path, data: path === "bin/tgd" ? readFileSync(TGD) : path === "boot.rc" ? "service x /y\n" : path === "mods/open_ofdm/open_ofdm.so" ? Buffer.alloc(100 + pad, 7) : path.endsWith("pcdisplay_bridge") ? "#!/bin/sh\necho 'wide-test: 4100 us a picture, longest 4200, 0 of 228 places wrong, by 1 at most'\n" : "data of " + path, mode: /bin\//.test(path) ? "0755" : "0644", label: path.endsWith(".so") ? "lib" : /bin\//.test(path) ? "exec" : "file" }))
  .concat([{ path: "menu", data: "core.settings.0\t10\tSettings\t\t\tcore/bin/settings\t\nopen_ofdm.0\t210\tOpenOFDM\tWatch\tmods/open_ofdm/assets/icon.rgba\tmods/open_ofdm/bin/channels\t\n", mode: "0644", label: "file" }, { path: "settings", data: "tinkerglass-settings\t1\nmod\topen_ofdm\tOpenOFDM\nopen\topen_ofdm\topen_ofdm.0\tOpenOFDM\n", mode: "0644", label: "file" }]);
function index(r: Root, st: string) {       // the fixture's index names its own mods: ours instead
  const p = join(r.dir, st, "index"); let t = readFileSync(p, "utf8").split("\n").filter((l) => l && !/^(preload|mod|dir) /.test(l));
  t.push("preload lib/loader.so", "preload core/display.so", "preload core/menu.so", "preload mods/open_ofdm/open_ofdm.so", "mod core.display 0.5.0 core", "mod open_ofdm 0.2.3 mod", "mod pcdisplay 0.5.0 mod", "dir display", "dir open_ofdm", "dir pcdisplay"); writeFileSync(p, t.join("\n") + "\n"); }
async function begin(ram = true, pad = 0) {
  const r = makeRoot(); const st = stage(r, { version: "0.5.0", files: base(pad) }); index(r, st); let c = run(r, ["commit", st, ...(ram ? ["--ram"] : [])]); assert.equal(c.code, 0, c.out);
  sessions.push(spawn(TGD, ["start"], { env: r.env, stdio: "ignore" })); for (let i = 0; i < 100 && !/, healthy,/.test(run(r, ["status"]).out); i++) await sleep(100); assert.match(run(r, ["status"]).out, /, healthy,/); return r; }
const cur = (r: Root) => readlinkSync(join(r.dir, "vendor/tinkerglass/current")); const file = (r: Root, f: string) => readFileSync(join(r.dir, "vendor/tinkerglass/current", f), "utf8");
describe("kookaburra", () => {
  for (const ram of [true, false]) test(ram ? "next to a RAM try" : "next to a real install", async () => {
    const r = await begin(ram); const old = cur(r); const a = add(r); assert.equal(a.code, 0, a.out); console.log(a.out);
    assert.match(a.out, /kookaburra: added/); assert.match(a.out, /full screen: on \(4100 us/); assert.ok(existsSync(join(r.dir, "tmp/kooka-app/wide-ok"))); assert.notEqual(cur(r), old); const s = run(r, ["status"]).out; assert.match(s, /ram: yes/); assert.match(s, /kookaburra 0\.43\.0/); assert.match(s, new RegExp(", healthy, dir " + cur(r)));
    assert.match(file(r, "menu"), /^kookaburra\.0\t212\tKookaburra\t.*\t\tmods\/kookaburra\/bin\/kookaburra\t$/m); assert.match(file(r, "menu"), /^open_ofdm\.0/m); assert.equal(readFileSync(join(r.dir, "tmp/kooka-app/vtx"), "utf8"), "1234abcd\n"); assert.match(file(r, "mods/kookaburra/bin/kookaburra"), /exec/); JSON.parse(file(r, "manifests/kookaburra.json"));
    assert.match(readFileSync(join(r.dir, "ui.log"), "utf8").trim().split("\n").filter((l) => /start/.test(l)).pop()!, /mods\/kookaburra\/kookaburra\.so/); assert.ok(!existsSync(join(r.dir, "data/tinkerglass/stage-kooka"))); console.log(readdirSync(join(r.dir, "vendor/tinkerglass")), readdirSync(join(r.dir, "data/tinkerglass")));
    const b = add(r); assert.equal(b.code, 0, b.out); assert.match(b.out, /added/);           // once more: nothing to do
    const one = cur(r), c = add(r, "1234abce"); assert.equal(c.code, 0, c.out); assert.equal(cur(r), one); assert.equal(readFileSync(join(r.dir, "tmp/kooka-app/vtx"), "utf8"), "1234abce\n"); assert.equal(file(r, "menu").match(/^kookaburra/gm)!.length, 1); assert.equal(file(r, "index").match(/^mod kookaburra/gm)!.length, 1); assert.equal(file(r, "settings").match(/kookaburra/g)!.length, 3);   // another VTX
    const n = add(r, "-"); assert.equal(n.code, 0, n.out); assert.equal(readFileSync(join(r.dir, "tmp/kooka-app/vtx"), "utf8"), "1234abce\n");      // no ID: the one that was learned stays
    writeFileSync(join(r.dir, "tmp/kooka-app/vtxs"), "1234abce\naaaa1111\n"); writeFileSync(join(r.dir, "tmp/kooka-vtxs"), "bbbb2222\naaaa1111\nnonsense\n"); const m = add(r, "bbbb2222"); assert.equal(m.code, 0, m.out); assert.equal(readFileSync(join(r.dir, "tmp/kooka-app/vtxs"), "utf8"), "1234abce\naaaa1111\nbbbb2222\n");      // several VTXs: none is lost
    const l = run(r, ["leave-ram"]); assert.equal(l.code, 0, l.out); assert.equal(existsSync(join(r.dir, "vendor/tinkerglass/current")), !ram); if (!ram) assert.equal(cur(r), old);
  });
  test("what it refuses", async () => {
    const r = await begin(true, 10689810), old = cur(r); let a = add(r); assert.equal(a.code, 1); assert.match(a.out, /too many mods for a try/); console.log(a.out); a = add(r, "xyz"); assert.match(a.out, /8 digits/); a = add(r, "1234abcd", { FW: "39000" }); assert.match(a.out, /only made for firmware/); assert.equal(cur(r), old); assert.match(run(r, ["status"]).out, /, healthy,/); console.log(a.out);
  });
  test("a menu that does not come back", async () => {
    const r = await begin(true); writeFileSync(join(r.dir, "ui.mode"), "crash"); const a = add(r); console.log(a.out.slice(-600)); assert.equal(a.code, 1); assert.match(a.out, /did not come back in time/); assert.ok(!existsSync(join(r.dir, "vendor/tinkerglass/current")));
  });
  // The mod itself (mod.json), kept after a restart, and taken off again
  const mod = () => { const row = readFileSync(join(A, "menu/kookaburra.so")), b = base().map((f) => f.path === "menu" ? { ...f, data: f.data + "kookaburra.0\t212\tKookaburra\tLive\t\tmods/kookaburra/bin/kookaburra\t\n" } : f);
    return b.concat([{ path: "mods/kookaburra/kookaburra.so", data: row }, { path: "mods/kookaburra/bin/kookaburra", data: "x" }, { path: "mods/kookaburra/assets/programs.kpk", data: readFileSync(join(A, "out/assets/programs.kpk")) }, { path: "mods/kookaburra/assets/tile.rgba", data: readFileSync(join(A, "assets/tile.rgba")) }, { path: "manifests/kookaburra.json", data: readFileSync(join(A, "mod.json")) }] as never); };
  const put = (r: Root, files: ReturnType<typeof base>, ours: boolean, ram: boolean) => { const st = stage(r, { version: "0.5.0", files }); index(r, st); if (ours) { const p = join(r.dir, st, "index"); writeFileSync(p, readFileSync(p, "utf8") + "preload mods/kookaburra/kookaburra.so\nmod kookaburra 0.44.0 mod\ndir kookaburra\n"); } const c = run(r, ["commit", st, ...(ram ? ["--ram"] : [])]); assert.equal(c.code, 0, c.out); };
  const healthy = async (r: Root) => { for (let i = 0; i < 100 && !/, healthy,/.test(run(r, ["status"]).out); i++) await sleep(100); assert.match(run(r, ["status"]).out, /, healthy,/); };
  const loaded = (r: Root) => /kookaburra\.so/.test(readFileSync(join(r.dir, "ui.log"), "utf8").trim().split("\n").filter((l) => /start/.test(l)).pop()!);
  const restart = async (r: Root) => { run(r, ["stop"]); writeFileSync(join(r.dir, "ui.log"), ""); const c = session(r, "boot"); return c; };
  test("kept after a restart, then removed", async () => {
    const r = makeRoot(); put(r, mod(), true, false); assert.equal(run(r, ["arm"]).code, 0);
    for (let n = 0; n < 2; n++) { await restart(r); await healthy(r); assert.ok(loaded(r)); assert.match(run(r, ["status"]).out, /kookaburra 0\.43\.0/); }      // two restarts
    const d = join(r.dir, "data/tinkerglass/data/kookaburra"), l = join(r.dir, "data/tinkerglass/run/kookaburra"); for (const x of [d, l]) mkdirSync(x, { recursive: true }); writeFileSync(join(d, "vtx"), "1234abcd\n"); writeFileSync(join(l, "session.log"), "x");
    put(r, base(), false, false); await restart(r); await healthy(r); assert.ok(!loaded(r)); assert.ok(!existsSync(join(r.dir, "vendor/tinkerglass/current/mods/kookaburra"))); assert.doesNotMatch(run(r, ["status"]).out, /kookaburra/); assert.doesNotMatch(file(r, "menu"), /kookaburra/);
    run(r, ["finalize"]); console.log("versions left:", readdirSync(join(r.dir, "vendor/tinkerglass")), "our data stays:", existsSync(join(d, "vtx")), existsSync(join(l, "session.log")));
    const u = run(r, ["uninstall", "--purge"]); assert.equal(u.code, 0, u.out); assert.ok(!existsSync(join(r.dir, "vendor/tinkerglass"))); assert.ok(!existsSync(join(r.dir, "data/tinkerglass"))); });
  test("a try is gone after a restart", async () => {
    const r = makeRoot(); put(r, base(), false, false); const old = cur(r); assert.equal(run(r, ["arm"]).code, 0); put(r, mod(), true, true); assert.match(run(r, ["status"]).out, /ram: yes/); assert.match(run(r, ["status"]).out, /kookaburra/);
    run(r, ["leave-ram"]); assert.equal(cur(r), old); await restart(r); await healthy(r); assert.ok(!loaded(r)); });
  test("kept, but the goggles' menu crashes with it", async () => {
    const r = makeRoot(); put(r, mod(), true, false); assert.equal(run(r, ["arm"]).code, 0); writeFileSync(join(r.dir, "ui.mode"), "crash"); const c = await restart(r); await exited(c); const s = run(r, ["status"]).out; console.log(s.split("\n").filter((x) => /armed|session|attempt|paused|crash|suspect/i.test(x)).join(" | ")); assert.doesNotMatch(s, /, healthy,/); });
});
