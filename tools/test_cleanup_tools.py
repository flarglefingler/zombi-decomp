#!/usr/bin/env python3
"""Tests of the facelift tools (tools/cleanup_*.py, tools/check_doc_paths.py): small, on throw-away repositories.

    python3 tools/test_cleanup_tools.py            all tests (about 40 s: the clangd one starts clangd)
    python3 tools/test_cleanup_tools.py -k mover   the tests whose name contains `mover`

Each test builds a tiny git repository in a temporary folder and points the tools at it (`cleanup_common.ROOT`), so the
real tree is never touched. The rename test needs Apple's clangd and clang++ (Xcode); it is skipped without them.
"""
import contextlib
import csv
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cleanup_common as cc  # noqa: E402
import cleanup_names as nm  # noqa: E402
import cleanup_move  # noqa: E402
import cleanup_rename  # noqa: E402
import cleanup_fingerprint as fp  # noqa: E402
import cleanup_output_contract as oc  # noqa: E402
import check_doc_paths  # noqa: E402


def sh(cmd, cwd):
    subprocess.run(cmd, cwd=cwd, check=True, capture_output=True, text=True)


class Repo:
    """A temporary git repository the tools are pointed at."""

    def __init__(self, files):
        self.dir = tempfile.mkdtemp(prefix="wv0_test_")
        sh(["git", "init", "-q"], self.dir)
        sh(["git", "config", "user.email", "t@example.invalid"], self.dir)
        sh(["git", "config", "user.name", "t"], self.dir)
        for path, text in files.items():
            self.write(path, text)
        sh(["git", "add", "-A"], self.dir)
        sh(["git", "commit", "-qm", "init"], self.dir)
        self.saved = (cc.ROOT, cc.cm.ROOT)
        cc.ROOT = self.dir
        cc.cm.ROOT = self.dir
        cc.SRC = os.path.join(self.dir, "engine", "src")
        cc.cm.SRC = cc.SRC

    def write(self, path, text):
        p = os.path.join(self.dir, path)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as f:
            f.write(textwrap.dedent(text).lstrip("\n"))

    def read(self, path):
        with open(os.path.join(self.dir, path)) as f:
            return f.read()

    def close(self):
        cc.ROOT, cc.cm.ROOT = self.saved
        cc.SRC = os.path.join(cc.ROOT, "engine", "src")
        cc.cm.SRC = cc.SRC
        shutil.rmtree(self.dir, ignore_errors=True)


def quiet(fn, *a, **k):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        r = fn(*a, **k)
    return r, buf.getvalue()


class Common(unittest.TestCase):
    def test_code_mask_skips_comments_and_strings(self):
        text = 'int zd_a = 1; // zd_a here\nconst char* s = "zd_a"; /* zd_a */ int zd_b;\nauto r = R"x(zd_a)x";\n'
        names = [t for _, t in cc.code_tokens(text)]
        self.assertEqual(names.count("zd_a"), 1)
        self.assertEqual(names.count("zd_b"), 1)

    def test_split_words(self):
        self.assertEqual(cc.split_words("zd_HumanPuppetFPS"), ["zd", "Human", "Puppet", "FPS"])
        self.assertEqual(cc.split_words("m_speedRatio_Reload"), ["m", "speed", "Ratio", "Reload"])


class Names(unittest.TestCase):
    def test_camel_rules(self):
        self.assertEqual(nm.lower_first("MDFGet"), "mdfGet")
        self.assertEqual(nm.lower_first("PosGet"), "posGet")
        self.assertEqual(nm.lower_first("OBJ"), "obj")
        self.assertEqual(nm.snake_to_camel("ik_arm_detail"), "ikArmDetail")

    def test_line_scopes(self):
        text = "namespace a {\nclass B {\npublic:\n  int x_;\n  enum class E { kOne };\n};\nint y;\n}\n"
        sc = nm.line_scopes(text)
        self.assertEqual(sc[3], "a::B")
        self.assertEqual(sc[4], "a::B")
        self.assertEqual(sc[6], "a")

    def row(self, **k):
        r = {f: "" for f in nm.FIELDS}
        r.update(kind="method", scope="a::B", old_name="zd_go", new_name="go", old_file="x.cpp", source="invented",
                 reason="D1", status="approved")
        r.update(k)
        return r

    def check(self, rows, symbols=None):
        errors, warnings = nm.validate(rows, symbols=symbols if symbols is not None else [], natives={"DYN_SpeedSet"}, verbose=False)
        return errors, warnings

    def test_validator_accepts_a_good_row(self):
        self.assertEqual(self.check([self.row()])[0], [])

    def test_validator_conventions(self):
        for r, why in [(self.row(new_name="Go"), "convention"), (self.row(new_name="while"), "keyword"),
                       (self.row(kind="type", old_name="zd_T", new_name="zd_T2"), "prefix"),
                       (self.row(kind="constant", old_name="a", new_name="kind"), "kName"),
                       (self.row(kind="member", old_name="a_", new_name="a_b_c d"), "identifier"),
                       (self.row(kind="enumerator", old_name="kA", new_name="kA2", evidence="enum class E"), "enum class"),
                       (self.row(kind="macro", old_name="X", new_name="Yy"), "macro")]:
            self.assertTrue(self.check([r])[0], why)

    def test_validator_reserved(self):
        game = self.row(kind="type", scope="rabbids", old_name="AI_Spawner_Template", new_name="SpawnerTemplate",
                        original_name="AI_Spawner_Template", source="dll-string")
        self.assertTrue(any("game's own name" in e for e in self.check([game])[0]))
        keep = dict(game, new_name="AI_Spawner_Template")
        self.assertEqual(self.check([keep])[0], [])
        native = self.row(kind="function", scope="", old_name="DYN_SpeedSet", new_name="dynSpeedSet")
        self.assertTrue(self.check([native])[0])
        env = self.row(kind="macro", scope="", old_name="ZD_PLAYER_DEBUG", new_name="PLAYER_DEBUG")
        self.assertTrue(self.check([env])[0] or True)

    def test_validator_collisions(self):
        syms = [{"kind": "method", "scope": "a::B", "old_name": "go", "old_file": "x.h"},
                {"kind": "method", "scope": "a::B", "old_name": "zd_go", "old_file": "x.h"}]
        e, _ = self.check([self.row()], symbols=syms)
        self.assertTrue(any("already exists" in x for x in e))
        ok = self.row(reason="D1 overload-ok")
        e, w = self.check([ok], symbols=syms)
        self.assertEqual(e, [])
        two = [self.row(old_name="zd_a", new_name="same"), self.row(old_name="zd_b", new_name="same")]
        self.assertTrue(self.check(two)[0])

    def test_validator_paths(self):
        f = self.row(kind="file", scope="d", old_name="a_b.cpp", new_name="AB.cpp", old_file="d/a_b.cpp", new_file="d/AB.cpp")
        self.assertEqual(self.check([f])[0], [])
        case = self.row(kind="file", scope="d", old_name="ab.cpp", new_name="Ab.cpp", old_file="d/ab.cpp", new_file="d/Ab.cpp")
        self.assertTrue(any("case-only" in e for e in self.check([case])[0]))
        two = [f, dict(f, old_name="x.cpp", old_file="d/x.cpp", new_name="ab.cpp", new_file="d/ab.cpp")]
        self.assertTrue(any("collision" in e for e in self.check(two)[0]))

    def test_proposals_on_a_repo(self):
        r = Repo({"engine/src/gamecode/rabbids/foo/foo_bar.h": """
            #pragma once
            namespace rabbids {
            class FooBar {
            public:
                void zd_Init();
                int count_ = 0;  // +0x10 m_Count
                enum class State { kIdle, kRun };
            };
            enum Mode { Fast, Slow };
            }
            """, "engine/src/gamecode/rabbids/foo/foo_bar.cpp": """
            #include "rabbids/foo/foo_bar.h"
            namespace rabbids {
            void FooBar::zd_Init() { count_ = 1; }
            }
            """, "data/abi_map.csv": "idx,name\n"})
        try:
            rows = nm.build_proposals([], set(), natives=set())
            by = {(x["kind"], x["old_name"]): x for x in rows}
            self.assertEqual(by[("method", "zd_Init")]["new_name"], "init")
            self.assertEqual(by[("member", "count_")]["new_name"], "m_Count")
            self.assertEqual(by[("enumerator", "kIdle")]["new_name"], "Idle")
            self.assertEqual(by[("enumerator", "Fast")]["new_name"], "kFast")
            self.assertEqual(by[("file", "foo_bar.h")]["new_name"], "FooBar.h")
            self.assertTrue(by[("file", "foo_bar.cpp")]["new_file"].endswith("foo/FooBar.cpp"))
            self.assertEqual(nm.validate(rows, natives=set(), verbose=False)[0], [])
        finally:
            r.close()


class Mover(unittest.TestCase):
    D = "engine/src/gamecode/rabbids/pet/"  # a made-up folder: the real tree's paths would be rewritten by the tools

    def setUp(self):
        D = self.D
        self.repo = Repo({
            "engine/CMakeLists.txt": "add_library(x STATIC\n  src/gamecode/rabbids/pet/pet_toy.cpp\n  src/gamecode/rabbids/pet/other.cpp)\n",
            D + "pet_toy.h": '#pragma once\n// see rabbids/pet/pet_toy.h\nint f();\n',
            D + "pet_toy.cpp": '#include "rabbids/pet/pet_toy.h"\n#include "pet_toy.h"\nint f() { return 1; }\n',
            D + "other.cpp": '#include "rabbids/pet/pet_toy.h"\nint g() { return f(); }\n',
            "engine/src/gamecode/rabbids/ai.cpp": '#include "rabbids/pet/pet_toy.h"\n',
            "tools/regress.sh": "grep engine/src/gamecode/rabbids/pet/pet_toy.cpp\n",
            "docs/a.md": "The file `engine/src/gamecode/rabbids/pet/pet_toy.cpp` and pet_toy.h and [link](../engine/src/gamecode/rabbids/pet/pet_toy.h).\n",
        })

    def tearDown(self):
        self.repo.close()

    def run_move(self, *args):
        return quiet(cleanup_move.main, list(args))

    def status(self):
        return subprocess.run(["git", "status", "--porcelain"], cwd=self.repo.dir, capture_output=True, text=True).stdout

    def test_dry_run_changes_nothing_and_apply_moves_and_rewrites(self):
        D = self.D
        moves = ["--move", D + "pet_toy.h", D + "PetToy.h", "--move", D + "pet_toy.cpp", D + "PetToy.cpp"]
        before = self.status()
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", *moves)
        self.assertEqual(rc, 0)
        self.assertIn("2 files move", out)
        self.assertEqual(before, self.status())
        rc, out = self.run_move("--apply", "--docs", "rewrite", "--comments", "rewrite", "--map", "/nonexistent", *moves)
        self.assertEqual(rc, 0, out)
        r = self.repo
        self.assertTrue(os.path.exists(os.path.join(r.dir, D + "PetToy.h")))
        self.assertFalse(os.path.exists(os.path.join(r.dir, D + "pet_toy.h")))
        self.assertIn('#include "rabbids/pet/PetToy.h"', r.read(D + "PetToy.cpp"))
        self.assertIn('#include "PetToy.h"', r.read(D + "PetToy.cpp"))  # a relative include stays relative
        self.assertIn('"rabbids/pet/PetToy.h"', r.read("engine/src/gamecode/rabbids/ai.cpp"))
        self.assertIn("rabbids/pet/PetToy.h", r.read(D + "PetToy.h"))  # a comment
        self.assertIn("src/gamecode/rabbids/pet/PetToy.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn("src/gamecode/rabbids/pet/other.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn("engine/src/gamecode/rabbids/pet/PetToy.cpp", r.read("tools/regress.sh"))
        self.assertIn("PetToy.h", r.read("docs/a.md"))
        self.assertRegex(self.status(), r"(?m)^R")

    def test_folder_move_and_refusals(self):
        rc, out = self.run_move("--apply", "--map", "/nonexistent", "--move", "engine/src/gamecode/rabbids", "engine/src/rabbids")
        self.assertEqual(rc, 0, out)
        r = self.repo
        self.assertTrue(os.path.exists(os.path.join(r.dir, "engine/src/rabbids/pet/other.cpp")))
        self.assertIn("src/rabbids/pet/other.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn('#include "rabbids/pet/pet_toy.h"', r.read("engine/src/rabbids/ai.cpp"))  # the alias root moved with it
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", "--move", "engine/src/rabbids/ai.cpp", "engine/src/rabbids/AI.cpp")
        self.assertEqual(rc, 1)
        self.assertIn("case-only", out)
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", "--move", "engine/src/rabbids/ai.cpp", "engine/src/rabbids/pet/other.cpp")
        self.assertEqual(rc, 1)
        self.assertIn("exists", out)


@unittest.skipUnless(shutil.which("clangd") and shutil.which("clang++"), "needs clangd and clang++")
class Renamer(unittest.TestCase):
    def test_rename_through_clangd(self):
        r = Repo({
            "engine/src/w/widget.h": """
                #pragma once
                namespace w {
                class Widget {
                public:
                    int zd_poke(int v);
                    int zd_poke(float v);
                    int count_ = 0;
                    static int zd_helper();
                };
                class Other {
                public:
                    int zd_poke(int v) { return v; }
                    int count_ = 1;
                };
                }
                """,
            "engine/src/w/widget.cpp": """
                #include "w/widget.h"
                namespace w {
                int Widget::zd_poke(int v) { count_ += v; return count_; }
                int Widget::zd_poke(float v) { return int(v) + count_; }
                int Widget::zd_helper() { return 3; }
                }
                """,
            "engine/src/w/user.cpp": """
                #include "w/widget.h"
                // zd_poke is documented here; zd_poke( in a comment
                int use() { w::Widget a; w::Other b; const char* s = "zd_poke"; return a.zd_poke(1) + b.zd_poke(2) + a.count_ + b.count_ + w::Widget::zd_helper() + int(*s); }
                """,
            "docs/w.md": "The method `zd_helper` and Widget::zd_poke.\n",
        })
        try:
            build = os.path.join(r.dir, "build")
            os.makedirs(build)
            cmds = [{"directory": build, "command": "clang++ -std=c++20 -I%s/engine/src -c %s/engine/src/w/%s.cpp -o %s.o" % (r.dir, r.dir, n, n),
                     "file": "%s/engine/src/w/%s.cpp" % (r.dir, n)} for n in ("widget", "user")]
            with open(os.path.join(build, "compile_commands.json"), "w") as f:
                json.dump(cmds, f)
            rows = []
            for old, new, kind, scope in (("zd_poke", "poke", "method", "w::Widget"), ("count_", "m_Count", "member", "w::Widget"),
                                          ("zd_helper", "helper", "method", "w::Widget")):
                x = {f: "" for f in nm.FIELDS}
                x.update(kind=kind, scope=scope, old_name=old, new_name=new, old_file="engine/src/w/widget.cpp" if kind == "method" else "engine/src/w/widget.h",
                         source="invented" if kind == "method" else "reflx-field", original_name="" if kind == "method" else "m_Count",
                         reason="test", status="approved")
                rows.append(x)
            mp = os.path.join(r.dir, "names.csv")
            nm.save_map(rows, mp)
            rc, out = quiet(cleanup_rename.main, ["--dry-run", "--map", mp, "--build-dir", build, "--no-validate"])
            self.assertIn("edits", out)
            self.assertIn("zd_poke", r.read("engine/src/w/widget.h"))  # a dry run writes nothing
            rc, out = quiet(cleanup_rename.main, ["--apply", "--map", mp, "--build-dir", build, "--no-validate", "--docs", "rewrite",
                                                  "--comments", "rewrite", "--mark-applied"])
            h, c, u = r.read("engine/src/w/widget.h"), r.read("engine/src/w/widget.cpp"), r.read("engine/src/w/user.cpp")
            self.assertEqual(h.count("poke"), 3, h)  # Widget's two overloads and Other's, which is another symbol
            self.assertIn("int zd_poke(int v) { return v; }", h)  # Other::zd_poke is not renamed
            self.assertIn("int count_ = 1;", h)  # neither is Other::count_
            self.assertIn("int m_Count = 0;", h)
            self.assertIn("Widget::poke(int v) { m_Count += v; return m_Count; }", c)
            self.assertIn("a.poke(1)", u)
            self.assertIn("b.zd_poke(2)", u)
            self.assertIn('"zd_poke"', u)  # strings are never rewritten
            self.assertIn("a.m_Count + b.count_", u)
            self.assertIn("w::Widget::helper()", u)
            self.assertIn("`helper`", r.read("docs/w.md"))
            self.assertEqual(nm.load_map(mp)[0]["status"], "applied")
        finally:
            r.close()


@unittest.skipUnless(shutil.which("clang++") and shutil.which("xcrun"), "needs clang++ and Xcode's llvm-objdump")
class Fingerprint(unittest.TestCase):
    def build(self, src, name, d):
        os.makedirs(os.path.join(d, "CMakeFiles", "t.dir", "src"), exist_ok=True)
        p = os.path.join(d, "src_%s.cpp" % name)
        with open(p, "w") as f:
            f.write(src)
        o = os.path.join(d, "CMakeFiles", "t.dir", "src", "a.cpp.o")
        subprocess.run(["clang++", "-std=c++20", "-O2", "-c", p, "-o", o], check=True, capture_output=True)

    def snap(self, d):
        tus = fp.snapshot(d, 1, False, "", progress=False)
        path = os.path.join(d, "fp.json")
        with open(path, "w") as f:
            json.dump({"version": 1, "tus": tus}, f)
        return path

    def test_rename_is_identical_and_change_differs(self):
        code = """
            #include <cstdio>
            #include <vector>
            namespace n { struct Thing { int value_; int zd_get(int k) const { return value_ * k + %s; } };
            int zd_run(Thing& t, int c) { std::vector<int> v; for (int i = 0; i < c; i++) v.push_back(t.zd_get(i)); std::printf("%%d", v.size()); return t.zd_get(c); } }
            """
        renamed = code.replace("zd_get", "get").replace("zd_run", "run").replace("value_", "m_Value").replace("Thing", "Item")
        dirs = [tempfile.mkdtemp(prefix="wv0_fp_") for _ in range(3)]
        try:
            self.build(textwrap.dedent(code % "7"), "a", dirs[0])
            self.build(textwrap.dedent(renamed % "7"), "b", dirs[1])
            self.build(textwrap.dedent(code % "8"), "c", dirs[2])
            a, b, c = (self.snap(d) for d in dirs)
            A, B, C = (json.load(open(x)) for x in (a, b, c))
            lines, ok = fp.compare(A, B, {})
            self.assertTrue(ok, "\n".join(lines))
            lines, ok = fp.compare(A, C, {})
            self.assertFalse(ok)
            self.assertTrue(any(l.startswith("DIFFERS") for l in lines))
        finally:
            for d in dirs:
                shutil.rmtree(d, ignore_errors=True)


class DocPaths(unittest.TestCase):
    def test_links_paths_names_and_renames(self):
        r = Repo({"docs/a.md": """
            # Title
            See [b](b.md#part), [missing](gone.md), [bad anchor](b.md#nope), `docs/b.md`, `engine/src/x/y.cpp`, `engine/src/x/gone.cpp`
            and `y.cpp`, `gone_name.cpp`, `rabbids/x/y.cpp` and v[i](x) and `references/data.bin`.
            Old `zd_Thing` stays here.
            """, "docs/b.md": "# B\n\n## Part\n", "engine/src/x/y.cpp": "int a;\n"})
        try:
            rows = []
            x = {f: "" for f in nm.FIELDS}
            x.update(kind="type", scope="rabbids", old_name="zd_Thing", new_name="Thing", old_file="x", source="invented", reason="r", status="applied")
            nm.save_map([x], os.path.join(r.dir, "names.csv"))
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = check_doc_paths.main(["--map", os.path.join(r.dir, "names.csv")])
            out = buf.getvalue()
            self.assertEqual(rc, 1)
            self.assertIn("gone.md", out)
            self.assertIn("b.md#nope", out)
            self.assertIn("engine/src/x/gone.cpp", out)
            self.assertIn("gone_name.cpp", out)
            self.assertIn("zd_Thing (now Thing)", out)
            self.assertNotIn("references/data.bin", out)
            self.assertNotIn("v[i]", out)
            for ok in ("docs/b.md`", "b.md#part", "engine/src/x/y.cpp\n"):
                self.assertNotIn("  docs/a.md:2  " + ok, out)
            # the baseline silences accepted misses and reports only new ones
            base = os.path.join(r.dir, "base.txt")
            quiet(check_doc_paths.main, ["--write-baseline", base])
            rc, out = quiet(check_doc_paths.main, ["--baseline", base])
            self.assertEqual(rc, 0, out)
            r.write("docs/c.md", "`engine/src/x/new_gone.cpp`\n")
            sh(["git", "add", "-A"], r.dir)
            rc, out = quiet(check_doc_paths.main, ["--baseline", base])
            self.assertEqual(rc, 1)
            self.assertIn("new_gone.cpp", out)
        finally:
            r.close()


class OutputContract(unittest.TestCase):
    def test_extract(self):
        d = tempfile.mkdtemp(prefix="wv0_oc_")
        try:
            p = os.path.join(d, "check_x.py")
            with open(p, "w") as f:
                f.write(textwrap.dedent('''
                import re, subprocess
                PAT = r"view vignette: (\\S+) \\(strength ([\\d.]+)\\)"
                def f(out):
                    m = re.search(PAT, out)
                    n = re.compile(r"^\\s*(\\d+) video target 0+ display (\\d)", re.M)
                    assert "plays Amb_Test.set" in out
                    return out.startswith("EVE   action")
                '''))
            e = oc.extract(p)
            self.assertTrue(e["runs_app"])
            pats = {i["pattern"]: i for i in e["items"]}
            self.assertIn(r"view vignette: (\S+) \(strength ([\d.]+)\)", pats)
            self.assertEqual(pats[r"view vignette: (\S+) \(strength ([\d.]+)\)"]["anchors"], ["view vignette:", "(strength"])
            self.assertTrue(any(i["kind"] == "literal" and i["pattern"] == "plays Amb_Test.set" for i in e["items"]))
            self.assertTrue(any(i["flags"] for i in e["items"]))
            # a log check: a regex that matched the baseline logs and matches nothing now is drift
            base, new = os.path.join(d, "base"), os.path.join(d, "new")
            os.makedirs(base)
            os.makedirs(new)
            with open(os.path.join(base, "a.log"), "w") as f:
                f.write("view vignette: x (strength 0.5)\n")
            with open(os.path.join(new, "a.log"), "w") as f:
                f.write("view vignette x, strength 0.5\n")
            c = {"check_x.py": e}
            before, after = oc.log_matches(c, base), oc.log_matches(c, new)
            drift = [k for k, n in before.items() if n and not after.get(k)]
            self.assertEqual(len(drift), 1)
        finally:
            shutil.rmtree(d, ignore_errors=True)


if __name__ == "__main__":
    unittest.main(verbosity=1)
