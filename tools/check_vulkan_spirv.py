#!/usr/bin/env python3
"""The Vulkan backend's SPIR-V checks (docs/after-finishing/vulkan-backend.md, sections 3.6 and 5): headless, no GPU.

A build configured with -DZD_VULKAN=ON finishes the SPIR-V that the Metal chain keeps (engine/src/Host/Render/Vulkan/Vulkan.cmake,
the tool zd_spirv_finish) and writes each module's `.finish` record beside it (shaders/vulkan/<library>/<entry>.spv). This checks
what the build made, with the Khronos tools as the second opinion (spirv-val, spirv-dis, spirv-cross, glslangValidator; a check
whose tool is not installed says so and is skipped, it does not pass silently):
 * every entry of the build's library table has a finished module and a record, and no other module is there;
 * each record's model matches the table (vertex, fragment, compute), and a vertex stage's position is Invariant unless its
   table flags say `noinvariant` (and then is not);
 * every finished module is valid Vulkan 1.3 SPIR-V (spirv-val);
 * every Pow of the Metal chain's module is guarded in the finished one (the record's count, the module's own count, and one
   comparison and select more for each), and a second run of the tool changes nothing (idempotent);
 * the reflection the backend builds its descriptor set layouts from (zd_spirv_finish --reflect) says what spirv-cross says:
   the set, binding and kind of every resource, the size of every uniform block, the specialisation constants;
 * the baked samplers a record names are samplers of set 2 the module declares;
 * synthetic modules made with glslangValidator for what the game's shaders do not cover (a scalar, a vector and a half
   Pow, a Pow in a loop of another function, a position already Invariant, a stage with no position at all) come out valid,
   guarded and unchanged by a second run;
 * the tool refuses what is not SPIR-V.
The build is the one of ZD_DUMP's folder (tools/regress.sh sets it), or ZD_BUILD, else engine/build."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
BUILD = Path(os.environ.get("ZD_BUILD") or (Path(os.environ["ZD_DUMP"]).parent if "ZD_DUMP" in os.environ else ROOT / "engine/build"))
FINISH = BUILD / "zd_spirv_finish"
VULKAN = BUILD / "shaders/vulkan"
METAL_CHAIN = BUILD / "shaders/hlsl"
TABLE = BUILD / "shaders/library_table.txt"

STAGE_MODEL = {"vert": 0, "frag": 4, "comp": 5}
failures = []
skipped = []


def need(tool):
    found = shutil.which(tool)
    if not found:
        skipped.append(tool)
    return found


def say(ok, name, text):
    print(f"{'ok' if ok else 'FAIL':5} {name:44} {text}")
    if not ok:
        failures.append(name)


def run(*args, **kw):
    return subprocess.run([str(a) for a in args], text=True, capture_output=True, **kw)


def read_table():
    entries = {}  # (library, entry) -> (stage, flags)
    for line in TABLE.read_text().splitlines():
        if not line.strip():
            continue
        library, items = line.split("|", 1)
        for item in items.split(","):
            fields = item.split(":")
            entries[(library, fields[0])] = (fields[1], set(fields[2:]))
    return entries


def read_finish(path):
    record = {"samplers": []}
    for line in path.read_text().splitlines():
        words = line.split()
        if words[0] == "zd-finish":
            record["version"] = int(words[1])
        elif words[0] == "sampler":
            record["samplers"].append(words[1:])
        else:
            record[words[0]] = int(words[1])
    return record


def reflect(path):
    """zd_spirv_finish --reflect: ({(set, binding): (kind, size, input index)}, {spec id}, header words)"""
    out = run(FINISH, "--reflect", path)
    assert out.returncode == 0, f"--reflect {path}: {out.stderr}"
    bindings, specs, header = {}, set(), None
    for line in out.stdout.splitlines():
        words = line.split()
        if words[0] == "entry":
            header = words
        elif words[0] == "binding":
            kind = " ".join(words[6:words.index("count")])
            bindings[(int(words[2]), int(words[4]))] = (kind, int(words[words.index("size") + 1]))
        elif words[0] == "spec":
            specs.add(int(words[2]))
    return bindings, specs, header


CROSS_KINDS = {"ubos": "uniform buffer", "ssbos": "storage buffer", "textures": "sampled image", "separate_images": "sampled image",
               "images": "storage image", "separate_samplers": "sampler", "subpass_inputs": "input attachment",
               "samplers": "combined image sampler"}


def cross_reflect(spirv_cross, path):
    out = run(spirv_cross, path, "--vulkan-semantics", "--reflect")
    assert out.returncode == 0, f"spirv-cross {path}: {out.stderr}"
    j = json.loads(out.stdout)
    bindings = {}
    for key, kind in CROSS_KINDS.items():
        for r in j.get(key, []):
            bindings[(r.get("set", 0), r["binding"])] = (kind, r.get("block_size", 0) if key == "ubos" else 0)
    specs = {c["id"] for c in j.get("specialization_constants", [])}
    return bindings, specs


def count(text, pattern):
    return len(re.findall(pattern, text))


def disassemble(spirv_dis, path):
    out = run(spirv_dis, path)
    assert out.returncode == 0, f"spirv-dis {path}: {out.stderr}"
    return out.stdout


def check_entries():
    table = read_table()
    found = {(p.parent.relative_to(VULKAN).as_posix(), p.stem) for p in VULKAN.rglob("*.spv")}
    records = {(p.parent.relative_to(VULKAN).as_posix(), p.stem) for p in VULKAN.rglob("*.finish")}
    expected = set(table)
    say(found == expected and records == expected, "entries finished",
        f"{len(found)} modules and {len(records)} records for the table's {len(expected)} entries"
        + (f"; missing {sorted(expected - found)[:3]}, extra {sorted(found - expected)[:3]}" if found != expected else ""))
    return table


def check_records(table):
    vertex = marked = flagged = 0
    wrong = []
    for (library, entry), (stage, flags) in sorted(table.items()):
        record = read_finish(VULKAN / library / f"{entry}.finish")
        if record.get("version") != 1 or record["model"] != STAGE_MODEL[stage]:
            wrong.append(f"{library}/{entry}: model {record['model']} for {stage}")
            continue
        if stage == "vert":
            vertex += 1
            want = "noinvariant" not in flags
            marked += record["invariant"] == 1
            flagged += not want
            if (record["invariant"] == 1) != want:
                wrong.append(f"{library}/{entry}: invariant {record['invariant']}, flags {sorted(flags)}")
        elif record["invariant"]:
            wrong.append(f"{library}/{entry}: a {stage} stage marked invariant")
    say(not wrong and vertex > 0 and vertex - flagged == marked, "invariant positions",
        f"{marked} of {vertex} vertex stages Invariant, the {flagged} flagged noinvariant left unmarked" + (f"; {wrong[:3]}" if wrong else ""))


def check_valid(table):
    spirv_val = need("spirv-val")
    if not spirv_val:
        return
    bad = []
    for library, entry in sorted(table):
        out = run(spirv_val, "--target-env", "vulkan1.3", VULKAN / library / f"{entry}.spv")
        if out.returncode != 0:
            bad.append(f"{library}/{entry}: {out.stderr.strip().splitlines()[0] if out.stderr.strip() else out.returncode}")
    say(not bad, "spirv-val (Vulkan 1.3)", f"{len(table) - len(bad)} of {len(table)} modules valid" + (f"; {bad[:2]}" if bad else ""))


def check_pow(table):
    spirv_dis = need("spirv-dis")
    if not spirv_dis:
        return
    entries = guarded = instructions = unguarded = 0
    bad = []
    for library, entry in sorted(table):
        record = read_finish(VULKAN / library / f"{entry}.finish")
        before = disassemble(spirv_dis, METAL_CHAIN / library / f"{entry}.spv")
        after = disassemble(spirv_dis, VULKAN / library / f"{entry}.spv")
        pows_before, pows_after = count(before, r"OpExtInst \S+ \S+ Pow\b"), count(after, r"OpExtInst \S+ \S+ Pow\b")
        extra_compares = count(after, r"OpFOrdEqual") - count(before, r"OpFOrdEqual")
        extra_selects = count(after, r"OpSelect") - count(before, r"OpSelect")
        if not (pows_before == pows_after == record["pow"] and extra_compares == record["pow"] and extra_selects == record["pow"]):
            bad.append(f"{library}/{entry}: pow {pows_before}->{pows_after}, record {record['pow']}, compares +{extra_compares}, selects +{extra_selects}")
        if record["pow"]:
            entries += 1
            instructions += record["pow"]
    say(not bad, "Pow guarded (all entries)", f"{instructions} Pow instructions in {entries} entries, each with one comparison and one select" + (f"; {bad[:2]}" if bad else ""))


def check_idempotent(table):
    bad = []
    with tempfile.TemporaryDirectory(prefix="zd-vk-finish-") as scratch:
        for library, entry in sorted(table):
            once = VULKAN / library / f"{entry}.spv"
            twice = Path(scratch) / "twice.spv"
            args = [FINISH, once, twice]
            if read_finish(VULKAN / library / f"{entry}.finish")["invariant"] == 0:
                args.append("--no-invariant")  # a stage the build left unmarked stays so
            out = run(*args)
            if out.returncode != 0 or twice.read_bytes() != once.read_bytes():
                bad.append(f"{library}/{entry}")
    say(not bad, "finishing is idempotent", f"{len(table) - len(bad)} of {len(table)} modules unchanged by a second run" + (f"; {bad[:3]}" if bad else ""))


def check_reflection(table):
    spirv_cross = need("spirv-cross")
    if not spirv_cross:
        return
    bad = []
    resources = blocks = specs_total = 0
    per_set = [0, 0, 0, 0]
    for library, entry in sorted(table):
        path = VULKAN / library / f"{entry}.spv"
        mine, my_specs, _ = reflect(path)
        theirs, their_specs = cross_reflect(spirv_cross, path)
        if mine != theirs:
            bad.append(f"{library}/{entry}: {sorted(set(mine.items()) ^ set(theirs.items()))[:2]}")
        if my_specs != their_specs:
            bad.append(f"{library}/{entry}: specialisation {sorted(my_specs ^ their_specs)}")
        resources += len(mine)
        blocks += sum(1 for kind, size in mine.values() if kind == "uniform buffer")
        specs_total += len(my_specs)
        for (s, _), _v in mine.items():
            per_set[s] += 1
    say(not bad, "reflection against spirv-cross",
        f"{resources} resources (set 0 {per_set[0]}, set 1 {per_set[1]}, set 2 {per_set[2]}, set 3 {per_set[3]}), {blocks} uniform block sizes, "
        f"{specs_total} specialisation constants agree" + (f"; {bad[:2]}" if bad else ""))


def check_samplers(table):
    bad, lines, files = [], 0, set()
    for library, entry in sorted(table):
        record = read_finish(VULKAN / library / f"{entry}.finish")
        mine, _, _ = reflect(VULKAN / library / f"{entry}.spv")
        for sampler in record["samplers"]:
            lines += 1
            files.add(library)
            binding = int(sampler[0].lstrip("s"))
            if mine.get((2, binding), ("",))[0] != "sampler":
                bad.append(f"{library}/{entry}: {sampler[0]} is not a sampler of set 2")
    say(not bad and lines > 0, "baked samplers", f"{lines} uses in {len(files)} libraries, each a set 2 sampler the module declares" + (f"; {bad[:2]}" if bad else ""))


def check_subgroup(table):
    asked = [(l, e) for (l, e) in sorted(table) if read_finish(VULKAN / l / f"{e}.finish")["subgroup"]]
    say(asked == [("zd/lighting/lightCulling", "cs_cull_lights")] and read_finish(VULKAN / "zd/lighting/lightCulling/cs_cull_lights.finish")["subgroup"] == 32,
        "subgroup size 32", f"requested by {', '.join(f'{l}/{e}' for l, e in asked) or 'no entry'}")


# gl_Position is a member of the gl_PerVertex block: OpMemberDecorate %block 0 Invariant (or OpDecorate for a bare variable)
INVARIANT = r"Op(?:Member)?Decorate %\S+ (?:\d+ )?Invariant"


SYNTHETIC = {
    "scalar": ("frag", """#version 450
layout(location=0) in float x; layout(location=1) in float y; layout(location=0) out float o;
void main() { o = pow(x, y); }""", 1),
    "vector": ("frag", """#version 450
layout(location=0) in vec3 x; layout(location=1) in vec3 y; layout(location=0) out vec3 o;
void main() { o = pow(x, y); }""", 1),
    "half": ("frag", """#version 450
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
layout(location=0) in float x; layout(location=1) in float y; layout(location=0) out float o;
void main() { o = float(pow(float16_t(x), float16_t(y))); }""", 1),
    "loop_in_function": ("frag", """#version 450
layout(location=0) in vec4 x; layout(location=1) in vec4 y; layout(location=0) out vec4 o;
vec4 accumulate(vec4 a, vec4 b) { vec4 r = vec4(0.0); for (int i = 0; i < 4; i++) r += pow(a + float(i), b); return r; }
void main() { o = accumulate(x, y) + pow(x, y); }""", 2),
    "two_types": ("frag", """#version 450
layout(location=0) in vec2 x; layout(location=1) in float y; layout(location=0) out vec3 o;
void main() { o = vec3(pow(x, vec2(y)), pow(y, 2.2)); }""", 2),
    "no_pow": ("frag", """#version 450
layout(location=0) in float x; layout(location=0) out float o;
void main() { o = x * 2.0; }""", 0),
    "vertex_plain": ("vert", """#version 450
layout(location=0) in vec4 p; void main() { gl_Position = p; }""", 0),
    "vertex_invariant": ("vert", """#version 450
layout(location=0) in vec4 p; invariant gl_Position; void main() { gl_Position = p; }""", 0),
    "vertex_no_position": ("vert", """#version 450
layout(location=0) in vec4 p; layout(location=0) out vec4 q; void main() { q = p; }""", 0),
}


def check_synthetic():
    glslang, spirv_val, spirv_dis = need("glslangValidator"), need("spirv-val"), need("spirv-dis")
    if not (glslang and spirv_val and spirv_dis):
        return
    bad, guarded_total = [], 0
    with tempfile.TemporaryDirectory(prefix="zd-vk-synthetic-") as scratch:
        scratch = Path(scratch)
        for name, (stage, source, pows) in SYNTHETIC.items():
            glsl, raw, done, again = (scratch / f"{name}.{ext}" for ext in ("glsl", "raw.spv", "spv", "again.spv"))
            glsl.write_text(source)
            made = run(glslang, "-V", "--target-env", "vulkan1.3", "-S", stage, "-o", raw, glsl)
            if made.returncode != 0:
                bad.append(f"{name}: glslang: {made.stdout.strip().splitlines()[-1] if made.stdout.strip() else made.stderr}")
                continue
            # an `invariant` position is the one case where the tool must not add a second decoration
            out = run(FINISH, raw, done)
            record = read_finish(done.with_suffix(".finish")) if done.with_suffix(".finish").exists() else None
            if out.returncode != 0 or record is None:
                bad.append(f"{name}: zd_spirv_finish failed: {out.stderr.strip()}")
                continue
            dis = disassemble(spirv_dis, done)
            raw_dis = disassemble(spirv_dis, raw)
            checks = [
                (run(spirv_val, "--target-env", "vulkan1.3", done).returncode == 0, "finished module is not valid"),
                (record["pow"] == pows and count(dis, r"OpExtInst \S+ \S+ Pow\b") == pows, f"pow count {record['pow']} (want {pows})"),
                (count(dis, r"OpFOrdEqual") - count(raw_dis, r"OpFOrdEqual") == pows, "one comparison per Pow"),
                (count(dis, r"OpSelect") - count(raw_dis, r"OpSelect") == pows, "one select per Pow"),
            ]
            if stage == "vert":
                position = "BuiltIn Position" in raw_dis
                checks.append((count(dis, INVARIANT) == (1 if position else 0), "invariant decorations of the position"))
                checks.append((record["invariant"] == (1 if position else 0), "record's invariant"))
            out2 = run(FINISH, done, again)
            checks.append((out2.returncode == 0 and again.read_bytes() == done.read_bytes(), "a second run changes the module"))
            for ok, what in checks:
                if not ok:
                    bad.append(f"{name}: {what}")
            guarded_total += record["pow"]
            # the same module with the position flagged noinvariant
            if stage == "vert":
                out3 = run(FINISH, raw, scratch / f"{name}.no.spv", "--no-invariant")
                no_dis = disassemble(spirv_dis, scratch / f"{name}.no.spv")
                already = count(raw_dis, INVARIANT) > 0
                if out3.returncode != 0 or (count(no_dis, INVARIANT) != (1 if already else 0)):
                    bad.append(f"{name}: --no-invariant changed the position's decorations")
    say(not bad, "synthetic modules (glslangValidator)", f"{len(SYNTHETIC)} modules, {guarded_total} Pow instructions guarded, valid, stable" + (f"; {bad[:3]}" if bad else ""))


def check_refusals():
    with tempfile.TemporaryDirectory(prefix="zd-vk-refuse-") as scratch:
        scratch = Path(scratch)
        short = scratch / "short.spv"
        short.write_bytes(b"\x03\x02\x23\x07" + b"\0" * 8)
        text = scratch / "text.spv"
        text.write_text("not a module")
        results = [run(FINISH, short, scratch / "o.spv").returncode, run(FINISH, text, scratch / "o.spv").returncode,
                   run(FINISH, scratch / "missing.spv", scratch / "o.spv").returncode, run(FINISH, "--reflect", text).returncode]
        say(all(code != 0 for code in results) and not (scratch / "o.spv").exists(), "what is not SPIR-V is refused",
            "a truncated header, a text file, a missing file and --reflect of a text file: each a failure, no output written")


def main():
    for needed in (FINISH, VULKAN, METAL_CHAIN, TABLE):
        assert needed.exists(), f"{needed} is not there: configure and build with -DZD_VULKAN=ON ({BUILD})"
    table = check_entries()
    check_records(table)
    check_subgroup(table)
    check_valid(table)
    check_pow(table)
    check_idempotent(table)
    check_reflection(table)
    check_samplers(table)
    check_synthetic()
    check_refusals()
    if skipped:
        print(f"note  skipped for want of {', '.join(sorted(set(skipped)))}")
    assert not failures, f"{len(failures)} checks failed: {', '.join(failures)}"


if __name__ == "__main__":
    main()
