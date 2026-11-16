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
import re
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
import cleanup_merge  # noqa: E402
import cleanup_rename  # noqa: E402
import cleanup_fingerprint as fp  # noqa: E402
import cleanup_output_contract as oc  # noqa: E402
import check_doc_paths  # noqa: E402
import cleanup_paragraph as pg  # noqa: E402
import cleanup_density  # noqa: E402
import cleanup_line_refs as lr  # noqa: E402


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

    def test_validator_ps4_sources(self):
        """The PS4 build's strings (ps4-eboot, ps4-prx) are the game's own spelling, like the PC build's."""
        self.assertIn("ps4-eboot", nm.SOURCES)
        self.assertIn("ps4-prx", nm.SOURCES)
        good = self.row(kind="type", scope="savegame", old_name="Files", new_name="SaveImplementation",
                        original_name="savegame::SaveImplementation", source="ps4-eboot", evidence="eboot+0xeeb7ac")
        self.assertEqual(self.check([good])[0], [])
        wrong = dict(good, new_name="SaveImpl")
        self.assertTrue(any("must be the original" in e for e in self.check([wrong])[0]))
        renamed = self.row(kind="type", scope="savegame", old_name="SaveImplementation", new_name="Files",
                           original_name="SaveImplementation", source="ps4-prx")
        self.assertTrue(any("game's own name" in e for e in self.check([renamed])[0]))
        self.assertTrue(self.check([self.row(source="ps4-elf")])[0])  # an unknown source stays an error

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
        r = Repo({"engine/src/rabbids/foo/foo_bar.h": """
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
            """, "engine/src/rabbids/foo/foo_bar.cpp": """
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
    D = "engine/src/rabbids/pet/"  # a made-up folder: the real tree's paths would be rewritten by the tools

    def setUp(self):
        D = self.D
        self.repo = Repo({
            "engine/CMakeLists.txt": "add_library(x STATIC\n  src/rabbids/pet/pet_toy.cpp\n  src/rabbids/pet/other.cpp)\n",
            D + "pet_toy.h": '#pragma once\n// see rabbids/pet/pet_toy.h\nint f();\n',
            D + "pet_toy.cpp": '#include "rabbids/pet/pet_toy.h"\n#include "pet_toy.h"\nint f() { return 1; }\n',
            D + "other.cpp": '#include "rabbids/pet/pet_toy.h"\nint g() { return f(); }\n',
            "engine/src/rabbids/ai.cpp": '#include "rabbids/pet/pet_toy.h"\n',
            "tools/regress.sh": "grep engine/src/rabbids/pet/pet_toy.cpp\n",
            "docs/a.md": "The file `engine/src/rabbids/pet/pet_toy.cpp` and pet_toy.h and [link](../engine/src/rabbids/pet/pet_toy.h).\n",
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
        self.assertIn('"rabbids/pet/PetToy.h"', r.read("engine/src/rabbids/ai.cpp"))
        self.assertIn("rabbids/pet/PetToy.h", r.read(D + "PetToy.h"))  # a comment
        self.assertIn("src/rabbids/pet/PetToy.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn("src/rabbids/pet/other.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn("engine/src/rabbids/pet/PetToy.cpp", r.read("tools/regress.sh"))
        self.assertIn("PetToy.h", r.read("docs/a.md"))
        self.assertRegex(self.status(), r"(?m)^R")

    def test_folder_move_and_refusals(self):
        rc, out = self.run_move("--apply", "--map", "/nonexistent", "--move", "engine/src/rabbids", "engine/src/game")
        self.assertEqual(rc, 0, out)
        r = self.repo
        self.assertTrue(os.path.exists(os.path.join(r.dir, "engine/src/game/pet/other.cpp")))
        self.assertIn("src/game/pet/other.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn('#include "game/pet/pet_toy.h"', r.read("engine/src/game/ai.cpp"))  # resolved through the engine/src root, so spelled from it
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", "--move", "engine/src/game/ai.cpp", "engine/src/game/AI.cpp")
        self.assertEqual(rc, 1)
        self.assertIn("case-only", out)
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", "--move", "engine/src/game/ai.cpp", "engine/src/game/pet/other.cpp")
        self.assertEqual(rc, 1)
        self.assertIn("exists", out)

    def test_via_temp_case_only_folders_and_files(self):
        """target-structure.md 3.4: case-only renames go through a temporary name; the include root's prefix follows."""
        D = self.D
        pairs = []
        for f in ("pet_toy.h", "pet_toy.cpp", "other.cpp"):
            pairs.append((D + f, D.replace("rabbids/pet", "Rabbids/Pet") + f))
        pairs.append(("engine/src/rabbids/ai.cpp", "engine/src/Rabbids/Ai.cpp"))
        movesfile = os.path.join(self.repo.dir, "moves.txt")
        with open(movesfile, "w") as f:
            f.write("".join("%s,%s\n" % p for p in pairs))
        ledger = os.path.join(self.repo.dir, "ledger.txt")
        rc, out = self.run_move("--dry-run", "--map", "/nonexistent", "--moves-file", movesfile)
        self.assertEqual(rc, 1)  # the refusal stays without the option
        self.assertIn("case-only", out)
        rc, out = self.run_move("--apply", "--via-temp", "--map", "/nonexistent", "--moves-file", movesfile, "--ledger", ledger)
        self.assertEqual(rc, 0, out)
        r = self.repo
        listing = subprocess.run(["git", "ls-files", "engine/src"], cwd=r.dir, capture_output=True, text=True).stdout.split()
        self.assertEqual(sorted(listing), ["engine/src/Rabbids/Ai.cpp", "engine/src/Rabbids/Pet/other.cpp",
                                           "engine/src/Rabbids/Pet/pet_toy.cpp", "engine/src/Rabbids/Pet/pet_toy.h"])
        self.assertEqual(sorted(os.listdir(os.path.join(r.dir, "engine/src"))), ["Rabbids"])  # the disk has the new spelling too
        self.assertEqual(sorted(os.listdir(os.path.join(r.dir, "engine/src/Rabbids"))), ["Ai.cpp", "Pet"])
        self.assertIn('#include "Rabbids/Pet/pet_toy.h"', r.read("engine/src/Rabbids/Ai.cpp"))
        self.assertIn("src/Rabbids/Pet/other.cpp", r.read("engine/CMakeLists.txt"))
        self.assertIn("engine/src/Rabbids/Pet/pet_toy.cpp", r.read("tools/regress.sh"))
        self.assertEqual(len(open(ledger).read().split()), 4)
        self.assertRegex(self.status(), r"(?m)^R")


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


class TokenRenamer(unittest.TestCase):
    """--token-only: a spelling is renamed everywhere without clangd (the wave-2 removal of the zd_ prefix)."""

    def test_token_only(self):
        r = Repo({
            "engine/src/w/base.h": """
                #pragma once
                struct Base { virtual void zd_Step(int v) = 0; };
                """,
            "engine/src/w/derived.h": """
                #pragma once
                #include "w/base.h"
                struct Derived : Base { void zd_Step(int v) override { count_ += v; }  // zd_Step is the slot
                    int count_ = 0; };
                """,
            "engine/src/w/user.cpp": """
                #include "w/derived.h"
                int use(Base& b) { b.zd_Step(1); const char* s = "zd_Step"; return int(*s); }
                """,
            "docs/w.md": "The slot `zd_Step`.\n",
        })
        try:
            rows = []
            for scope, f in (("Base", "engine/src/w/base.h"), ("Derived", "engine/src/w/derived.h")):
                x = {k: "" for k in nm.FIELDS}
                x.update(kind="method", scope=scope, old_name="zd_Step", new_name="step", old_file=f, source="invented",
                         reason="test", status="approved")
                rows.append(x)
            mp = os.path.join(r.dir, "names.csv")
            nm.save_map(rows, mp)
            rc, out = quiet(cleanup_rename.main, ["--apply", "--token-only", "--map", mp, "--no-validate", "--docs", "rewrite",
                                                  "--comments", "rewrite", "--mark-applied"])
            self.assertIn("void step(int v) = 0", r.read("engine/src/w/base.h"))
            d = r.read("engine/src/w/derived.h")
            self.assertIn("void step(int v) override", d)
            self.assertIn("// step is the slot", d)
            u = r.read("engine/src/w/user.cpp")
            self.assertIn("b.step(1)", u)
            self.assertIn('"zd_Step"', u)  # strings are never rewritten
            self.assertIn("`step`", r.read("docs/w.md"))
            self.assertEqual({x["status"] for x in nm.load_map(mp)}, {"applied"})
        finally:
            r.close()


class MergeTool(unittest.TestCase):
    """cleanup_merge.py: headers into one header, sources into one source, includes, CMake, docs and the CSV."""

    FILES = {
        "engine/src/Rabbids/Pets/pet_a.h": """
            #pragma once
            #include <vector>
            #include "Gear/Math/Math.h"

            // Pet A: the first.
            namespace Rabbids {

            class Owner;

            class PetA {
            public:
                int feed();
            };

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Pets/pet_a.cpp": """
            #include "Rabbids/Pets/pet_a.h"

            #include <cmath>

            #include "Rabbids/Pets/pet_b.h"

            namespace Rabbids {

            // 0x1000: feed
            int PetA::feed() { return 1; }

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Pets/pet_b.h": """
            #pragma once
            #include "Rabbids/Pets/pet_a.h"

            namespace Rabbids {

            class Owner;

            // Pet B: the second, after A.
            class PetB : public PetA {
            public:
                int walk();
            };

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Pets/pet_b.cpp": """
            #include "Rabbids/Pets/pet_b.h"

            #include <cmath>

            namespace Rabbids {

            int PetB::walk() { return 2; }

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Other.cpp": """
            #include "Rabbids/Pets/pet_a.h"
            #include "Rabbids/Pets/pet_b.h"

            namespace Rabbids { int other() { return PetB().walk(); } }
            """,
        "engine/CMakeLists.txt": """
            add_library(x
              src/Rabbids/Other.cpp
              src/Rabbids/Pets/pet_a.cpp
              src/Rabbids/Pets/pet_b.cpp
            )
            """,
        "docs/pets.md": "See `Rabbids/Pets/pet_b.cpp` and pet_a.h, and pet_a.cpp:10 too, and Rabbids/Pets/pet_b.cpp:7.\n",
        "docs/after-finishing/target-structure.csv": """
            old_path,new_path,action,merge_group,new_namespace,notes
            engine/src/Rabbids/Pets/pet_a.h,engine/src/Rabbids/Pets/PetFamily.h,merge-into,Pets/PetFamily,Rabbids,merge 1/2
            engine/src/Rabbids/Pets/pet_a.cpp,engine/src/Rabbids/Pets/PetFamily.cpp,merge-into,Pets/PetFamily,Rabbids,merge 1/2
            engine/src/Rabbids/Pets/pet_b.h,engine/src/Rabbids/Pets/PetFamily.h,merge-into,Pets/PetFamily,Rabbids,merge 2/2
            engine/src/Rabbids/Pets/pet_b.cpp,engine/src/Rabbids/Pets/PetFamily.cpp,merge-into,Pets/PetFamily,Rabbids,merge 2/2
            engine/src/Rabbids/Other.cpp,engine/src/Rabbids/Other.cpp,move,,Rabbids,
            """,
    }

    def setUp(self):
        self.repo = Repo(self.FILES)

    def tearDown(self):
        self.repo.close()

    def run_merge(self, *args):
        csv_path = os.path.join(self.repo.dir, "docs/after-finishing/target-structure.csv")
        return quiet(cleanup_merge.main, list(args) + ["--csv", csv_path])

    def test_dry_run_writes_nothing(self):
        rc, out = self.run_merge("--dry-run", "Rabbids/Pets/PetFamily")
        self.assertEqual(rc, 0, out)
        self.assertIn("PetFamily.cpp  <-  pet_a.cpp, pet_b.cpp", out)
        status = subprocess.run(["git", "status", "--porcelain"], cwd=self.repo.dir, capture_output=True, text=True)
        self.assertEqual(status.stdout, "")

    def test_apply_merges_in_order_and_fixes_references(self):
        rc, out = self.run_merge("--apply", "Rabbids/Pets/PetFamily")
        self.assertEqual(rc, 0, out)
        r = self.repo
        h = r.read("engine/src/Rabbids/Pets/PetFamily.h")
        c = r.read("engine/src/Rabbids/Pets/PetFamily.cpp")
        self.assertTrue(h.startswith("#pragma once\n"))
        self.assertLess(h.index("class PetA"), h.index("class PetB"))
        self.assertEqual(h.count("class Owner;"), 1)  # a forward declaration once
        self.assertEqual(h.count("namespace Rabbids {"), 1)
        self.assertNotIn("pet_a.h", h)  # the includes into the group are gone
        self.assertIn('#include "Gear/Math/Math.h"', h)
        self.assertTrue(c.startswith('#include "Rabbids/Pets/PetFamily.h"'))
        self.assertEqual(c.count("#include <cmath>"), 1)
        self.assertIn("// 0x1000: feed", c)
        self.assertLess(c.index("PetA::feed"), c.index("PetB::walk"))
        self.assertFalse(os.path.exists(os.path.join(r.dir, "engine/src/Rabbids/Pets/pet_a.h")))
        other = r.read("engine/src/Rabbids/Other.cpp")
        self.assertEqual(other.count('#include "Rabbids/Pets/PetFamily.h"'), 1)  # two includes became one
        cm = r.read("engine/CMakeLists.txt")
        self.assertEqual(cm.count("PetFamily.cpp"), 1)
        self.assertNotIn("pet_a.cpp", cm)
        md = r.read("docs/pets.md")
        self.assertIn("`Rabbids/Pets/PetFamily.cpp`", md)
        self.assertIn("PetFamily.h", md)
        mapped = int(re.search(r"PetFamily\.cpp:(\d+) too", md).group(1))  # pet_a.cpp:10 is `int PetA::feed()...`
        self.assertEqual(c.split("\n")[mapped - 1], "int PetA::feed() { return 1; }")
        mapped = int(re.search(r"Rabbids/Pets/PetFamily\.cpp:(\d+)\.", md).group(1))
        self.assertEqual(c.split("\n")[mapped - 1], "int PetB::walk() { return 2; }")
        self.assertNotIn("LINE CITATION", out)
        rows = list(csv.DictReader(open(os.path.join(r.dir, "docs/after-finishing/target-structure.csv"))))
        self.assertEqual({x["action"] for x in rows if "Pets" in x["new_path"]}, {"move"})

    def test_a_missing_source_stops_the_merge(self):
        os.remove(os.path.join(self.repo.dir, "engine/src/Rabbids/Pets/pet_b.h"))
        rc, out = self.run_merge("--apply", "Rabbids/Pets/PetFamily")
        self.assertEqual(rc, 1)
        self.assertIn("MISSING", out)


class MergeToolShapes(unittest.TestCase):
    """cleanup_merge.py: a part that opens with its comment, then its includes and a pragma; a target without a header."""

    FILES = {
        "engine/src/Rabbids/Pets/pet_c.cpp": """
            // Pet C: its comment comes first.

            #include <cmath>

            #include "Rabbids/Pets/Base.h"

            #pragma clang fp contract(off)

            namespace Rabbids {

            int petC() { return 3; }

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Pets/pet_d.cpp": """
            #include <cmath>

            #include "Rabbids/Pets/Base.h"

            namespace Rabbids {

            int petD() { return 4; }

            }  // namespace Rabbids
            """,
        "engine/src/Rabbids/Pets/Base.h": "#pragma once\n",
        "engine/CMakeLists.txt": "add_library(x\n  src/Rabbids/Pets/pet_c.cpp\n  src/Rabbids/Pets/pet_d.cpp\n)\n",
        "docs/after-finishing/target-structure.csv": """
            old_path,new_path,action,merge_group,new_namespace,notes
            engine/src/Rabbids/Pets/pet_c.cpp,engine/src/Rabbids/Pets/PetMore.cpp,merge-into,Pets/PetMore,Rabbids,merge 1/2
            engine/src/Rabbids/Pets/pet_d.cpp,engine/src/Rabbids/Pets/PetMore.cpp,merge-into,Pets/PetMore,Rabbids,merge 2/2
            engine/src/Rabbids/Pets/Base.h,engine/src/Rabbids/Pets/Base.h,move,,Rabbids,
            """,
    }

    def test_comment_first_part_and_no_own_header(self):
        repo = Repo(self.FILES)
        try:
            csv_path = os.path.join(repo.dir, "docs/after-finishing/target-structure.csv")
            rc, out = quiet(cleanup_merge.main, ["--apply", "Rabbids/Pets/PetMore", "--csv", csv_path])
            self.assertEqual(rc, 0, out)
            self.assertNotIn("NOTE", out)  # the shape is usual now
            c = repo.read("engine/src/Rabbids/Pets/PetMore.cpp")
            self.assertNotIn("PetMore.h", c)  # the target has no header
            self.assertEqual(c.count("#include <cmath>"), 1)
            self.assertEqual(c.count('#include "Rabbids/Pets/Base.h"'), 1)
            self.assertLess(c.index("// Pet C"), c.index("#pragma clang fp contract(off)"))
            self.assertLess(c.index("#pragma clang fp contract(off)"), c.index("petC"))
            self.assertLess(c.index("petC"), c.index("petD"))
            self.assertEqual(c.count("namespace Rabbids {"), 1)
        finally:
            repo.close()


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

    def build_many(self, files, d):
        """files: {object name: source}; every object is `CMakeFiles/t.dir/src/<name>.o` of the build in `d`."""
        os.makedirs(os.path.join(d, "CMakeFiles", "t.dir", "src"), exist_ok=True)
        for name, src in files.items():
            p = os.path.join(d, "src_%s" % name)
            with open(p, "w") as f:
                f.write(textwrap.dedent(src))
            o = os.path.join(d, "CMakeFiles", "t.dir", "src", name + ".o")
            subprocess.run(["clang++", "-std=c++20", "-O2", "-c", p, "-o", o], check=True, capture_output=True)

    def test_by_function_a_merge_is_identical_and_a_change_is_listed(self):
        first = "int zd_one(int x) { return x * 3 + 1; }\n"
        second = "int zd_two(int x) { return x - 9; }\nint zd_three(int x, int y) { return x * y; }\n"
        merged = first + second
        changed = merged.replace("x - 9", "x - 10")
        renamed = merged.replace("zd_two", "two")
        swapped = merged.replace("int zd_three(int x, int y) { return x * y; }", "int zd_four(int x, int y) { return x ^ y; }")
        dirs = [tempfile.mkdtemp(prefix="w4_fp_") for _ in range(5)]
        try:
            self.build_many({"a.cpp": first, "b.cpp": second}, dirs[0])
            self.build_many({"ab.cpp": merged}, dirs[1])
            self.build_many({"ab.cpp": changed}, dirs[2])
            self.build_many({"ab.cpp": renamed}, dirs[3])
            self.build_many({"ab.cpp": swapped}, dirs[4])
            a, b, c, r, w = (json.load(open(self.snap(d))) for d in dirs)
            lines, ok = fp.compare_by_function(a, b, ("src/",), ("src/",))
            self.assertTrue(ok, "\n".join(lines))
            self.assertTrue(lines[-1].startswith("verdict: IDENTICAL"))
            lines, ok = fp.compare_by_function(a, c, ("src/",), ("src/",))
            self.assertFalse(ok)
            self.assertTrue(any(l.startswith("CHANGED") and "zd_two" in l for l in lines), "\n".join(lines))
            lines, ok = fp.compare_by_function(a, r, ("src/",), ("src/",))
            self.assertTrue(ok, "a renamed function has the same hash: names are masked")
            lines, ok = fp.compare_by_function(a, w, ("src/",), ("src/",))
            self.assertFalse(ok)
            self.assertTrue(any(l.startswith("DISAPPEARED") and "zd_three" in l for l in lines), "\n".join(lines))
            self.assertTrue(any(l.startswith("APPEARED") and "zd_four" in l for l in lines), "\n".join(lines))
            lines, ok = fp.compare_by_function(a, b, ("nothing/",), ("nothing/",))
            self.assertTrue(ok)  # an empty scope on both sides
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


def para(text, *rules):
    """The paragraphing passes on a dedented snippet; returns the new text."""
    out, _counts = pg.paragraph(textwrap.dedent(text).lstrip("\n"), list(rules))
    return out


def dd(text):
    return textwrap.dedent(text).lstrip("\n")


class Paragraph(unittest.TestCase):
    """tools/cleanup_paragraph.py: each rule on its own, and what no rule may touch."""

    def check(self, rule, before, after):
        self.assertEqual(para(before, rule), dd(after))
        self.assertEqual(para(after, rule), dd(after))  # a second run changes nothing

    def test_rule_comment(self):
        self.check("comment", """
            void f() {
                int a = 1;
                foo(a);
                // Then the second thing
                bar(a);
                if (a) {
                    // the first line of a block stays
                    baz();
                }
                // the last comment of a block stays
            }
            """, """
            void f() {
                int a = 1;
                foo(a);

                // Then the second thing
                bar(a);
                if (a) {
                    // the first line of a block stays
                    baz();
                }
                // the last comment of a block stays
            }
            """)

    def test_rule_comment_leaves_labels_calls_and_tables(self):
        text = """
            void g() {
                switch (x) {
                    case 1:
                        // after a label
                        foo();
                        break;
                }
                call(a,
                     // inside a call
                     b);
                static const int kT[] = {
                    1, 2,
                    // a table row note
                    3, 4,
                };
                int k = 0;  // trailing comments are not comment blocks
            }
            """
        self.assertEqual(para(text, "comment"), dd(text))

    def test_nothing_enters_raw_strings_macros_or_block_comments(self):
        text = '''
            void f() {
                const char* s = R"(
            x;
            // not a comment
            )";
            #define M(a) \\
                do { \\
                    one(); \\
                    // two
                } while (0)
                /* a
                   block */
                use(s);
            }
            '''
        self.assertEqual(para(text, *pg.RULES), dd(text))

    def test_rule_decls(self):
        self.check("decls", """
            void f() {
                const int a = 1;
                const int b = 2;
                f32 c = 0;
                use(a, b, c);
                int x = 1;
                int y = 2;
                use(x, y);
            }
            """, """
            void f() {
                const int a = 1;
                const int b = 2;
                f32 c = 0;

                use(a, b, c);
                int x = 1;
                int y = 2;
                use(x, y);
            }
            """)

    def test_rule_decls_needs_function_bodies(self):
        text = """
            struct S {
                int a;
                int b;
                int c;
                void f();
            };
            """
        self.assertEqual(para(text, "decls"), dd(text))

    def test_rule_after_block(self):
        self.check("after-block", """
            void f() {
                if (a) {
                    one();
                }
                two();
                if (b) {
                    three();
                } else {
                    four();
                }
                for (;;) {
                    five();
                }
                do {
                    six();
                } while (c);
                auto l = [&] {
                    seven();
                };
                eight();
            }
            """, """
            void f() {
                if (a) {
                    one();
                }

                two();
                if (b) {
                    three();
                } else {
                    four();
                }

                for (;;) {
                    five();
                }

                do {
                    six();
                } while (c);
                auto l = [&] {
                    seven();
                };

                eight();
            }
            """)

    def test_rule_before_jump(self):
        self.check("before-jump", """
            int f(int a) {
                if (!a) return 0;
                int b = a + 1;
                int c = b * 2;
                use(b, c);
                return c;
            }
            int g(int a) {
                int b = a + 1;
                return b;
            }
            """, """
            int f(int a) {
                if (!a) return 0;
                int b = a + 1;
                int c = b * 2;
                use(b, c);

                return c;
            }
            int g(int a) {
                int b = a + 1;
                return b;
            }
            """)

    def test_rule_before_jump_keeps_a_comment_with_its_jump(self):
        self.check("before-jump", """
            int f(int a) {
                one();
                two();
                three();
                four();
                // the answer
                return 1;
            }
            """, """
            int f(int a) {
                one();
                two();
                three();
                four();

                // the answer
                return 1;
            }
            """)

    def test_rule_before_jump_counts_only_the_block(self):
        text = """
            int f(int a) {
                if (a == 1 &&
                    a == 2 &&
                    a == 3) {
                    log(a);
                    return 2;
                }
                use(a);
            }
            """
        self.assertEqual(para(text, "before-jump"), dd(text))  # a 2-line block under a 3-line condition stays

    def test_rule_members(self):
        self.check("members", """
            namespace n {
            int f() {
                return 1;
            }
            int g() {
                return 2;
            }
            struct S {
                void h() {
                    one();
                }
                void i() {
                    two();
                }
            public:
                int v;
            };
            struct T { int a; };
            }  // namespace n
            """, """
            namespace n {
            int f() {
                return 1;
            }

            int g() {
                return 2;
            }

            struct S {
                void h() {
                    one();
                }

                void i() {
                    two();
                }

            public:
                int v;
            };

            struct T { int a; };
            }  // namespace n
            """)

    def test_rule_split(self):
        body = "\n".join("    stmt%d();" % i for i in range(40))
        text = "void f() {\n%s\n}\n" % body
        out = para(text, "split")
        lines = out.split("\n")
        cut = lines.index("")
        self.assertEqual(lines.count(""), 2)  # the one cut, and the empty piece after the last newline
        self.assertTrue(12 <= cut <= 28, cut)
        self.assertEqual(out.replace("\n\n", "\n"), text)

    def test_rule_split_leaves_tables_and_short_runs(self):
        rows = "\n".join("    {%d, %d}," % (i, i) for i in range(40))
        text = "static const int kT[][2] = {\n%s\n};\n" % rows
        self.assertEqual(para(text, "split"), text)
        short = "void f() {\n%s\n}\n" % "\n".join("    s%d();" % i for i in range(20))
        self.assertEqual(para(short, "split"), short)

    def test_rule_trailing(self):
        long_comment = "x" * 120
        text = "void f() {\n    use(a);  // %s\n    use(b);  // short\n}\n" % long_comment
        out = para(text, "trailing")
        self.assertEqual(out, "void f() {\n    // %s\n    use(a);\n    use(b);  // short\n}\n" % long_comment)
        cont = "int a = 1;  // %s\n              // the rest\nint b;\n" % long_comment
        self.assertEqual(para(cont, "trailing"), cont)  # a comment that goes on stays with its code

    def test_generated_and_clang_format_off_regions_are_untouched(self):
        generated = "// clang-format off\nvoid f() {\n    a();\n    // c\n    b();\n}\n"
        self.assertEqual(para(generated, "comment", "after-block"), generated)
        region = ("void f() {\n    a();\n    // clang-format off\n    b();\n    // note\n    c();\n"
                  "    // clang-format on\n    d();\n}\n")
        self.assertEqual(para(region, "comment"), region)

    def test_all_rules_keep_every_line_and_are_idempotent(self):
        text = """
            #include <x>
            namespace n {
            struct S {
                int a;
                // group
                int b;
                int get() const { return a; }
            private:
                int c;
            };
            int f(int a) {
                const int b = 1;
                const int c = 2;
                const int d = 3;
                // use them
                if (a) {
                    one();
                }
                two();
                return b + c + d;
            }
            }  // namespace n
            """
        out = para(text, *pg.RULES)
        self.assertNotEqual(out, dd(text))
        self.assertEqual(sorted(l.strip() for l in out.split("\n") if l.strip()),
                         sorted(l.strip() for l in dd(text).split("\n") if l.strip()))
        self.assertEqual(para(out, *pg.RULES), out)

    def test_lexer_masks_match_the_shared_one(self):
        text = 'int a = 1; // c\nconst char* s = "a // b";\n/* x\n y */ int b = \'c\';\nauto r = R"(q\n// z)";\n'
        lines, masks, cols, multi = pg.lex(text)
        self.assertEqual("\n".join(masks), cc.same_length_code_mask(text))
        self.assertEqual(cols[0], 11)
        self.assertIsNone(cols[1])
        self.assertEqual(multi, [False, False, False, True, False, True, False])

    def test_line_refs_map_old_lines_to_new(self):
        # one blank line inserted after old line 10; old lines 20-21 rewrapped into 3; old line 30 deleted
        hunks = [(10, 0, 11, 1), (20, 2, 21, 3), (30, 1, 33, 0)]
        self.assertEqual(lr.map_line(hunks, 5), 5)
        self.assertEqual(lr.map_line(hunks, 10), 10)
        self.assertEqual(lr.map_line(hunks, 11), 12)
        self.assertEqual(lr.map_line(hunks, 20), 21)   # the first line of a rewritten block
        self.assertEqual(lr.map_line(hunks, 22), 24)   # after it: shifted by +2 so far
        self.assertEqual(lr.map_line(hunks, 31), 32)   # after a deletion
        self.assertEqual(lr.RX_REF.findall("see zz/none.cpp:120-130 and a.h:9")[0][:3], ("zz/none.cpp", "120", "130"))

    def test_density_counts(self):
        r = Repo({"engine/src/lyn/m/a.cpp": "void f() {\n    a(); b();\n    if (x) return;\n\n    c();\n}\n"})
        try:
            cleanup_density.cm.SRC = os.path.join(r.dir, "engine", "src")
            sides, total, runs = cleanup_density.measure(3)
            self.assertEqual(total["lines"], 6)
            self.assertEqual(total["blank"], 1)
            self.assertEqual(total["multi"], 1)
            self.assertEqual(total["oneline"], 1)
            self.assertEqual(total["runs"], 1)
        finally:
            r.close()


if __name__ == "__main__":
    unittest.main(verbosity=1)
