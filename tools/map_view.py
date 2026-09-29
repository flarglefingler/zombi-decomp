"""Top-down map of every object in a map's worlds, one panel per layer.

Reads object positions straight from the game data (via the .obj parser), so it's a
quick visual check that the transforms decode correctly.

Usage:
  python tools/map_view.py <depot_dir> <wor_log> <path_substring> <out.html>

  <wor_log>         "Wor Descriptors.txt" (the leftover build log mapping wor keys to paths)
  <path_substring>  selects worlds by their build path, e.g. "/SafeHouse_Room/MAP_Topo/"

Output is local only (it contains game data); write it under out/, which git ignores.
"""

import html
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

from zombi import obj  # noqa: E402
from zombi.bfz import BfzLibrary  # noqa: E402
from zombi.resource import Resource  # noqa: E402

LAYER_NAMES = {
    "LA": "Level art",
    "LD": "Level design",
    "LGT": "Lighting",
    "SND": "Sound",
    "VFX": "Effects",
}


def load_worlds(lib, wor_log, needle):
    text = open(wor_log, encoding="latin1").read()
    worlds = []
    for m in re.finditer(r"Binarizing wor ([0-9A-F]+) \(([^)]*)\)", text):
        key, path = int(m.group(1), 16), m.group(2)
        if needle not in path or not lib.locate(key):
            continue
        archive, entry = lib.locate(key)[0]
        world = Resource(archive.read(entry))
        layer = path.rsplit("_", 1)[-1].removesuffix(".wor")
        objects = []
        for ref in world.refs:
            hits = lib.locate(ref.key)
            if not hits or not hits[0][1].name.lower().endswith(".obj"):
                continue
            o_archive, o_entry = hits[0]
            o = obj.parse(o_archive.read(o_entry))
            x, y, z = o.position
            objects.append({"name": o_entry.name, "key": o_entry.key_hex, "x": x, "y": y, "z": z})
        worlds.append({"layer": layer, "path": path, "objects": objects})
    order = list(LAYER_NAMES)
    worlds.sort(key=lambda w: order.index(w["layer"]) if w["layer"] in order else len(order))
    return worlds


PAGE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>__TITLE__</title>
<style>
.viz-root {
  color-scheme: light;
  --surface-1: #fcfcfb;
  --surface-2: #f3f2ef;
  --border: #dddcd6;
  --text-primary: #0b0b0b;
  --text-secondary: #52514e;
  --context: #c9c8c2;
  --series-1: #2a78d6;
}
@media (prefers-color-scheme: dark) {
  :root:where(:not([data-theme="light"])) .viz-root {
    color-scheme: dark;
    --surface-1: #1a1a19;
    --surface-2: #232321;
    --border: #3a3a37;
    --text-primary: #ffffff;
    --text-secondary: #c3c2b7;
    --context: #4a4a46;
    --series-1: #3987e5;
  }
}
:root[data-theme="dark"] .viz-root {
  color-scheme: dark;
  --surface-1: #1a1a19;
  --surface-2: #232321;
  --border: #3a3a37;
  --text-primary: #ffffff;
  --text-secondary: #c3c2b7;
  --context: #4a4a46;
  --series-1: #3987e5;
}
body { margin: 0; background: var(--surface-1); font: 14px/1.4 -apple-system, system-ui, sans-serif; }
.viz-root { font: 14px/1.4 -apple-system, system-ui, sans-serif; color: var(--text-primary);
  background: var(--surface-1); padding: 24px 16px; max-width: 1200px; margin: 0 auto; }
h1 { font-size: 20px; margin: 0 0 4px; }
.sub { color: var(--text-secondary); margin: 0 0 20px; }
.grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(340px, 1fr)); gap: 16px; }
.panel { background: var(--surface-2); border: 1px solid var(--border); border-radius: 8px; padding: 12px; }
.panel h2 { font-size: 14px; margin: 0; }
.panel p { margin: 2px 0 8px; color: var(--text-secondary); font-size: 12px; }
svg { width: 100%; height: auto; display: block; }
.ctx { fill: var(--context); }
.dot { fill: var(--series-1); stroke: var(--surface-2); stroke-width: 1.5; }
.hit { fill: transparent; cursor: crosshair; }
.hit:hover + .dot, .dot.active { stroke: var(--text-primary); }
#tip { position: fixed; pointer-events: none; background: var(--surface-1); color: var(--text-primary);
  border: 1px solid var(--border); border-radius: 6px; padding: 6px 8px; font-size: 12px;
  box-shadow: 0 2px 8px rgba(0,0,0,.15); display: none; max-width: 320px; }
#tip .muted { color: var(--text-secondary); }
.legend { display: flex; gap: 16px; align-items: center; color: var(--text-secondary); font-size: 12px; margin: 0 0 12px; }
.legend i { display: inline-block; width: 10px; height: 10px; border-radius: 50%; margin-right: 6px; vertical-align: -1px; }
</style>
</head>
<body class="viz-root" style="padding:0;max-width:none">
<div class="viz-root">
  <h1>__TITLE__</h1>
  <p class="sub">Top-down (x right, y up), positions decoded from each object's transform. Hover a dot for details.</p>
  <div class="legend"><span><i style="background:var(--series-1)"></i>Objects in this layer</span><span><i style="background:var(--context)"></i>Level art, for context</span></div>
  <div class="grid" id="grid"></div>
</div>
<div id="tip"></div>
<script>
const worlds = __DATA__;
const names = __NAMES__;
const all = worlds.flatMap(w => w.objects);
const ctx = (worlds.find(w => w.layer === "LA") || worlds[0]).objects;
const xs = all.map(o => o.x), ys = all.map(o => o.y);
const pad = 4, minX = Math.min(...xs) - pad, maxX = Math.max(...xs) + pad, minY = Math.min(...ys) - pad, maxY = Math.max(...ys) + pad;
const W = 400, H = Math.round(W * (maxY - minY) / (maxX - minX));
const sx = x => (x - minX) / (maxX - minX) * W, sy = y => H - (y - minY) / (maxY - minY) * H;
const NS = "http://www.w3.org/2000/svg", tip = document.getElementById("tip");
for (const w of worlds) {
  const panel = document.createElement("div"); panel.className = "panel";
  const title = names[w.layer] ? `${names[w.layer]} (${w.layer})` : w.layer;
  panel.innerHTML = `<h2>${title}</h2><p>${w.objects.length} objects · ${w.path.split("/").pop()}</p>`;
  const svg = document.createElementNS(NS, "svg"); svg.setAttribute("viewBox", `0 0 ${W} ${H}`);
  svg.setAttribute("role", "img"); svg.setAttribute("aria-label", `${title}: ${w.objects.length} objects`);
  if (w.layer !== "LA") for (const o of ctx) {
    const c = document.createElementNS(NS, "circle"); c.setAttribute("class", "ctx");
    c.setAttribute("cx", sx(o.x)); c.setAttribute("cy", sy(o.y)); c.setAttribute("r", 1.6); svg.appendChild(c);
  }
  for (const o of w.objects) {
    const hit = document.createElementNS(NS, "circle"); hit.setAttribute("class", "hit");
    hit.setAttribute("cx", sx(o.x)); hit.setAttribute("cy", sy(o.y)); hit.setAttribute("r", 7);
    const dot = document.createElementNS(NS, "circle"); dot.setAttribute("class", "dot");
    dot.setAttribute("cx", sx(o.x)); dot.setAttribute("cy", sy(o.y)); dot.setAttribute("r", 3.5);
    hit.addEventListener("mousemove", e => {
      tip.innerHTML = `<b>${o.name}</b><br><span class="muted">key ${o.key}</span><br>x ${o.x.toFixed(2)}, y ${o.y.toFixed(2)}, z ${o.z.toFixed(2)}`;
      tip.style.display = "block";
      tip.style.left = Math.min(e.clientX + 14, innerWidth - tip.offsetWidth - 8) + "px";
      tip.style.top = (e.clientY + 14) + "px";
    });
    hit.addEventListener("mouseleave", () => { tip.style.display = "none"; });
    svg.appendChild(hit); svg.appendChild(dot);
  }
  panel.appendChild(svg); document.getElementById("grid").appendChild(panel);
}
</script>
</body>
</html>
"""


def main():
    depot, wor_log, needle, out = Path(sys.argv[1]), sys.argv[2], sys.argv[3], Path(sys.argv[4])
    lib = BfzLibrary(depot / "Data")
    worlds = load_worlds(lib, wor_log, needle)
    title = "Object map: " + needle.strip("/").replace("/", " · ")
    page = (PAGE.replace("__TITLE__", html.escape(title))
                .replace("__DATA__", json.dumps(worlds))
                .replace("__NAMES__", json.dumps(LAYER_NAMES)))
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page)
    for w in worlds:
        print(f"{w['layer']:>4}: {len(w['objects']):4d} objects  {w['path']}")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
