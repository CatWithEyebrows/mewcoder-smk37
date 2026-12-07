// SPDX-License-Identifier: GPL-3.0-only
// The Mewcoder Mesh editor (web/mesh-editor.html) against its firmware, in Node (no browser, no unit). Run from the
// repo root: node web/test_mesh_editor.mjs
// - the CI coverage check (mesh-ui-spec.md §9.1): every group the firmware puts an ID in (firmware/src/mesh_proto.c
//   MP_GROUP_NAME) has a page in the editor, and every ID the firmware describes lands on one;
// - the editor's protocol part (between PROTO-BEGIN / PROTO-END) reads the firmware's own replies
//   (tests/mesh_proto_vectors.json, written by the host test tests/mesh_ui_test.c from the real firmware);
// - its command numbers and header are the firmware's; its requests are what the firmware parses.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const ROOT = fileURLToPath(new URL("..", import.meta.url));
let failed = 0;
const ok = (cond, what) => { console.log(`mesh editor: ${what.padEnd(84)} ${cond ? "ok" : "FAIL"}`); if (!cond) failed++; };
const hex = s => s.split(" ").map(x => parseInt(x, 16));

const html = readFileSync(join(ROOT, "web/mesh-editor.html"), "utf8");
const proto = readFileSync(join(ROOT, "firmware/src/mesh_proto.c"), "utf8");
const editorC = readFileSync(join(ROOT, "firmware/src/editor.c"), "utf8");
const vec = JSON.parse(readFileSync(join(ROOT, "tests/mesh_proto_vectors.json"), "utf8"));

/* the editor's protocol part, run as the page runs it */
const part = html.slice(html.indexOf("// PROTO-BEGIN"), html.indexOf("// PROTO-END"));
const ctx = { setTimeout, clearTimeout, Promise, console };
vm.createContext(ctx);
vm.runInContext(part + "\nthis.E = { HDR, CMD, parse, req, Session, v14, rv14, OPEN_PATCH, EXPECT_BUILD };", ctx);
const E = ctx.E;

/* the firmware's names: the groups, the commands, the header */
const groups = [...proto.match(/MP_GROUP_NAME\[MPG_N\] = \{([^}]*)\}/)[1].matchAll(/"([^"]+)"/g)].map(m => m[1]);
const cmdEnum = proto.match(/enum \{ (MP_INFO = 1,[^}]*)\}/)[1].replace(/\/\*[^]*?\*\//g, "").split(",")
  .map(s => s.trim().replace(/ = \d+/, "")).filter(Boolean).map(s => s.replace(/^MP_/, ""));
ok(groups.length >= 14, `the firmware's groups read (${groups.length})`);
ok(cmdEnum.every((c, i) => E.CMD[c] === i + 1) && Object.keys(E.CMD).length === cmdEnum.length,
  `the editor's command numbers are the firmware's (${cmdEnum.length})`);
const h1 = editorC.match(/#if SMK_MESH_BUILD[^]*?#define ED_HDR1 (0x[0-9A-F]+)\s+#define ED_HDR2 (0x[0-9A-F]+)/);
ok(h1 && E.HDR[1] === 0x7D && E.HDR[2] === +h1[1] && E.HDR[3] === +h1[2], "the editor's header is Mesh's (F0 7D 4D 53)");
ok(E.EXPECT_BUILD === "__MESH_BUILD__", "the build's name is left for CI to write (__MESH_BUILD__)");

/* the coverage check: a page for every group */
const pageGroups = new Set([...html.matchAll(/groups: \[([^\]]*)\]/g)].flatMap(m => [...m[1].matchAll(/"([^"]+)"/g)].map(x => x[1])));
const missing = groups.filter(g => !pageGroups.has(g));
ok(!missing.length, `every firmware group has an editor page${missing.length ? ": missing " + missing.join(", ") : ""}`);

/* INFO */
const info = E.parse(hex(vec.info));
ok(info && info.name === "mewcoder-mesh-host" && info.proto === 1 && info.rate === 44100 && info.groups.join() === groups.join(),
  "INFO (the firmware's reply): the name, protocol 1, 44.1 kHz, the groups in order");

/* every DESC the firmware sent: parsed, in a group with a page, the names whole */
let n = 0, bad = [];
for (const [id, frames] of Object.entries(vec.desc)) {
  const d = frames.map(f => E.parse(hex(f)));
  const names = d.flatMap(x => x.names);
  const g = info.groups[d[0].group];
  n++;
  if (!d[0].exists || d[0].id !== +id || !d[0].label || !g || !pageGroups.has(g) || names.length !== d[0].nn ||
      d[0].min > d[0].max || d[0].def < d[0].min || d[0].def > d[0].max || (d[0].lane && g !== "ARP"))
    bad.push(id);
}
ok(n === 243 && !bad.length, `every ID the firmware describes (${n}) parses and lands on a page${bad.length ? ": " + bad.join(" ") : ""}`);

/* a SET's reply; the request bytes the firmware parses (tests/mesh_ui_test.c sends the same) */
const s = E.parse(hex(vec.set_lms_64));
ok(s.cmd === E.CMD.SET && s.id === 0x83 && s.lane === 0 && s.value === 64 && s.text === "50%", "SET's reply: the ID, the value, the device's text");
ok(JSON.stringify(E.req.set(0x83, 64)) === JSON.stringify([0xF0, 0x7D, 0x4D, 0x53, 4, 3, 1, 64, 64, 0, 0xF7]),
  "SET's request: the ID in two bytes, the value offset 8192 LSB first, the lane");
ok(E.req.patPut(1, "lib saw", new Array(info.msN).fill(0)).length - 5 <= 200 - 4,
  "PAT_PUT fits the firmware's frame copy (mesh_proto.c mp_service: 200 bytes)");
ok(E.rv14(E.v14(-64), 0) === -64 && E.rv14(E.v14(2000), 0) === 2000, "14-bit values both ways (-64, 2000)");

/* the session against a device answering from the firmware's replies: every ID described, the names asked again */
{
  const byId = new Map(Object.entries(vec.desc).map(([id, f]) => [+id, f.map(hex)]));
  let S;
  const dev = b => {
    let r = null;
    if (b[4] === E.CMD.INFO) r = hex(vec.info);
    if (b[4] === E.CMD.DESC) {
      const id = b[5] | (b[6] << 7), first = b[7], f = byId.get(id);
      r = f ? f.find(x => E.parse(x).first === first) : [0xF0, 0x7D, 0x4D, 0x53, 2, b[5], b[6], 0, 0xF7];
    }
    if (r) setTimeout(() => S.recv(r), 0);
  };
  S = new E.Session(dev);
  const run = async () => {
    const i = await S.ask(E.req.info());
    let count = 0, whole = true;
    for (let id = 0; id < 256; id++) {
      const d = await S.describe(id);
      if (!d) continue;
      count++;
      if (d.names.length !== d.nn) whole = false;
    }
    return [i, count, whole];
  };
  const [i, count, whole] = await run();
  ok(i.name === "mewcoder-mesh-host" && count === 243 && whole, "the editor's session reads all 243 IDs, every name list whole");
  let pushed = null;
  S.onPush = r => { pushed = r; };
  S.recv([0xF0, 0x7D, 0x4D, 0x53, 6, 0x45, 0, 0, ...E.v14(35), 0x33, 0x35, 0, 0xF7]);   /* (ID 0x45, 35, "35") */
  ok(pushed && pushed.id === 0x45 && pushed.value === 35 && pushed.text === "35", "a CHANGED push goes to onPush, not to a waiting request");
}

console.log(failed ? `mesh editor: ${failed} FAILED` : "mesh editor: all ok");
process.exit(failed ? 1 : 0);
