"""Tests for ci/docs_build.py and its two helpers.

The stdlib classes run everywhere: config and header rules on strings,
the site file rules on synthetic trees, the releases parser, git staging
in temp repositories. The tool classes need the pinned doxygen, the docs
venv and `unshare` (/opt/blfx-docs): they skip where those are missing,
and fail when GITHUB_ACTIONS=true. Hostile fixtures are made here, in
temp dirs; the static fixture project is docs_fixtures/project."""

import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest
from pathlib import Path
from unittest import mock

CI = Path(__file__).resolve().parents[1]
REPO = CI.parent
sys.path.insert(0, str(CI))

import docs_build as db  # noqa: E402

FIXTURE = Path(__file__).resolve().parent / "docs_fixtures" / "project"
IN_CI = os.environ.get("GITHUB_ACTIONS") == "true"
GIT_ENV = {"GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_NOSYSTEM": "1"}


def tools_present() -> bool:
    return os.name == "posix" and all(os.path.exists(p) for p in (db.doxygen_path(), db.VENV_PY, db.UNSHARE))


def needs_tools(test: unittest.TestCase) -> None:
    if not tools_present():
        if IN_CI:
            test.fail("the pinned docs tools are missing, and GITHUB_ACTIONS=true")
        test.skipTest("needs the pinned docs tools under /opt/blfx-docs")


def needs_posix(test: unittest.TestCase) -> None:
    if os.name != "posix":
        if IN_CI:
            test.fail("this test needs POSIX, and GITHUB_ACTIONS=true")
        test.skipTest("needs POSIX (symlinks, shell stubs)")


def rules(findings):
    return {f.rule for f in findings}


def run_git(repo, *args, data=None):
    p = subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", "-c", "core.autocrlf=false",
                        "-C", str(repo), *args], capture_output=True, input=data,
                       env={**os.environ, **GIT_ENV}, timeout=120)
    if p.returncode != 0:
        raise AssertionError(f"git {args}: {p.stderr!r}")
    return p.stdout


def write_tree(root, files):
    for rel, content in files.items():
        path = Path(root, *rel.split("/"))
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content if isinstance(content, bytes) else content.encode())


def make_repo(root, files):
    """A git repository holding files, its main also as origin/main."""
    os.makedirs(root, exist_ok=True)
    run_git(root, "init", "-q", "-b", "main")
    write_tree(root, files)
    run_git(root, "add", "-A")
    run_git(root, "commit", "-qm", "c")
    run_git(root, "update-ref", "refs/remotes/origin/main", "HEAD")
    return root


def fixture_files(doxyfile=None, toml=None):
    """The fixture project, with the repository's Doxyfile, zensical.toml
    and API page templates (tool tests only: they run on POSIX, where all
    are LF). A page of the repository's nav that the fixture has not is a
    page with its title only."""
    files = {}
    for p in FIXTURE.rglob("*"):
        if p.is_file():
            files[p.relative_to(FIXTURE).as_posix()] = p.read_bytes()
    files["Doxyfile"] = doxyfile if doxyfile is not None else (REPO / "Doxyfile").read_bytes()
    files["zensical.toml"] = toml if toml is not None else (REPO / "zensical.toml").read_bytes()
    if toml is None:
        for entry in tomllib.loads(files["zensical.toml"].decode("utf-8"))["project"]["nav"]:
            for title, page in entry.items():
                if page.endswith(".md"):
                    files.setdefault(f"docs/{page}", f"# {title}\n".encode())
    for name in db.TEMPLATES:
        files[f"doxygen/{name}"] = (REPO / "doxygen" / name).read_bytes()
    return files


def repo_tabs():
    """The API tab row of the repository's own nav, as [text, href] pairs."""
    nav = tomllib.loads((REPO / "zensical.toml").read_text(encoding="utf-8"))["project"]["nav"]
    tabs, why = db.nav_tabs(nav)
    assert not why, why
    return [list(t) for t in tabs]


class Temp(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="docs-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        patch = mock.patch.dict(os.environ, GIT_ENV)
        patch.start()
        self.addCleanup(patch.stop)

    def assertRule(self, findings, rule):
        self.assertIn(rule, rules(findings), "\n".join(map(str, findings)) or "no finding")


# --- config rules (strings) ------------------------------------------------------

DOXY_OK = "\n".join([f"{k} = {v}" for k, v in db.DOXYFILE_PINNED.items()] +
                    ["PROJECT_NAME = blfx", "PROJECT_NUMBER = $(BLFX_DOCS_VERSION)",
                     ]) + "\n"

TOML_OK = """[project]
site_name = "blfx"
site_url = "https://iulianst.github.io/blfx/"
docs_dir = "docs"
site_dir = "site"
strict = true
use_directory_urls = true
copyright = "blfx, Apache License 2.0"
nav = [{ "Home" = "index.md" }, { "API reference" = "api/index.html" }]

[project.theme]
font = false
language = "en"

[project.extra.version]
provider = "mike"
default = "latest"

[project.markdown_extensions.toc]
permalink = true

[project.markdown_extensions.tables]
[project.markdown_extensions.admonition]
[project.markdown_extensions.footnotes]
[project.markdown_extensions.def_list]
[project.markdown_extensions.pymdownx.highlight]
[project.markdown_extensions.pymdownx.superfences]
[project.markdown_extensions.pymdownx.details]
[project.markdown_extensions.pymdownx.inlinehilite]
"""


class DoxyfileRules(unittest.TestCase):
    def findings(self, text):
        values, f = db.parse_doxyfile(text)
        return f + db.gate_options(values)

    def test_green(self):
        self.assertEqual(self.findings(DOXY_OK), [])

    def test_gate_options(self):
        for old, new in (("EXTRACT_ALL = NO", "EXTRACT_ALL = YES"),
                         ("EXCLUDE_SYMBOLS = blfx::detail blfx::detail::*", "EXCLUDE_SYMBOLS = blfx::detail blfx::*"),
                         ("WARN_AS_ERROR = FAIL_ON_WARNINGS", "WARN_AS_ERROR = NO"),
                         ("ENABLED_SECTIONS = ", "ENABLED_SECTIONS = BLFX_INTERNAL")):
            with self.subTest(new=new):
                self.assertIn(old, DOXY_OK)
                self.assertIn("gate-options", rules(self.findings(DOXY_OK.replace(old, new))))

    def test_source_pages_are_pinned_off(self):
        # doxygen publishes header source pages (blfx::detail and @cond code
        # included) unless both are NO; VERBATIM_HEADERS is YES when absent.
        base, _ = db.parse_doxyfile(DOXY_OK)
        base.update(VERBATIM_HEADERS="NO", SOURCE_BROWSER="NO")
        for content_only in (False, True):
            self.assertEqual(db.gate_options(base, content_only=content_only), [])
            for key in ("VERBATIM_HEADERS", "SOURCE_BROWSER"):
                for value in (None, "YES"):
                    with self.subTest(content_only=content_only, key=key, value=value):
                        values = dict(base)
                        if value is None:
                            del values[key]
                        else:
                            values[key] = value
                        self.assertIn("gate-options", rules(db.gate_options(values, content_only=content_only)))

    def test_doc_config(self):
        for extra in ("INPUT_FILTER = sh -c x", "FILTER_PATTERNS = *.h=x", "OUTPUT_DIRECTORY = /tmp/x",
                      "@INCLUDE = other", "PROJECT_BRIEF = $(HOME)", "HTML_HEADER = h.html",
                      "PREDEFINED = A= \\", "PROJECT_NAME = other"):
            with self.subTest(extra=extra):
                key = extra.split(" ")[0]
                # A key the text already holds is replaced, so "set twice" cannot mask the rule.
                text = "".join(ln + "\n" for ln in DOXY_OK.splitlines() if ln.split(" ")[0] != key)
                self.assertIn("doc-config", rules(self.findings(text + extra + "\n")))
        self.assertIn("doc-config", rules(self.findings(DOXY_OK + "EXTRACT_ALL = NO\n")))   # twice

    def test_style_keys_stay_out_of_a_tracked_doxyfile(self):
        # The style lines are appended by the script only, for the published
        # view; a tracked Doxyfile (this commit's or a tag's) may not set them.
        for line in ("HTML_HEADER = doxygen/header.html", "HTML_FOOTER = doxygen/footer.html",
                     "HTML_STYLESHEET = x.css", "HTML_EXTRA_STYLESHEET = doxygen/blfx-api.css",
                     "HTML_EXTRA_FILES = x.js", "HTML_COLORSTYLE = LIGHT", "HTML_COLORSTYLE_HUE = 220",
                     "HTML_COLORSTYLE_SAT = 100", "HTML_COLORSTYLE_GAMMA = 80", "LAYOUT_FILE = x.xml"):
            with self.subTest(line):
                self.assertIn("doc-config", rules(self.findings(DOXY_OK + line + "\n")))


class TomlRules(unittest.TestCase):
    def test_green(self):
        doc, f = db.check_zensical_toml(TOML_OK)
        self.assertEqual(f, [])
        self.assertIsNotNone(doc)

    def test_doc_config(self):
        cases = {
            "repo_url": TOML_OK.replace('strict = true', 'strict = true\nrepo_url = "https://example.invalid/r"'),
            "hooks": TOML_OK.replace('strict = true', 'strict = true\nhooks = ["x.py"]'),
            "plugins": TOML_OK.replace('strict = true', 'strict = true\nplugins = ["search"]'),
            "extra_javascript": TOML_OK.replace('strict = true', 'strict = true\nextra_javascript = ["x.js"]'),
            "custom_dir": TOML_OK.replace('language = "en"', 'language = "en"\ncustom_dir = "overrides"'),
            "font default": TOML_OK.replace("font = false\n", ""),
            "script in copyright": TOML_OK.replace('"blfx, Apache License 2.0"', '"<script>x</script>"'),
            "< in a nav title": TOML_OK.replace('"Home"', '"Home <b>"'),
            "no [project]": TOML_OK.replace("[project]\n", "[other]\n", 1),
            "a second table": TOML_OK + "\n[other]\nx = 1\n",
            "extension option naming a function": TOML_OK.replace(
                "permalink = true", 'permalink = true\nslugify = "pymdownx.slugs.slugify"'),
            "an extra extension": TOML_OK + "[project.markdown_extensions.pymdownx.snippets]\n",
            "strict off": TOML_OK.replace("strict = true", "strict = false"),
            "other site_url": TOML_OK.replace("iulianst.github.io/blfx/", "example.invalid/"),
        }
        for name, text in cases.items():
            with self.subTest(name):
                self.assertIn("doc-config", rules(db.check_zensical_toml(text)[1]))

    TABS_THEME = 'language = "en"\nfeatures = ["navigation.tabs"]'

    def test_theme_features(self):
        with_tabs = TOML_OK.replace('language = "en"', self.TABS_THEME)
        self.assertEqual(db.check_zensical_toml(with_tabs)[1], [])
        self.assertEqual(db.check_zensical_toml(with_tabs, require_features=True)[1], [])
        # An old tag's theme without the feature passes; this commit's fails.
        self.assertEqual(db.check_zensical_toml(TOML_OK)[1], [])
        self.assertIn("doc-config", rules(db.check_zensical_toml(TOML_OK, require_features=True)[1]))
        for features in ('["navigation.tabs", "x"]', '["navigation.instant"]', '[]', '"navigation.tabs"'):
            with self.subTest(features):
                text = TOML_OK.replace('language = "en"', f'language = "en"\nfeatures = {features}')
                self.assertIn("doc-config", rules(db.check_zensical_toml(text)[1]))

    def test_directory_urls_required(self):
        for name, text in (("false", TOML_OK.replace("use_directory_urls = true", "use_directory_urls = false")),
                           ("absent", TOML_OK.replace("use_directory_urls = true\n", "")),
                           ("not a boolean", TOML_OK.replace("use_directory_urls = true", "use_directory_urls = 1"))):
            with self.subTest(name):
                self.assertIn("doc-config", rules(db.check_zensical_toml(text)[1]))

    NAV = 'nav = [{ "Home" = "index.md" }, { "API reference" = "api/index.html" }]'

    def nav(self, entries):
        self.assertIn(self.NAV, TOML_OK)
        return db.check_zensical_toml(TOML_OK.replace(self.NAV, f"nav = [{entries}]"))[1]

    def test_nav_gives_the_tab_row(self):
        self.assertEqual(self.nav('{ "Home" = "index.md" }, { "Format notes" = "format-notes.md" }, '
                                  '{ "Usage (C++)" = "usage/index.md" }, { "API reference" = "api/index.html" }'), [])
        rows = {
            "an & in a title": '{ "A & B" = "index.md" }, { "API" = "api/index.html" }',
            "a < in a title": '{ "A <b>" = "index.md" }, { "API" = "api/index.html" }',
            "an empty title": '{ "" = "index.md" }, { "API" = "api/index.html" }',
            "a blank title": '{ " " = "index.md" }, { "API" = "api/index.html" }',
            "no api/index.html": '{ "Home" = "index.md" }',
            "two api/index.html": '{ "API" = "api/index.html" }, { "API 2" = "api/index.html" }',
            "a nested guide": '{ "B" = "a/b.md" }, { "API" = "api/index.html" }',
            "x.md beside x/index.md": '{ "X" = "x.md" }, { "X 2" = "x/index.md" }, { "API" = "api/index.html" }',
            "index.md twice": '{ "A" = "index.md" }, { "B" = "index.md" }, { "API" = "api/index.html" }',
        }
        for name, entries in rows.items():
            with self.subTest(name):
                self.assertIn("doc-config", rules(self.nav(entries)))


class TabRow(unittest.TestCase):
    def test_target_shapes(self):
        nav = [{"Home": "index.md"}, {"Format notes": "format-notes.md"}, {"Usage": "usage/index.md"},
               {"API reference": "api/index.html"}]
        self.assertEqual(db.nav_tabs(nav), ([("Home", "../"), ("Format notes", "../format-notes/"),
                                             ("Usage", "../usage/"), ("API reference", "index.html")], []))

    def test_render_escapes(self):
        # The nav charset already refuses these; the renderer escapes anyway.
        self.assertEqual(db.render_tabs([("A & B <x>", "../a/"), ('Q "r"', "../q/"), ("API", "index.html")]),
                         '<a href="../a/">A &amp; B &lt;x&gt;</a>\n<a href="../q/">Q &quot;r&quot;</a>\n'
                         '<a class="bx-active" href="index.html">API</a>')


# --- the API page templates (stdlib) ---------------------------------------------------

def template_blobs():
    return {n: (REPO / "doxygen" / n).read_bytes() for n in db.TEMPLATES}


class TemplateLint(unittest.TestCase):
    def lint(self, name=None, old=None, new=None, blobs=None):
        blobs = blobs or template_blobs()
        if name is not None:
            self.assertIn(old, blobs[name])
            blobs[name] = blobs[name].replace(old, new, 1)
        return db.template_findings(blobs)

    def red(self, name, old, new):
        f = self.lint(name, old, new)
        self.assertIn("doc-api-template", rules(f), f"{name}: {new[:80]!r}")
        return f

    def test_tracked_templates_pass(self):
        # The bytes as checked out (a Windows checkout too: .gitattributes
        # keeps the three LF).
        self.assertEqual(self.lint(), [])

    def test_scripts(self):
        self.red("header.html", b"</head>", b"<script>x()</script>\n</head>")
        self.red("footer.html", b"</footer>", b'</footer>\n<script src="x.js"></script>')
        self.red("header.html", b"</head>", b"<SCRIPT>x()</SCRIPT>\n</head>")

    def test_handlers_and_style(self):
        for attr in (b' onclick="x()"', b' onload="x()"', b' style="color:red"', b' ONCLICK="x()"'):
            with self.subTest(attr):
                self.red("header.html", b'<div class="bx-bar"', b'<div class="bx-bar"' + attr)
        self.red("header.html", b"<body>", b'<body onload="x()">')
        self.red("footer.html", b'<footer class="bx-footer"', b'<footer class="bx-footer" style="x:1"')

    def test_urls_and_links(self):
        self.red("header.html", b"</head>", b'<link href="//example.invalid/x.css" rel="stylesheet" type="text/css"/>'
                 b"\n</head>")
        self.red("footer.html", b"<p>blfx", b'<p><a href="https://example.invalid/">x</a></p>\n<p>blfx')
        self.red("footer.html", b"<p>blfx", b"<p>see https://example.invalid/ blfx")
        for href in (b"index.html", b"../../", b"../format-notes/", b"./", b"/", b"javascript:x()"):
            with self.subTest(href):
                self.red("header.html", b'class="bx-name" href="../"', b'class="bx-name" href="' + href + b'"')
        self.red("header.html", b'<link href="tabs.css"', b'<link href="other.css"')
        self.red("header.html", b'<link href="tabs.css" rel="stylesheet"', b'<link href="tabs.css" rel="preload"')
        self.red("header.html", b'<link href="tabs.css"', b'<link href="$relpath^tabs.css"')

    def test_stylesheet(self):
        for plant in (b"a { background: url(x.png) }", b"@import x.css;", b"@font-face { font-family: x }",
                      b'a { font-family: "x" }', b"a { font-family: 'x' }", b"a { b: c } // x", b"@charset x;",
                      b"@namespace x;", b"/* a second comment */", b"a { b: \\75 rl(x) }",
                      b"a { width: expression(x) }", b"a<b { }", b"a { b: http }"):
            with self.subTest(plant):
                blobs = template_blobs()
                blobs["blfx-api.css"] += plant + b"\n"
                self.assertIn("doc-api-template", rules(db.template_findings(blobs)))
        blobs = template_blobs()
        blobs["blfx-api.css"] = b"a { color: #000 }\n"
        self.assertIn("doc-api-template", rules(db.template_findings(blobs)))

    def test_bytes(self):
        for name in db.TEMPLATES:
            for bad in (b"\xc3\xa9", b"\r", b"\0", b"\t", b"\x1b", b"\xef\xbb\xbf"):
                with self.subTest(name=name, bad=bad):
                    blobs = template_blobs()
                    blobs[name] = bad + blobs[name] if bad.startswith(b"\xef") else \
                        blobs[name][:40] + bad + blobs[name][40:]
                    f = db.template_findings(blobs)
                    self.assertIn("doc-api-template", rules(f))
                    self.assertTrue(any("bytes outside" in x.text for x in f), f)

    def test_http_equiv_and_prefix(self):
        refresh = b'<meta http-equiv="refresh" content="0;url=index.html"/>\n'
        self.red("header.html", b"<meta name=", refresh + b"<meta name=")
        self.red("header.html", b"<title>", b'<title data-x="http-equiv">')
        self.red("footer.html", b"<p>blfx", b"<p>http-equiv blfx")
        header = template_blobs()["header.html"]
        self.red("header.html", header[:20], b"<!-- HTML header for doxygen 1.9.8-->\n" + header[:20])
        self.red("header.html", b' lang="en-US"', b' lang="$langISO"')
        self.red("header.html", b"<meta name=", b'<meta name="generator" content="Doxygen $doxygenversion"/>\n'
                 b"<meta name=")

    def test_doxygen_blocks_placeholders_and_references(self):
        for plant in (b"<!--BEGIN SEARCHENGINE-->x<!--END SEARCHENGINE-->", b"$searchbox", b"$darkmode",
                      b"$search", b"$treeview", b"$mathjax", b"$navpath", b"$projectlogo", b"$extrastylesheet",
                      b"$stylesheet", b"$date", b"$generatedby", b"$relpath^", b"&#106;", b"&#x6a;", b"$",
                      b"<![CDATA[x]]>", b"<?php x ?>", b"\\"):
            with self.subTest(plant):
                self.red("footer.html", b"<p>blfx", b"<p>" + plant + b" blfx")

    def test_no_placeholder_in_an_attribute(self):
        # doxygen expands its keywords across the whole header, so a $title
        # in an attribute value could close the attribute.
        for plant in (b'<div class="$title">', b'<a href="../" class="$projectname">', b'<p id="x$projectnumber">'):
            with self.subTest(plant):
                self.red("footer.html", b"<p>blfx", plant + b"\n<p>blfx")
        self.red("header.html", b'<div class="bx-bar">', b'<div class="bx-bar $title">')

    def test_tab_marker(self):
        self.red("header.html", b"\nBLFX-TABS\n", b"\n")
        self.red("header.html", b"\nBLFX-TABS\n", b"\nBLFX-TABS\nBLFX-TABS\n")
        self.red("header.html", b"\nBLFX-TABS\n", b"\n<a href=\"../\">BLFX-TABS</a>\n")
        self.red("header.html", b'<nav class="bx-tabs" aria-label="Tabs">', b'<nav class="bx-tabs">')
        self.red("footer.html", b"<p>blfx", b"<p>BLFX-TABS blfx")

    def test_tags_and_endings(self):
        for plant in (b'<img src="x.png"/>', b"<iframe></iframe>", b"<style>a{}</style>", b"<form></form>",
                      b"<svg></svg>", b'<base href="../"/>', b"<a href=../>x</a>", b"<a href='../'>x</a>",
                      b'<a  href="../" class="x" class="y">x</a>', b'<p class="x" data-x="y">x</p>',
                      b'</p class="x">', b"<object></object>", b'<a href="../" title="x">x</a>'):
            with self.subTest(plant):
                self.red("footer.html", b"<p>blfx", plant + b"\n<p>blfx")
        header = template_blobs()["header.html"]
        self.red("header.html", b'<div id="top">\n', b'<div id="top"></div>\n')
        self.red("footer.html", b"</html>\n", b"</html>")
        self.assertTrue(header.endswith(b'<div id="top">\n'))


# --- header rules (strings) -------------------------------------------------------

class HeaderRules(unittest.TestCase):
    def scan(self, text):
        return db.scan_header(text)

    def test_fixture_headers_pass(self):
        for p in (FIXTURE / "include" / "blfx").iterdir():
            text = p.read_bytes().decode().replace("\r\n", "\n")
            scan = self.scan(text)
            self.assertEqual(db.gate_cond(p.name, scan) + db.gate_backslash(p.name, scan), [], p.name)
            for c in scan.comments:
                if c.doc:
                    self.assertEqual(db.header_comment_findings(p.name, c.text), [], p.name)

    def test_gate_cond(self):
        cases = {
            "a public function in @cond": "/** @cond BLFX_INTERNAL */\nint f();\n/** @endcond */\n",
            "another section": "/** @cond OTHER */\n#define BLFX_U8_(v) (v)\n/** @endcond */\n",
            "a macro not on the list": "/** @cond BLFX_INTERNAL */\n#define BLFX_OTHER 1\n/** @endcond */\n",
            "@internal": "/** @internal hidden */\nint f();\n",
            "@private": "/** @private */\nint f();\n",
            "unterminated": "/** @cond BLFX_INTERNAL */\nint f();\n",
        }
        for name, text in cases.items():
            with self.subTest(name):
                self.assertIn("gate-cond", rules(db.gate_cond("h.hpp", self.scan(text))))
        ok = ("/** @cond BLFX_INTERNAL */\n#ifdef __cplusplus\n#define BLFX_U32_(v) (v)\n#else\n"
              "#define BLFX_U32_(v) \\\n  ((v))\n#endif\n/** @endcond */\n"
              "/** @cond BLFX_INTERNAL */\ntemplate <>\nstruct std::is_error_code_enum<blfx::errc> : std::true_type {};\n"
              "/** @endcond */\n")
        self.assertEqual(db.gate_cond("h.hpp", self.scan(ok)), [])

    def test_gate_backslash(self):
        cases = {
            "/// ending in a backslash": "/// Returns x \\\nint f();\n",
            "a trigraph": "/// Returns x ??/\nint f();\n",
            "code line": "int f(); \\\n",
            "/* inside /**": "/** a /* b */\nint f();\n",
        }
        for name, text in cases.items():
            with self.subTest(name):
                self.assertIn("gate-backslash", rules(db.gate_backslash("h.hpp", self.scan(text))))
        ok = "#define A(x) \\\n  ((x) + \\\n   1)\n/// A doc line.\nint f();\n"
        self.assertEqual(db.gate_backslash("h.hpp", self.scan(ok)), [])

    def test_header_comments(self):
        for text in ('<a href="java&#115;cript:x">x</a>', 'x onclick="f()"', "a \\f$ x^2 \\f$ formula",
                     "<script>x</script>", "[x](file:///etc/passwd)", "<img src=x>", "[x](data:text/html,x)"):
            with self.subTest(text):
                self.assertIn("doc-header-comments", rules(db.header_comment_findings("h.hpp", text)))
        for text in ("see [docs](https://example.org/x) and [notes](../format-notes.md)", "`a < b`", "@ref x"):
            self.assertEqual(db.header_comment_findings("h.hpp", text), [], text)

    def test_keywords_on_title_lines(self):
        # doxygen puts a page title into the header's $title and expands the
        # header's keywords afterwards: a keyword in a title prints markup.
        for text in ("@mainpage A $extrastylesheet", "\\page p A $search title", "@file x.hpp $treeview",
                     "@brief The $navpath", "@defgroup g $relpath^", "# A $darkmode heading",
                     "A $title heading\n=====", "A $title\n---", "@section s $projectname"):
            with self.subTest(text):
                self.assertIn("doc-header-comments", rules(db.header_comment_findings("x.md", text)))
        for text in ("@mainpage blfx API reference", "costs $5 in a body line", "a $x in body text", "@brief $5",
                     "# Price: $ 5"):
            with self.subTest(ok=text):
                self.assertEqual(db.header_comment_findings("x.md", text), [], text)

    def test_header_comments_cxx_scope_is_not_a_link(self):
        # `<std::...>` is C++ scope, not an autolink's scheme; an autolink or
        # href with a refused scheme still fails.
        for text in ("`std::span<std::uint8_t>`", "read <std::uint64_t> here", "`std::bit_cast<std::uint64_t>(*v)`"):
            self.assertEqual(db.header_comment_findings("h.hpp", text), [], text)
        for text in ('<a href="java&#115;cript:x">x</a>', "<javascript:alert(1)>", "<file:///etc/passwd>",
                     "<data:text/html,x>"):
            with self.subTest(text):
                self.assertIn("doc-header-comments", rules(db.header_comment_findings("h.hpp", text)))


class RenderReduction(unittest.TestCase):
    def test_reduction(self):
        self.assertEqual(db.reduce_source("@brief A @p x and @ref y \"the y\" \\< b"), " A  x and the y < b")
        self.assertEqual(db.reduce_source("@section probe_codec The probe codec"), " The probe codec")
        self.assertEqual(db.reduce_source("`a & b`"), "a & b")


# --- names, guide files, inputs (stdlib) ----------------------------------------------

class InputRules(Temp):
    def test_names(self):
        for path, rule in (("docs/binlog.h", "doc-names"), ("docs/x.blf", "doc-names"),
                           ("docs/oracle/x.md", "doc-names"), ("include/blfx/libbinlog.so.1", "doc-names")):
            with self.subTest(path):
                self.assertRule(db.name_findings([path]), rule)
        self.assertEqual(db.name_findings(["docs/index.md", "include/blfx/reader.hpp"]), [])

    def test_guide_files(self):
        for path in ("docs/x.html", "docs/A b.md", "docs/a/b/c.md", "docs/api/x.md", "docs/X.md", "docs/x.MD"):
            with self.subTest(path):
                self.assertRule(db.guide_file_findings({path: "100644"}), "guide-files")
        self.assertEqual(db.guide_file_findings({"docs/a.md": "100644", "docs/a/b.md": "100644"}), [])

    def test_switch_names(self):
        write_tree(self.tmp, {"docs/x.md": "# x\n\nset blfx_realfile_dir here\n"})
        self.assertRule(db.switch_findings(self.tmp, ["docs/x.md"]), "doc-switch-names")

    def stage(self, extra):
        files = {"Doxyfile": DOXY_OK, "zensical.toml": TOML_OK, "docs/index.md": "# x\n",
                 "include/blfx/a.hpp": "/// @file\n/// A.\n"}
        files.update(extra)
        write_tree(self.tmp, files)
        return db.check_inputs(self.tmp, {k: "100644" for k in files})[2]

    def test_check_inputs(self):
        self.assertEqual(self.stage({}), [])
        self.assertRule(self.stage({"docs/mkdocs.yml": "x: 1\n"}), "doc-config")
        self.assertRule(self.stage({"mkdocs.yaml": "x: 1\n"}), "doc-config")
        self.assertRule(self.stage({"docs/index.md": "# BLFX_ORACLE_TESTS\n"}), "doc-switch-names")
        self.assertRule(self.stage({"include/blfx/b.hpp": "/// x onclick=\"y\"\nint f();\n"}), "doc-header-comments")

    def test_check_inputs_gate_requires_the_tab_feature(self):
        files = {"Doxyfile": DOXY_OK, "zensical.toml": TOML_OK, "docs/index.md": "# x\n"}
        write_tree(self.tmp, files)
        modes = {k: "100644" for k in files}
        self.assertEqual(db.check_inputs(self.tmp, modes)[2], [])
        self.assertRule(db.check_inputs(self.tmp, modes, gate=True)[2], "doc-config")
        write_tree(self.tmp, {"zensical.toml": TOML_OK.replace('language = "en"',
                                                               'language = "en"\nfeatures = ["navigation.tabs"]')})
        self.assertEqual(db.check_inputs(self.tmp, modes, gate=True)[2], [])

    def test_templates_are_not_doxygen_pages(self):
        # A tag's templates are never rendered; doxygen/*.md is still linted.
        bad = '<a href="https://example.invalid/" onclick="x()">x</a>\n'
        self.assertEqual(self.stage({f"doxygen/{n}": bad for n in db.TEMPLATES}), [])
        self.assertRule(self.stage({"doxygen/other.html": bad}), "doc-header-comments")

    def test_head_templates(self):
        files = {"docs/index.md": "# x\n", **{f"doxygen/{n}": b for n, b in template_blobs().items()}}
        repo = make_repo(os.path.join(self.tmp, "ok"), files)
        self.assertEqual(db.head_templates(repo), template_blobs())
        for name in db.TEMPLATES:
            with self.subTest(absent=name):
                repo = make_repo(os.path.join(self.tmp, f"no-{name}"),
                                 {k: v for k, v in files.items() if k != f"doxygen/{name}"})
                with self.assertRaises(db.Failed) as cm:
                    db.head_templates(repo)
                self.assertRule(cm.exception.findings, "doc-api-template")
            # The entry's mode alone must refuse it: the blob is the real
            # template, which passes the content lint.
            for mode in ("120000", "100755"):
                with self.subTest(mode=mode, name=name):
                    repo = make_repo(os.path.join(self.tmp, f"m{mode}-{name}"), files)
                    sha = run_git(repo, "hash-object", "-w", "--stdin",
                                  data=template_blobs()[name]).decode().strip()
                    run_git(repo, "update-index", "--cacheinfo", f"{mode},{sha},doxygen/{name}")
                    run_git(repo, "commit", "-qm", mode)
                    self.assertIn(mode, run_git(repo, "ls-tree", "HEAD", "--", f"doxygen/{name}").decode())
                    with self.assertRaises(db.Failed) as cm:
                        db.head_templates(repo)
                    self.assertRule(cm.exception.findings, "doc-api-template")
                    self.assertTrue(any("git mode" in x.text for x in cm.exception.findings), cm.exception.findings)
        # Bytes as tracked: a CRLF blob is refused, whatever the checkout does.
        crlf = dict(files, **{"doxygen/footer.html": template_blobs()["footer.html"].replace(b"\n", b"\r\n")})
        repo = make_repo(os.path.join(self.tmp, "crlf"), crlf)
        with self.assertRaises(db.Failed) as cm:
            db.head_templates(repo)
        self.assertRule(cm.exception.findings, "doc-api-template")

    def test_symlink_in_git(self):
        repo = make_repo(os.path.join(self.tmp, "r"), {"docs/index.md": "# x\n"})
        sha = run_git(repo, "hash-object", "-w", "--stdin", data=b"index.md").decode().strip()
        run_git(repo, "update-index", "--add", "--cacheinfo", f"120000,{sha},docs/link.md")
        run_git(repo, "commit", "-qm", "link")
        modes, f = db.tracked(repo, "HEAD")
        self.assertRule(f, "doc-symlinks")
        f = db.stage_rev(repo, "HEAD", os.path.join(self.tmp, "stage"))
        self.assertRule(f, "doc-symlinks")
        self.assertFalse(os.path.lexists(os.path.join(self.tmp, "stage", "docs", "link.md")))


# --- site file rules on synthetic trees (stdlib) -------------------------------------------

ALLOW = db.read_allowlist()
POLICY = db.make_policy(ALLOW)


def guide_page(body="<p>x</p>"):
    return (b'<!doctype html>\n<html lang="en" class="no-js">\n  <head>' + db.meta(POLICY) +
            b'<meta charset="utf-8"></head><body>' + body.encode() + b"</body></html>\n")


class SiteFileRules(Temp):
    def site(self, files):
        write_tree(self.tmp, {"index.html": guide_page(), **files})
        return db.site_file_findings(self.tmp, ALLOW, assembled=False)

    def test_green(self):
        self.assertEqual(self.site({}), [])

    def test_policy(self):
        self.assertEqual(db.check_policy(POLICY), [])
        for old, new in (("script-src https://iulianst.github.io/blfx/",
                          "script-src https://iulianst.github.io/blfx/ 'unsafe-inline'"),
                         ("default-src https://iulianst.github.io/blfx/", "default-src 'self'"),
                         ("connect-src https://iulianst.github.io/blfx/", "connect-src *"),
                         ("img-src https://iulianst.github.io/blfx/ data:", "img-src https:")):
            with self.subTest(new=new):
                self.assertIn(old, POLICY)
                self.assertRule(db.check_policy(POLICY.replace(old, new)), "csp-policy")
        self.assertRule(db.check_policy(POLICY.replace("; base-uri 'none'", "")), "csp-policy")

    def test_prefix(self):
        page = guide_page()
        cases = {
            "comment before the policy": page.replace(b"<head>", b"<head><!--> <script>x</script>"),
            "an attribute on head": page.replace(b"<head>", b'<head id="h">'),
            "a second head": page.replace(b"<body>", b"<body><head>"),
            "no head": page.replace(b"<head>", b""),
            "another policy": page.replace(db.meta(POLICY), db.meta(POLICY.replace("form-action", "form-x"))),
        }
        for name, data in cases.items():
            with self.subTest(name):
                self.assertRule(self.site({"index.html": data}), "csp-prefix")
        self.assertEqual(self.site({"index.html": page.replace(b"<body>", b"<body><header>h</header>")}), [])

    def test_inject_refuses_an_existing_policy(self):
        write_tree(self.tmp, {"index.html": guide_page()})
        self.assertRule(db.inject(self.tmp, POLICY, assembled=False), "csp-prefix")

    def test_inject_strips_only_the_two_handler_forms_on_the_four_pages(self):
        # blfx has no public concept: a concepts.html page appearing later
        # keeps its handlers and fails the script check.
        head = db.DOXYGEN_PREFIX + b"<title>x</title></head><body>"
        legal = b"<tr onclick=\"toggleFolder('1_2_')\"><td onclick=\"javascript:toggleLevel(2);\">x</td></tr>"
        write_tree(self.tmp, {"api/files.html": head + legal + b"</body>",
                              "api/other.html": head + legal + b"</body>",
                              "api/concepts.html": head + legal + b"</body>",
                              "api/annotated.html": head + b"<tr onclick=\"toggleFolder(x)\">x</tr></body>"})
        self.assertEqual(db.inject(self.tmp, POLICY, assembled=False), [])
        self.assertNotIn(b"onclick", Path(self.tmp, "api", "files.html").read_bytes())
        self.assertIn(b"onclick", Path(self.tmp, "api", "other.html").read_bytes())
        self.assertIn(b"onclick", Path(self.tmp, "api", "concepts.html").read_bytes())
        self.assertIn(b"toggleFolder(x)", Path(self.tmp, "api", "annotated.html").read_bytes())
        self.assertTrue(Path(self.tmp, "api", "other.html").read_bytes().startswith(db.DOXYGEN_PREFIX + db.meta(POLICY)))

    def test_file_rules(self):
        cases = [
            ({"x.so": b"\x7fELF"}, "doc-file-types"),
            ({"sitemap.xml.gz": b"x"}, "doc-file-types"),
            ({".nojekyll": b""}, "doc-file-types"),
            ({"assets/x.JS": b""}, "doc-file-types"),
            ({"x/index.html": guide_page("<p>/home/blfxci/x</p>")}, "doc-local-paths"),
            ({"search.json": b'{"a": "C:\\\\Users\\\\x"}'}, "doc-local-paths"),
            ({"x/index.html": guide_page("<p>file://srv/x</p>")}, "doc-local-paths"),
            ({"x/index.html": guide_page("<p>BLFX_REALFILE_DIR</p>")}, "doc-switch-names"),
            ({"assets/javascripts/x.js": b'fetch("https://example.invalid/x")'}, "doc-bundle-urls"),
            ({"api/doc.svg": b"<svg><script>x</script></svg>"}, "csp-svg"),
            ({"x.svg": b"<svg/>"}, "csp-svg"),
            ({"404.html": guide_page()}, "csp-version-404"),
            ({"binlog.h": b""}, "doc-names"),
        ]
        for files, rule in cases:
            with self.subTest(files=list(files)):
                self.assertRule(self.site(files), rule)
                for rel in files:
                    os.unlink(os.path.join(self.tmp, *rel.split("/")))

    def test_bundle_urls_listed_pass(self):
        js = " ".join(f'"{u}"' for u in db.BUNDLE_URLS).encode()
        self.assertEqual(self.site({"assets/javascripts/x.js": js}), [])

    def test_doxygen_svg_one_byte_changed(self):
        # The pinned hashes are doxygen's own bytes: a fake icon never matches.
        self.assertRule(self.site({"api/minus.svg": b"<svg xmlns='http://www.w3.org/2000/svg'/>"}), "csp-svg")

    def test_sitemap(self):
        ok = (b'<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">'
              b"<url><loc>https://iulianst.github.io/blfx/</loc></url></urlset>\n")
        self.assertEqual(db.sitemap_findings("sitemap.xml", ok), [])
        for bad in (ok.replace(b"?>\n", b'?>\n<?xml-stylesheet type="text/xsl" href="x.xsl"?>', 1),
                    ok.replace(b"<url>", b"<!-- c --><url>"),
                    ok.replace(b"<url>", b'<url><script xmlns="http://www.w3.org/1999/xhtml">x</script>'),
                    b"<urlset/>"):
            with self.subTest(bad=bad[:60]):
                self.assertRule(db.sitemap_findings("sitemap.xml", bad), "csp-sitemap")

    @unittest.skipUnless(os.name == "posix", "symlinks")
    def test_symlink_in_site(self):
        os.symlink("/etc/passwd", os.path.join(self.tmp, "x.html"))
        self.assertRule(self.site({}), "doc-symlinks")

    def test_assembled_kinds(self):
        self.assertEqual(db.page_kind("index.html", True), "root-index")
        self.assertEqual(db.page_kind("404.html", True), "root-404")
        self.assertEqual(db.page_kind("0.3/api/x.html", True), "api")
        self.assertEqual(db.page_kind("0.3/index.html", True), "guide")
        self.assertEqual(db.page_kind("api/x.html", False), "api")
        self.assertEqual(db.version_root("latest/a/index.html", True), "latest/")


class Allowlist(unittest.TestCase):
    def test_measured_shape(self):
        self.assertEqual(len(ALLOW.scripts), 5)
        self.assertEqual(len(ALLOW.styles), 1)
        self.assertEqual(sum('__md_scope=new URL("' in s for s in ALLOW.scripts), 3)
        self.assertEqual(db.check_policy(POLICY), [])


# --- releases ----------------------------------------------------------------------------

def releases(tags, draft=False, prerelease=False):
    return [{"tag_name": t, "draft": draft, "prerelease": prerelease} for t in tags]


PAGE1 = [f"v1.0.{z}" for z in range(99, -1, -1)]      # newest first, as the API lists them
PAGE2 = ["v0.3.0"]


class Releases(Temp):
    def test_both_shapes(self):
        two = json.dumps(releases(PAGE1)) + "\n" + json.dumps(releases(PAGE2)) + "\n"
        one = json.dumps(releases(PAGE1 + PAGE2)) + "\n"
        for name, text in (("one array per page", two), ("one merged array", one)):
            with self.subTest(name):
                got = db.parse_release_pages(text)
                self.assertEqual(len(got), 101)
                self.assertEqual(db.published_minors(got), {(1, 0): (99, "v1.0.99"), (0, 3): (0, "v0.3.0")})

    def test_not_arrays(self):
        for text in ("", "{}", "[1]", "[] x", "[{}] {"):
            with self.subTest(text):
                with self.assertRaises(db.Failed):
                    db.parse_release_pages(text)

    def test_published_minors(self):
        rel = releases(["v0.3.1", "v0.3.10", "v0.3.2", "v0.4.0-rc1", "v01.2.3", "0.5.0", "v0.6.0"]) + \
            releases(["v0.7.0"], draft=True) + [{"tag_name": "v0.8.0"}, {"tag_name": 5, "draft": False}]
        self.assertEqual(db.published_minors(rel), {(0, 3): (10, "v0.3.10"), (0, 6): (0, "v0.6.0")})

    def test_prereleases_are_not_published(self):
        # A release marked prerelease is not a published version, and one
        # without the field is not taken for published either.
        rel = releases(["v0.6.0"]) + releases(["v0.9.0", "v0.6.1"], prerelease=True) + \
            [{"tag_name": "v0.10.0", "draft": False}]
        self.assertEqual(db.published_minors(rel), {(0, 6): (0, "v0.6.0")})

    def test_draft_prerelease_is_not_published(self):
        rel = releases(["v0.6.0"]) + releases(["v0.7.0"], draft=True, prerelease=True)
        self.assertEqual(db.published_minors(rel), {(0, 6): (0, "v0.6.0")})
        self.assertFalse(db.published({"tag_name": "v0.7.0", "draft": True, "prerelease": True}))

    def stub_gh(self, merged):
        """A gh that serves PAGE1 alone without --paginate, and both pages
        with it (two arrays back to back, or one merged array)."""
        d = Path(self.tmp, "gh")
        d.mkdir()
        (d / "page1").write_text(json.dumps(releases(PAGE1)) + "\n")
        full = json.dumps(releases(PAGE1 + PAGE2)) if merged else \
            json.dumps(releases(PAGE1)) + "\n" + json.dumps(releases(PAGE2))
        (d / "full").write_text(full + "\n")
        gh = d / "gh"
        gh.write_text(f'#!/bin/sh\ncase " $* " in\n  *" --paginate "*) cat {d}/full ;;\n  *) cat {d}/page1 ;;\nesac\n')
        gh.chmod(0o755)
        return str(gh)

    def test_read_releases_pages(self):
        needs_posix(self)
        for merged in (False, True):
            with self.subTest(merged=merged):
                got = db.read_releases("o/blfx", self.stub_gh(merged))
                self.assertIn((0, 3), db.published_minors(got))
                shutil.rmtree(os.path.join(self.tmp, "gh"))

    def test_repository_name(self):
        for name in ("", "o", "o/b/c", "o/b;x", "o/b c"):
            with self.subTest(name):
                with self.assertRaises(db.Failed):
                    db.read_releases(name, "/nonexistent/gh")

    def test_require_tag_missing(self):
        needs_posix(self)
        gh = self.stub_gh(True)
        with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "o/blfx"}):
            with self.assertRaises(db.Failed) as cm:
                db.cmd_assemble(self.tmp, os.path.join(self.tmp, "out"), check=True, require_tag="v9.9.9",
                                with_head=False, gh=gh, wait=0)
        self.assertRule(cm.exception.findings, "releases")
        self.assertIn("not in the published list", "\n".join(map(str, cm.exception.findings)))
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "out")))


class Cli(unittest.TestCase):
    def test_usage(self):
        for argv in ([], ["build"], ["assemble"], ["other"], ["assemble", "--out", "x", "--with-head", "dev"]):
            with self.subTest(argv):
                with mock.patch("sys.stderr", io.StringIO()):
                    self.assertEqual(db.main(argv), 2)


# --- tool tests: doxygen views on the fixture stage ------------------------------------------

class Views(Temp):
    def setUp(self):
        needs_tools(self)
        super().setUp()
        self.stage = os.path.join(self.tmp, "stage")
        write_tree(self.stage, {k: v for k, v in fixture_files().items() if not k.startswith("docs/")})
        self.doxyfile = Path(self.stage, "Doxyfile").read_text()

    def view(self, edits=(), extra=(), doxyfile=None):
        for rel, old, new in edits:
            p = Path(self.stage, rel)
            text = p.read_text()
            self.assertIn(old, text)
            p.write_text(text.replace(old, new, 1))
        out = os.path.join(self.tmp, f"v{len(os.listdir(self.tmp))}")
        rc, warnings = db.run_view(self.stage, doxyfile or self.doxyfile, "linux-cpp", db.VIEWS[0][1], out,
                                   "0.3.0", extra=extra)
        log = Path(warnings).read_text() if os.path.exists(warnings) else ""
        return rc, log, os.path.join(out, "xml")

    def test_fixture_views_pass(self):
        for name, macros in db.VIEWS:
            with self.subTest(name):
                out = os.path.join(self.tmp, name)
                rc, warnings = db.run_view(self.stage, self.doxyfile, name, macros, out, "0.3.0")
                self.assertEqual(rc, 0)
                self.assertEqual(Path(warnings).read_text(), "")

    def test_broken_reference(self):
        rc, log, _ = self.view([("include/blfx/probe_c.h", "/** Returns 0. */", "/** Returns 0, @ref no_such_thing. */")])
        self.assertEqual(rc, 1)
        self.assertIn("no_such_thing", log)

    def test_detail_symbols(self):
        doxy = self.doxyfile.replace("EXCLUDE_SYMBOLS        = blfx::detail blfx::detail::*", "EXCLUDE_SYMBOLS        =")
        self.assertNotEqual(doxy, self.doxyfile)
        rc, log, _ = self.view(doxyfile=doxy)
        self.assertEqual(rc, 1)
        self.assertIn("blfx::detail", log)
        rc, log, _ = self.view()
        self.assertEqual((rc, log), (0, ""))

    def test_cond_removed(self):
        rc, log, _ = self.view([("include/blfx/probe_error.hpp",
                                 "/** @cond BLFX_INTERNAL */\n#define BLFX_U8_", "#define BLFX_U8_")])
        self.assertEqual(rc, 1)
        self.assertIn("BLFX_U8_", log)

    def test_cond_removed_around_error_code_enum(self):
        rc, log, _ = self.view([("include/blfx/probe_error.hpp",
                                 "/** @cond BLFX_INTERNAL */\ntemplate <>", "template <>")])
        self.assertEqual(rc, 1)
        self.assertIn("Internal inconsistency", log)

    def test_section_in_a_file_block(self):
        rc, log, xml = self.view()
        self.assertEqual((rc, log), (0, ""))
        headers = sorted(f"include/blfx/{p.name}" for p in (FIXTURE / "include" / "blfx").iterdir())
        self.assertEqual(db.render_check(self.stage, xml, headers), [])
        self.assertEqual(db.gate_file_set(xml, headers), [])

    def test_render_mangling(self):
        for text, exit_code in (("*p and p*", 0), ("a \\n b", 0), ("a@b.c", None)):
            with self.subTest(text):
                rc, log, xml = self.view([("include/blfx/probe_c.h", "/** Returns 0. */", f"/** Returns 0: {text}. */")])
                if exit_code is not None:
                    self.assertEqual(rc, exit_code, log)
                f = db.render_check(self.stage, xml, ["include/blfx/probe_c.h"])
                self.assertIn("render", rules(f), f"{text}: {f}")
                Path(self.stage, "include/blfx/probe_c.h").write_bytes(
                    (FIXTURE / "include" / "blfx" / "probe_c.h").read_bytes())

    CANARY = "CANARY-7f3a"
    INCLUDES = ("@include {c}", "@verbinclude {c}", "@includedoc {c}", "@include{{doc}} {c}", "@htmlinclude {c}",
                "@dontinclude {c}\n * @skipline CANARY", "@snippet {c} x")

    def canary(self):
        path = os.path.join(self.tmp, "canary.txt")
        Path(path).write_text(f"{self.CANARY}-outer\n//! [x]\n{self.CANARY}-inner\n//! [x]\n")
        return path

    def published(self, out):
        for dp, _, fns in os.walk(out):
            for name in fns:
                if self.CANARY.encode() in Path(dp, name).read_bytes():
                    return os.path.join(dp, name)
        return None

    def test_include_family_reads_nothing_outside_the_sandbox(self):
        """Every include command with an absolute path to a file outside the
        stage: doxygen cannot see it, warns (the gate fails), and its text
        is published nowhere."""
        canary = self.canary()
        original = (FIXTURE / "include" / "blfx" / "probe_c.h").read_text()
        for cmd in self.INCLUDES:
            with self.subTest(cmd):
                Path(self.stage, "include/blfx/probe_c.h").write_text(
                    original.replace("/** Returns 0. */", "/** Returns 0.\n * " + cmd.format(c=canary) + "\n */"))
                rc, log, xml = self.view()
                self.assertNotEqual(rc, 0, log)
                self.assertIsNone(self.published(os.path.dirname(xml)))
        Path(self.stage, "include/blfx/probe_c.h").write_text(original)
        Path(self.stage, "doxygen/mainpage.md").write_text(f"@mainpage Probe\n\n@include {canary}\n")
        rc, log, xml = self.view()
        self.assertNotEqual(rc, 0, log)
        self.assertIsNone(self.published(os.path.dirname(xml)))

    def test_file_left_out(self):
        write_tree(self.stage, {"include/blfx/sub/extra.hpp": "/// @file\n/// Extra.\n\n/// Returns 1.\nint extra();\n"})
        rc, log, xml = self.view(extra=("RECURSIVE = NO",))
        self.assertEqual((rc, log), (0, ""))
        headers = sorted(f"include/blfx/{p.name}" for p in (FIXTURE / "include" / "blfx").iterdir())
        f = db.gate_file_set(xml, headers + ["include/blfx/sub/extra.hpp"])
        self.assertIn("gate-file-set", rules(f))


# --- tool tests: the fixture site --------------------------------------------------------------

def strip_policy(data):
    return data.replace(db.meta(POLICY), b"", 1)


class FixtureSite(unittest.TestCase):
    """The fixture project built once through the CLI; each red mutates a
    copy of the built site and runs every site check."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="docs-site-")
        cls.site = None
        if not tools_present():
            return
        with mock.patch.dict(os.environ, GIT_ENV):
            repo = make_repo(os.path.join(cls.tmp, "repo"), fixture_files())
            out = os.path.join(cls.tmp, "site")
            cls.build = subprocess.run([sys.executable, "-I", str(CI / "docs_build.py"), "build", "--out", out],
                                       cwd=repo, capture_output=True, text=True, stdin=subprocess.DEVNULL,
                                       env={**os.environ, **GIT_ENV}, timeout=900)
        cls.site = out if cls.build.returncode == 0 else None

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def setUp(self):
        needs_tools(self)
        if self.site is None:
            self.fail("the fixture build failed:\n" + self.build.stdout + self.build.stderr)
        self.work = tempfile.mkdtemp(prefix="docs-red-")
        self.addCleanup(shutil.rmtree, self.work, True)

    def copy(self):
        dst = os.path.join(self.work, f"s{len(os.listdir(self.work))}")
        shutil.copytree(self.site, dst)
        return dst

    def check(self, site, assembled=False, tabs=None):
        work = tempfile.mkdtemp(dir=self.work)
        if tabs is None:
            tabs = {"0.3/": repo_tabs(), "latest/": repo_tabs()} if assembled else {"": repo_tabs()}
        return db.check_site(site, ALLOW, assembled, work, tabs=tabs)

    def red(self, page, old, new, *want, count=1):
        site = self.copy()
        p = Path(site, page)
        data = p.read_bytes()
        self.assertEqual(data.count(old), count if count else data.count(old), old)
        self.assertIn(old, data)
        p.write_bytes(data.replace(old, new, 1))
        f = self.check(site)
        for rule in want:
            self.assertIn(rule, rules(f), f"{page}: {new[:80]!r}: {f}")
        return f

    def test_build_passed_and_clean(self):
        self.assertEqual(self.build.returncode, 0, self.build.stdout + self.build.stderr)
        self.assertEqual(self.check(self.copy()), [])
        self.assertTrue(os.path.isfile(os.path.join(self.site, "api", "index.html")))
        self.assertFalse(os.path.exists(os.path.join(self.site, "404.html")))
        self.assertEqual([n for n in os.listdir(os.path.join(self.site, "api")) if n.endswith(".js")], [])
        row = db.render_tabs([tuple(t) for t in repo_tabs()]).encode()
        for rel in db._html_pages(os.path.join(self.site, "api")):
            data = Path(self.site, "api", rel).read_bytes()
            with self.subTest(rel):
                self.assertIn(row, data)
                self.assertNotIn(b"<script", data)
                self.assertEqual(data.lower().count(b"http-equiv"), 3)

    def test_api_template(self):
        page = "api/index.html"
        rows = [(b'<header class="bx-header">', b'<header class="other">'),
                (b'<footer class="bx-footer">', b'<footer class="other">'),
                (b'<nav class="bx-tabs" aria-label="Tabs">', b'<nav class="other">'),
                (b">Format notes</a>", b">Format</a>"),
                (b'<a href="../format-notes/">', b'<a href="../format-notes/">x</a><a href="../format-notes/">'),
                (b'<link href="blfx-api.css" rel="stylesheet" type="text/css"/>', b""),
                (b'<a class="bx-name" href="../">', b'<a class="bx-name" href="https://example.invalid/">'),
                (b'<p>blfx, Apache', b'<p><a href="https://example.invalid/">x</a>blfx, Apache'),
                (b'<p>blfx, Apache', b'<p><a href="//example.invalid/">x</a>blfx, Apache')]
        for old, new in rows:
            with self.subTest(new):
                self.red(page, old, new, "api-template")
        # An absolute <a href> elsewhere on the page stays allowed: the
        # header and footer rule alone catches the footer one.
        f = self.red(page, b'<p>blfx, Apache', b'<p><a href="https://example.invalid/">x</a>blfx, Apache')
        self.assertEqual(rules(f), {"api-template"})
        self.assertEqual(self.red(page, b'<div class="contents">', b'<div class="contents"><a href='
                                  b'"https://example.invalid/">x</a>'), [])
        # A version root with no known tab row fails; so does a stylesheet
        # that is linked but missing.
        self.assertIn("api-template", rules(self.check(self.copy(), tabs={})))
        site = self.copy()
        os.unlink(os.path.join(site, "api", "blfx-api.css"))
        self.assertTrue({"api-template", "api-link"} <= rules(self.check(site)))

    def test_api_pages_run_no_script(self):
        for new in (b'<script type="text/javascript" src="jquery.js"></script>',
                    b'<script type="text/javascript" src="dynsections.js"></script>', b"<script>x</script>"):
            with self.subTest(new):
                self.red("api/index.html", b"</head>", new + b"</head>", "csp-scripts")

    def test_api_links_stay_in_the_version(self):
        page = "api/index.html"
        self.red(page, b'href="../format-notes/"', b'href="../format-note/"', "api-link")
        for new in (b"../../0.3/", b"/blfx/", b"../nope/", b"../format-notes/x/"):
            with self.subTest(new):
                self.red(page, b'<div class="contents">', b'<div class="contents"><a href="' + new + b'">x</a>',
                         "api-link")
        self.red(page, b'<link href="tabs.css"', b'<link href="../tabs.css"', "api-link")
        # Links inside api/ stay unchecked, as before.
        self.assertEqual(self.red(page, b'<div class="contents">', b'<div class="contents"><a href="nope.html">x</a>'),
                         [])

    def test_a_script_left_under_api(self):
        for name in db.DOXYGEN_JS + ("other.js",):
            with self.subTest(name):
                site = self.copy()
                Path(site, "api", name).write_bytes(b"var x = 1;\n")
                self.assertIn("doc-file-types", rules(self.check(site)))

    BODY = b'<div class="md-content"'

    def guide(self, new, *want, page="index.html"):
        return self.red(page, self.BODY, new + self.BODY, *want)

    def test_scripts(self):
        bundle = db.BUNDLE.encode()
        scope = next(s for s in ALLOW.scripts if 'URL(".",' in s).encode()
        rows = [
            (b"<script>alert(1)</script>", "csp-scripts"),
            (b'<script type="text/plain">' + scope + b"</script>", "csp-scripts"),
            (b'<script type="module">' + scope + b"</script>", "csp-scripts"),
            (b'<script id="__config" type="application/json">{"base": "."}</script>', "csp-scripts"),
            (b'<script src="x.js"></script>', "csp-scripts"),
            (b'<script src="' + bundle.replace(b"6e080b7b", b"00000000") + b'"></script>', "csp-scripts"),
            (b'<p onclick="x()">x</p>', "csp-scripts"),
            (b'<a href="java&#115;cript:x">x</a>', "csp-scripts"),
            (b"<style>p{}</style>", "csp-scripts"),
            (b'<svg><script xlink:href="https://example.invalid/x.js"></script></svg>', "csp-scripts"),
            (b"<svg><style>p{}</style></svg>", "csp-scripts"),
        ]
        for new, rule in rows:
            with self.subTest(new):
                self.guide(new, rule)

    def test_api_handler_on_another_page(self):
        self.red("api/index.html", b"<body>", b'<body><p onclick="x()">x</p>', "csp-scripts")

    def test_handlers_not_stripped(self):
        """Point 4: a handler of another form on a stripped page, and a legal
        form on a page of another name, survive the strip and fail."""
        for page, bad in (("api/files.html", b'<p onclick="toggleFolder(x)">x</p>'),
                          ("api/probe_8hpp.html", b"<p onclick=\"toggleFolder('1_')\">x</p>")):
            with self.subTest(page):
                site = self.copy()
                for rel in db._html_pages(site):
                    p = Path(site, rel)
                    p.write_bytes(strip_policy(p.read_bytes()))
                p = Path(site, page)
                p.write_bytes(p.read_bytes().replace(b"<body>", b"<body>" + bad, 1))
                self.assertEqual(db.inject(site, POLICY, assembled=False), [])
                self.assertIn("csp-scripts", rules(self.check(site)))

    def test_allowlist_texts(self):
        deep = next(s for s in ALLOW.scripts if 'URL("../..",' in s).encode()
        f = self.guide(b"<script>" + deep + b"</script>")
        self.assertEqual(f, [])
        f = self.guide(b"<script>" + deep.replace(b"__md_scope", b"__md_scopX", 1) + b"</script>", "csp-scripts")

    def test_http_equiv(self):
        refresh = b'<meta http-equiv="refresh" content="0;url=https://example.invalid/">'
        self.guide(refresh, "csp-http-equiv", "csp-http-equiv-count")
        rows = [b"<!-->" + refresh, b"<!--->" + refresh, b"<p><![CDATA[ x > " + refresh + b" ]]></p>",
                b"<textarea><!--</textarea>" + refresh + b"--></textarea>",
                b"<title><!--</title>" + refresh + b"--></title>",
                b"<p>the word http-equiv in text</p>"]
        # html5lib, like a browser, sees these three metas: the allowlist fires too.
        for new in rows[:3]:
            with self.subTest(new, rule="csp-http-equiv"):
                self.guide(new, "csp-http-equiv-count", "csp-http-equiv")
        for new in rows:
            with self.subTest(new):
                self.guide(new, "csp-http-equiv-count")
        bundle_tag = b'<script src="./assets/javascripts/bundle.6e080b7b.min.js"></script>'
        self.red("index.html", bundle_tag, bundle_tag + b"</script x>" + refresh, "csp-http-equiv-count")
        self.red("api/index.html", b'<meta http-equiv="Content-Type"',
                 b'<meta http-equiv="refresh" content="0;url=https://example.invalid/"/><meta http-equiv="Content-Type"',
                 "csp-http-equiv-count", "csp-http-equiv")

    def test_point_6a(self):
        refresh = b'<meta http-equiv="refresh" content="0;url=https://example.invalid/">'
        for wrap in (b"<select>%s</select>", b"<select><div>%s</div></select>", b"<select><option>%s</option></select>",
                     b"<button>%s</button>", b"<svg>%s</svg>", b"<button><selectedcontent>%s</selectedcontent></button>"):
            with self.subTest(wrap):
                self.guide(wrap.replace(b"%s", refresh), "csp-http-equiv-count")
        self.guide(b"<select>" + refresh + b"</select>", "csp-http-equiv-count", "csp-refused-element")
        self.guide(b'<select><link rel="preconnect" href="https://example.invalid/"></select>', "csp-link-count")
        for new in (b"<noscript><p title=\"</noscript>" + refresh + b"\"></noscript>", b"<noscript>" + refresh + b"</noscript>",
                    b"<template>" + refresh + b"</template>"):
            with self.subTest(new):
                self.guide(new, "csp-refused-element")
        self.red("index.html", b"<head>" + db.meta(POLICY), b"<head>" + db.meta(POLICY) + b"<noscript>" + refresh +
                 b"</noscript>", "csp-refused-element")

    def test_link_counts_and_controls(self):
        # html5lib, like a browser, reads <!--> as an empty comment: the link is
        # parsed, so the counts agree, and the URL rule refuses it.
        self.guide(b'<!--><link rel="preconnect" href="https://example.invalid/">', "doc-urls")
        self.guide(b'<link\0 rel=stylesheet href=x.css><!--><link rel=preconnect href=https://example.invalid/><!--x-->',
                   "csp-control-chars", "csp-link-count")

    def test_non_utf8(self):
        self.guide(b"<p>\xff</p>", "csp-control-chars")

    def test_urls(self):
        rows = [b'<img src="https://example.invalid/x.png">',
                b'<link rel="stylesheet" href="https://fonts.googleapis.com/css?family=Roboto">',
                b'<img srcset="https://example.invalid/x.png 1x">',
                b'<link rel="prefetch" href="https://example.invalid/x">',
                b'<link rel="preconnect" href="https://example.invalid/">',
                b'<p style="background:url(https://example.invalid/x.png)">x</p>',
                b'<p style="x:1;@import \'//example.invalid/x.css\'">x</p>',
                b'<link rel="dns-prefetch" href="/\\example.invalid/">',
                b'<link rel="dns-prefetch" href="http:example.invalid/">',
                b'<link rel="dns-prefetch" href="ht&#9;tps://example.invalid/">',
                b'<link rel="canonical" href="https://example.invalid/">']
        for new in rows:
            with self.subTest(new):
                self.guide(new, "doc-urls")

    def test_api_links(self):
        self.guide(b'<a href="nope.html">x</a>', "api-link")
        site = self.copy()
        shutil.rmtree(os.path.join(site, "api"))
        # No page links to api/ any more: only the api/index.html check is left to fire.
        for rel in db._html_pages(site):
            p = Path(site, rel)
            p.write_bytes(p.read_bytes().replace(b"api/index.html", b"index.html"))
        self.assertIn("api-link", rules(self.check(site)))

    def test_site_files(self):
        for rel, data, rule in (("x.so", b"\x7fELF", "doc-file-types"), ("x.svg", b"<svg><script/></svg>", "csp-svg"),
                                ("api/minus.svg", None, "csp-svg"), ("404.html", None, "csp-version-404")):
            with self.subTest(rel):
                site = self.copy()
                p = Path(site, rel)
                if data is None:
                    data = p.read_bytes() + b" " if p.exists() else Path(site, "index.html").read_bytes()
                p.write_bytes(data)
                self.assertIn(rule, rules(self.check(site)))

    def test_assembled(self):
        """The assemble layout injected once on the final tree passes; an
        injector that skips latest/ leaves latest/ red."""
        for skip in (False, True):
            with self.subTest(skip_latest=skip):
                target = os.path.join(self.work, f"a{skip}")
                for v in ("0.3", "latest"):
                    shutil.copytree(self.site, os.path.join(target, v))
                    for rel in db._html_pages(os.path.join(target, v)):
                        p = Path(target, v, rel)
                        p.write_bytes(strip_policy(p.read_bytes()))
                write_tree(target, {k: v for k, v in db.root_pages().items()})
                write_tree(target, {"versions.json": '[{"version": "0.3", "title": "0.3", "aliases": ["latest"]}]\n'})
                pages = db._html_pages
                with mock.patch.object(db, "_html_pages",
                                       lambda r: [x for x in pages(r) if not (skip and x.startswith("latest/"))]):
                    self.assertEqual(db.inject(target, POLICY, assembled=True), [])
                f = self.check(target, assembled=True)
                if skip:
                    self.assertIn("csp-prefix", rules(f))
                else:
                    self.assertEqual(f, [])

    def test_assembled_links_stay_in_their_version(self):
        target = os.path.join(self.work, "a")
        for v in ("0.3", "latest"):
            shutil.copytree(self.site, os.path.join(target, v))
            for rel in db._html_pages(os.path.join(target, v)):
                p = Path(target, v, rel)
                p.write_bytes(strip_policy(p.read_bytes()))
        write_tree(target, {k: v for k, v in db.root_pages().items()})
        write_tree(target, {"versions.json": '[{"version": "0.3", "title": "0.3", "aliases": ["latest"]}]\n'})
        self.assertEqual(db.inject(target, POLICY, assembled=True), [])
        self.assertEqual(self.check(target, assembled=True), [])
        for v in ("0.3", "latest"):
            self.assertIn(b'href="../format-notes/"', Path(target, v, "api", "index.html").read_bytes())
        p = Path(target, "latest", "api", "index.html")
        good = p.read_bytes()
        for new in (b"../../0.3/", b"../../0.3/api/index.html", b"../../index.html"):
            with self.subTest(new):
                p.write_bytes(good.replace(b'<div class="contents">', b'<div class="contents"><a href="' + new +
                                           b'">x</a>', 1))
                self.assertIn("api-link", rules(self.check(target, assembled=True)))
        p.write_bytes(good)
        # Each version root is judged against its own tab row.
        other = repo_tabs()[:1] + [["Usage", "../usage/"]] + repo_tabs()[1:]
        self.assertIn("api-template", rules(self.check(target, assembled=True,
                                                       tabs={"0.3/": repo_tabs(), "latest/": other})))

    def test_candidates_and_tokens(self):
        rows = [b'<img src="a.png" srcset="a.png 1x, https://example.invalid/x.png 2x">',
                b'<link rel="preload" as="image" imagesrcset="a.png 1x, https://example.invalid/x.png 2x">',
                b'<a href="index.html" ping="index.html https://example.invalid/p">x</a>',
                b'<p style="background:\\75 rl(https://example.invalid/x.png)">x</p>']
        for new in rows:
            with self.subTest(new):
                self.guide(new, "doc-urls")

    def test_mailto(self):
        self.assertEqual(self.guide(b'<a href="mailto:x@example.invalid">x</a>'), [])


# --- tool tests: guides and builds from git ---------------------------------------------------------

class Guides(Temp):
    def setUp(self):
        needs_tools(self)
        super().setUp()

    def md(self, text):
        write_tree(self.tmp, {"docs/x.md": text})
        return db.check_guides(self.tmp, self.tmp)

    def test_green(self):
        self.assertEqual(self.md("# A\n\nText with `<b>` in code and a [link](y.md).\n\n```\n<div>\n```\n"), [])

    def test_rows(self):
        rows = [("---\ntitle: x\n---\n# A\n", "guide-front-matter"),
                ("\ufeff# A\n", "guide-front-matter"),
                ("---\r\ntitle: x\r\n---\r\n# A\r\n", "guide-front-matter"),
                (b"# A\n\xff\n", "guide-front-matter"),
                ("# A `</title>`\n", "guide-headings"),
                ("# A\n\nB &lt; c\n=====\n", "guide-headings"),
                ("# A & B\n", "guide-headings"),
                ('# A\n\n<select><meta http-equiv="refresh" content="0;url=https://example.invalid/"></select>\n',
                 "guide-raw-html"),
                ("# A\n\n<!-- c -->\n", "guide-raw-html"),
                ("# A\n\n<div>\nx\n</div>\n", "guide-raw-html"),
                ("# A\n\nSome <b>bold</b>.\n", "guide-raw-html")]
        for text, rule in rows:
            with self.subTest(text):
                self.assertRule(self.md(text) if isinstance(text, str) else self.md_bytes(text), rule)

    def test_offline_probe(self):
        with mock.patch.object(db, "UNSHARE", "/bin/false"):
            with self.assertRaises(db.Failed) as cm:
                self.md("# A\n")
        self.assertRule(cm.exception.findings, "doc-offline")

    def md_bytes(self, data):
        write_tree(self.tmp, {"docs/x.md": data})
        return db.check_guides(self.tmp, self.tmp)


class BuildCase(Temp):
    def setUp(self):
        needs_tools(self)
        super().setUp()

    def build(self, files):
        repo = make_repo(os.path.join(self.tmp, f"r{len(os.listdir(self.tmp))}"), files)
        out = os.path.join(self.tmp, f"o{len(os.listdir(self.tmp))}")
        with mock.patch("sys.stdout", io.StringIO()), mock.patch("sys.stderr", io.StringIO()):
            try:
                db.cmd_build(repo, out, None)
            except db.Failed as e:
                self.assertFalse(os.path.exists(out))
                return e.findings
        return []


class Builds(BuildCase):

    def test_strict_links(self):
        for link in ("[x](missing.md)", "[x](format-notes.md#no-such-anchor)"):
            with self.subTest(link):
                files = fixture_files()
                files["docs/index.md"] = f"# Probe\n\nSee {link}.\n"
                self.assertIn("zensical", rules(self.build(files)))

    def test_gate_stops_the_build(self):
        files = fixture_files(doxyfile=(REPO / "Doxyfile").read_bytes().replace(b"EXTRACT_ALL            = NO",
                                                                                  b"EXTRACT_ALL            = YES"))
        self.assertIn("gate-options", rules(self.build(files)))
        files = fixture_files()
        files["include/blfx/probe_c.h"] += b"\nint blfx_undocumented(void);\n"
        self.assertIn("doxygen", rules(self.build(files)))

    def test_symlink_under_docs(self):
        files = fixture_files()
        repo = make_repo(os.path.join(self.tmp, "r"), files)
        sha = run_git(repo, "hash-object", "-w", "--stdin", data=b"index.md").decode().strip()
        run_git(repo, "update-index", "--add", "--cacheinfo", f"120000,{sha},docs/link.md")
        run_git(repo, "commit", "-qm", "link")
        with self.assertRaises(db.Failed) as cm:
            db.cmd_build(repo, os.path.join(self.tmp, "o"), None)
        self.assertIn("doc-symlinks", rules(cm.exception.findings))

    def test_hidden_api_under_a_predefined_macro(self):
        files = fixture_files(doxyfile=(REPO / "Doxyfile").read_bytes().replace(
            b"BLFX_CALLBACK_CALL=", b"BLFX_CALLBACK_CALL= BLFX_HIDE="))
        files["include/blfx/probe_c.h"] = files["include/blfx/probe_c.h"].replace(
            b"/** Returns 0. */", b"#ifndef BLFX_HIDE\nint blfx_hidden(void);\n#endif\n/** Returns 0. */")
        self.assertIn("gate-options", rules(self.build(files)))

    def test_out_through_a_symlink(self):
        os.makedirs(os.path.join(self.tmp, "real"))
        os.symlink(os.path.join(self.tmp, "real"), os.path.join(self.tmp, "link"))
        repo = make_repo(os.path.join(self.tmp, "rs"), fixture_files())
        out = os.path.join(self.tmp, "link", "o2")
        with mock.patch("sys.stdout", io.StringIO()), mock.patch("sys.stderr", io.StringIO()):
            db.cmd_build(repo, out, None)
        self.assertTrue(os.path.isfile(os.path.join(out, "index.html")))

    def test_guides_read_no_file(self):
        """No pinned Markdown extension reads files (pymdownx.snippets is not
        in the table): a snippet line naming another guide stays text."""
        files = fixture_files()
        files["docs/snip.md"] = b"# Snip\n\nCANARY-7f3a\n"
        files["docs/index.md"] = b'# Probe\n\n--8<-- "docs/snip.md"\n\nSee [api](api/index.html).\n'
        repo = make_repo(os.path.join(self.tmp, "rg"), files)
        out = os.path.join(self.tmp, "og")
        with mock.patch("sys.stdout", io.StringIO()):
            db.cmd_build(repo, out, None)
        page = Path(out, "index.html").read_bytes()
        self.assertIn(b"--8&lt;--", page)
        self.assertNotIn(b"CANARY", page)

    def test_digit_separator_formula_never_reaches_doxygen(self):
        files = fixture_files()
        files["include/blfx/probe_sep.hpp"] = DIGIT_SEPARATOR
        self.assertIn("doc-header-comments", rules(self.build(files)))

    def test_head_needs_the_tab_feature(self):
        files = fixture_files()
        files["zensical.toml"] = files["zensical.toml"].replace(b'features = ["navigation.tabs"]\n', b"")
        self.assertIn("doc-config", rules(self.build(files)))


class TemplateLintOff(BuildCase):
    """With the template lint switched off, each template plant still
    fails a check on the built pages (each a full fixture build)."""

    ROWS = [
        ("header.html", b"</head>", b"<script>alert(1)</script>\n</head>", {"csp-scripts"}),
        ("footer.html", b"</footer>", b'</footer>\n<script src="x.js"></script>', {"csp-scripts"}),
        ("header.html", b'<div class="bx-bar">', b'<div class="bx-bar" onclick="x()">', {"csp-scripts"}),
        ("header.html", b"<body>", b'<body onload="x()">', {"csp-scripts"}),
        ("header.html", b"</head>", b'<link href="//example.invalid/x.css" rel="stylesheet" type="text/css"/>\n'
         b"</head>", {"doc-urls"}),
        ("header.html", b"</head>", b'<meta http-equiv="refresh" content="0;url=https://example.invalid/"/>\n</head>',
         {"csp-http-equiv-count", "csp-http-equiv"}),
        ("blfx-api.css", b"\n.bx-header {", b"\n.bx-x { background: url(https://example.invalid/x.png) }\n.bx-header {",
         {"doc-bundle-urls"}),
    ]

    def lint_off_build(self, name, old, new):
        files = fixture_files()
        key = f"doxygen/{name}"
        self.assertEqual(files[key].count(old), 1, old)
        files[key] = files[key].replace(old, new, 1)
        with mock.patch.object(db, "template_findings", lambda blobs: []):
            return self.build(files)

    def test_boundary_checks_catch_the_plants(self):
        for name, old, new, want in self.ROWS:
            with self.subTest(new):
                self.assertNotEqual(db.template_findings({**template_blobs(), name: template_blobs()[name].replace(
                    old, new, 1)}), [])
                f = self.lint_off_build(name, old, new)
                self.assertTrue(want <= rules(f), f)

    def test_doxygens_first_line(self):
        header = template_blobs()["header.html"]
        f = self.lint_off_build("header.html", header[:20], b"<!-- HTML header for doxygen 1.9.8-->\n" + header[:20])
        self.assertIn("csp-prefix", rules(f))

    def test_an_absolute_footer_link_only_the_template_rule_catches(self):
        f = self.lint_off_build("footer.html", b"<p>blfx", b'<p><a href="https://example.invalid/">x</a></p>\n<p>blfx')
        self.assertEqual(rules(f), {"api-template"})


class Assemble(Temp):
    """Two published minors served by a stub gh, each built from its own tag."""

    def setUp(self):
        needs_tools(self)
        super().setUp()

    def repo(self, v03_edit=None, v04_edit=None):
        repo = os.path.join(self.tmp, "repo")
        files = fixture_files()
        if v03_edit:
            v03_edit(files)
        make_repo(repo, files)
        run_git(repo, "tag", "v0.3.0")
        files = fixture_files()
        files["CMakeLists.txt"] = files["CMakeLists.txt"].replace(b"0.3.0", b"0.4.0")
        if v04_edit:
            v04_edit(files)
        write_tree(repo, files)
        run_git(repo, "add", "-A")
        run_git(repo, "commit", "-qm", "v0.4.0", "--allow-empty")
        run_git(repo, "tag", "v0.4.0")
        run_git(repo, "update-ref", "refs/remotes/origin/main", "HEAD")
        gh = Path(self.tmp, "gh")
        Path(self.tmp, "list.json").write_text(json.dumps(releases(["v0.4.0", "v0.3.0"])))
        gh.write_text(f"#!/bin/sh\ncat {self.tmp}/list.json\n")
        gh.chmod(0o755)
        return repo, str(gh)

    def assemble(self, repo, gh, check=False, with_head=False):
        out = os.path.join(self.tmp, "out")
        with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "o/blfx"}), \
                mock.patch("sys.stdout", io.StringIO()), mock.patch("sys.stderr", io.StringIO()):
            try:
                db.cmd_assemble(repo, out, check=check, require_tag="v0.4.0", with_head=with_head, gh=gh, wait=0)
            except db.Failed as e:
                self.assertFalse(os.path.exists(out))
                return out, e.findings
        return out, []

    def test_green(self):
        def undocumented(files):
            files["include/blfx/probe_c.h"] += b"\nint blfx_undocumented(void);\n"
        repo, gh = self.repo(v03_edit=undocumented)
        out, f = self.assemble(repo, gh)
        self.assertEqual(f, [])
        self.assertEqual(json.loads(Path(out, "versions.json").read_text())[0],
                         {"version": "0.4", "title": "0.4", "aliases": ["latest"]})
        for rel in ("0.3/index.html", "0.4/api/index.html", "latest/index.html", "index.html", "404.html"):
            self.assertTrue(Path(out, rel).is_file(), rel)
        self.assertFalse(Path(out, "0.3", "404.html").exists())
        self.assertIn(b"https://iulianst.github.io/blfx/0.3/", Path(out, "0.3", "index.html").read_bytes())

    def api_pages(self, out, vroot):
        return {rel: Path(out, vroot, "api", rel).read_bytes() for rel in db._html_pages(os.path.join(out, vroot, "api"))}

    def assert_tabs(self, out, vroot, nav):
        row = db.render_tabs(db.nav_tabs(nav)[0]).encode()
        pages = self.api_pages(out, vroot)
        self.assertTrue(pages)
        for rel, data in pages.items():
            with self.subTest(root=vroot, page=rel):
                self.assertEqual(data.count(b'<nav class="bx-tabs" aria-label="Tabs">\n' + row + b"\n</nav>"), 1)

    NAV_03 = tomllib.loads((REPO / "zensical.toml").read_text(encoding="utf-8"))["project"]["nav"]
    _AT = next(i for i, entry in enumerate(NAV_03) if "Format notes" in entry)
    NAV_04 = NAV_03[:_AT] + [{"Usage (C++)": "usage.md"}] + NAV_03[_AT:]  # before "Format notes"

    def test_each_minor_has_its_own_tabs(self):
        """Two minors with different navs: every API page of each version
        root holds its own version's tabs (latest/ and main/ the newest's),
        and every tab resolves inside that root."""
        def usage(files):
            files["docs/usage.md"] = b"# Usage\n\nHow to read a file.\n"
            old = b'  { "Format notes" = "format-notes.md" },\n'
            self.assertIn(old, files["zensical.toml"])
            files["zensical.toml"] = files["zensical.toml"].replace(old, b'  { "Usage (C++)" = "usage.md" },\n' + old)
        repo, gh = self.repo(v04_edit=usage)
        out, f = self.assemble(repo, gh, with_head=True)
        self.assertEqual(f, [], "\n".join(map(str, f)))
        self.assertEqual(self.NAV_03, tomllib.loads(run_git(repo, "show", "v0.3.0:zensical.toml").decode())
                         ["project"]["nav"])
        self.assert_tabs(out, "0.3", self.NAV_03)
        for vroot in ("0.4", "latest", "main"):
            self.assert_tabs(out, vroot, self.NAV_04)
        for vroot in ("0.3", "0.4", "latest"):
            self.assertIn(b'<a href="../format-notes/">Format notes</a>', Path(out, vroot, "api", "index.html").read_bytes())
        self.assertNotIn(b"../usage/", Path(out, "0.3", "api", "index.html").read_bytes())

    def test_an_old_tag_without_templates_is_styled(self):
        """A tag like v0.3.0: no template files, a theme without the tab
        feature. Its API pages get this commit's templates and its own
        nav's tabs; its guides keep their sidebar."""
        def v030(files):
            for name in db.TEMPLATES:
                del files[f"doxygen/{name}"]
            files["zensical.toml"] = files["zensical.toml"].replace(b'features = ["navigation.tabs"]\n', b"")
            self.assertNotIn(b"features", files["zensical.toml"])
        repo, gh = self.repo(v03_edit=v030)
        self.assertEqual(run_git(repo, "ls-tree", "v0.3.0", "--", "doxygen/header.html"), b"")
        out, f = self.assemble(repo, gh)
        self.assertEqual(f, [])
        self.assert_tabs(out, "0.3", self.NAV_03)
        for rel, data in self.api_pages(out, "0.3").items():
            with self.subTest(rel):
                self.assertEqual(data.count(b'<header class="bx-header">'), 1)
                self.assertEqual(data.count(b'<footer class="bx-footer">'), 1)
        self.assertNotIn(b"md-tabs", Path(out, "0.3", "index.html").read_bytes())
        self.assertIn(b"md-tabs", Path(out, "0.4", "index.html").read_bytes())

    def test_an_old_tags_templates_are_never_rendered(self):
        def planted(files):
            files["doxygen/header.html"] = b"<script>alert('tag header')</script>\n"
            files["doxygen/footer.html"] = b"<script src=\"x.js\"></script>\n"
        repo, gh = self.repo(v03_edit=planted)
        out, f = self.assemble(repo, gh)
        self.assertEqual(f, [])
        for vroot in ("0.3", "0.4", "latest"):
            for rel, data in self.api_pages(out, vroot).items():
                with self.subTest(root=vroot, page=rel):
                    self.assertNotIn(b"<script", data)
                    self.assertNotIn(b"tag header", data)

    def test_this_commits_templates_are_linted_before_any_build(self):
        def planted(files):
            files["doxygen/header.html"] = files["doxygen/header.html"].replace(b"</head>", b"<script>x</script></head>")
        repo, gh = self.repo(v04_edit=planted)
        out, f = self.assemble(repo, gh)
        self.assertEqual(rules(f), {"doc-api-template"})

    def test_an_old_tag_keeps_the_content_pins(self):
        # The gate is not judged again on an old tag, but what its Doxyfile
        # publishes is: internal sections, extracted undocumented entities,
        # other inputs (a path outside the stage included) fail.
        for key, value in (("ENABLED_SECTIONS", "BLFX_INTERNAL"), ("EXTRACT_ALL", "YES"),
                           ("INPUT", "/usr/include"), ("INPUT", "include doxygen/mainpage.md"),
                           ("RECURSIVE", "NO"), ("FILE_PATTERNS", "*.h *.hpp *.md"), ("EXCLUDE_SYMBOLS", "blfx::x"),
                           ("EXCLUDE", "include/blfx/objects"), ("HIDE_UNDOC_MEMBERS", "YES")):
            def edit(files, key=key, value=value):
                text, n = re.subn(rf"(?m)^{key}[ \t]*=.*$", f"{key} = {value}", files["Doxyfile"].decode())
                self.assertEqual(n, 1)
                files["Doxyfile"] = text.encode()
            with self.subTest(key=key, value=value):
                repo, gh = self.repo(v03_edit=edit)
                out, f = self.assemble(repo, gh)
                self.assertIn("gate-options", rules(f))
                shutil.rmtree(os.path.join(self.tmp, "repo"))

    def test_an_old_tag_may_relax_the_warnings(self):
        def quiet(files):
            files["Doxyfile"] = re.sub(rb"(?m)^WARN_IF_UNDOCUMENTED[ \t]*=.*$", b"WARN_IF_UNDOCUMENTED = NO",
                                       files["Doxyfile"])
        repo, gh = self.repo(v03_edit=quiet)
        out, f = self.assemble(repo, gh)
        self.assertEqual(f, [])

    def test_a_prerelease_is_not_deployed(self):
        repo, gh = self.repo()
        Path(self.tmp, "list.json").write_text(json.dumps(releases(["v0.3.0"]) + releases(["v0.4.0"],
                                                                                           prerelease=True)))
        out, f = self.assemble(repo, gh)
        self.assertIn("releases", rules(f))

    def test_a_failing_minor_fails_the_whole(self):
        def broken(files):
            files["docs/index.md"] = b"# Probe\n\nSee [x](missing.md).\n"
        repo, gh = self.repo(v03_edit=broken)
        out, f = self.assemble(repo, gh)
        self.assertIn("zensical", rules(f))

    def test_a_planted_path_in_an_old_minor(self):
        def planted(files):
            files["docs/index.md"] = b"# Probe\n\nBuilt in /home/x/blfx.\n"
        repo, gh = self.repo(v03_edit=planted)
        out, f = self.assemble(repo, gh)
        self.assertIn("doc-local-paths", rules(f))

    def test_check_hands_nothing_on(self):
        repo, gh = self.repo()
        out, f = self.assemble(repo, gh, check=True)
        self.assertEqual(f, [])
        self.assertFalse(os.path.exists(out))

    def test_nothing_published_with_docs_yet(self):
        # What CI meets until the first minor with docs is published: the
        # releases before it hold no zensical.toml and are skipped, so the
        # check passes with its notice and a deploy has nothing to deploy.
        repo = os.path.join(self.tmp, "repo")
        files = fixture_files()
        del files["zensical.toml"]
        make_repo(repo, files)
        for tag in ("v0.1.0", "v0.2.0"):
            run_git(repo, "tag", tag)
        gh = Path(self.tmp, "gh")
        gh.write_text(f"#!/bin/sh\ncat {self.tmp}/list.json\n")
        gh.chmod(0o755)
        for tags in (["v0.2.0", "v0.1.0"], []):
            Path(self.tmp, "list.json").write_text(json.dumps(releases(tags)))
            for check in (True, False):
                with self.subTest(tags=tags, check=check):
                    out = os.path.join(self.tmp, "out")
                    stdout = io.StringIO()
                    with mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": "o/blfx"}), \
                            mock.patch("sys.stdout", stdout), mock.patch("sys.stderr", io.StringIO()):
                        try:
                            db.cmd_assemble(repo, out, check=check, require_tag=None, with_head=False,
                                            gh=str(gh), wait=0)
                            findings = []
                        except db.Failed as e:
                            findings = e.findings
                    self.assertFalse(os.path.exists(out))
                    if check:
                        self.assertEqual(findings, [])
                        self.assertIn("no published minor with docs yet", stdout.getvalue())
                    else:
                        self.assertIn("nothing to deploy", " ".join(map(str, findings)))

    def test_a_ref_named_like_a_tag(self):
        repo, gh = self.repo()
        broken = run_git(repo, "commit-tree", "-m", "decoy", run_git(repo, "mktree", data=b"").decode().strip())
        run_git(repo, "update-ref", "refs/v0.3.0", broken.decode().strip())
        out, f = self.assemble(repo, gh)
        self.assertEqual(f, [])


# --- gate bypasses (review cycle 1) ---------------------------------------------------------------

DIGIT_SEPARATOR = (b"/// @file\n/// Probe.\n#ifndef X_HPP\n#define X_HPP\n/// A value.\n"
                   b"constexpr int blfx_v = 1'000; /**< \\f$x\\f$ */\n#endif\n")


class GateBypasses(Temp):
    def cond(self, text):
        return db.gate_cond("h.hpp", db.scan_header(text))

    def test_nested_cond(self):
        text = ("/** @cond BLFX_INTERNAL */\n/** @cond BLFX_INTERNAL */\n#define BLFX_U32_(v) (v)\n"
                "/** @endcond */\nint blfx_hidden_api(void);\n/** @endcond */\n")
        self.assertRule(self.cond(text), "gate-cond")

    def test_stray_endcond(self):
        self.assertRule(self.cond("/** @endcond */\nint f(void);\n"), "gate-cond")

    def test_access_sections(self):
        for cmd in ("@privatesection", "\\protectedsection", "@protected", "\\private", "@internal"):
            with self.subTest(cmd):
                self.assertRule(self.cond(f"struct S {{\n  /** {cmd} */\n  int x;\n}};\n"), "gate-cond")
        self.assertEqual(self.cond("struct S {\n  /** @publicsection */\n  int x;\n};\n"), [])

    def stage(self, files):
        write_tree(self.tmp, files)
        return db.check_headers(self.tmp, gate=True)

    def test_digit_separator_hides_a_comment(self):
        self.assertEqual(db.scan_header("int a = 1'000; /**< doc */\n").comments[0].text.strip(), "doc")
        self.assertEqual(db.scan_header("char c = u8'a'; /**< doc */\n").comments[0].text.strip(), "doc")
        self.assertRule(self.stage({"include/blfx/x.hpp": DIGIT_SEPARATOR}), "doc-header-comments")

    def test_encodings(self):
        utf16 = "\ufeff/// @file\n/// x \\f$ y \\f$\nint f();\n".encode("utf-16-le")
        for name, data in (("utf-16 with a BOM", utf16), ("utf-8 BOM", b"\xef\xbb\xbf/// @file\n"),
                           ("a NUL", b"/// @file\n/// x\0\n"), ("not UTF-8", b"/// @file\n/// \xff\n")):
            with self.subTest(name):
                self.assertRule(self.stage({"include/blfx/x.hpp": data}), "doc-header-comments")
                os.unlink(os.path.join(self.tmp, "include", "blfx", "x.hpp"))
        self.assertRule(self.stage({"doxygen/mainpage.md": b"\xef\xbb\xbf@mainpage x\n"}), "doc-header-comments")

    def test_whole_text_and_new_commands(self):
        for text in ("/// @file\n/// \\fileinfo\n", "/// @file\n/// @lineinfo\n",
                     '/// @file\nconst char* s = "<script>x</script>";\n'):
            with self.subTest(text):
                self.assertRule(self.stage({"include/blfx/x.hpp": text}), "doc-header-comments")

    INCLUDE_COMMANDS = ("include", "includelineno", "includedoc", "snippet", "snippetlineno", "snippetdoc",
                        "dontinclude", "skip", "skipline", "until", "line", "verbinclude", "htmlinclude",
                        "latexinclude", "rtfinclude", "maninclude", "docbookinclude", "xmlinclude", "example",
                        "image", "dotfile", "mscfile", "diafile")

    def test_include_family_is_refused(self):
        for cmd in self.INCLUDE_COMMANDS:
            for form in (f"/// @file\n/// x @{cmd} /etc/passwd\n", f"/// @file\nint a; // \\{cmd}{{doc}} x\n"):
                with self.subTest(cmd=cmd, form=form):
                    self.assertRule(self.stage({"include/blfx/x.hpp": form}), "doc-header-comments")
                    os.unlink(os.path.join(self.tmp, "include", "blfx", "x.hpp"))
        self.assertRule(self.stage({"doxygen/mainpage.md": "@mainpage x\n\n@verbinclude /etc/passwd\n"}),
                        "doc-header-comments")

    def test_command_names_end_like_doxygen(self):
        for cmd in ("@private1", "\\protectedsection2", "@internal9"):
            with self.subTest(cmd):
                self.assertRule(self.cond(f"struct S {{\n  /** {cmd} */\n  int x;\n}};\n"), "gate-cond")
        self.assertRule(self.stage({"include/blfx/x.hpp": "/// @file\n/// @fileinfo1\n"}), "doc-header-comments")

    def test_code_is_not_a_handler(self):
        self.assertEqual(self.stage({"include/blfx/x.hpp": "/// @file\n/// Probe.\n"
                                     "inline void f(int n) { int once = 0; for (int i=0; i<n; ++i) once = 1; }\n"}),
                         [])

    def test_raw_string_delimiters(self):
        text = ('/// @file\n/** Raw probe. */\nconst char* blfx_raw = R"x\n(" /** <a href="https://evil.example/">'
                'EVILLINK</a> */ ")x\n";\n')
        self.assertTrue(self.stage({"include/blfx/x.hpp": text}))
        md = '# Main\n\n```cpp\nauto s = R"(x)";\n```\n'
        self.assertRule(self.stage({"include/blfx/x.hpp": "/// @file\n/// Probe.\n", "doxygen/mainpage.md": md}),
                        "doc-header-comments")
        self.assertEqual(self.stage({"include/blfx/x.hpp": "/// @file\n/// Probe.\n",
                                     "doxygen/mainpage.md": '# Main\n\nA FOOR"x" probe.\n'}), [])

    def test_include_paths(self):
        for line in ('#include "/etc/x.h"', "#include </usr/include/x.h>", '#include "../x.h"', "#  include <a/../../b.h>"):
            with self.subTest(line):
                self.assertRule(self.stage({"include/blfx/x.hpp": f"/// @file\n{line}\n"}), "doc-header-comments")
        self.assertEqual(self.stage({"include/blfx/x.hpp": "/// @file\n/// Probe.\n#include <blfx/a.hpp>\n"
                                     '#include "b.hpp"\n'}), [])

    def test_doxygen_runs_with_an_empty_path(self):
        needs_posix(self)
        seen = {}

        def fake_run(argv, **kw):
            # The environment is handed to env -i inside the sandbox, as NAME=value.
            seen.update(a.split("=", 1) for a in argv[argv.index("--", argv.index("sandbox")) + 1:] if
                        re.match(r"[A-Z_]+=", a))
            return subprocess.CompletedProcess(argv, 0, "", "")

        os.makedirs(os.path.join(self.tmp, "stage"))
        with mock.patch.object(db.subprocess, "run", fake_run):
            db.run_view(os.path.join(self.tmp, "stage"), DOXY_OK, "v", "", os.path.join(self.tmp, "out"),
                        "0.3.0", doxygen="/x/doxygen")
        self.assertTrue(os.path.isdir(seen["PATH"]) and os.listdir(seen["PATH"]) == [], seen.get("PATH"))

    def test_run_view_appends_the_style_lines(self):
        needs_posix(self)
        inputs = []

        def fake_run(argv, cwd, env, **kw):
            inputs.append(kw["input"].split("\n"))
            return subprocess.CompletedProcess(argv, 0, "", "")

        stage = os.path.join(self.tmp, "stage")
        os.makedirs(stage)
        with mock.patch.object(db.sandbox, "run", fake_run):
            db.run_view(stage, DOXY_OK, "v", "", os.path.join(self.tmp, "o1"), "0.3.0", doxygen="/x/doxygen",
                        style=f"{stage}/style")
            db.run_view(stage, DOXY_OK, "v", "", os.path.join(self.tmp, "o2"), "0.3.0", doxygen="/x/doxygen")
        style_keys = ("HTML_HEADER", "HTML_FOOTER", "HTML_STYLESHEET", "HTML_EXTRA", "HTML_COLORSTYLE", "LAYOUT_FILE")
        self.assertEqual([ln for ln in inputs[0] if ln.startswith(style_keys)],
                         [f"HTML_HEADER = {stage}/style/header.html", f"HTML_FOOTER = {stage}/style/footer.html",
                          f"HTML_EXTRA_STYLESHEET = {stage}/style/blfx-api.css", "HTML_COLORSTYLE = LIGHT"])
        self.assertEqual([ln for ln in inputs[1] if ln.startswith(style_keys)], [])
        with self.assertRaises(db.Failed):
            db.run_view(stage, DOXY_OK, "v", "", os.path.join(self.tmp, "o3"), "0.3.0", doxygen="/x/doxygen",
                        style=os.path.join(self.tmp, "elsewhere"))

    def test_doxyfile_pins(self):
        rows = [("PREDEFINED = BLFX_API= BLFX_C_API=", "PREDEFINED = BLFX_API= BLFX_C_API= X="),
                ("MACRO_EXPANSION = YES", "MACRO_EXPANSION = NO"),
                ("EXPAND_ONLY_PREDEF = YES", "EXPAND_ONLY_PREDEF = NO"),
                ("ENABLE_PREPROCESSING = YES", "ENABLE_PREPROCESSING = NO"),
                ("INPUT_ENCODING = UTF-8", "INPUT_ENCODING = UTF-16LE")]
        ok = DOXY_OK
        for old, new in rows:
            with self.subTest(new):
                self.assertIn(old, ok)
                values, f = db.parse_doxyfile(ok.replace(old, new))
                self.assertIn("gate-options", rules(f + db.gate_options(values)))
        values, f = db.parse_doxyfile(ok + "STRIP_FROM_PATH = <b>x</b>\n")
        self.assertIn("doc-config", rules(f))
        values, f = db.parse_doxyfile(ok + "PREDEFINED += X\n")
        self.assertIn("doc-config", rules(f))

    def test_toml_types_and_site_url(self):
        rows = {"strict = 1": TOML_OK.replace("strict = true", "strict = 1"),
                "font = 0": TOML_OK.replace("font = false", "font = 0"),
                "permalink = 1": TOML_OK.replace("permalink = true", "permalink = 1"),
                "no site_url": TOML_OK.replace('site_url = "https://iulianst.github.io/blfx/"\n', ""),
                "site_url literal string": TOML_OK.replace('site_url = "https://iulianst.github.io/blfx/"',
                                                           "site_url = 'https://iulianst.github.io/blfx/'"),
                "site_url spacing": TOML_OK.replace('site_url = "', 'site_url  =  "')}
        for name, text in rows.items():
            with self.subTest(name):
                self.assertIn("doc-config", rules(db.check_zensical_toml(text)[1]))

    def test_work_path_in_a_site_file(self):
        write_tree(self.tmp, {"index.html": guide_page(), "assets/x.js": "var p = '/srv/w/docs-work-1/stage';\n"})
        f = db.site_file_findings(self.tmp, ALLOW, assembled=False, secret_paths=["/srv/w/docs-work-1"])
        self.assertRule(f, "doc-local-paths")

    def test_inject_allows_the_words(self):
        write_tree(self.tmp, {"index.html": guide_page().replace(db.meta(POLICY), b"").replace(
            b"<p>x</p>", b"<p>About content-security-policy headers.</p>")})
        self.assertEqual(db.inject(self.tmp, POLICY, assembled=False), [])


class SandboxProbes(Temp):
    """What a tool inside the sandbox can and cannot do."""

    def setUp(self):
        needs_tools(self)
        super().setUp()

    def run_in(self, argv):
        cmd = db.sandbox.command(argv, "/", {"PATH": "/usr/bin"}, self.tmp, unshare=db.UNSHARE)
        return subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)

    def test_usr_submounts_are_covered(self):
        """Every mount below /usr on the host (WSL: a 9p mount of the Windows
        driver store, an overlay of modules) shows empty inside."""
        subs = []
        with open("/proc/self/mountinfo", encoding="utf-8") as fh:
            for line in fh:
                point = line.split()[4]
                if point.startswith("/usr/") and os.path.isdir(point) and os.listdir(point):
                    subs.append(point)
        for point in subs:
            with self.subTest(point):
                p = self.run_in(["/usr/bin/ls", "-A", point])
                self.assertEqual((p.returncode, p.stdout), (0, ""), p.stderr)

    def probe(self, script=None):
        with mock.patch.object(db.sandbox, "SCRIPT", script or db.sandbox.SCRIPT):
            return self.run_in(["/usr/bin/true"])

    def host_submounts(self):
        with open("/proc/self/mountinfo", encoding="utf-8") as fh:
            return [ln.split()[4] for ln in fh if ln.split()[4].startswith("/usr/")]

    def test_whitespace_in_paths_is_refused(self):
        for bad in ("/tmp/a b", "/tmp/a\tb", "/tmp/a\\b"):
            with self.subTest(bad):
                with self.assertRaises(db.sandbox.SandboxError):
                    db.sandbox.command(["/usr/bin/true"], "/", {}, self.tmp, ro=[bad])
        spaced = os.path.join(self.tmp, "x sp")
        os.makedirs(spaced)
        with mock.patch.object(tempfile, "tempdir", spaced):
            with self.assertRaises(db.sandbox.SandboxError):
                db.sandbox.run(["/usr/bin/true"], "/", {})

    def test_a_symlinked_path_is_refused(self):
        link = os.path.join(self.tmp, "out")
        os.symlink("/etc", link)
        with self.assertRaises(db.sandbox.SandboxError):
            db.sandbox.command(["/usr/bin/true"], "/", {}, self.tmp, rw=[link])

    def test_a_skipped_cover_is_caught(self):
        if not self.host_submounts():
            self.skipTest("no mount below /usr on this host to cover")
        line = 'mount -t tmpfs -o ro,mode=0555,nosuid,nodev,noexec tmpfs "$point"'
        self.assertIn(line, db.sandbox.SCRIPT)
        self.assertEqual(self.probe().returncode, 0)
        # The mount check after the covers, not cover itself, refuses it.
        self.assertEqual(self.probe(db.sandbox.SCRIPT.replace(line, "true")).returncode, 70)

    def test_an_unreadable_mountinfo_aborts(self):
        self.assertIn("/proc/self/mountinfo", db.sandbox.SCRIPT)
        p = self.probe(db.sandbox.SCRIPT.replace("/proc/self/mountinfo", "/nonexistent/mountinfo"))
        self.assertNotEqual(p.returncode, 0)
        sort = 'awk -v p="$1/" \'index($5, p) == 1 { print length'
        self.assertEqual(db.sandbox.SCRIPT.count(sort), 1)
        for bad in (sort.replace("awk", "/nonexistent/awk", 1), "false && " + sort):
            with self.subTest(bad):
                self.assertNotEqual(self.probe(db.sandbox.SCRIPT.replace(sort, bad)).returncode, 0)
        self.assertNotEqual(self.probe(db.sandbox.SCRIPT.replace('sort -rn "$st/below"', 'false')).returncode, 0)

    def test_output_is_noexec(self):
        out = os.path.join(self.tmp, "out")
        os.makedirs(out)
        cmd = db.sandbox.command(["/bin/sh", "-c", f"printf '#!/bin/sh\\nexit 0\\n' > {out}/x && chmod +x {out}/x && "
                                  f"{out}/x"], "/", {"PATH": "/usr/bin"}, self.tmp, rw=[out], unshare=db.UNSHARE)
        p = subprocess.run(cmd, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)
        self.assertNotEqual(p.returncode, 0, p.stderr)
        self.assertTrue(os.path.isfile(os.path.join(out, "x")))

    def test_no_nested_user_namespace(self):
        p = self.run_in(["/usr/bin/unshare", "--user", "/usr/bin/true"])
        self.assertNotEqual(p.returncode, 0, p.stderr)

    def test_tmp_is_noexec(self):
        p = self.run_in(["/bin/sh", "-c", "printf '#!/bin/sh\\nexit 0\\n' > /tmp/x && chmod +x /tmp/x && /tmp/x"])
        self.assertNotEqual(p.returncode, 0, p.stderr)

    def test_a_signal_is_not_a_success(self):
        p = self.run_in(["/usr/bin/python3", "-I", "-c", "import os, signal; os.kill(os.getpid(), signal.SIGTERM)"])
        self.assertEqual(p.returncode, 128 + 15, p.stderr)


class ToolOutput(Temp):
    def test_symlink_in_tool_output_is_refused(self):
        needs_posix(self)
        src, dst = os.path.join(self.tmp, "html"), os.path.join(self.tmp, "api")
        write_tree(src, {"index.html": "<p>x</p>"})
        os.symlink("/etc/hostname", os.path.join(src, "leak.html"))
        with self.assertRaises(db.Failed) as cm:
            db.copy_tool_output(src, dst)
        self.assertRule(cm.exception.findings, "doc-symlinks")
        self.assertFalse(os.path.lexists(os.path.join(dst, "leak.html")))

    def test_raw_string_literals_are_refused(self):
        # Any raw string literal is refused in a public header (a lint rule):
        # doxygen 1.9.8 ends one greedily, so text after it could hide
        # comments from this lint.
        for code in ('const char* v = R"a(x)a""c";\nint undocumented_after();\n',
                     'auto a = R""(a)"";\n', 'auto b = R"q"(b)q"";\n', 'auto d = R"d(a)d";\n',
                     'auto e = u8R"(e)";\n', 'auto f = LR"(f)";\n', 'auto g = uR"(g)";\n', 'auto h = UR"(h)";\n'):
            with self.subTest(code):
                errors = db.scan_header(code).errors
                self.assertTrue(errors and "raw string literal" in errors[0][1], errors)
        for code in ('/// R"x( in a comment\nint f();\n', '/* uR"(y)" */\nint g();\n',
                     '#define FOOR\nauto i = FOOR"x";\n', 'auto j = "R\\"(z)";\n', "auto k = 'R';\n"):
            with self.subTest(code):
                self.assertEqual(db.scan_header(code).errors, [])

if __name__ == "__main__":
    unittest.main()
