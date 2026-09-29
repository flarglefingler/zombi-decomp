"""Wrap a .glb in a self-contained HTML viewer (three.js, orbit camera).

Usage:
  python tools/glb_viewer.py <in.glb> <out.html>

The .glb is embedded in the page, so it opens straight from disk. Output contains
game data; keep it under out/ (git ignores it).
"""

import base64
import sys
from pathlib import Path

PAGE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>__TITLE__</title>
<style>
  :root { color-scheme: dark; }
  html, body { margin: 0; height: 100%; background: #1a1a19; color: #e8e7e1;
    font: 13px/1.4 -apple-system, system-ui, sans-serif; overflow: hidden; }
  #hud { position: fixed; left: 12px; top: 12px; background: rgba(26,26,25,.85); padding: 8px 10px;
    border-radius: 6px; border: 1px solid #3a3a37; max-width: 360px; }
  #hud b { display: block; margin-bottom: 2px; }
  #hud span { color: #a9a89f; }
  #pick { margin-top: 6px; color: #e8e7e1; }
</style>
<script type="importmap">
{ "imports": {
  "three": "https://cdn.jsdelivr.net/npm/three@0.169.0/build/three.module.js",
  "three/addons/": "https://cdn.jsdelivr.net/npm/three@0.169.0/examples/jsm/"
} }
</script>
</head>
<body>
<div id="hud"><b>__TITLE__</b><span>Drag to orbit, right-drag to pan, scroll to zoom. Click a mesh to name it.</span><div id="pick"></div></div>
<script type="module">
import * as THREE from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";

const b64 = "__GLB__";
const bytes = Uint8Array.from(atob(b64), c => c.charCodeAt(0));

const renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(devicePixelRatio);
renderer.setSize(innerWidth, innerHeight);
document.body.appendChild(renderer.domElement);
const scene = new THREE.Scene();
scene.background = new THREE.Color(0x1a1a19);
scene.add(new THREE.HemisphereLight(0xffffff, 0x404040, 1.6));
const sun = new THREE.DirectionalLight(0xffffff, 1.4); sun.position.set(1, 2, 1.5); scene.add(sun);
const camera = new THREE.PerspectiveCamera(55, innerWidth / innerHeight, 0.05, 5000);
const controls = new OrbitControls(camera, renderer.domElement);
window.viewer = { THREE, scene, camera, controls, renderer };

new GLTFLoader().parse(bytes.buffer, "", gltf => {
  const root = gltf.scene;
  root.traverse(o => { if (o.isMesh) o.material = new THREE.MeshStandardMaterial({ color: 0xb8b4a8, roughness: 0.9, side: THREE.DoubleSide }); });
  scene.add(root);
  // Frame the densest part of the scene: the median object position, not the bounding box,
  // so a few far-away stray objects don't push the camera out.
  const pts = []; root.traverse(o => { if (o.isMesh) pts.push(o.getWorldPosition(new THREE.Vector3())); });
  const med = k => pts.map(p => p[k]).sort((a, b) => a - b)[pts.length >> 1];
  const center = new THREE.Vector3(med("x"), med("y"), med("z"));
  controls.target.copy(center);
  camera.position.copy(center).add(new THREE.Vector3(25, 30, 25));
  controls.update();
});

const ray = new THREE.Raycaster(), mouse = new THREE.Vector2();
renderer.domElement.addEventListener("click", e => {
  mouse.set(e.clientX / innerWidth * 2 - 1, -(e.clientY / innerHeight) * 2 + 1);
  ray.setFromCamera(mouse, camera);
  const hit = ray.intersectObjects(scene.children, true)[0];
  let node = hit && hit.object; while (node && !(node.name && node.name.endsWith(".obj"))) node = node.parent;
  document.getElementById("pick").textContent = node ? node.name : "";
});
addEventListener("resize", () => { camera.aspect = innerWidth / innerHeight; camera.updateProjectionMatrix(); renderer.setSize(innerWidth, innerHeight); });
renderer.setAnimationLoop(() => { controls.update(); renderer.render(scene, camera); });
</script>
</body>
</html>
"""


def main():
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    page = PAGE.replace("__TITLE__", src.stem).replace("__GLB__", base64.b64encode(src.read_bytes()).decode())
    out.write_text(page)
    print(f"wrote {out} ({out.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
