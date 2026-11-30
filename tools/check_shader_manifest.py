#!/usr/bin/env python3
"""The shader start-up check of the real program (docs/after-finishing/wave8-logging-parity.md, 3.4; Host/Render/ShaderManifest.h).

`zd_dump --check-shader-manifest` (regress case shader_manifest) checks the reader and the comparison on files it makes; this
checks the manifest the build wrote and what the program does with it. ZOMBI.exe's shader start (0x5A3510) logs
"Initializing shaders..." and checks its cache's three lists; ours writes shaders/shaders.manifest beside the libraries
(engine/shaders/WriteShaderManifest.cmake) and checks the libraries against it at the first one it loads:
 * the build's manifest: every library's recorded hash is the hash of the library beside it (computed here with hashlib,
   not by the program), every .metallib of the folder has a record and every record a file, every entry point's function
   is in its library's HLSL source, and the tools line names the three tools of the chain;
 * an offscreen run (--screenshot) prints "Initializing shaders..." once and then one "shaders: N libraries, M entry
   points, built with ..." line with the manifest's counts, and no warning;
 * /shaderlog:2 adds one line per entry point (the manifest's count), /shaderlog:1 and no option none;
 * a copy of the app with one library changed: one warning naming it, the run goes on; with a library missing: the run ends
   with the fatal handler's status 3 and "shader library <name> is missing"; with no manifest: one warning, no check.
The save and config folders are isolated by the caller (tools/regress.sh); the copies are in a temporary folder."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
DUMP = Path(os.environ.get("ZD_DUMP", ROOT / "engine/build/zd_dump"))
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
SHADER_SOURCES = ROOT / "engine/shaders"
LIBRARY = "core/utils"  # the first library the renderer loads: the one the damaged copies change

TIMEOUT_SECONDS = 300
ENTRY_LINE = re.compile(r"^shaders: \S+:\S+ \(\w+, flags \S+\) from [0-9a-f]{12}$", re.M)
SUMMARY_LINE = re.compile(r"^shaders: (\d+) libraries, (\d+) entry points, built with (.+)$", re.M)


def run(zombi, *extra):
    with tempfile.TemporaryDirectory(prefix="zd-shader-manifest-run-") as scratch:
        return subprocess.run([str(zombi), *extra, "--data", DATA, "--size", "320x180", "--front-end-screen", "main",
                               "--screenshot", str(Path(scratch) / "view.png")],
                              text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              timeout=TIMEOUT_SECONDS)


def read_manifest(folder):
    libraries, entries, tools = {}, [], []
    lines = (folder / "shaders.manifest").read_text().splitlines()
    assert lines[0] == "ZOMBI shader manifest 1", lines[0]
    for line in lines[1:]:
        fields = line.split()
        if fields[0] == "tool":
            tools.append(line[5:])
        elif fields[0] == "library":
            libraries[fields[1]] = (fields[2], fields[3])
        elif fields[0] == "entry":
            entries.append(fields[1:])
    return libraries, entries, tools


def main():
    assert ZOMBI.is_file(), f"build ZOMBI first: {ZOMBI}"
    app = ZOMBI.parent.parent.parent
    shaders = app / "Contents/Resources/shaders"

    # The build's manifest
    libraries, entries, tools = read_manifest(shaders)
    files = {str(p.relative_to(shaders))[:-len(".metallib")] for p in shaders.rglob("*.metallib")}
    assert files == set(libraries), f"libraries without a record: {sorted(files - set(libraries))}, records without a library: {sorted(set(libraries) - files)}"
    for name, (library_hash, source_hash) in libraries.items():
        assert hashlib.sha256((shaders / f"{name}.metallib").read_bytes()).hexdigest() == library_hash, f"{name}: the hash of the library"
        source = SHADER_SOURCES / f"{name}.hlsl"
        assert hashlib.sha256(source.read_bytes()).hexdigest() == source_hash, f"{name}: the hash of the HLSL source (the build is older than the source?)"
    sources = {name: (SHADER_SOURCES / f"{name}.hlsl").read_text() for name in libraries}
    for library, function, stage, flags, _ in entries:
        assert library in libraries, f"an entry of the unknown library {library}"
        assert stage in ("vert", "frag", "comp"), f"{library}:{function}: the stage {stage}"
        assert re.search(rf"\b{re.escape(function)}\s*\(", sources[library]), f"{library}: no function {function} in its source"
    assert [t.split()[0] for t in tools] == ["glslangValidator", "spirv-cross", "metal"], tools
    print(f"ok   the manifest: {len(libraries)} libraries, {len(entries)} entry points, tools {', '.join(tools)}")

    result = subprocess.run([str(DUMP), DATA, "--check-shader-manifest", str(shaders)], text=True, errors="backslashreplace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=TIMEOUT_SECONDS)
    assert result.returncode == 0 and "the app's libraries are the ones its manifest names" in result.stdout, result.stdout[-1000:]
    print("ok   zd_dump reads the manifest and finds every library as it names it")

    # The program's lines
    result = run(ZOMBI)
    assert result.returncode == 0, result.stderr[-2000:]
    assert result.stderr.count("Initializing shaders...") == 1, "the start line is not written once"
    summary = SUMMARY_LINE.findall(result.stderr)
    assert summary == [(str(len(libraries)), str(len(entries)), ", ".join(tools))], summary
    assert "shaders: library" not in result.stderr and "not checked" not in result.stderr, "a warning on an intact app"
    assert not ENTRY_LINE.search(result.stderr), "an entry line without /shaderlog:2"
    print("ok   an intact app: Initializing shaders... once, then the summary with the manifest's counts")

    result = run(ZOMBI, "/shaderlog:1")
    assert not ENTRY_LINE.search(result.stderr), "an entry line with /shaderlog:1"
    result = run(ZOMBI, "/shaderlog:2")
    assert result.returncode == 0, result.stderr[-2000:]
    assert len(ENTRY_LINE.findall(result.stderr)) == len(entries), f"{len(ENTRY_LINE.findall(result.stderr))} entry lines for {len(entries)} entry points"
    print(f"ok   /shaderlog:2 adds one line for each of the {len(entries)} entry points, /shaderlog:1 none")

    # The same program over damaged copies of its shader folder
    with tempfile.TemporaryDirectory(prefix="zd-shader-manifest-app-") as scratch:
        copy = Path(scratch) / "ZOMBI.app"
        shutil.copytree(app, copy, symlinks=True)
        zombi = copy / "Contents/MacOS" / ZOMBI.name
        folder = copy / "Contents/Resources/shaders"

        victim = folder / f"{LIBRARY}.metallib"
        original = victim.read_bytes()
        victim.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        result = run(zombi)
        assert LIBRARY in result.stderr and "is not the one this build made" in result.stderr, result.stderr[-1500:]
        assert not SUMMARY_LINE.search(result.stderr), "the summary of a changed library"
        assert result.stderr.count("is not the one this build made") == 1, "one warning for one library"
        print("ok   a library changed by one bit: one warning naming it, no summary")

        victim.unlink()
        result = run(zombi)
        assert result.returncode == 3, f"a missing library ends with status {result.returncode}, wanted the fatal handler's 3"
        assert LIBRARY in result.stderr and "is missing" in result.stderr, result.stderr[-1500:]
        assert "shaders: library" in result.stderr, "the check's own line for a missing library"
        print("ok   a library missing: the check's error line, then the fatal handler's status 3")

        victim.write_bytes(original)
        (folder / "shaders.manifest").unlink()
        result = run(zombi)
        assert result.returncode == 0, result.stderr[-1500:]
        assert result.stderr.count("the libraries are not checked") == 1 and "shaders.manifest" in result.stderr, result.stderr[-1500:]
        assert not SUMMARY_LINE.search(result.stderr), "a summary with no manifest"
        print("ok   no manifest: one warning, the libraries are not checked, the run goes on")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
