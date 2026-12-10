#!/usr/bin/env python3
"""Build and check blfx's documentation site (stdlib; its Markdown and HTML
checks run as two helpers under the pinned venv's Python, without network).

  docs_build.py build --out <dir> [--pack <tar>]
      this commit: every gate, the six doxygen views, the render check,
      Zensical strict, the API link check, the content-security policy and
      every site check; the built site goes to <dir> (which must not exist)
  docs_build.py assemble --out <dir> [--check] [--require-tag vX.Y.Z]
                         [--with-head main]
      every published minor (the releases list through gh), each built from
      its own tag's inputs with this script and the pinned tools, plus
      versions.json, latest/, index.html and 404.html; --check builds and
      checks everything and hands nothing on (<dir> is removed again);
      --require-tag fails unless that release is in the list (read again 3
      times, 10 s apart); --with-head main also builds HEAD as main/

Inputs are read from git (`git archive`), so only tracked files reach the
site. doxygen runs only as the wrapper /opt/blfx-docs/<dir>/doxygen (the
lock's dir), Zensical and the helpers only as /opt/blfx-docs/venv/bin/python;
all three run in the sandbox of ci/docs_sandbox.py (no network, no host file
but /usr, the pinned tools and their inputs), each with a minimal
environment. Every finding is printed
as `<path>: <rule>: <text>`; exit 0 when there is none, 1 otherwise, 2 on a
usage error. The rules:

doc-names         no input or site path with a Vector library or header
                  basename, an `oracle`/`realfiles` component, or a log or
                  data suffix (check_artifacts.py's lists)
doc-file-types    the site holds only .html .css .js .json .svg .png .woff2
                  .xml .txt .map files (exact, case-sensitive suffixes), plus
                  the theme's licence file assets/javascripts/LICENSE; no
                  dotfile; no .js under an api/ directory
doc-local-paths   no absolute local path (/home/, /mnt/, /opt/, /tmp/,
                  /root/, /var/lib/, a drive path, a UNC share, file://) in a
                  page, .json, .xml or .txt file of the site, and the build's
                  own working path in no site file at all
doc-switch-names  no oracle or real-log switch name (the workflow linter's
                  list), any letter case, in any input or site file
doc-urls          an absolute or protocol-relative URL in a page attribute
                  only as <a href> (http, https or mailto), <link href> rel
                  canonical/alternate to the site itself, or a w3.org xmlns;
                  each srcset/imagesrcset candidate and ping token judged
                  alone; no URL holding a backslash; no backslash, absolute
                  url() or @import in a style attribute
doc-bundle-urls   every http(s) URL in a bundled .js/.css file is on the
                  reviewed list below
doc-offline       the sandbox the tools run in (no network, no host files)
                  can be made
doc-config        the Doxyfile and zensical.toml use only allowlisted keys
                  and values, compared with their types; config strings
                  hold no markup characters (Doxyfile values only
                  [A-Za-z0-9 .,:;()/_+*=$-]); site_url on its one rewritable
                  line; no mkdocs.yml or mkdocs.yaml among the inputs; the
                  nav maps to the API tab row (index.md, X.md, X/index.md,
                  one api/index.html; no empty title, no two entries with
                  one link); use_directory_urls = true; this commit's theme
                  holds features = ["navigation.tabs"]
doc-api-template  doxygen/header.html, footer.html and blfx-api.css are
                  tracked at HEAD as regular files (mode 100644) and pass
                  the template lint: ASCII, LF, the pinned page prefix and
                  the two doxygen metas, allowlisted tags and attributes,
                  no script, handler, style attribute, comment, character
                  reference, backslash or URL, links only ../ and the three
                  stylesheets, only four doxygen placeholders, the tab
                  marker once in the tab nav; a stylesheet with one leading
                  comment, no quote, URL, escape or at-rule but @media
doc-symlinks      no symlink or other non-regular file in the inputs (git
                  mode 120000) or the site
doc-header-comments  headers and doxygen/*.md are strict UTF-8 without a
                  byte-order mark or NUL; no markup, handler, script URL,
                  character reference, formula or @fileinfo/@lineinfo in a
                  header doc comment or doxygen/*.md, nor (code-safe forms)
                  anywhere in their text; no command that reads a file by
                  name (@include, @snippet, @verbinclude, @image, ...), no
                  #include of an absolute or .. path, no raw
                  string; a link target is http(s), relative or a doxygen
                  reference
guide-files       docs/ holds only [a-z0-9_-]+(/[a-z0-9_-]+)?.md, nothing
                  under docs/api/
guide-front-matter  each guide is UTF-8 without a BOM and starts with `# `
guide-raw-html    no raw HTML in a guide (lint)
guide-headings    no `<`, `>` or `&` in a heading
csp-prefix        each page starts with its generator's exact prefix
                  directly followed by the injected policy, which is head's
                  first child and the page's only policy
csp-policy        the policy holds no unsafe keyword and no 'self'
csp-scripts       srcless scripts only from ci/docs_csp_allowlist.txt (and
                  one __config per guide page), script src only the theme
                  bundle; no script at all on an API page; no on* handler,
                  no script URL scheme, no <style>
csp-http-equiv    a <meta http-equiv> only as the policy, doxygen's
                  Content-Type/X-UA-Compatible pair, or the root redirect
csp-http-equiv-count  raw `http-equiv` count per page kind (guide 1, api 3,
                  root index 2, root 404 1)
csp-link-count    raw `<link` count equals the parsed link elements
csp-control-chars  pages are UTF-8 without C0 controls but TAB, LF, FF, CR
csp-refused-element  no noscript, template or select element
csp-svg           every .svg is one of doxygen's pinned icons, byte for byte
csp-sitemap       every .xml is a plain sitemap: one leading <?xml ...?>,
                  no <!, only sitemap elements
csp-version-404   no per-version 404.html
api-link          every relative link of a guide page resolves, and
                  api/index.html exists; on an API page every <link href>,
                  and every relative <a href> leaving the page's directory,
                  resolves inside the page's own version root (an absolute
                  http(s)/mailto <a href> is doc-urls' and, in the blfx
                  header and footer, api-template's)
api-template      each API page holds one header.bx-header with one
                  nav.bx-tabs equal to its version's nav-derived tabs, one
                  footer.bx-footer, the blfx-api.css stylesheet beside it,
                  and no absolute URL in the header or footer
render            no `* _ \\ @ < > # % &` of a header doc comment is lost in
                  doxygen's rendering
gate-options      the Doxyfile's gate options equal their pinned values (an
                  old tag's too, but for the WARN_* ones)
gate-file-set     the published view documents exactly the tracked headers
gate-cond         @cond only as `@cond BLFX_INTERNAL` around the allowlisted
                  internal items, never nested, no stray @endcond; no
                  @internal, @private, @privatesection, @protected or
                  @protectedsection (@public and @publicsection hide nothing)
gate-backslash    no header line ends in a backslash or ??/ outside a
                  #define continuation, no /* inside a /** comment
doxygen, zensical, releases, git   a tool or a step failed
"""

from __future__ import annotations

import argparse
import base64
import fnmatch
import hashlib
import html
import importlib.util
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import tomllib
import xml.etree.ElementTree as ET
from pathlib import Path, PurePosixPath
from typing import Callable, Dict, Iterable, List, NamedTuple, Optional, Sequence, Tuple

CI_DIR = os.path.dirname(os.path.abspath(__file__))


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, os.path.join(CI_DIR, name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


dtc = _load("docs_tools_check")
check_artifacts = _load("check_artifacts")
sandbox = _load("docs_sandbox")
project_version = _load("project_version")

SITE = "https://iulianst.github.io/blfx/"
FIRST_DOCS_MINOR = (0, 3)       # the first minor whose tag holds zensical.toml
STAGED = ("docs", "include", "doxygen", "Doxyfile", "zensical.toml")
UNSHARE = "/usr/bin/unshare"
GH = "/usr/bin/gh"
VENV_PY = f"{dtc.DOCS_BASE}/venv/bin/python"
TAG = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")
REPO = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+")
SWITCH_NAMES = ("BLFX_ORACLE_TESTS", "BLFX_ORACLE_LIBRARY", "BLFX_REALFILE_TESTS", "BLFX_REALFILE_DIR")


def doxygen_path() -> str:
    with open(os.path.join(CI_DIR, dtc.DOCS_LOCK), "rb") as fh:
        return f"{dtc.DOCS_BASE}/{dtc.parse_doxygen_lock(fh.read()).dir}/doxygen"


class Finding(NamedTuple):
    path: str
    rule: str
    text: str

    def __str__(self) -> str:
        return f"{self.path}: {self.rule}: {self.text}"


class Failed(Exception):
    """A step failed; its findings are printed and the run exits 1."""

    def __init__(self, findings: Sequence[Finding]):
        super().__init__("\n".join(map(str, findings)))
        self.findings = list(findings)


def _stop(findings: List[Finding]) -> None:
    if findings:
        raise Failed(findings)


# --- the Doxyfile -----------------------------------------------------------

# Gate options: each must be present with exactly this value.
DOXYFILE_PINNED: Dict[str, str] = {
    "EXTRACT_ALL": "NO", "WARN_IF_UNDOCUMENTED": "YES", "WARN_IF_DOC_ERROR": "YES",
    "WARN_IF_INCOMPLETE_DOC": "YES", "WARN_AS_ERROR": "FAIL_ON_WARNINGS",
    "EXCLUDE_SYMBOLS": "blfx::detail blfx::detail::*", "EXCLUDE": "", "EXCLUDE_PATTERNS": "",
    "HIDE_UNDOC_MEMBERS": "NO", "HIDE_UNDOC_CLASSES": "NO", "ENABLED_SECTIONS": "",
    "INPUT": "include/blfx doxygen/mainpage.md", "RECURSIVE": "YES", "FILE_PATTERNS": "*.h *.hpp",
    "SEARCHENGINE": "NO", "HTML_DYNAMIC_MENUS": "NO", "INLINE_INHERITED_MEMB": "YES",
    "HTML_INDEX_NUM_ENTRIES": "0", "GENERATE_TREEVIEW": "NO", "HTML_DYNAMIC_SECTIONS": "NO",
    "USE_MATHJAX": "NO", "HTML_CODE_FOLDING": "NO", "INTERACTIVE_SVG": "NO",
    "HAVE_DOT": "NO", "DIAFILE_DIRS": "", "PLANTUML_JAR_PATH": "", "CITE_BIB_FILES": "",
    # No source pages: VERBATIM_HEADERS is YES when absent, and the pages
    # would show blfx::detail and @cond code.
    "VERBATIM_HEADERS": "NO", "SOURCE_BROWSER": "NO",
    # The preprocessor: each view adds its macros from this script only.
    "ENABLE_PREPROCESSING": "YES", "MACRO_EXPANSION": "YES", "EXPAND_ONLY_PREDEF": "YES",
    "PREDEFINED": "BLFX_API= BLFX_C_API= BLFX_CALL= BLFX_CALLBACK_CALL=", "INPUT_ENCODING": "UTF-8",
    "INPUT_FILTER": "", "FILTER_PATTERNS": "", "FILTER_SOURCE_FILES": "NO", "FILE_VERSION_FILTER": "",
}
# Keys that start a program or read the environment: empty, or refused.
DOXYFILE_EMPTY = ("INPUT_FILTER", "FILTER_PATTERNS", "FILE_VERSION_FILTER", "DIAFILE_DIRS",
                  "PLANTUML_JAR_PATH", "CITE_BIB_FILES")
DOXYFILE_KEYS = set(DOXYFILE_PINNED) | {
    "PROJECT_NAME", "PROJECT_NUMBER", "WARN_NO_PARAMDOC", "WARN_IF_UNDOC_ENUM_VAL", "QUIET",
    "JAVADOC_AUTOBRIEF", "MARKDOWN_SUPPORT", "ENABLE_PREPROCESSING", "MACRO_EXPANSION",
    "EXPAND_ONLY_PREDEF", "PREDEFINED", "FULL_PATH_NAMES", "STRIP_FROM_PATH", "STRIP_FROM_INC_PATH",
    "VERBATIM_HEADERS", "SOURCE_BROWSER", "TIMESTAMP", "SERVER_BASED_SEARCH", "GENERATE_HTML",
    "GENERATE_LATEX", "GENERATE_XML", "INPUT_ENCODING", "EXCLUDE_SYMLINKS",
}
_DOXY_LINE = re.compile(r"([A-Z][A-Z0-9_]*)[ \t]*=[ \t]*(.*?)[ \t]*")
DOXY_VALUE = re.compile(r"[A-Za-z0-9 .,:;()/_+*=$-]*")


def parse_doxyfile(text: str, path: str = "Doxyfile") -> Tuple[Dict[str, str], List[Finding]]:
    """KEY = value lines (comments and blank lines skipped). doc-config
    findings for anything else: +=, @INCLUDE, a continuation, a duplicate or
    unknown key, an output location, a $( other than $(BLFX_DOCS_VERSION),
    a value for a key that starts a program."""
    values: Dict[str, str] = {}
    findings: List[Finding] = []
    for n, raw in enumerate(text.split("\n"), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        where = f"{path}:{n}"
        m = _DOXY_LINE.fullmatch(line)
        if not m:
            findings.append(Finding(where, "doc-config", f"not a KEY = value line: {line[:80]!r}"))
            continue
        key, value = m.group(1), m.group(2)
        if value.endswith("\\"):
            findings.append(Finding(where, "doc-config", f"{key}: continuation lines are refused"))
        if key not in DOXYFILE_KEYS:
            findings.append(Finding(where, "doc-config", f"{key} is not an allowed key"))
        if key in values:
            findings.append(Finding(where, "doc-config", f"{key} is set twice"))
        if "$(" in value.replace("$(BLFX_DOCS_VERSION)", ""):
            findings.append(Finding(where, "doc-config", f"{key}: only $(BLFX_DOCS_VERSION) may be expanded"))
        if key in DOXYFILE_EMPTY and value:
            findings.append(Finding(where, "doc-config", f"{key} must be empty (it starts a program)"))
        if key == "PROJECT_NAME" and value != "blfx":
            findings.append(Finding(where, "doc-config", "PROJECT_NAME must be blfx"))
        if not DOXY_VALUE.fullmatch(value):
            findings.append(Finding(where, "doc-config", f"{key}: the value holds a character outside "
                                    "[A-Za-z0-9 .,:;()/_+*=$-]"))
        values[key] = " ".join(value.split())
    return values, findings


def gate_options(values: Dict[str, str], path: str = "Doxyfile", content_only: bool = False) -> List[Finding]:
    """The pinned options; content_only: all but the WARN_* ones, which
    decide what is published (inputs, sections, extraction, exclusions),
    as an old tag's Doxyfile must also keep them."""
    out = []
    for key, want in DOXYFILE_PINNED.items():
        if content_only and key.startswith("WARN_"):
            continue
        if key not in values:
            out.append(Finding(path, "gate-options", f"{key} is missing (pinned: {want!r})"))
        elif values[key] != want:
            out.append(Finding(path, "gate-options", f"{key} = {values[key]!r}, pinned: {want!r}"))
    return out


# --- zensical.toml ------------------------------------------------------------

TOML_EXTENSIONS = {"toc": {"permalink": True}, "tables": {}, "admonition": {}, "footnotes": {},
                   "def_list": {}, "pymdownx": {"highlight": {}, "superfences": {}, "details": {},
                                                "inlinehilite": {}}}
TOML_STRING = re.compile(r"[A-Za-z0-9 .,:;()/_+-]*")
NAV_TARGET = re.compile(r"[a-z0-9_-]+(/[a-z0-9_-]+)?\.md|api/index\.html")


SITE_URL_LINE = re.compile(r'(?m)^site_url = "[^"\r\n]*"\r?$')


def same(a, b) -> bool:
    """Equal with the same types all the way down (1 is not true)."""
    if type(a) is not type(b):
        return False
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    if isinstance(a, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    return a == b


THEME = {"font": False, "language": "en"}
THEME_TABS = {**THEME, "features": ["navigation.tabs"]}
# The four nav target shapes the API tab row maps (from api/, a version's
# guides are one level up); any other shape is refused.
_TAB_GUIDE = re.compile(r"([a-z0-9_-]+)(/index)?\.md")


def nav_tabs(nav: list) -> Tuple[List[Tuple[str, str]], List[str]]:
    """The API pages' tab row from a version's nav: (title, href) per entry,
    in order, href as seen from that version's api/ (index.md -> ../,
    X.md and X/index.md -> ../X/, api/index.html -> index.html); and why
    the nav cannot be one (an unmapped shape, an empty title, two entries
    with one href, not exactly one api/index.html)."""
    tabs: List[Tuple[str, str]] = []
    why: List[str] = []
    for item in nav:
        if not (isinstance(item, dict) and len(item) == 1):
            why.append(f"a nav entry must be one {{ title = target }}: {item!r}")
            continue
        (title, target), = item.items()
        if not title.strip():
            why.append(f"nav entry {target!r} has an empty title (it would be an empty API tab)")
        m = _TAB_GUIDE.fullmatch(target) if isinstance(target, str) else None
        if target == "api/index.html":
            href = "index.html"
        elif target == "index.md":
            href = "../"
        elif m:
            href = f"../{m.group(1)}/"
        else:
            why.append(f"nav target {target!r} has no API tab form (only index.md, X.md, X/index.md and "
                       "api/index.html)")
            continue
        if href in [h for _, h in tabs]:
            why.append(f"nav target {target!r} gives the API tab link {href!r} a second time")
        tabs.append((title, href))
    if sum(h == "index.html" for _, h in tabs) != 1:
        why.append("the nav must hold api/index.html exactly once (the API tab)")
    return tabs, why


def render_tabs(tabs: Sequence[Tuple[str, str]]) -> str:
    """The lines that replace the header's tab marker: one link per tab, the
    title escaped (the nav charset already refuses markup characters), the
    API tab marked active."""
    lines = []
    for title, href in tabs:
        active = ' class="bx-active"' if href == "index.html" else ""
        lines.append(f'<a{active} href="{html.escape(href)}">{html.escape(title)}</a>')
    return "\n".join(lines)


def check_zensical_toml(text: str, path: str = "zensical.toml",
                        require_features: bool = False) -> Tuple[Optional[dict], List[Finding]]:
    """doc-config findings: [project] is the only table, every key and value
    is allowlisted (no repo_url, hooks, plugins, custom_dir, extra scripts,
    validation), the extension table is exactly the pinned one, every
    string matches the plain charset, and the nav gives the API tab row.
    require_features: the theme must enable the guides' tab row (this
    commit's file, not an old tag's)."""
    f: List[Finding] = []

    def bad(text_: str) -> None:
        f.append(Finding(path, "doc-config", text_))

    try:
        doc = tomllib.loads(text)
    except tomllib.TOMLDecodeError as e:
        return None, [Finding(path, "doc-config", f"not TOML ({e})")]
    if list(doc) != ["project"] or not isinstance(doc["project"], dict):
        return None, [Finding(path, "doc-config", "the document must be exactly one table, [project]")]
    p = doc["project"]
    allowed = {"site_name", "site_url", "docs_dir", "site_dir", "strict", "use_directory_urls", "nav",
               "copyright", "theme", "extra", "markdown_extensions"}
    for key in p:
        if key not in allowed:
            bad(f"project.{key} is not an allowed key")
    fixed = {"docs_dir": "docs", "site_dir": "site", "strict": True}
    for key, want in fixed.items():
        if not same(p.get(key), want):
            bad(f"project.{key} must be {want!r}")
    for key in ("site_name", "site_url", "copyright"):
        if key in p and not isinstance(p[key], str):
            bad(f"project.{key} must be a string")
    # Present, and on the one line form a versioned build rewrites.
    if len(SITE_URL_LINE.findall(text)) != 1 or not same(p.get("site_url"), SITE):
        bad(f'project.site_url must be set once, on its own line, as site_url = "{SITE}"')
    # The API tab links are directory URLs (../X/), so the guides must be too.
    if not same(p.get("use_directory_urls"), True):
        bad("project.use_directory_urls must be set to true (the API tab links are directory URLs)")
    theme = p.get("theme", {})
    if not (same(theme, THEME) or same(theme, THEME_TABS)):
        bad("project.theme must be exactly font = false, language = \"en\", optionally with "
            "features = [\"navigation.tabs\"]")
    elif require_features and not same(theme, THEME_TABS):
        bad("project.theme must hold features = [\"navigation.tabs\"] (the guides' tab row)")
    if not same(p.get("extra", {}), {"version": {"provider": "mike", "default": "latest"}}):
        bad("project.extra must be exactly version = { provider = \"mike\", default = \"latest\" }")
    if not same(p.get("markdown_extensions"), TOML_EXTENSIONS):
        bad("project.markdown_extensions must be exactly the pinned table (toc permalink, tables, "
            "admonition, footnotes, def_list, pymdownx highlight, superfences, details, inlinehilite)")
    nav = p.get("nav", [])
    if not isinstance(nav, list):
        bad("project.nav must be a list")
        nav = []
    for item in nav:
        if not (isinstance(item, dict) and len(item) == 1):
            continue                # nav_tabs reports it
        (title, target), = item.items()
        if not isinstance(target, str) or not NAV_TARGET.fullmatch(target):
            bad(f"nav target {target!r} must be a guide .md path or api/index.html")
    for why in nav_tabs(nav)[1]:
        bad(why)

    def strings(v, where):
        if isinstance(v, str):
            if not TOML_STRING.fullmatch(v):
                bad(f"{where}: {v[:60]!r} holds a character outside [A-Za-z0-9 .,:;()/_+-]")
        elif isinstance(v, dict):
            for k, x in v.items():
                strings(k, f"{where}.{k} (key)")
                strings(x, f"{where}.{k}")
        elif isinstance(v, list):
            for x in v:
                strings(x, where)

    strings(p, "project")
    return (doc if not f else None), f


# --- headers: comments, cond regions, detail namespaces -----------------------

class Comment(NamedTuple):
    line: int
    doc: bool
    text: str          # the body, markers removed
    raw: str


class HeaderScan(NamedTuple):
    comments: List[Comment]
    code_lines: Dict[int, str]          # line -> code text (comments and literals blanked)
    in_detail: List[bool]               # per comment: inside namespace detail
    lines: List[str]
    errors: List[Tuple[int, str]] = []  # (line, text): input the lexer cannot read safely


def _in_number(text: str, i: int) -> bool:
    """Whether the ' at text[i] sits inside a pp-number: the token it ends
    starts with a digit (1'000, 0x1'F), unlike a prefix (u8'a', L'a')."""
    j = i
    while j > 0 and (text[j - 1].isalnum() or text[j - 1] in "_.'"):
        j -= 1
    return j < i and text[j].isdigit() and i + 1 < len(text) and text[i + 1].isalnum()


RAW_STRING_MSG = ("a raw string literal (R\"...\", also u8R, uR, UR, LR) is refused in public headers and "
                  "doxygen/*.md (lint rule: doxygen 1.9.8 ends one greedily, which can hide the comments after it)")
# A raw string's prefix at a token start in a doxygen page (no lexing there).
RAW_IN_PAGE = re.compile(r'(?<![A-Za-z0-9_])(?:u8|u|U|L)?R"')


def _raw_prefix(text: str, k: int) -> bool:
    """Whether text[k] is the R of a raw string literal's prefix: R, u8R,
    uR, UR or LR, not the end of a longer identifier."""
    if k < 0 or text[k] != "R":
        return False
    j = k
    for prefix in ("u8", "u", "U", "L"):
        if text[max(0, k - len(prefix)):k] == prefix:
            j = k - len(prefix)
            break
    return j == 0 or not (text[j - 1].isalnum() or text[j - 1] == "_")


def scan_header(text: str) -> HeaderScan:
    """A small C/C++ lexer: comments (doc or not), code with literals
    blanked, and whether each comment lies inside a namespace detail."""
    comments: List[Comment] = []
    in_detail: List[bool] = []
    code: List[str] = []
    i, n, line = 0, len(text), 1
    stack: List[Optional[str]] = []
    pending: Optional[str] = None
    code_tail = ""

    errors: List[Tuple[int, str]] = []

    def detail() -> bool:
        return any(s == "detail" for s in stack)

    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            raw = text[i:j]
            is_doc = (raw.startswith("///") and not raw.startswith("////")) or raw.startswith("//!")
            body = re.sub(r"^//[/!]<?", "", raw) if is_doc else raw[2:]
            comments.append(Comment(line, is_doc, body, raw))
            in_detail.append(detail())
            code.append(" ")
            i = j
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            raw = text[i:j]
            is_doc = (raw.startswith("/**") and not raw.startswith("/**/")) or raw.startswith("/*!")
            body = raw[2:-2] if raw.endswith("*/") else raw[2:]
            if is_doc:
                body = re.sub(r"^[*!]<?", "", body)
                body = "\n".join(re.sub(r"^\s*\*(?!/)", "", ln) for ln in body.split("\n"))
            comments.append(Comment(line, is_doc, body, raw))
            in_detail.append(detail())
            code.append(" " + "\n" * raw.count("\n"))
            line += raw.count("\n")
            i = j
            continue
        if c == "'" and _in_number(text, i):
            # A C++14 digit separator (1'000), not a character literal.
            code.append(c)
            i += 1
            continue
        if c in "\"'":
            raw = c == '"' and _raw_prefix(text, i - 1)
            if raw:
                # Any raw string literal is refused (a lint rule): doxygen
                # 1.9.8 ends one greedily, so where it ends is not known and
                # the rest of the file is not lexed.
                errors.append((line, RAW_STRING_MSG))
                end = n
            else:
                end = i + 1
                while end < n and text[end] != c and text[end] != "\n":
                    end += 2 if text[end] == "\\" else 1
                end = min(end + 1, n)
            lit = text[i:end]
            code.append(c + "\n" * lit.count("\n") + c)
            line += lit.count("\n")
            i = end
            continue
        if c == "\n":
            line += 1
        if c == "{":
            stack.append(pending)
            pending = None
        elif c == "}":
            if stack:
                stack.pop()
        elif c == ";":
            pending = None
        code.append(c)
        code_tail = (code_tail + c)[-200:]
        m = re.search(r"\bnamespace\s+([A-Za-z_][A-Za-z0-9_:]*)\s*$", code_tail)
        if m:
            pending = m.group(1).split("::")[-1]
        i += 1
    code_text = "".join(code)
    code_lines = {k + 1: v for k, v in enumerate(code_text.split("\n"))}
    return HeaderScan(comments, code_lines, in_detail, text.split("\n"), errors)


# doxygen ends a command name at the first character outside [A-Za-z_], so
# every command pattern ends with that look-ahead, never with \b (@private1
# is @private).
_END = r"(?![A-Za-z_])"
_COND = re.compile(r"[@\\](cond|endcond)" + _END + r"[ \t]*([A-Za-z0-9_]*)")
COND_MACROS = ("BLFX_INT_CAST_", "BLFX_U32_", "BLFX_U8_", "BLFX_ANON")
COND_NAMES = ("blfx_bl_wchar_width_check", "is_error_code_enum")


def cond_markers(scan: HeaderScan) -> List[Tuple[str, int, int, str]]:
    """(cond or endcond, line, last line of its comment, section) in order."""
    return [(m.group(1), c.line, c.line + c.raw.count("\n"), m.group(2))
            for c in scan.comments for m in _COND.finditer(c.text)]


def cond_regions(scan: HeaderScan) -> List[Tuple[int, int, str]]:
    """(first line, last line, section) of each outermost @cond ...
    @endcond; doxygen nests them, so a region ends at the matching
    @endcond, and an unterminated one runs to the end of the file."""
    out, depth, start, section = [], 0, 0, ""
    for kind, line, last, sec in cond_markers(scan):
        if kind == "cond":
            if depth == 0:
                start, section = line, sec
            depth += 1
        elif depth > 0:
            depth -= 1
            if depth == 0:
                out.append((start, last, section))
    if depth > 0:
        out.append((start, len(scan.lines), section))
    return out


# Commands that hide documented API from the reference. @publicsection and
# @public only make members public in the documentation, which hides nothing.
_HIDING = re.compile(r"[@\\](internal|private(section)?|protected(section)?)" + _END)


def gate_cond(path: str, scan: HeaderScan) -> List[Finding]:
    out = []
    for c in scan.comments:
        m = _HIDING.search(c.text)
        if m:
            out.append(Finding(f"{path}:{c.line}", "gate-cond", f"@{m.group(1)} hides API; refused"))
    depth = 0
    for kind, line, _, _ in cond_markers(scan):
        if kind == "cond" and depth > 0:
            out.append(Finding(f"{path}:{line}", "gate-cond", "a nested @cond: refused (the outer @endcond "
                               "would not end the hidden region)"))
        elif kind == "endcond" and depth == 0:
            out.append(Finding(f"{path}:{line}", "gate-cond", "an @endcond without an open @cond"))
        depth = depth + 1 if kind == "cond" else max(depth - 1, 0)
    for first, last, section in cond_regions(scan):
        if section != "BLFX_INTERNAL":
            out.append(Finding(f"{path}:{first}", "gate-cond", f"@cond {section or '(no section)'}: "
                               "only @cond BLFX_INTERNAL is allowed"))
        cont = False
        for ln in range(first, last + 1):
            code = scan.code_lines.get(ln, "").strip()
            was_cont, cont = cont, code.endswith("\\")
            if not code or was_cont:
                continue
            if re.match(r"#\s*(if|ifdef|ifndef|else|elif|endif|pragma)\b", code):
                continue
            m = re.match(r"#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)", code)
            if m:
                if m.group(1) not in COND_MACROS:
                    out.append(Finding(f"{path}:{ln}", "gate-cond", f"#define {m.group(1)} inside @cond is "
                                       "not an allowlisted internal macro"))
                continue
            if re.fullmatch(r"template\s*<\s*>", code) or any(name in code for name in COND_NAMES):
                continue
            out.append(Finding(f"{path}:{ln}", "gate-cond", f"code inside @cond that is not an allowlisted "
                               f"internal item: {code[:60]!r}"))
    return out


def gate_backslash(path: str, scan: HeaderScan) -> List[Finding]:
    out = []
    directive = False
    for ln, raw in enumerate(scan.lines, 1):
        text = raw.rstrip("\r")
        starts_directive = scan.code_lines.get(ln, "").lstrip().startswith("#")
        in_directive = directive or starts_directive
        ends = text.endswith("\\") or text.endswith("??/")
        if ends and not in_directive:
            out.append(Finding(f"{path}:{ln}", "gate-backslash", "line ends in a backslash outside a #define "
                               "continuation: a compiler joins the next line into it"))
        directive = in_directive and ends
    for c in scan.comments:
        if c.raw.startswith("/**") and "/*" in c.raw[3:]:
            out.append(Finding(f"{path}:{c.line}", "gate-backslash", "/* inside a /** comment"))
    return out


_HEADER_BAD = [
    (re.compile(r"(?i)<\s*(script|iframe|object|embed|img)\b|<a\s"), "markup"),
    (re.compile(r"(?i)\bon[a-z]+\s*="), "an on...= handler"),
    (re.compile(r"(?i)javascript\s*:"), "a javascript: URL"),
    (re.compile(r"&#"), "a numeric character reference"),
    (re.compile(r"[@\\]f[$\[{(]"), "a formula (doxygen would run latex)"),
    (re.compile(r"[@\\](fileinfo|lineinfo)" + _END), "a build path command"),
]
# Commands that read a file by name: doxygen 1.9.8 takes an absolute path
# whatever EXAMPLE_PATH says. The sandbox hides every host file; these are
# refused as well, as lint.
INCLUDE_FAMILY = re.compile(r"[@\\](include|includelineno|includedoc|snippet|snippetlineno|snippetdoc|"
                            r"dontinclude|skip|skipline|until|line|verbinclude|htmlinclude|latexinclude|"
                            r"rtfinclude|maninclude|docbookinclude|xmlinclude|example|image|dotfile|mscfile|"
                            r"diafile)" + _END)
# Run on each file's whole text as well, so a comment the lexer misreads is
# still judged; only patterns that ordinary C and C++ code never holds.
_WHOLE_BAD = [
    (re.compile(r"(?i)<\s*(script|iframe|embed)\b"), "markup"),
    (INCLUDE_FAMILY, "a command that reads a file by name"),
    (re.compile(r'(?m)^[ \t]*#[ \t]*include[ \t]*[<"]([/\\]|[A-Za-z]:|[^>"\n]*\.\.)'),
     "an #include of an absolute or .. path"),
    (re.compile(r"(?i)javascript\s*:"), "a javascript: URL"),
    (re.compile(r"&#"), "a numeric character reference"),
    (re.compile(r"[@\\]f[$\[{(]"), "a formula (doxygen would run latex)"),
    (re.compile(r"[@\\](fileinfo|lineinfo)" + _END), "a build path command"),
]
# An autolink is <scheme:...>; a scheme followed by a second colon is C++
# scope (`<std::uint64_t>`), not a URL.
_MD_LINK = re.compile(r"\]\(\s*<?([^)\s>]*)|<([A-Za-z][A-Za-z0-9+.-]*:(?!:)[^>\s]*)>")


# Lines whose text can become a page title (doxygen puts the title into
# the header's $title, then expands every $keyword of the header again, so
# a $extrastylesheet in a title would print markup): a title command, or a
# Markdown heading (ATX, or setext with its underline).
_TITLE_LINE = re.compile(r"[@\\](mainpage|page|subpage|file|brief|short|defgroup|addtogroup|weakgroup|name|"
                         r"section|subsection|subsubsection|paragraph|class|struct|union|enum|namespace|fn|var|"
                         r"typedef|def)" + _END + r"|^[ \t]{0,3}#{1,6}([ \t]|$)")
_SETEXT = re.compile(r"[ \t]{0,3}(=+|-+)[ \t]*")
_KEYWORD = re.compile(r"\$[A-Za-z]")


def title_keyword_findings(path: str, text: str) -> List[Finding]:
    """doc-header-comments: no $ followed by a letter on a title line."""
    out = []
    lines = text.split("\n")
    for i, line in enumerate(lines):
        title = _TITLE_LINE.search(line) or (i + 1 < len(lines) and line.strip() and _SETEXT.fullmatch(lines[i + 1]))
        m = _KEYWORD.search(line) if title else None
        if m:
            out.append(Finding(f"{path}:+{i}", "doc-header-comments", f"a doxygen keyword ({m.group(0)}...) on a "
                               "title line: doxygen would expand it in the page header"))
    return out


def header_comment_findings(path: str, text: str) -> List[Finding]:
    out = title_keyword_findings(path, text)
    for pattern, what in _HEADER_BAD:
        for m in pattern.finditer(text):
            line = text.count("\n", 0, m.start())
            out.append(Finding(f"{path}:+{line}", "doc-header-comments", f"{what}: {m.group(0)!r}"))
    for m in _MD_LINK.finditer(text):
        target = m.group(1) if m.group(1) is not None else m.group(2)
        if re.match(r"https?://", target) or (":" not in target):
            continue
        out.append(Finding(path, "doc-header-comments", f"link target {target[:60]!r} is not http(s), "
                           "relative without a colon, or a doxygen reference"))
    return out


def read_doc_input(path: str, rel: str) -> Tuple[Optional[str], List[Finding]]:
    """A header or doxygen page as strict UTF-8 without a byte-order mark
    or a NUL: doxygen converts other encodings itself, so the checks would
    judge different text than doxygen reads."""
    with open(path, "rb") as fh:
        data = fh.read()
    if data.startswith((b"\xef\xbb\xbf", b"\xff\xfe", b"\xfe\xff")) or b"\0" in data:
        return None, [Finding(rel, "doc-header-comments", "a byte-order mark or a NUL: only plain UTF-8 is read")]
    try:
        return data.decode("utf-8"), []
    except UnicodeDecodeError as e:
        return None, [Finding(rel, "doc-header-comments", f"not UTF-8 ({e.reason} at byte {e.start})")]


def whole_text_findings(rel: str, text: str) -> List[Finding]:
    out = []
    for pattern, what in _WHOLE_BAD:
        for m in pattern.finditer(text):
            out.append(Finding(f"{rel}:{text.count(chr(10), 0, m.start()) + 1}", "doc-header-comments",
                               f"{what}: {m.group(0)[:60]!r}"))
    return out


def check_headers(stage: str, gate: bool) -> List[Finding]:
    """doc-header-comments on every header (its doc comments and its whole
    text) and doxygen/*.md; with gate, also gate-cond and gate-backslash."""
    out: List[Finding] = []
    for rel in sorted(_files_under(stage, "include")):
        if not rel.endswith((".h", ".hpp")):
            continue
        text, f = read_doc_input(os.path.join(stage, rel), rel)
        out += f
        if text is None:
            continue
        out += whole_text_findings(rel, text)
        scan = scan_header(text)
        out += [Finding(f"{rel}:{ln}", "doc-header-comments", msg) for ln, msg in scan.errors]
        for c in scan.comments:
            if c.doc:
                out += [Finding(f"{rel}:{c.line}", f.rule, f.text) for f in header_comment_findings(rel, c.text)]
        if gate:
            out += gate_cond(rel, scan) + gate_backslash(rel, scan)
    for rel in sorted(_files_under(stage, "doxygen")):
        if rel in TEMPLATE_PATHS:
            # The API page templates are not doxygen input: HEAD's copies are
            # judged by the template lint, a tag's are never rendered.
            continue
        text, f = read_doc_input(os.path.join(stage, rel), rel)
        out += f
        if text is not None:
            out += header_comment_findings(rel, text) + whole_text_findings(rel, text)
            out += [Finding(f"{rel}:{text.count(chr(10), 0, m.start()) + 1}", "doc-header-comments", RAW_STRING_MSG)
                    for m in RAW_IN_PAGE.finditer(text)]
    return out


# --- the API page templates ----------------------------------------------------

# doxygen's header, footer and extra stylesheet for the published view: read
# from this commit (HEAD) for every version built, never from a tag.
TEMPLATES = ("header.html", "footer.html", "blfx-api.css")
TEMPLATE_PATHS = tuple(f"doxygen/{n}" for n in TEMPLATES)
TABS_MARKER = "BLFX-TABS"
HEADER_METAS = ('<meta http-equiv="Content-Type" content="text/xhtml;charset=UTF-8"/>\n'
                '<meta http-equiv="X-UA-Compatible" content="IE=11"/>\n')
TEMPLATE_TAGS = {"html", "head", "meta", "title", "link", "body", "header", "nav", "div", "span", "a", "footer", "p"}
TEMPLATE_ATTRS = {"class", "id", "href", "rel", "type", "name", "content", "aria-label"}
TEMPLATE_LINKS = tuple(f'<link href="{n}" rel="stylesheet" type="text/css"/>'
                       for n in ("tabs.css", "doxygen.css", "blfx-api.css"))
# doxygen's placeholders a template may use; $projectname is PROJECT_NAME
# (pinned to blfx), and doxygen escapes it.
TEMPLATE_PLACEHOLDERS = ("projectname", "title", "projectnumber", "doxygenversion")
_TPL_TAG = re.compile(r'<(/?)([A-Za-z][A-Za-z0-9]*)((?:\s+[^\s=<>"\'/]+="[^"<>]*")*)\s*(/?)>')
_TPL_ATTR = re.compile(r'\s+([^\s=<>"\'/]+)="([^"<>]*)"')
_TPL_STARTS = re.compile(r"<[A-Za-z/!?]")
_TPL_SCHEME = re.compile(r"(?i)[a-z][a-z0-9+.-]*:\s*/|\b(?:javascript|vbscript|data|mailto|file)\s*:")


def _template_bytes(path: str, data: bytes) -> Tuple[Optional[str], List[Finding]]:
    """ASCII, no BOM, NUL, CR or C0 control but LF."""
    bad = sorted({b for b in data if b >= 0x80 or (b < 0x20 and b != 0x0A)})
    if bad:
        return None, [Finding(path, "doc-api-template", f"bytes outside printable ASCII and LF: "
                              f"{[hex(b) for b in bad[:8]]}")]
    return data.decode("ascii"), []


def _markup_findings(path: str, text: str) -> List[Finding]:
    """The tag, attribute, URL and placeholder rules on a template's text
    after its pinned prefix."""
    out: List[Finding] = []

    def bad(msg: str) -> None:
        out.append(Finding(path, "doc-api-template", msg))

    for needle, what in (("<!--", "a comment (doxygen's <!--BEGIN/END--> blocks included)"), ("<![", "a CDATA "
                         "section"), ("<?", "a processing instruction"), ("&#", "a numeric character reference"),
                         ("\\", "a backslash"), ("//", "a URL (//)")):
        if needle in text:
            bad(f"{what}: refused")
    if "<script" in text.lower():
        bad("a <script>: refused (API pages run no script)")
    if _TPL_SCHEME.search(text):
        bad("a URL: refused (the only links are ../ and the three stylesheets)")
    for m in re.finditer(r"\$([A-Za-z0-9_]*)", text):
        if m.group(1) not in TEMPLATE_PLACEHOLDERS:
            bad(f"doxygen placeholder ${m.group(1)}: only ${', $'.join(TEMPLATE_PLACEHOLDERS)} are allowed")
    for s in _TPL_STARTS.finditer(text):
        m = _TPL_TAG.match(text, s.start())
        if not m:
            bad(f"markup that is not a plain tag: {text[s.start():s.start() + 40]!r}")
            continue
        closing, name, attr_text, selfclose = m.group(1), m.group(2), m.group(3), m.group(4)
        if name not in TEMPLATE_TAGS:
            bad(f"<{closing}{name}>: not an allowed element")
            continue
        attrs = _TPL_ATTR.findall(attr_text)
        if closing and (attrs or selfclose):
            bad(f"</{name}> with attributes")
        names = [a.lower() for a, _ in attrs]
        if len(set(names)) != len(names):
            bad(f"<{name}> repeats an attribute")
        for a, value in attrs:
            low = a.lower()
            if "$" in value:
                # doxygen expands its keywords across the whole header, so a
                # $title in an attribute could close it; titles go in <title>.
                bad(f"<{name} {a}=...>: a doxygen placeholder ($) in an attribute value")
            if low.startswith("on"):
                bad(f"<{name} {a}=...>: an event handler")
            elif low == "style":
                bad(f"<{name} style=...>: a style attribute")
            elif a not in TEMPLATE_ATTRS:
                bad(f"<{name} {a}=...>: not an allowed attribute")
        if name == "link" and not closing:
            if m.group(0) not in TEMPLATE_LINKS:
                bad(f"{m.group(0)[:80]!r}: a <link> only as one of the three pinned stylesheet lines")
            continue
        if name == "meta" and not closing and not (sorted(names) == ["content", "name"] and
                                                   dict(attrs).get("name") == "viewport"):
            bad(f"{m.group(0)[:80]!r}: another <meta> only as name=\"viewport\"")
        for a, value in attrs:
            if a == "href" and value != "../":
                bad(f"<{name} href={value!r}>: every link is ../ (this version's Home)")
    return out


def template_findings(blobs: Dict[str, bytes]) -> List[Finding]:
    """doc-api-template on the three templates as tracked (before the tab
    marker is replaced)."""
    out: List[Finding] = []
    texts: Dict[str, str] = {}
    for name in TEMPLATES:
        path = f"doxygen/{name}"
        text, f = _template_bytes(path, blobs[name])
        out += f
        if text is not None:
            texts[name] = text

    def bad(name: str, msg: str) -> None:
        out.append(Finding(f"doxygen/{name}", "doc-api-template", msg))

    header = texts.get("header.html")
    if header is not None:
        start = DOXYGEN_PREFIX.decode() + "\n" + HEADER_METAS
        pinned_start = header.startswith(start)
        body = header[len(start):] if pinned_start else header
        if not pinned_start:
            bad("header.html", "must start with the pinned doxygen page prefix and doxygen's two http-equiv metas, "
                "byte for byte")
        if header.lower().count("http-equiv") != 2:
            bad("header.html", f"holds {header.lower().count('http-equiv')} http-equiv, not doxygen's 2")
        out += _markup_findings("doxygen/header.html", body)
        if header.count(TABS_MARKER) != 1 or \
                header.count(f'<nav class="bx-tabs" aria-label="Tabs">\n{TABS_MARKER}\n</nav>') != 1:
            bad("header.html", f"{TABS_MARKER} must appear once, as the only line of "
                '<nav class="bx-tabs" aria-label="Tabs">')
        if not header.endswith('<div id="top">\n'):
            bad("header.html", 'must end by opening <div id="top"> (doxygen closes it)')
    footer = texts.get("footer.html")
    if footer is not None:
        if "http-equiv" in footer.lower():
            bad("footer.html", "holds an http-equiv")
        if TABS_MARKER in footer:
            bad("footer.html", f"holds {TABS_MARKER}")
        out += _markup_findings("doxygen/footer.html", footer)
        if not footer.endswith("</body>\n</html>\n"):
            bad("footer.html", "must end with </body> and </html> lines")
    css = texts.get("blfx-api.css")
    if css is not None:
        end = css.find("*/")
        if not css.startswith("/*") or end < 0:
            bad("blfx-api.css", "must start with its one leading /* ... */ comment")
        else:
            rest = css[end + 2:]
            low = rest.lower()
            for needle, what in (("/*", "a second comment"), ("*/", "a stray comment end"), ('"', "a quote"),
                                 ("'", "a quote"), ("//", "a //"), ("\\", "a backslash (CSS escape)"),
                                 ("<", "a <"), ("url(", "url()"), ("expression", "expression()"),
                                 ("http", "a URL")):
                if needle in low:
                    bad("blfx-api.css", f"{what} after the leading comment: refused")
            for m in re.finditer(r"@([A-Za-z-]*)", rest):
                if m.group(1).lower() != "media":
                    bad("blfx-api.css", f"@{m.group(1)}: no at-rule but @media")
    return out


def head_templates(repo: str) -> Dict[str, bytes]:
    """The three templates of this commit (HEAD), as tracked: each a regular
    file (mode 100644), read as bytes and linted before any doxygen run.
    Failed with doc-api-template otherwise."""
    paths = [f"doxygen/{n}" for n in TEMPLATES]
    p = git(repo, "ls-tree", "-z", "HEAD", "--", *paths)
    if p.returncode != 0:
        raise Failed([Finding("HEAD", "doc-api-template", f"git ls-tree failed: {p.stderr.strip()[:200]}")])
    entries = {}
    for entry in p.stdout.split("\0"):
        if entry:
            meta_, path = entry.split("\t", 1)
            entries[path] = meta_.split(" ")[:2]
    out: List[Finding] = []
    blobs: Dict[str, bytes] = {}
    for name, path in zip(TEMPLATES, paths):
        if path not in entries:
            out.append(Finding(path, "doc-api-template", "not tracked at HEAD"))
        elif entries[path] != ["100644", "blob"]:
            out.append(Finding(path, "doc-api-template", f"git mode {' '.join(entries[path])}: only a regular "
                               "file (100644) is read"))
        else:
            b = git(repo, "show", f"HEAD:{path}", binary=True)
            if b.returncode != 0:
                out.append(Finding(path, "doc-api-template", "git show failed"))
            else:
                blobs[name] = b.stdout
    _stop(out)
    _stop(template_findings(blobs))
    return blobs


# --- render check -------------------------------------------------------------

RENDER_CHARS = "*_\\@<>#%&"
_RENDER_STEPS = [
    (re.compile(r"[@\\]ref\s+\S+\s+\"([^\"]*)\""), r"\1"),
    (re.compile(r"[@\\]ref\s+\S+"), ""),
    (re.compile(r"[@\\](?:cond|anchor)(?:[ \t]+[A-Za-z0-9_]+)?"), ""),
    (re.compile(r"[@\\]file(?:[ \t]+\S+)?"), ""),
    (re.compile(r"[@\\](?:page|section|subsection)[ \t]+[A-Za-z0-9_]+"), ""),
    (re.compile(r"[@\\](?:endcond|brief|mainpage|name|note|see|warning|returns?|p|c|a|param(?:\[[a-z,]+\])?"
                r"|tparam|copydoc)" + _END), ""),
    (re.compile(r"\\([\\@<>&#%$])"), r"\1"),
    (re.compile(r"%(?=\w)"), ""),
    (re.compile(r"`"), ""),
]


def reduce_source(text: str) -> str:
    for pattern, repl in _RENDER_STEPS:
        text = pattern.sub(repl, text)
    return text


def _xml_text(el: Optional[ET.Element], refs: List[str]) -> str:
    """The text of a description element, <ref> text collected apart."""
    if el is None:
        return ""
    parts: List[str] = []

    def walk(e: ET.Element) -> None:
        if e.tag == "ref":
            refs.append("".join(e.itertext()))
        else:
            parts.append(e.text or "")
            for child in e:
                walk(child)
        parts.append(e.tail or "")

    parts.append(el.text or "")
    for child in el:
        walk(child)
    return "".join(parts)


def rendered_by_file(xml_dir: str) -> Dict[str, Tuple[str, List[str]]]:
    """header (as doxygen names its location) -> (rendered text, ref texts),
    each entity once."""
    seen: set = set()
    out: Dict[str, Tuple[List[str], List[str]]] = {}
    for name in sorted(os.listdir(xml_dir)):
        if not name.endswith(".xml") or name == "index.xml":
            continue
        root = ET.parse(os.path.join(xml_dir, name)).getroot()
        for el in root.iter():
            if el.tag not in ("compounddef", "memberdef"):
                continue
            ident = el.get("id")
            loc = el.find("location")
            if ident in seen or loc is None or not loc.get("file"):
                continue
            seen.add(ident)
            texts, refs = out.setdefault(loc.get("file"), ([], []))
            for tag in ("briefdescription", "detaileddescription", "inbodydescription"):
                texts.append(_xml_text(el.find(tag), refs))
            for ev in el.findall("enumvalue"):
                for tag in ("briefdescription", "detaileddescription"):
                    texts.append(_xml_text(ev.find(tag), refs))
    return {k: ("\n".join(t), r) for k, (t, r) in out.items()}


def render_check(stage: str, xml_dir: str, headers: Iterable[str]) -> List[Finding]:
    """Per header: each of `* _ \\ @ < > # % &` appears at least as often in
    the rendered descriptions as in the reduced doc comments (minus
    @cond BLFX_INTERNAL regions and namespace detail). Words doxygen turned
    into links are paired with their source occurrence, then dropped."""
    rendered = rendered_by_file(xml_dir)
    out: List[Finding] = []
    for rel in headers:
        scan = scan_header(_read_text(os.path.join(stage, rel)))
        regions = cond_regions(scan)
        parts = []
        for c, det in zip(scan.comments, scan.in_detail):
            if c.doc and not det and not any(a <= c.line <= b for a, b, _ in regions):
                parts.append(c.text)
        source = reduce_source("\n".join(parts))
        key = rel
        text, refs = rendered.get(key, ("", []))
        for ref in refs:
            k = source.find(ref)
            if k >= 0:
                source = source[:k] + source[k + len(ref):]
        for ch in RENDER_CHARS:
            if text.count(ch) < source.count(ch):
                out.append(Finding(rel, "render", f"{ch!r} appears {source.count(ch)} times in the doc comments "
                                   f"but {text.count(ch)} times in the rendered text (markup ate it?)"))
    return out


# --- doxygen views ------------------------------------------------------------

VIEWS: Tuple[Tuple[str, str], ...] = (
    ("linux-cpp", "__cplusplus=202002L"),       # published
    ("linux-c", ""),
    ("win64-cpp", "_WIN32 _WIN64 __cplusplus=202002L"),
    ("win64-c", "_WIN32 _WIN64"),
    ("win32-cpp", "_WIN32 __cplusplus=202002L"),
    ("win32-c", "_WIN32"),
)
_SAFE_PATH = re.compile(r"/[A-Za-z0-9._/+-]*")


def tool_env(home: str, version: str = "") -> Dict[str, str]:
    env = {"PATH": "/usr/bin:/bin", "HOME": home, "LANG": "C.UTF-8", "GIT_CONFIG_GLOBAL": "/dev/null",
           "GIT_CONFIG_NOSYSTEM": "1"}
    if version:
        env["BLFX_DOCS_VERSION"] = version
    return env


def copy_tool_output(src: str, dst: str) -> None:
    """Copy a tool's output tree; a symlink or special file in it is refused
    (a planted link would otherwise turn into the content of its target)."""
    bad = []
    for dp, dns, fns in os.walk(src):
        for name in dns + fns:
            full = os.path.join(dp, name)
            if os.path.islink(full) or not (os.path.isdir(full) or os.path.isfile(full)):
                bad.append(Finding(os.path.relpath(full, src), "doc-symlinks", "a symlink or special file in "
                                   "doxygen's output"))
    _stop(bad)
    shutil.copytree(src, dst, symlinks=False)


def run_view(stage: str, doxyfile: str, view: str, macros: str, outdir: str, version: str,
             html_dir: Optional[str] = None, extra: Sequence[str] = (),
             doxygen: Optional[str] = None, style: Optional[str] = None) -> Tuple[int, str]:
    """One doxygen run over the staged inputs: the Doxyfile text with the
    output locations, the staged paths and the view's macros appended, fed
    on stdin, cwd the staged directory; style (the published view): the
    directory of the rendered header, footer and stylesheet, appended as
    the four style lines (a tracked Doxyfile may not set them). Returns
    (exit status, warnings file)."""
    if html_dir is not None and not html_dir.startswith(outdir + "/"):
        raise Failed([Finding(html_dir, "doxygen", "the HTML output must lie in the view's output directory")])
    if style is not None and not style.startswith(stage + "/"):
        raise Failed([Finding(style, "doxygen", "the style templates must lie in the stage")])
    for p in (stage, outdir) + ((html_dir,) if html_dir else ()) + ((style,) if style else ()):
        if not _SAFE_PATH.fullmatch(p):
            raise Failed([Finding(p, "doxygen", "a path doxygen would need quoted; refused")])
    os.makedirs(outdir, exist_ok=True)
    warnings = os.path.join(outdir, "warnings.txt")
    lines = [doxyfile, f"OUTPUT_DIRECTORY = {outdir}", f"XML_OUTPUT = {outdir}/xml", "GENERATE_XML = YES",
             f"WARN_LOGFILE = {warnings}", f"STRIP_FROM_PATH = {stage}",
             f"STRIP_FROM_INC_PATH = {stage}/include"]
    lines += [f"GENERATE_HTML = YES", f"HTML_OUTPUT = {html_dir}"] if html_dir else ["GENERATE_HTML = NO"]
    if macros:
        lines.append(f"PREDEFINED += {macros}")
    if style is not None:
        lines += [f"HTML_HEADER = {style}/header.html", f"HTML_FOOTER = {style}/footer.html",
                  f"HTML_EXTRA_STYLESHEET = {style}/blfx-api.css", "HTML_COLORSTYLE = LIGHT"]
    lines += list(extra)
    home = os.path.join(outdir, "home")
    os.makedirs(home, exist_ok=True)
    # doxygen starts latex, dvips and gs by name for a formula (LATEX_CMD_NAME
    # does not apply to HTML formulas in 1.9.8, measured) and dot for a graph:
    # an empty PATH means none of them can start, whatever the runner holds.
    empty = os.path.join(outdir, "empty-path")
    os.makedirs(empty, exist_ok=True)
    env = {**tool_env(home, version), "PATH": empty}
    # In the sandbox doxygen sees the stage read-only and writes only outdir:
    # an absolute path a comment names (@include /x) does not exist there.
    p = sandbox.run([doxygen or doxygen_path(), "-"], stage, env, ro=[stage], rw=[outdir], unshare=UNSHARE,
                    input="\n".join(lines) + "\n", text=True, capture_output=True, timeout=600)
    if p.returncode != 0:
        print(f"doxygen view {view}: exit {p.returncode}", file=sys.stderr)
        for stream in (p.stdout, p.stderr):
            if stream.strip():
                print(stream.rstrip(), file=sys.stderr)
        if os.path.exists(warnings):
            print(_read_text(warnings).rstrip(), file=sys.stderr)
    return p.returncode, warnings


def gate_file_set(xml_dir: str, headers: Iterable[str]) -> List[Finding]:
    got = set()
    for name in os.listdir(xml_dir):
        if not name.endswith(".xml") or name == "index.xml":
            continue
        root = ET.parse(os.path.join(xml_dir, name)).getroot()
        for cd in root.iter("compounddef"):
            if cd.get("kind") == "file":
                loc = cd.find("location")
                name = loc.get("file") if loc is not None else None
                if name and not name.endswith(".md"):     # doxygen/mainpage.md is a page
                    got.add(name)
    want = set(headers)
    out = [Finding(h, "gate-file-set", "tracked header not in the reference (left out of INPUT?)")
           for h in sorted(want - got)]
    out += [Finding(h, "gate-file-set", "documented file that is not a tracked header") for h in sorted(got - want)]
    return out


# --- staging from git -------------------------------------------------------

def git(repo: str, *args: str, binary: bool = False) -> subprocess.CompletedProcess:
    env = {k: v for k, v in os.environ.items() if k not in ("GH_TOKEN", "GITHUB_TOKEN")}
    return subprocess.run(["git", "-C", repo, *args], capture_output=True, text=not binary, env=env,
                          stdin=subprocess.DEVNULL, timeout=600)


def tracked(repo: str, rev: str) -> Tuple[Dict[str, str], List[Finding]]:
    """path -> git mode of the staged inputs at rev; doc-symlinks for any
    entry that is not a regular file."""
    p = git(repo, "ls-tree", "-r", "-z", "--full-tree", rev, "--", *STAGED)
    if p.returncode != 0:
        raise Failed([Finding(rev, "git", f"git ls-tree failed: {p.stderr.strip()[:200]}")])
    modes, out = {}, []
    for entry in p.stdout.split("\0"):
        if not entry:
            continue
        meta, path = entry.split("\t", 1)
        mode = meta.split(" ")[0]
        modes[path] = mode
        if mode not in ("100644", "100755"):
            out.append(Finding(path, "doc-symlinks", f"git mode {mode}: only regular files may be built"))
    return modes, out


def stage_rev(repo: str, rev: str, stage: str) -> List[Finding]:
    """Extract the staged inputs of rev into stage (regular files only)."""
    names = git(repo, "ls-tree", "--name-only", rev, "--", *STAGED)
    present = [s for s in STAGED if names.returncode == 0 and s in names.stdout.split("\n")]
    if not present:
        raise Failed([Finding(rev, "git", "none of the documentation inputs is tracked")])
    p = git(repo, "archive", "--format=tar", rev, "--", *present, binary=True)
    if p.returncode != 0:
        raise Failed([Finding(rev, "git", f"git archive failed: {p.stderr.decode(errors='replace').strip()[:200]}")])
    out = []
    os.makedirs(stage)
    with tarfile.open(fileobj=io.BytesIO(p.stdout), mode="r:") as tf:
        for m in tf.getmembers():
            if m.isdir():
                continue
            if not m.isreg():
                out.append(Finding(m.name, "doc-symlinks", "not a regular file"))
                continue
            rel = PurePosixPath(m.name)
            if rel.is_absolute() or ".." in rel.parts:
                out.append(Finding(m.name, "doc-symlinks", "path leaves the staging directory"))
                continue
            dest = os.path.join(stage, *rel.parts)
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, "wb") as fh:
                fh.write(tf.extractfile(m).read())
    return out


def _files_under(root: str, sub: str = "") -> List[str]:
    base = os.path.join(root, sub) if sub else root
    out = []
    for dp, dns, fns in os.walk(base):
        for name in dns + fns:
            full = os.path.join(dp, name)
            if os.path.isfile(full) and not os.path.islink(full):
                out.append(os.path.relpath(full, root).replace(os.sep, "/"))
    return sorted(out)


def _read_text(path: str) -> str:
    with open(path, "rb") as fh:
        return fh.read().decode("utf-8", errors="replace")


# --- input checks ----------------------------------------------------------

GUIDE_NAME = re.compile(r"docs/[a-z0-9_-]+(/[a-z0-9_-]+)?\.md")


def name_findings(paths: Iterable[str], where: str = "") -> List[Finding]:
    """doc-names: check_artifacts.py's Vector basenames, banned components
    and data suffixes."""
    out = []
    for path in paths:
        parts = path.lower().split("/")
        base = parts[-1]
        if any(fnmatch.fnmatchcase(base, pat) for pat in check_artifacts.DENY_BASENAMES):
            out.append(Finding(where + path, "doc-names", "a Vector library or header name"))
        elif any(c in check_artifacts.BANNED_COMPONENTS for c in parts):
            out.append(Finding(where + path, "doc-names", "an oracle or realfiles path component"))
        elif base.endswith(check_artifacts.DATA_SUFFIXES):
            out.append(Finding(where + path, "doc-names", "a log or data file"))
    return out


def switch_findings(root: str, files: Iterable[str]) -> List[Finding]:
    out = []
    for rel in files:
        with open(os.path.join(root, rel), "rb") as fh:
            low = fh.read().decode("latin-1").lower()
        for name in SWITCH_NAMES:
            if name.lower() in low:
                out.append(Finding(rel, "doc-switch-names", f"{name} must not appear in the docs (any case)"))
    return out


def guide_file_findings(modes: Dict[str, str]) -> List[Finding]:
    out = []
    for path in sorted(modes):
        if not path.startswith("docs/"):
            continue
        if path.startswith("docs/api/"):
            out.append(Finding(path, "guide-files", "nothing may be tracked under docs/api/ (doxygen writes it)"))
        elif not GUIDE_NAME.fullmatch(path):
            out.append(Finding(path, "guide-files", "docs/ holds only [a-z0-9_-]+(/[a-z0-9_-]+)?.md files"))
    return out


def check_inputs(stage: str, modes: Dict[str, str],
                 gate: bool = False) -> Tuple[Optional[str], Optional[dict], List[Finding]]:
    """The input rules (names, guide files, switch names, configs, header
    comments) on the staged inputs; gate: this commit's, whose theme must
    enable the guides' tab row. Returns (Doxyfile text, zensical.toml
    document, findings)."""
    out = name_findings(modes) + guide_file_findings(modes)
    out += switch_findings(stage, _files_under(stage))
    for path in modes:
        if PurePosixPath(path).name.lower() in ("mkdocs.yml", "mkdocs.yaml"):
            out.append(Finding(path, "doc-config", "an mkdocs.yml/.yaml is refused (its YAML loader runs code)"))
    doxy_path, toml_path = os.path.join(stage, "Doxyfile"), os.path.join(stage, "zensical.toml")
    doxyfile, doc = None, None
    if not os.path.isfile(doxy_path):
        out.append(Finding("Doxyfile", "doc-config", "missing"))
    else:
        doxyfile = _read_text(doxy_path).replace("\r\n", "\n")
        out += parse_doxyfile(doxyfile)[1]
    if not os.path.isfile(toml_path):
        out.append(Finding("zensical.toml", "doc-config", "missing"))
    else:
        doc, f = check_zensical_toml(_read_text(toml_path), require_features=gate)
        out += f
    out += check_headers(stage, gate=False)
    return doxyfile, doc, out


# --- the helpers under the venv ------------------------------------------------

def probe_sandbox(work: str) -> None:
    """doc-offline: the sandbox (no network, no host files) can be made."""
    try:
        p = sandbox.run(["/usr/bin/true"], "/", {}, unshare=UNSHARE, capture_output=True, text=True,
                        stdin=subprocess.DEVNULL, timeout=60)
    except sandbox.SandboxError as e:
        raise Failed([Finding(UNSHARE, "doc-offline", f"the sandbox cannot be made: {e}")])
    if p.returncode != 0:
        raise Failed([Finding(UNSHARE, "doc-offline", "the sandbox (user, mount, network and pid namespaces) "
                              f"cannot be made: exit {p.returncode} {p.stderr.strip()[-200:]}")])


def run_helper(helper: str, payload: dict, work: str) -> List[Finding]:
    """Run ci/<helper> in the sandbox with the venv's Python (-I) and a JSON
    payload file; it sees the scripts and work read-only. Its stdout lines
    are findings."""
    probe_sandbox(work)
    path = os.path.join(work, helper + ".json")
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(payload, fh)
    ci = os.path.realpath(CI_DIR)
    p = sandbox.run([VENV_PY, "-I", os.path.join(ci, helper), path], "/", tool_env("/tmp"),
                    ro=sorted({ci, os.path.realpath(work), os.path.realpath(payload["root"])}), unshare=UNSHARE,
                    capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=900)
    out = []
    for line in p.stdout.splitlines():
        m = re.match(r"(.*?): ([a-z0-9-]+): (.*)", line)
        out.append(Finding(*m.groups()) if m else Finding(helper, helper, line))
    if p.returncode not in (0, 1) or (p.returncode == 1 and not out):
        out.append(Finding(helper, "helper", f"exit {p.returncode}: {p.stderr.strip()[-400:]}"))
    elif p.returncode == 0 and out:
        out.append(Finding(helper, "helper", "printed findings but exited 0"))
    return out


def check_guides(stage: str, work: str) -> List[Finding]:
    md = [rel for rel in _files_under(stage, "docs") if rel.endswith(".md")]
    return run_helper("docs_md_checks.py", {"root": stage, "files": md, "extensions": TOML_EXTENSIONS}, work)


# --- the content-security policy ------------------------------------------------

DOXYGEN_PREFIX = ('<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.0 Transitional//EN" '
                  '"https://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd">\n'
                  '<html xmlns="http://www.w3.org/1999/xhtml" lang="en-US">\n<head>').encode()
ZENSICAL_PREFIX = re.compile(rb'[ \t\r\n]*<!doctype html>\n<html lang="en" class="no-js">\n  <head>')
ROOT_PREFIX = b'<!doctype html>\n<html lang="en">\n<head>'
HEAD_TAG = re.compile(rb"(?i)<head[\s/>]")
EXISTING_POLICY = re.compile(rb"(?i)<meta[^>]*http-equiv\s*=\s*[\"']?\s*content-security-policy")
# The index pages whose folding handlers are stripped. No concepts.html:
# blfx has no public concept, so one appearing later keeps its handlers and
# fails csp-scripts until it is reviewed.
STRIP_PAGES = ("annotated.html", "files.html", "hierarchy.html", "namespaces.html")
STRIP_HANDLERS = re.compile(rb" onclick=\"toggleFolder\('[0-9_]+'\)\"| onclick=\"javascript:toggleLevel\([0-9]+\);\"")
FORBIDDEN_KEYWORDS = ("'unsafe-inline'", "'unsafe-eval'", "'strict-dynamic'", "'unsafe-hashes'",
                      "'wasm-unsafe-eval'", "'nonce-", "'self'", "*", "https:", "http:")
HTTP_EQUIV_COUNT = {"guide": 1, "api": 3, "root-index": 2, "root-404": 1}
BUNDLE = "assets/javascripts/bundle.6e080b7b.min.js"     # zensical-ui 0.0.45
LICENSE_FILE = "assets/javascripts/LICENSE"
CONFIG_KEYS = ["annotate", "base", "features", "redirect", "search", "tags", "translations", "version"]
SUFFIXES = (".html", ".css", ".js", ".json", ".svg", ".png", ".woff2", ".xml", ".txt", ".map")
# doxygen 1.9.8's icons, written into every api/ directory.
DOXYGEN_SVG = {
    "doc.svg": "83a7c9918c8b9ae1bb31a7bfee6f9c3e099f1ffe5dbf798232218d60ad2a6401",
    "docd.svg": "6b1d157a374648a3aa2c4b387ec7f9bad398ab00c41c2958fcbec2e3382cff1e",
    "doxygen.svg": "2c92e9d85d456640d5f2bbdf717112a216230e4b5be7450983c6182afbaf1fc9",
    "folderclosed.svg": "5e69d68baad1ee117dac14f49cad9afbfb73cce14d48d28560c89b0b7345f205",
    "folderclosedd.svg": "3d53dd5faa7a4fcac2695013494b8ba5b2466d85c5b2e0959a2f8ce0f4d23ee3",
    "folderopen.svg": "54a824d5208f5b504b2d283899fe31e45918df7df9b8af104f95a2f47bd5230d",
    "folderopend.svg": "21337c5db15aaf20a567216c02e21225b36b8f86d15217018c84a13218e1f9a5",
    "minus.svg": "422b18aa23b98c22464d121c12bc52f870e6312db42cbf87e06f2036e85c9fa1",
    "minusd.svg": "25594bc92fcf5604e7f70f85607806057c12eb081f6738eacc815227a6da7f1b",
    "plus.svg": "d61742bec8a971f30ae95299e6563256662fe8e2bc68382833a959e063a10063",
    "plusd.svg": "85b5f198191092946af4ca07025e904eb8ade8930176626e8a6e88ac1bdb247c",
}
# Every http(s) URL in a bundled .js or .css file, with why it is harmless.
BUNDLE_URLS = {
    "http://www.w3.org/1998/Math/MathML": "namespace name, never fetched",
    "http://www.w3.org/1999/xhtml": "namespace name, never fetched",
    "http://www.w3.org/2000/svg": "namespace name in CSS icons and the bundle, never fetched",
    "https://fontawesome.com": "licence comment in the theme CSS",
    "https://fontawesome.com/license/free": "licence comment in the theme CSS",
    "https://unicode.org/emoji/charts/full-emoji-list.html": "comment in doxygen.css",
    "https://${e}/api/v4/projects/${encodeURIComponent(t": "repository widget (GitLab form): needs repo_url, "
    "which doc-config refuses; connect-src blocks it",
    "https://api.github.com/repos/${e}/${t}": "repository widget: needs repo_url (refused); connect-src blocks it",
    "https://api.github.com/users/${e}": "repository widget: needs repo_url (refused); connect-src blocks it",
    "https://cdn.jsdelivr.net/pyodide/v314.0.2/full/": "Pyodide loader for .pyodide blocks; script-src blocks it",
    "https://unpkg.com/ace-builds@1.44.0/src-noconflict/ace.js": "Ace loader for .pyodide blocks; script-src "
    "blocks it",
    "https://unpkg.com/glightbox@3/dist/css/glightbox.min.css": "lightbox loader; style-src-elem blocks it",
    "https://unpkg.com/glightbox@3/dist/js/glightbox.min.js": "lightbox loader; script-src blocks it",
    "https://unpkg.com/mermaid@12/dist/mermaid.min.js": "mermaid loader (no mermaid fence is configured); "
    "script-src blocks it",
    "https://unpkg.com/pyodide@314.0.2/pyodide.js": "Pyodide loader for .pyodide blocks; script-src blocks it",
    "https://unpkg.com/resize-observer-polyfill": "polyfill only for browsers without ResizeObserver; "
    "script-src blocks it",
}
_URL_SCAN = re.compile(r"https?://[^\s\"'`)<>,;\\]*")
LOCAL_PATHS = re.compile(r"/home/|/mnt/|/opt/|/tmp/|/root/|/var/lib/|(?<![A-Za-z])[A-Za-z]:[\\/][A-Za-z0-9_.]"
                         r"|\\\\[A-Za-z0-9_.-]{2,}\\|file://", re.I)


class Allowlist(NamedTuple):
    scripts: Tuple[str, ...]
    styles: Tuple[str, ...]


def read_allowlist(path: str = os.path.join(CI_DIR, "docs_csp_allowlist.txt")) -> Allowlist:
    """`script <text>` and `style <text>` lines; `#` lines are comments."""
    scripts, styles = [], []
    with open(path, "rb") as fh:
        data = fh.read().decode("utf-8")
    if "\r" in data:
        raise Failed([Finding(path, "csp-scripts", "the allowlist holds a carriage return")])
    for n, line in enumerate(data.split("\n"), 1):
        if not line or line.startswith("#"):
            continue
        kind, _, text = line.partition(" ")
        if kind == "script" and text:
            scripts.append(text)
        elif kind == "style" and text:
            styles.append(text)
        else:
            raise Failed([Finding(f"{path}:{n}", "csp-scripts", "not a `script <text>` or `style <text>` line")])
    return Allowlist(tuple(scripts), tuple(styles))


def _hash(text: str) -> str:
    return "'sha256-" + base64.b64encode(hashlib.sha256(text.encode()).digest()).decode() + "'"


def make_policy(allow: Allowlist, origin: str = SITE) -> str:
    scripts = " ".join(sorted(_hash(t) for t in allow.scripts))
    styles = " ".join(sorted(_hash(t) for t in allow.styles))
    return (f"default-src {origin}; script-src {origin} {scripts}; style-src {origin}; "
            f"style-src-elem {origin} {styles}; style-src-attr 'unsafe-inline'; img-src {origin} data:; "
            f"font-src {origin}; connect-src {origin}; worker-src {origin}; manifest-src {origin}; "
            f"frame-src 'none'; object-src 'none'; base-uri 'none'; form-action 'none'")


def check_policy(policy: str, origin: str = SITE) -> List[Finding]:
    out = []
    directives = {}
    for part in policy.split(";"):
        words = part.split()
        if words:
            directives[words[0]] = words[1:]
    for name, sources in directives.items():
        for s in sources:
            if name == "style-src-attr" and s == "'unsafe-inline'":
                continue
            if any(s == k or (k.endswith("-") and s.startswith(k)) for k in FORBIDDEN_KEYWORDS):
                out.append(Finding("policy", "csp-policy", f"{name} holds {s}"))
            elif not (s == origin or s in ("'none'", "data:") or re.fullmatch(r"'sha256-[A-Za-z0-9+/=]+'", s)):
                out.append(Finding("policy", "csp-policy", f"{name} holds the source {s}"))
        hashes = any(s.startswith("'sha256-") for s in sources)
        if hashes and "'unsafe-inline'" in sources:
            out.append(Finding("policy", "csp-policy", f"{name} mixes hashes and 'unsafe-inline'"))
    if directives.get("style-src-attr") != ["'unsafe-inline'"]:
        out.append(Finding("policy", "csp-policy", "style-src-attr must be exactly 'unsafe-inline'"))
    for name in ("default-src", "script-src", "style-src", "style-src-elem", "img-src", "font-src",
                 "connect-src", "worker-src", "manifest-src", "frame-src", "object-src", "base-uri",
                 "form-action"):
        if name not in directives:
            out.append(Finding("policy", "csp-policy", f"{name} is missing"))
    return out


def page_kind(rel: str, assembled: bool) -> str:
    parts = rel.split("/")
    if assembled and len(parts) == 1:
        return {"index.html": "root-index", "404.html": "root-404"}.get(parts[0], "guide")
    inner = parts[1:] if assembled else parts
    return "api" if inner and inner[0] == "api" else "guide"


def version_root(rel: str, assembled: bool) -> str:
    return rel.split("/")[0] + "/" if assembled and "/" in rel else ""


def meta(policy: str) -> bytes:
    return f'<meta http-equiv="Content-Security-Policy" content="{policy}">'.encode()


def _prefix(data: bytes, kind: str) -> Optional[int]:
    if kind == "api":
        return len(DOXYGEN_PREFIX) if data.startswith(DOXYGEN_PREFIX) else None
    if kind.startswith("root"):
        return len(ROOT_PREFIX) if data.startswith(ROOT_PREFIX) else None
    m = ZENSICAL_PREFIX.match(data)
    return m.end() if m else None


def _html_pages(root: str) -> List[str]:
    return [rel for rel in _files_under(root) if rel.endswith(".html")]


def inject(root: str, policy: str, assembled: bool) -> List[Finding]:
    """Strip doxygen's two folding-handler forms on its four index pages,
    then put the policy meta directly after each page's pinned prefix. The
    last write to any page."""
    out = []
    for rel in _html_pages(root):
        path = os.path.join(root, rel)
        with open(path, "rb") as fh:
            data = fh.read()
        kind = page_kind(rel, assembled)
        if EXISTING_POLICY.search(data):
            out.append(Finding(rel, "csp-prefix", "the page already holds a <meta http-equiv=\"Content-Security-Policy\">"))
            continue
        if kind == "api" and rel.split("/")[-1] in STRIP_PAGES:
            data = STRIP_HANDLERS.sub(b"", data)
        end = _prefix(data, kind)
        if end is None:
            out.append(Finding(rel, "csp-prefix", f"does not start with the {kind} page prefix"))
            continue
        with open(path, "wb") as fh:
            fh.write(data[:end] + meta(policy) + data[end:])
    return out


def site_file_findings(root: str, allow: Allowlist, assembled: bool,
                       secret_paths: Sequence[str] = ()) -> List[Finding]:
    """The stdlib site rules (names, file types, local paths, switch names,
    bundle URLs, the policy, the page prefix, icons, sitemaps, 404 pages)
    over the tree at root."""
    policy = make_policy(allow)
    # The build's own working directories, whatever their prefix, in every
    # file (.js and .css included), as text and resolved.
    needles = sorted({p.encode() for s in secret_paths for p in (s, os.path.realpath(s)) if len(p) > 1})
    out = check_policy(policy)
    files = []
    for dp, dns, fns in os.walk(root):
        for name in dns + fns:
            full = os.path.join(dp, name)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            if os.path.islink(full) or not (os.path.isdir(full) or os.path.isfile(full)):
                out.append(Finding(rel, "doc-symlinks", "a symlink or special file in the site"))
            elif os.path.isfile(full):
                files.append(rel)
    files.sort()
    out += name_findings(files)
    out += switch_findings(root, files)
    for rel in files:
        name = rel.split("/")[-1]
        vroot = version_root(rel, assembled)
        if name.startswith("."):
            out.append(Finding(rel, "doc-file-types", "a dotfile in the site"))
        elif not name.endswith(SUFFIXES) and rel != vroot + LICENSE_FILE:
            out.append(Finding(rel, "doc-file-types", "not an allowed site file type"))
        elif name.endswith(".js") and "api" in rel.split("/")[:-1]:
            out.append(Finding(rel, "doc-file-types", "a script under api/ (the API pages load none)"))
        with open(os.path.join(root, rel), "rb") as fh:
            data = fh.read()
        for secret in needles:
            if secret in data:
                out.append(Finding(rel, "doc-local-paths", "holds the build's own working path"))
                break
        if name.endswith((".html", ".json", ".xml", ".txt")):
            for m in LOCAL_PATHS.finditer(data.decode("utf-8", errors="replace")):
                out.append(Finding(rel, "doc-local-paths", f"local path {m.group(0)!r}"))
                break
        if name.endswith((".js", ".css")):
            for url in sorted(set(_URL_SCAN.findall(data.decode("utf-8", errors="replace")))):
                if url not in BUNDLE_URLS:
                    out.append(Finding(rel, "doc-bundle-urls", f"{url} is not on the reviewed list"))
        if name.endswith(".svg"):
            if DOXYGEN_SVG.get(name) != hashlib.sha256(data).hexdigest():
                out.append(Finding(rel, "csp-svg", "not one of doxygen 1.9.8's icons, byte for byte"))
        if name.endswith(".xml"):
            out += sitemap_findings(rel, data)
        if name == "404.html" and (not assembled or "/" in rel):
            out.append(Finding(rel, "csp-version-404", "a per-version 404 page (Pages serves only the root one)"))
        if name.endswith(".html"):
            kind = page_kind(rel, assembled)
            end = _prefix(data, kind)
            if end is None or not data[end:].startswith(meta(policy)) or len(HEAD_TAG.findall(data)) != 1:
                out.append(Finding(rel, "csp-prefix", "the bytes before the policy are not the pinned prefix, "
                                   "the policy is not the pinned one, or <head appears more than once"))
    return out


def check_site(root: str, allow: Allowlist, assembled: bool, work: str,
               secret_paths: Sequence[str] = (),
               tabs: Optional[Dict[str, Sequence[Tuple[str, str]]]] = None) -> List[Finding]:
    """Every site rule over the tree at root: the stdlib ones and
    the HTML helper. tabs: version root ("" in a build) -> the API tab row
    its pages must hold; an API page whose root is missing fails."""
    out = site_file_findings(root, allow, assembled, secret_paths)
    policy = make_policy(allow)
    files = [rel for rel in _files_under(root)]
    pages = [{"path": rel, "kind": page_kind(rel, assembled), "root": version_root(rel, assembled)}
             for rel in files if rel.endswith(".html")]
    payload = {"root": root, "pages": pages, "scripts": list(allow.scripts), "policy": policy, "origin": SITE,
               "bundle": BUNDLE, "config_keys": CONFIG_KEYS, "counts": HTTP_EQUIV_COUNT,
               "tabs": {k: [list(t) for t in v] for k, v in (tabs or {}).items()}}
    out += run_helper("docs_html_checks.py", payload, work)
    return out


def sitemap_findings(rel: str, data: bytes) -> List[Finding]:
    head = b'<?xml version="1.0" encoding="UTF-8"?>'
    if not data.startswith(head) or data.count(b"<?") != 1 or b"<!" in data:
        return [Finding(rel, "csp-sitemap", "an .xml must start with the one <?xml ...?> and hold no other <? "
                        "or any <!")]
    ns = "{http://www.sitemaps.org/schemas/sitemap/0.9}"
    try:
        root = ET.fromstring(data)
    except ET.ParseError as e:
        return [Finding(rel, "csp-sitemap", f"not XML ({e})")]
    allowed = {ns + t for t in ("urlset", "url", "loc", "lastmod", "changefreq", "priority")}
    bad = sorted({el.tag for el in root.iter() if el.tag not in allowed})
    if root.tag != ns + "urlset" or bad:
        return [Finding(rel, "csp-sitemap", f"not a plain sitemap (elements {bad or [root.tag]})")]
    return []


# --- one version's build ---------------------------------------------------------

class Tools(NamedTuple):
    doxygen: Optional[str] = None


# What doxygen 1.9.8 writes into the HTML output and the API pages no longer
# load (the header names no script; menudata.js feeds the dynamic menu).
DOXYGEN_JS = ("jquery.js", "dynsections.js", "menudata.js")


def build_version(repo: str, rev: str, version: str, work: str, gate: bool, site_url: Optional[str],
                  templates: Dict[str, bytes],
                  wait_tools: Tools = Tools()) -> Tuple[str, List[str], List[Tuple[str, str]]]:
    """Stage rev's inputs, judge them, run doxygen (six views and the gates
    when gate, else the published view with warnings not fatal) with the
    linted templates (HEAD's, whatever rev is) and rev's own nav as the tab
    row, Zensical, the API link check; returns (built site directory,
    headers, the API tab row)."""
    stage = os.path.join(work, "stage")
    modes, f = tracked(repo, rev)
    f += stage_rev(repo, rev, stage)
    _stop(f)
    doxyfile, doc, f = check_inputs(stage, modes, gate=gate)
    _stop(f)
    tabs, why = nav_tabs(doc["project"].get("nav", []))
    _stop([Finding("zensical.toml", "doc-config", w) for w in why])
    f = check_guides(stage, work)
    _stop(f)
    headers = sorted(p for p in modes if p.startswith("include/blfx/") and p.endswith((".h", ".hpp")))
    values, _ = parse_doxyfile(doxyfile)
    if gate:
        f = gate_options(values) + check_headers(stage, gate=True)
        _stop([x for x in f if x.rule.startswith("gate-")])
    else:
        # An old tag is not judged again for warnings, but its Doxyfile may
        # not publish anything else (internal sections, other inputs).
        _stop(gate_options(values, content_only=True))
    if site_url is not None:
        toml_path = os.path.join(stage, "zensical.toml")
        text = _read_text(toml_path)
        new, k = SITE_URL_LINE.subn(f'site_url = "{site_url}"', text)
        before, after = tomllib.loads(text), tomllib.loads(new) if k == 1 else None
        if after is None or {**before["project"], "site_url": None} != {**after["project"], "site_url": None} \
                or after["project"].get("site_url") != site_url:
            raise Failed([Finding("zensical.toml", "doc-config", "site_url could not be set for the version")])
        with open(toml_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(new)
    # The templates go into the stage (doxygen's read-only bind), the header
    # with this version's tab row in place of its marker line; style/ is
    # not a staged input name, so no tracked file can sit there.
    style = os.path.join(stage, "style")
    os.makedirs(style)
    rendered = {**templates, "header.html": templates["header.html"].replace(
        f"\n{TABS_MARKER}\n".encode(), f"\n{render_tabs(tabs)}\n".encode(), 1)}
    for name in TEMPLATES:
        with open(os.path.join(style, name), "wb") as fh:
            fh.write(rendered[name])
    views = os.path.join(work, "views")
    api = os.path.join(stage, "docs", "api")
    for name, macros in (VIEWS if gate else VIEWS[:1]):
        published = name == VIEWS[0][0]
        outdir = os.path.join(views, name)
        rc, _ = run_view(stage, doxyfile, name, macros, outdir, version,
                         html_dir=os.path.join(outdir, "html") if published else None,
                         extra=() if gate else ("WARN_AS_ERROR = NO",), doxygen=wait_tools.doxygen,
                         style=style if published else None)
        if rc != 0:
            raise Failed([Finding(f"view {name}", "doxygen", f"exit {rc} (warnings printed above)")])
        if published:
            copy_tool_output(os.path.join(outdir, "html"), api)
            for js in DOXYGEN_JS:
                if os.path.isfile(os.path.join(api, js)):
                    os.unlink(os.path.join(api, js))
    if gate:
        xml = os.path.join(views, VIEWS[0][0], "xml")
        _stop(gate_file_set(xml, headers) + render_check(stage, xml, headers))
    probe_sandbox(work)
    # Zensical sees the stage read-only and writes only site/ (fresh, so
    # --clean is not needed: it would remove the mount points); its .cache is
    # a private tmpfs.
    site = os.path.join(stage, "site")
    os.makedirs(site)
    os.makedirs(os.path.join(stage, ".cache"))
    p = sandbox.run([VENV_PY, "-I", "-m", "zensical", "build", "-f", "zensical.toml", "--strict"], stage,
                    tool_env("/tmp"), ro=[stage], rw=[site], tmp=[os.path.join(stage, ".cache")], unshare=UNSHARE,
                    capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=900)
    if p.returncode != 0:
        print((p.stdout + p.stderr).rstrip(), file=sys.stderr)
        raise Failed([Finding("zensical.toml", "zensical", f"zensical build --strict exit {p.returncode}")])
    for dp, _, fns in os.walk(site):
        if "404.html" in fns:
            os.unlink(os.path.join(dp, "404.html"))
    return site, headers, tabs


# --- build -------------------------------------------------------------------------

def _fresh(out: str) -> str:
    if os.path.exists(out) or os.path.islink(out):
        raise Failed([Finding(out, "usage", "--out must not exist")])
    parent = os.path.dirname(os.path.abspath(out))
    os.makedirs(parent, exist_ok=True)
    # Resolved once: every path handed to the sandbox and checked in the site
    # is then the one the kernel mounts.
    return os.path.realpath(tempfile.mkdtemp(prefix=".docs-work-", dir=parent))


def pack(site: str, tar_path: str) -> None:
    with tarfile.open(tar_path, "w", format=tarfile.PAX_FORMAT) as tf:
        for rel in _files_under(site):
            info = tf.gettarinfo(os.path.join(site, rel), arcname=rel)
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            info.mtime = 0
            with open(os.path.join(site, rel), "rb") as fh:
                tf.addfile(info, fh)


def cmd_build(repo: str, out: str, pack_to: Optional[str], tools: Tools = Tools()) -> None:
    templates = head_templates(repo)
    work = _fresh(out)
    try:
        version = project_version.read_version(git(repo, "show", "HEAD:CMakeLists.txt").stdout)
        site, _, tabs = build_version(repo, "HEAD", version, os.path.join(work, "head"), gate=True, site_url=SITE,
                                      templates=templates, wait_tools=tools)
        allow = read_allowlist()
        _stop(inject(site, make_policy(allow), assembled=False))
        _stop(check_site(site, allow, assembled=False, work=work, secret_paths=[work], tabs={"": tabs}))
        if pack_to:
            pack(site, pack_to)
        shutil.move(site, out)
    finally:
        shutil.rmtree(work, ignore_errors=True)


# --- assemble ------------------------------------------------------------------------

def parse_release_pages(text: str) -> List[dict]:
    """`gh api --paginate` output: one or more JSON arrays, back to back
    (one per page, or one merged array); anything else fails."""
    dec = json.JSONDecoder()
    i, out, arrays = 0, [], 0
    while True:
        while i < len(text) and text[i] in " \t\r\n":
            i += 1
        if i == len(text):
            break
        try:
            value, i = dec.raw_decode(text, i)
        except json.JSONDecodeError as e:
            raise Failed([Finding("releases", "releases", f"the releases list is not JSON arrays ({e})")])
        if not isinstance(value, list) or not all(isinstance(r, dict) for r in value):
            raise Failed([Finding("releases", "releases", "the releases list is not arrays of objects")])
        out += value
        arrays += 1
    if not arrays:
        raise Failed([Finding("releases", "releases", "the releases list is empty output")])
    return out


def read_releases(repo_name: str, gh: str = GH) -> List[dict]:
    if not REPO.fullmatch(repo_name):
        raise Failed([Finding("GITHUB_REPOSITORY", "releases", "the repository name is not known")])
    env = {"PATH": "/usr/bin:/bin", "HOME": tempfile.mkdtemp(), "GH_PROMPT_DISABLED": "1", "NO_COLOR": "1"}
    if os.environ.get("GH_TOKEN"):
        env["GH_TOKEN"] = os.environ["GH_TOKEN"]
    p = subprocess.run([gh, "api", "--paginate", f"repos/{repo_name}/releases?per_page=100"], capture_output=True,
                       text=True, env=env, stdin=subprocess.DEVNULL, timeout=300)
    shutil.rmtree(env["HOME"], ignore_errors=True)
    if p.returncode != 0:
        raise Failed([Finding("releases", "releases", f"gh api exit {p.returncode}: {p.stderr.strip()[:300]}")])
    return parse_release_pages(p.stdout)


def published(r: dict) -> bool:
    """A published release: neither a draft nor a prerelease (each field
    must be present and false)."""
    return r.get("draft") is False and r.get("prerelease") is False


def published_minors(releases: List[dict]) -> Dict[Tuple[int, int], Tuple[int, str]]:
    """(X, Y) -> (highest Z, tag) of the published vX.Y.Z releases."""
    out: Dict[Tuple[int, int], Tuple[int, str]] = {}
    for r in releases:
        tag = r.get("tag_name")
        if not published(r) or not isinstance(tag, str):
            continue
        m = TAG.fullmatch(tag)
        if not m:
            continue
        x, y, z = map(int, m.groups())
        if (x, y) not in out or out[(x, y)][0] < z:
            out[(x, y)] = (z, tag)
    return out


def root_pages() -> Dict[str, str]:
    latest = SITE + "latest/"
    index = (ROOT_PREFIX.decode() + '\n<meta charset="utf-8">\n'
             '<meta http-equiv="refresh" content="0; url=latest/">\n'
             f'<link rel="canonical" href="{latest}">\n<title>blfx documentation</title>\n</head>\n<body>\n'
             '<p><a href="latest/">blfx documentation (latest)</a></p>\n</body>\n</html>\n')
    notfound = (ROOT_PREFIX.decode() + '\n<meta charset="utf-8">\n<title>Page not found - blfx</title>\n</head>\n'
                f'<body>\n<p>This page does not exist. The documentation is at <a href="{latest}">{latest}</a>.'
                '</p>\n</body>\n</html>\n')
    return {"index.html": index, "404.html": notfound}


def cmd_assemble(repo: str, out: str, check: bool, require_tag: Optional[str], with_head: bool,
                 gh: str = GH, wait: float = 10.0, tools: Tools = Tools()) -> None:
    if require_tag is not None and not TAG.fullmatch(require_tag):
        raise Failed([Finding(require_tag, "usage", "--require-tag must be vX.Y.Z")])
    repo_name = os.environ.get("GITHUB_REPOSITORY", "")
    releases = read_releases(repo_name, gh)
    for _ in range(3):
        if require_tag is None or require_tag in {t for _, t in published_minors(releases).values()} \
                or any(r.get("tag_name") == require_tag and published(r) for r in releases):
            break
        time.sleep(wait)
        releases = read_releases(repo_name, gh)
    if require_tag is not None and not any(r.get("tag_name") == require_tag and published(r)
                                           for r in releases):
        raise Failed([Finding(require_tag, "releases", "the release is not in the published list")])
    minors = published_minors(releases)
    templates = head_templates(repo)
    work = _fresh(out)
    target = os.path.join(work, "site")
    os.makedirs(target)
    try:
        built: List[Tuple[int, int]] = []
        tab_rows: Dict[str, List[Tuple[str, str]]] = {}       # version root -> its API tab row
        for (x, y) in sorted(minors):
            z, tag = minors[(x, y)]
            ok = git(repo, "merge-base", "--is-ancestor", f"refs/tags/{tag}^{{commit}}", "refs/remotes/origin/main")
            if ok.returncode != 0:
                raise Failed([Finding(tag, "releases", "the tag's commit is not on main (or is missing)")])
            has_toml = git(repo, "cat-file", "-e", f"refs/tags/{tag}:zensical.toml").returncode == 0
            if not has_toml:
                if (x, y) < FIRST_DOCS_MINOR:
                    print(f"docs_build: {tag}: no zensical.toml (before the first docs minor), skipped")
                    continue
                raise Failed([Finding(tag, "releases", "a minor at or after the first docs minor without "
                                      "zensical.toml")])
            minor = f"{x}.{y}"
            site, _, tab_rows[minor + "/"] = build_version(
                repo, f"refs/tags/{tag}", f"{x}.{y}.{z}", os.path.join(work, minor), gate=False,
                site_url=f"{SITE}{minor}/", templates=templates, wait_tools=tools)
            shutil.move(site, os.path.join(target, minor))
            shutil.rmtree(os.path.join(work, minor), ignore_errors=True)
            built.append((x, y))
        if with_head:
            version = project_version.read_version(git(repo, "show", "HEAD:CMakeLists.txt").stdout)
            site, _, tab_rows["main/"] = build_version(repo, "HEAD", version, os.path.join(work, "main"), gate=False,
                                                       site_url=f"{SITE}main/", templates=templates,
                                                       wait_tools=tools)
            shutil.move(site, os.path.join(target, "main"))
        if built:
            newest = f"{built[-1][0]}.{built[-1][1]}"
            entries = [{"version": f"{x}.{y}", "title": f"{x}.{y}", "aliases": ["latest"] if (x, y) == built[-1]
                        else []} for (x, y) in reversed(built)]
            with open(os.path.join(target, "versions.json"), "w", encoding="utf-8") as fh:
                fh.write(json.dumps(entries) + "\n")
            _copy_files(os.path.join(target, newest), os.path.join(target, "latest"))
            tab_rows["latest/"] = tab_rows[newest + "/"]
            for name, text in root_pages().items():
                with open(os.path.join(target, name), "w", encoding="utf-8", newline="\n") as fh:
                    fh.write(text)
        elif not check:
            raise Failed([Finding("releases", "releases", "nothing to deploy: no published minor with docs")])
        else:
            print("docs_build: no published minor with docs yet; nothing to assemble")
        allow = read_allowlist()
        _stop(inject(target, make_policy(allow), assembled=True))
        _stop(check_site(target, allow, assembled=True, work=work, secret_paths=[work], tabs=tab_rows))
        if not check:
            shutil.move(target, out)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def _copy_files(src: str, dst: str) -> None:
    for rel in _files_under(src):
        os.makedirs(os.path.dirname(os.path.join(dst, rel)), exist_ok=True)
        shutil.copyfile(os.path.join(src, rel), os.path.join(dst, rel))


# --- main ----------------------------------------------------------------------------

def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(prog="docs_build.py", add_help=True)
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--out", required=True)
    b.add_argument("--pack")
    a = sub.add_parser("assemble")
    a.add_argument("--out", required=True)
    a.add_argument("--check", action="store_true")
    a.add_argument("--require-tag")
    a.add_argument("--with-head", choices=["main"])
    try:
        args = ap.parse_args(sys.argv[1:] if argv is None else argv)
    except SystemExit as e:
        return 2 if e.code else 0
    repo = os.getcwd()
    try:
        if args.cmd == "build":
            cmd_build(repo, args.out, args.pack)
        else:
            cmd_assemble(repo, args.out, args.check, args.require_tag, args.with_head == "main")
    except Failed as e:
        for f in e.findings:
            print(f)
        return 1
    print(f"docs_build: {args.cmd} passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
