#!/usr/bin/env python3
"""Repository rules for GitHub Actions workflows (stdlib, plus PyYAML for L11).

The workflows run on self-hosted runners on the owner's machine, so these
rules guard what actionlint does not:

L0  (shape) every job and every step is a block mapping, so no rule is
    bypassed by a flow mapping such as `- {run: ...}`; no NEL, LS or PS
    character, which GitHub's parser reads as a line break; and every
    mapping line is a plain or quoted key without escapes (an explicit
    `? run` key, or a quoted key spelled with a YAML escape, would name a
    key no rule sees);
L1  the triggers pull_request_target, workflow_run and issue_comment are
    forbidden anywhere (they run trusted code on untrusted input);
L2  every `uses:` is a local path (./...) or pinned to a full 40-hex commit;
L3  no `${{` anywhere in a `run:` value: expressions reach scripts only
    through `env:` (script injection); nor a YAML escape spelling `$` or
    `{` (x24, u0024, U00000024, x7b, ... after a backslash), nor an escaped
    line break inside a double-quoted run value, nor a run value that is an
    alias or a quoted scalar running past its first line (a loader does not
    check the indentation of a quoted scalar's continuation lines). Lines
    break only at LF, CRLF and CR (YAML 1.2 5.4). A run value is the text after `run:` on its line plus every
    following line indented deeper than the key (blank lines included), so
    block scalars and multi-line plain or quoted scalars are covered alike.
    Every `shell:` value (a step's or defaults.run's) is held to the same
    checks: GitHub expands expressions there too;
L4 outside release.yml / release-build.yml every `runs-on` names the literal
    label Linux or Windows and holds no expression; a label-JSON `*_labels`
    input passed to release-build.yml contains "Linux" resp. "Windows".
    Release runner registrations carry no OS label, so such a job can never
    land on them;
L5  ensure_vcpkg (the CI vcpkg provisioning) never appears in release.yml,
    release-build.yml or in a job that calls release-build.yml (release
    archives are built without vcpkg);
L6  `secrets: inherit` is refused;
L7  every actions/checkout step (any letter case) sets
    `persist-credentials: false`;
L8  in a job that can run on Windows every `run:` step names its shell, and
    the shell is tied to its OS: `bash` only under an `if:` that implies
    runner.os == 'Linux' (on Windows `bash` may resolve to WSL's launcher),
    `pwsh`/`cmd` only in a literal Windows-only job or under an `if:` that
    implies runner.os == 'Windows'. A job whose runs-on holds an
    expression counts as able to run on Windows. One exception: a step
    whose whole run: is `exit 1` under exactly `if: runner.os != '<OS>'`
    (a job's guard against landing on the wrong OS) may use bash or pwsh,
    since on the wrong OS it must fail whatever the shell resolves to;
L9  the switches and paths of the optional oracle test and of the local
    real-log check (BLFX_ORACLE_TESTS, BLFX_ORACLE_LIBRARY,
    BLFX_REALFILE_TESTS, BLFX_REALFILE_DIR) appear nowhere in a workflow
    file, comments included, in any letter case: neither ever runs in CI;
L10 no `run:` value fetches anything by URL: the words curl, wget,
    Invoke-WebRequest, iwr, Invoke-RestMethod, irm and Start-BitsTransfer
    (whole words, any letter case) and `git ... clone` are refused. The
    only network inputs are pinned actions, submodules, vcpkg through
    ci/ensure_vcpkg.py, the hash-pinned Python build tools and headers of
    ci/python_build.py, and the read-only list of published releases that
    ci/docs_build.py reads through gh;
L12 the required check ci-ok. A ci-ok job is any job whose id folds to
    ci-ok or whose `name:` (GitHub reports a job under its name) folds to
    ci-ok or holds an expression that may evaluate to it. Only ci.yml may
    hold one, and at most one (the linter reads one file at a time, so this
    is how "one across all workflow files" is kept): another job answering
    the check could pass it while the real one fails. A ci-ok job has no
    `name:` other than ci-ok; its `if:` is exactly always() or
    `always() && (<same-repository guard>)` (inside `${{ }}` or not, runs
    of whitespace as one space): any other condition can skip it, and a
    skipped required check counts as passed. Its `needs` lists every other
    job of the file except build-x86, and never build-x86 (allowed to
    fail): a job ci-ok does not need never blocks a merge. Job ids and keys
    compare case-folded (fail closed, as the parsed layer folds keys).
    Neither ci-ok nor a job it needs, nor any of their steps, sets
    `continue-on-error` (any value, an expression included): a job or
    step allowed to fail would count as a success in ci-ok's needs.
    No step of ci-ok has an `if:` key (any value: a skipped step passes);
    exactly one of its steps has `id: check`, and that step's env holds
    `RESULTS` whose value, runs of whitespace as one space, is exactly
    `${{ toJSON(needs) }}`; neither the ci-ok job's env nor the workflow's
    defines RESULTS (case-folded), and either must be a mapping if
    present. Exactly one step of ci-ok has `id: release-hold` (the release
    hold: on a release-please branch it fails while the repository has a
    release-hold label); it holds only name, id, shell, env and run, its
    shell is bash, its run is exactly `/usr/bin/python3 -I ci/release_hold.py`, and
    its env is exactly HEAD_REF, REF_NAME, REPOSITORY and GH_TOKEN with
    their pinned expressions (names as written in the line layer, folded
    in the parsed one). ci-ok's steps are exactly the check, a checkout
    and the release hold, in that order; the checkout holds only name,
    uses and with, and with is exactly persist-credentials: false and
    submodules: false (no ref, repository or path). What the steps inherit
    is pinned too: the ci-ok job holds only name, needs, if, runs-on,
    timeout-minutes, permissions, env and steps (no defaults, container,
    ...); neither its env nor the workflow's defines any name (the
    allow-list is empty: BASH_ENV, ENV, PATH, GH_*, *_PROXY would change
    what the steps run); the workflow's defaults hold at most run.shell,
    and only bash. The check step holds only name, id, env and run, its
    env only RESULTS, and its run is exactly CI_OK_CHECK_RUN (lines with
    trailing whitespace dropped); no ci-ok run names GITHUB_ENV,
    GITHUB_PATH or GITHUB_OUTPUT (a command-file write would reach the
    hold step); every actions/checkout of the file pins one commit. The
    other required check, every job of pr-title.yml (or
    .yaml), has no `if:` other than the same-repository guard (an absent
    one is allowed: it never skips the job), and neither it nor any of its
    steps sets `continue-on-error`, and none of its steps has an `if:`;
L13 nothing publishes fuzz data: no upload-artifact, upload-pages-artifact,
    actions/cache or cache/save step, and no gh release upload / gist / api
    run, in a job that mentions fuzz (any string or key of it), or whose
    path, name or key mentions fuzz, crash or corpus, or that names the
    runner's temp directory itself or a glob in its first component; keys
    are compared case-folded;
L14 in a job that mentions fuzz (other than in `needs` and `runs-on`)
    exactly one step has the id `fuzz` (compared case-folded) and runs
    exactly the file's fuzz command (`exec bash ci/run_fuzz.sh`; in
    nightly-fuzz.yml `exec python3 -I ci/nightly_fuzz.py`, in
    fuzz-minimise.yml `exec python3 -I ci/fuzz_minimise.py`; those two file
    names in any letter case and with .yml or .yaml), no other step runs a
    fuzz target (a command word that is a path through a bin/ directory
    ending in fuzz* or in a variable; in the two nightly files in every
    job, the scan job included), and neither the job nor any of its steps
    uses a local (./) workflow or action: a fuzzer's output (crash input,
    report, stack) would reach the public job log;
L15 the nightly fuzz and weekly minimise workflows (nightly-fuzz.yml,
    fuzz-minimise.yml, spelled as in L14) are pinned whole (NIGHTLY_FILES:
    every key but comments and the checkout's commit: the triggers, no
    run-name, concurrency, permissions, defaults, the job set, each job's
    keys, each step's name, id, if, env and run); besides, with their own
    messages: a job `gate` whose steps are exactly a checkout and the
    environment tripwire (`python3 -I ci/env_tripwire.py`), and every
    other job reaches gate through its needs; every job's runs-on names the
    fuzz runner label blfx-fuzz (one shared corpus); every job has a
    literal timeout-minutes, and the job holding the fuzz step exactly the
    file's (240 for the nightly, 120 for the minimisation, the only time
    limit there); no job has a strategy (a matrix value names a job in the
    log) or continue-on-error (on the job or a step), and no job id, job
    name, step name or step id holds a fuzz target name (fuzz_ and a word
    character, any letter case) or an expression. In any other file no job
    runs on the blfx-fuzz label;
L16 no xtrace in a job that mentions fuzz (other than in `needs` and
    `runs-on`), or in any job of the two nightly files: no run value or
    shell value (the step's, the job's or the workflow's default) has a
    `set` with an option word holding x, a shell (bash, sh, ...) with an
    option word holding x before its script (long options and -o/+o values
    skipped), the word xtrace (set -o xtrace, shopt -os xtrace) or one of
    SHELLOPTS, BASHOPTS, BASH_ENV, ENV; and no env (the workflow's, the
    job's, a step's) sets one of those: a traced command line would put
    paths and names in the public log;
L17 the documentation site reaches GitHub Pages from release.yml only:
    actions/upload-pages-artifact is used only by its job docs-assemble,
    actions/configure-pages and actions/deploy-pages only by its job
    docs-deploy (as a step or a called workflow, compared case-folded);
    docs-deploy has exactly the environment github-pages (a scalar, or a
    block mapping with that name), permissions exactly pages: write and
    id-token: write, runs-on exactly the release Linux labels, calls no
    workflow, and its steps are only the wrong-OS guard and those two
    actions (no checkout, no other run:), each with only its few keys
    (name, if, shell, run; name, id, if, uses); docs-deploy and attach hold
    only their listed job keys (no env, container, services, defaults,
    continue-on-error), attach's steps set only GH_TOKEN, GH_REPO and TAG
    in env and no continue-on-error, docs-assemble and docs-deploy no
    continue-on-error, and release.yml has no workflow-level env or
    defaults; no other job of any file, and no
    workflow-level permissions, may grant pages write, and id-token write
    only release.yml's attach and docs-deploy (write-all, or any scalar
    permissions but read-all and {}, counts as granting both).

L11 (parsed) the second layer: PyYAML loads the file (a safe loader typed
    by YAML 1.2's core schema, as GitHub's parser types plain scalars;
    anchors, aliases, explicit tags, merge keys, duplicate keys (case-folded)
    and non-string keys refused; a parse error is a finding), and on the
    decoded document: L3 and L10 on every `run` string anywhere (the mapping
    `defaults.run` excepted), L3 on every `shell` string anywhere, L2 on
    every `uses` string anywhere, L6 on every
    `secrets` value, L1 and L9 on every decoded key and string, L5 on the
    decoded strings of a release file or of a job calling release-build.yml,
    a step's every run/uses value (and a step's shell) must be a string, and
    L4, L7, L8, L12, L13, L14, L15, L16 and L17 as above. Without PyYAML it is a finding when
    GITHUB_ACTIONS=true, else skipped with one notice. The line rules above
    stay as the first layer.

Usage: lint_workflows.py <workflows dir or file>...
Exit 0 when clean, 1 with one `file:line: rule: text` line per finding,
2 on a usage error.
"""

from __future__ import annotations

import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterator, List, Optional, Tuple, Union

# --------------------------------------------------------------------------
# A small YAML-subset reader: block mappings and sequences, block scalars,
# multi-line plain/quoted scalars, flow sequences kept as text. Enough for
# workflow files; anything it cannot place is kept as text, never dropped.
# --------------------------------------------------------------------------


class Scalar(str):
    line: int = 0
    raw: str = ""
    tag: str = ""        # the resolved YAML type, set by the parsed layer only


class Map(dict):
    line: int = 0

    def __init__(self) -> None:
        super().__init__()
        self.key_lines: dict = {}


class Seq(list):
    line: int = 0


Node = Union[Scalar, Map, Seq, None]


@dataclass
class _Line:
    no: int          # 1-based line number in the file
    indent: int      # column of the first content character
    text: str        # content without the indentation
    raw: str         # the full line without its line break


def _split_lines(text: str) -> List[_Line]:
    # Only LF, CRLF and CR break a YAML line (YAML 1.2 5.4). str.splitlines
    # also breaks at a form feed, vertical tab, NEL, LS, PS, ...: a `${{`
    # after one would land on a "line" outside the run value and pass L3.
    out = []
    lines = re.split(r"\r\n|\r|\n", text)
    if lines and lines[-1] == "":
        lines.pop()
    for i, raw in enumerate(lines, start=1):
        stripped = raw.lstrip(" ")
        out.append(_Line(i, len(raw) - len(stripped), stripped, raw))
    return out


def _is_blank_or_comment(ln: _Line) -> bool:
    return ln.text.strip() == "" or ln.text.startswith("#")


def _strip_comment(value: str) -> str:
    """Drop a trailing ` # comment` outside quotes."""
    quote = None
    i = 0
    while i < len(value):
        c = value[i]
        if quote:
            if c == quote:
                if quote == "'" and i + 1 < len(value) and value[i + 1] == "'":
                    i += 2
                    continue
                quote = None
            elif c == "\\" and quote == '"':
                i += 2
                continue
        else:
            if c in "'\"" and (i == 0 or value[i - 1] in " [,{:"):
                quote = c
            elif c == "#" and (i == 0 or value[i - 1] in " \t"):
                return value[:i].rstrip()
        i += 1
    return value.rstrip()


def _unquote(value: str) -> str:
    v = value.strip()
    if len(v) >= 2 and v[0] == v[-1] and v[0] in "'\"":
        inner = v[1:-1]
        return inner.replace("''", "'") if v[0] == "'" else inner
    return v


_KEY_RE = re.compile(r"""^(?P<key>"[^"]*"|'[^']*'|[^\s'"#][^:#]*?)\s*:(?:\s+(?P<rest>.*)|$)""")


class _Reader:
    def __init__(self, text: str) -> None:
        self.lines = _split_lines(text)
        self.i = 0
        # Line numbers of mapping lines this reader could not read as a key
        # (an explicit `? key` / `: value` pair, a key written with a YAML
        # escape): a loader reads a key there that no rule would see.
        self.unread: List[int] = []

    def _next_sig(self, i: int) -> int:
        while i < len(self.lines) and _is_blank_or_comment(self.lines[i]):
            i += 1
        return i

    def _deeper_extent(self, start: int, indent: int) -> int:
        """Index after the last line belonging to a value whose key sits at
        `indent`: every following line indented deeper, blank lines
        included (trailing blank lines are not part of it)."""
        j = start
        last = start
        while j < len(self.lines):
            ln = self.lines[j]
            if ln.text.strip() == "":
                j += 1
                continue
            if ln.indent > indent:
                j += 1
                last = j
                continue
            break
        return last

    def parse(self) -> Node:
        i = self._next_sig(0)
        if i >= len(self.lines):
            return None
        node, _ = self._block(i, self.lines[i].indent)
        return node

    def _block(self, i: int, indent: int) -> Tuple[Node, int]:
        ln = self.lines[i]
        if ln.text == "-" or ln.text.startswith("- "):
            return self._seq(i, indent)
        return self._map(i, indent)

    def _value(self, i: int, key_indent: int, rest: str, line_no: int) -> Tuple[Node, int]:
        """Value of a key (or a sequence item) whose text after the
        indicator is `rest`; continuation lines are those deeper than
        key_indent."""
        rest_nc = _strip_comment(rest)
        end = self._deeper_extent(i + 1, key_indent)
        if rest_nc.startswith(("|", ">")):
            body = self.lines[i + 1:end]
            content = [b for b in body if b.text.strip() != ""]
            if content:
                ind = min(b.indent for b in content)
                m = re.search(r"[1-9]", rest_nc)
                if m:
                    ind = key_indent + int(m.group(0))
                while body and body[-1].text.strip() == "":
                    body = body[:-1]
                text = "\n".join(b.raw[ind:] if len(b.raw) >= ind else "" for b in body)
                if "-" not in rest_nc[1:]:   # clip (default) or keep: end with one newline
                    text += "\n"
            else:
                text = ""
            s = Scalar(text)
            s.line = line_no
            s.raw = "\n".join([rest] + [b.raw for b in self.lines[i + 1:end]])
            return s, end
        if rest_nc == "":
            j = self._next_sig(i + 1)
            if j < len(self.lines):
                nxt = self.lines[j]
                if nxt.indent > key_indent:
                    return self._block(j, nxt.indent)
                if nxt.indent == key_indent and (nxt.text == "-" or nxt.text.startswith("- ")):
                    return self._seq(j, key_indent)
            return None, i + 1
        parts = [rest_nc] + [_strip_comment(b.text) if b.text.strip() else "" for b in self.lines[i + 1:end]]
        joined = " ".join(p for p in parts if p != "")
        s = Scalar(_unquote(joined) if not joined.startswith(("[", "{")) else joined)
        s.line = line_no
        s.raw = "\n".join([rest] + [b.raw for b in self.lines[i + 1:end]])
        return s, end

    def _map(self, i: int, indent: int) -> Tuple[Map, int]:
        m = Map()
        m.line = self.lines[i].no
        while True:
            i = self._next_sig(i)
            if i >= len(self.lines):
                break
            ln = self.lines[i]
            if ln.indent != indent or ln.text == "-" or ln.text.startswith("- "):
                break
            km = _KEY_RE.match(ln.text)
            if not km:
                self.unread.append(ln.no)
                i += 1
                continue
            if km.group("key").startswith('"') and "\\" in km.group("key"):
                self.unread.append(ln.no)
            key = _unquote(km.group("key"))
            rest = km.group("rest") or ""
            val, i = self._value(i, indent, rest, ln.no)
            m[key] = val
            m.key_lines[key] = ln.no
        return m, i

    def _seq(self, i: int, indent: int) -> Tuple[Seq, int]:
        s = Seq()
        s.line = self.lines[i].no
        while True:
            i = self._next_sig(i)
            if i >= len(self.lines):
                break
            ln = self.lines[i]
            if ln.indent != indent or not (ln.text == "-" or ln.text.startswith("- ")):
                break
            item = ln.text[1:].lstrip(" ")
            col = indent + (len(ln.text) - len(item))
            if item == "" or item.startswith("#"):
                val, i = self._value(i, indent, "", ln.no)
            elif _KEY_RE.match(item) and not item.startswith(("'", '"', "[", "{")) or (
                    item[:1] in "'\"" and _KEY_RE.match(item)):
                # "- key: value": a mapping whose keys sit at `col`.
                self.lines[i] = _Line(ln.no, col, item, ln.raw)
                val, i = self._map(i, col)
            else:
                val, i = self._value(i, indent, item, ln.no)
            s.append(val)
        return s, i


def parse_yaml(text: str) -> Node:
    return _Reader(text).parse()


def parse_yaml_unread(text: str) -> Tuple[Node, List[int]]:
    """The parsed document and the mapping lines the reader could not read
    as a key (see _Reader.unread)."""
    r = _Reader(text)
    return r.parse(), r.unread


# --------------------------------------------------------------------------
# Workflow helpers
# --------------------------------------------------------------------------


@dataclass
class RunBlock:
    job: str
    step_id: Optional[str]
    step_name: Optional[str]
    shell: Optional[str]
    script: str
    line: int


def _jobs(doc: Node) -> List[Tuple[str, Map]]:
    if not isinstance(doc, Map):
        return []
    jobs = doc.get("jobs")
    if not isinstance(jobs, Map):
        return []
    return [(k, v) for k, v in jobs.items() if isinstance(v, Map)]


def _steps(job: Map) -> List[Map]:
    steps = job.get("steps")
    if not isinstance(steps, Seq):
        return []
    return [s for s in steps if isinstance(s, Map)]


def run_blocks(path: Union[str, Path]) -> List[RunBlock]:
    """Every `run:` step of a workflow file, with its job id, step id, shell
    (the step's own, else the job's or the workflow's default) and script."""
    text = Path(path).read_text(encoding="utf-8")
    doc = parse_yaml(text)
    wf_shell = _default_shell(doc)
    out = []
    for job_id, job in _jobs(doc):
        job_shell = _default_shell(job) or wf_shell
        for step in _steps(job):
            if "run" in step and isinstance(step["run"], Scalar):
                shell = step.get("shell")
                out.append(RunBlock(job_id, _s(step.get("id")), _s(step.get("name")),
                                    _s(shell) or job_shell, str(step["run"]),
                                    step.key_lines.get("run", 0)))
    return out


def _s(v: Node) -> Optional[str]:
    return str(v) if isinstance(v, Scalar) else None


def _default_shell(node: Node) -> Optional[str]:
    if isinstance(node, Map):
        d = node.get("defaults")
        if isinstance(d, Map) and isinstance(d.get("run"), Map):
            return _s(d["run"].get("shell"))
    return None


# --------------------------------------------------------------------------
# Rules
# --------------------------------------------------------------------------

RELEASE_FILES = {"release.yml", "release-build.yml"}
FORBIDDEN_TRIGGERS = ("pull_request_target", "workflow_run", "issue_comment")
OS_LABELS = ("Linux", "Windows")
SHA_RE = re.compile(r"^[^@\s]+@[0-9a-f]{40}$")


@dataclass
class Finding:
    file: str
    line: int
    rule: str
    text: str

    def __str__(self) -> str:
        return f"{self.file}:{self.line}: {self.rule}: {self.text}"


@dataclass
class _Ctx:
    name: str
    lines: List[_Line]
    doc: Node
    unread: List[int] = field(default_factory=list)
    findings: List[Finding] = field(default_factory=list)

    def add(self, line: int, rule: str, text: str) -> None:
        self.findings.append(Finding(self.name, line, rule, text))


def _key_lines(lines: List[_Line], key: str) -> Iterator[Tuple[int, _Line, str]]:
    """Lines holding `key:` as a mapping key (optionally as a sequence
    item's first key), not inside a comment. Yields (index, line, rest)."""
    k = re.escape(key)
    pat = re.compile(r"^(?:-\s+)*(?:" + k + "|\"" + k + "\"|'" + k + r"')\s*:(?:\s+(.*)|$)")
    for idx, ln in enumerate(lines):
        if ln.text.startswith("#"):
            continue
        m = pat.match(ln.text)
        if m:
            yield idx, ln, m.group(1) or ""


def _extent(lines: List[_Line], idx: int) -> Tuple[str, int]:
    """Text of the value of the key on lines[idx]: the rest of its line plus
    every following line indented deeper than the key (blank lines
    included). Returns (text, end index)."""
    ln = lines[idx]
    key_col = ln.indent + (len(ln.text) - len(ln.text.lstrip("- ")))
    parts = [ln.raw]
    j = idx + 1
    while j < len(lines):
        nxt = lines[j]
        if nxt.text.strip() == "" or nxt.indent > key_col:
            parts.append(nxt.raw)
            j += 1
            continue
        break
    return "\n".join(parts), j


YAML11_BREAKS = ("\x85", "\u2028", "\u2029")


def _rule_l0(c: _Ctx) -> None:
    """Fail closed on shapes the other rules cannot see: every job and every
    step must be a block mapping (a flow mapping `- {run: ...}` would be
    read as text and skip L2/L3/L7/L8)."""
    # NEL, LS and PS are line breaks to libyaml-derived parsers (YamlDotNet
    # on GitHub, go-yaml in actionlint) but not to this reader, so a key
    # after one would be a real key that no rule here sees.
    for ln in c.lines:
        if any(ch in ln.raw for ch in YAML11_BREAKS):
            c.add(ln.no, "L0", "NEL, LS or PS character (a line break to GitHub's YAML parser)")
    # An explicit key (`? run` then `: ...`) or an escaped quoted key
    # (`"r\u0075n":`) is a real key to a YAML loader that this reader
    # cannot name, so L2/L3/L7/L8 would never see it.
    for no in c.unread:
        c.add(no, "L0", "mapping line not readable as a plain or quoted key "
                        "(explicit `?` key, escaped quoted key, or other shape)")
    if not isinstance(c.doc, Map):
        c.add(1, "L0", "workflow is not a block mapping")
        return
    jobs = c.doc.get("jobs")
    if jobs is None or (isinstance(jobs, Scalar) and jobs.strip() == "{}"):
        return
    if not isinstance(jobs, Map):
        c.add(c.doc.key_lines.get("jobs", 1), "L0", "jobs must be a block mapping")
        return
    for job_id, job in jobs.items():
        line = jobs.key_lines.get(job_id, 1)
        if not isinstance(job, Map):
            c.add(line, "L0", f"job '{job_id}' must be a block mapping")
            continue
        steps = job.get("steps")
        if steps is None:
            continue
        if not isinstance(steps, Seq):
            c.add(job.key_lines.get("steps", line), "L0", f"job '{job_id}': steps must be a block sequence")
            continue
        for st in steps:
            if not isinstance(st, Map):
                c.add(getattr(st, "line", 0) or job.key_lines.get("steps", line), "L0",
                      f"job '{job_id}': every step must be a block mapping")


def _rule_l1(c: _Ctx) -> None:
    for ln in c.lines:
        code = _strip_comment(ln.text) if not ln.text.startswith("#") else ""
        for trig in FORBIDDEN_TRIGGERS:
            if re.search(r"(?<![A-Za-z0-9_])" + trig + r"(?![A-Za-z0-9_])", code):
                c.add(ln.no, "L1", f"forbidden trigger or context '{trig}'")


def _rule_l2(c: _Ctx) -> None:
    for _, ln, rest in _key_lines(c.lines, "uses"):
        v = _unquote(_strip_comment(rest))
        if v.startswith("./"):
            continue
        if not SHA_RE.match(v):
            c.add(ln.no, "L2", f"'uses: {v}' is neither ./local nor pinned to a 40-hex commit SHA")


# A double-quoted YAML scalar can spell `$` or `{` as an escape, or join two
# lines with an escaped line break (`$\` + newline + `{{`), and an alias can
# pull in a value written elsewhere; each would hide `${{` from the text.
_DOLLAR_ESCAPE_RE = re.compile(r"\\(?:x(?:24|7[bB])|u00(?:24|7[bB])|U000000(?:24|7[bB]))")
_ALIAS_RES = {k: re.compile(r"^(?:-\s+)*(?:" + k + "|\"" + k + "\"|'" + k + r"')\s*:\s*\*")
              for k in ("run", "shell")}
# A run value that is a double-quoted scalar (after any tag or anchor).
_DQ_START_RE = re.compile(r"""^(?:[!&]\S*\s+)*\"""")
# A run value that is a quoted scalar of either kind (after any tag or anchor).
_Q_START_RE = re.compile(r"""^(?:[!&]\S*\s+)*(["'])""")


def _quote_closes_on_line(value: str) -> bool:
    """For a value starting (after any tag or anchor) with a quote: whether
    that quoted scalar ends on the same line. YAML loaders do not enforce
    the indentation of a quoted scalar's continuation lines, so a value
    that goes on may reach lines the indentation-based extent never sees."""
    m = _Q_START_RE.match(value)
    if not m:
        return True
    q = m.group(1)
    i = m.end()
    while i < len(value):
        ch = value[i]
        if q == '"' and ch == "\\":
            i += 2
            continue
        if ch == q:
            if q == "'" and value[i + 1:i + 2] == "'":
                i += 2
                continue
            return True
        i += 1
    return False


def _rule_l3(c: _Ctx) -> None:
    # `shell:` (a step's, or defaults.run's) is checked like `run:`: GitHub
    # expands expressions in it too, and it is the command line the script
    # runs under.
    for key in ("run", "shell"):
        for idx, ln, rest in _key_lines(c.lines, key):
            text, _ = _extent(c.lines, idx)
            if "${{" in text:
                c.add(ln.no, "L3", f"'${{{{' inside a {key}: value; pass the expression through env: instead")
            elif _DOLLAR_ESCAPE_RE.search(text):
                c.add(ln.no, "L3", f"escaped '$' or '{{' inside a {key}: value; write it without YAML escapes for them")
            elif _DQ_START_RE.match(rest.strip()) and re.search(r"\\[ \t]*(?:\r?\n|$)", text):
                c.add(ln.no, "L3", f"escaped line break inside a double-quoted {key}: value; use a block scalar")
            elif not _quote_closes_on_line(rest.strip()):
                c.add(ln.no, "L3", f"a quoted {key}: value must end on its own line; use a block scalar")
            elif _ALIAS_RES[key].match(ln.text):
                c.add(ln.no, "L3", f"a {key}: value must not be a YAML alias")


def _flow_items(text: str) -> List[str]:
    t = text.strip()
    if t.startswith("[") and t.endswith("]"):
        t = t[1:-1]
    return [_unquote(x.strip()) for x in t.split(",") if x.strip() != ""]


def _list_values(node: Node) -> Optional[List[str]]:
    if isinstance(node, Seq):
        return [str(x) for x in node if isinstance(x, Scalar)] if all(isinstance(x, Scalar) for x in node) else None
    if isinstance(node, Scalar):
        if node.strip().startswith("["):
            return _flow_items(node)
        return [str(node)]
    return None


_EXPR_RE = re.compile(r"^\$\{\{\s*(.*?)\s*\}\}$", re.S)


def _runs_on_items(node: Node) -> Optional[List[str]]:
    vals = _list_values(node)
    return [v.strip() for v in vals] if vals is not None else None


def _has_expr(items: List[str]) -> bool:
    return any("${{" in i or "}}" in i for i in items)


def _calls_release_build(job: Map) -> bool:
    uses = _s(job.get("uses"))
    return bool(uses) and uses.split("@")[0].strip().endswith("release-build.yml")


def _rule_l4(c: _Ctx) -> None:
    if c.name in RELEASE_FILES:
        return
    for job_id, job in _jobs(c.doc):
        line = job.key_lines.get("runs-on", job.line)
        if "runs-on" in job:
            items = _runs_on_items(job["runs-on"])
            ok = items is not None and any(i in OS_LABELS for i in items) and not _has_expr(items)
            if not ok:
                c.add(line, "L4", f"job '{job_id}': runs-on must name the label Linux or Windows "
                                  "and hold no expression")
        if _calls_release_build(job):
            w = job.get("with")
            if isinstance(w, Map):
                for k, v in w.items():
                    if not k.endswith("_labels"):
                        continue
                    want = "Linux" if "linux" in k.lower() else "Windows" if "windows" in k.lower() else None
                    if want is None or not isinstance(v, Scalar) or f'"{want}"' not in str(v):
                        c.add(w.key_lines.get(k, job.line), "L4",
                              f"job '{job_id}': input {k} must contain \"{want or 'Linux/Windows'}\"")


def _rule_l5(c: _Ctx) -> None:
    if c.name in RELEASE_FILES:
        for ln in c.lines:
            if "ensure_vcpkg" in ln.text and not ln.text.startswith("#"):
                c.add(ln.no, "L5", f"ensure_vcpkg in {c.name}: release builds use no vcpkg")
        return
    jobs = c.doc.get("jobs") if isinstance(c.doc, Map) else None
    if not isinstance(jobs, Map):
        return
    for job_id, job in jobs.items():
        if not (isinstance(job, Map) and _calls_release_build(job)):
            continue
        start = jobs.key_lines[job_id]
        idx = next(i for i, ln in enumerate(c.lines) if ln.no == start)
        text, _ = _extent(c.lines, idx)
        for k, t in enumerate(text.split("\n")):
            if "ensure_vcpkg" in t and not t.lstrip().startswith("#"):
                c.add(start + k, "L5", f"ensure_vcpkg in job '{job_id}', which calls release-build.yml "
                                       "(release archives use no vcpkg)")


def _rule_l6(c: _Ctx) -> None:
    for _, ln, rest in _key_lines(c.lines, "secrets"):
        if _unquote(_strip_comment(rest)) == "inherit":
            c.add(ln.no, "L6", "'secrets: inherit' is refused; pass named secrets only")


def _all_steps(doc: Node) -> Iterator[Tuple[str, Map]]:
    for job_id, job in _jobs(doc):
        for st in _steps(job):
            yield job_id, st


def _rule_l7(c: _Ctx) -> None:
    for job_id, st in _all_steps(c.doc):
        uses = _s(st.get("uses"))
        # Owner and repository names are case-insensitive on GitHub.
        if uses and uses.split("@")[0].strip().lower() == "actions/checkout":
            w = st.get("with")
            pc = w.get("persist-credentials") if isinstance(w, Map) else None
            if not (isinstance(pc, Scalar) and str(pc).strip() == "false"):
                c.add(st.key_lines.get("uses", st.line), "L7",
                      f"job '{job_id}': actions/checkout needs 'persist-credentials: false'")


def implies_os(cond: Optional[str], os_name: str) -> bool:
    """True only when the `if:` text is syntactically a conjunction whose
    first term is runner.os == '<os_name>' (fail closed)."""
    if cond is None:
        return False
    t = cond.strip()
    m = _EXPR_RE.match(t)
    if m:
        t = m.group(1).strip()
    if "${{" in t or "}}" in t:
        return False
    test = f"runner.os == '{os_name}'"
    if t == test:
        return True
    if t.startswith(test) and t[len(test):].lstrip().startswith("&&") and "||" not in t:
        return True
    return False


_WRONG_OS_RE = re.compile(r"runner\.os != '(Linux|Windows)'")


def wrong_os_guard(cond: Optional[str], run: Optional[str]) -> bool:
    """True only for a step whose whole run: is `exit 1` under exactly
    `if: runner.os != 'Linux'` or `'Windows'`: it runs only on an OS its
    job was not written for, and fails there."""
    if cond is None or run is None or run.strip() != "exit 1":
        return False
    t = cond.strip()
    m = _EXPR_RE.match(t)
    if m:
        t = m.group(1).strip()
    return _WRONG_OS_RE.fullmatch(t) is not None


def _windows_only_literal(items: Optional[List[str]]) -> bool:
    return items is not None and "Windows" in items and "Linux" not in items and not _has_expr(items)


def _linux_only(job: Map) -> bool:
    """Fail closed: Linux-only only for a literal runs-on naming Linux and
    not Windows, with no expression."""
    items = _runs_on_items(job.get("runs-on"))
    if items is None or _has_expr(items):
        return False
    return "Linux" in items and "Windows" not in items


def _rule_l8(c: _Ctx) -> None:
    for job_id, job in _jobs(c.doc):
        if "uses" in job and "runs-on" not in job:
            continue
        if _linux_only(job):
            continue
        win_only = _windows_only_literal(_runs_on_items(job.get("runs-on")))
        for st in _steps(job):
            if "run" not in st:
                continue
            line = st.key_lines.get("run", st.line)
            shell = _s(st.get("shell"))
            cond = _s(st.get("if"))
            if shell is None:
                c.add(line, "L8", f"job '{job_id}' can run on Windows: this run: step needs an explicit shell")
            elif shell.strip() in ("bash", "pwsh") and wrong_os_guard(cond, _s(st.get("run"))):
                continue
            elif shell.strip() == "bash":
                if not implies_os(cond, "Linux"):
                    c.add(line, "L8", f"job '{job_id}': shell bash needs an if: starting with runner.os == 'Linux'")
            elif shell.strip() in ("pwsh", "cmd"):
                if not win_only and not implies_os(cond, "Windows"):
                    c.add(line, "L8", f"job '{job_id}': shell {shell} needs an if: starting with runner.os == 'Windows'")
            else:
                c.add(line, "L8", f"job '{job_id}': shell '{shell}' is not allowed in a Windows-capable job")


# The optional oracle test's and the local real-log check's switches and
# paths: neither ever runs in CI, so no workflow names them (the one
# negative check, the env tripwire and the archive configure live in ci/
# scripts).
FORBIDDEN_NAMES = ("BLFX_ORACLE_TESTS", "BLFX_ORACLE_LIBRARY", "BLFX_REALFILE_TESTS", "BLFX_REALFILE_DIR")


def _rule_l9(c: _Ctx) -> None:
    for ln in c.lines:
        up = ln.raw.upper()
        for name in FORBIDDEN_NAMES:
            if name in up:
                c.add(ln.no, "L9", f"{name} must not appear in a workflow file (not even in a comment)")


# Fetching by URL in a run step (clean room: no build input from the web).
# Whole words in any letter case (PowerShell names are case-insensitive).
FETCH_WORDS = ("curl", "wget", "Invoke-WebRequest", "iwr", "Invoke-RestMethod", "irm", "Start-BitsTransfer")
_FETCH_RE = re.compile(r"(?i)(?<![A-Za-z0-9_])(?:" + "|".join(re.escape(w) for w in FETCH_WORDS)
                       + r")(?![A-Za-z0-9_])")
# `git clone` with any options between the two words on one command.
_GIT_CLONE_RE = re.compile(r"(?i)(?<![A-Za-z0-9_])git(?![A-Za-z0-9_])[^\n;&|]*?"
                           r"(?<![A-Za-z0-9_-])clone(?![A-Za-z0-9_])")


def _rule_l10(c: _Ctx) -> None:
    for idx, ln, _rest in _key_lines(c.lines, "run"):
        text, _ = _extent(c.lines, idx)
        m = _FETCH_RE.search(text) or _GIT_CLONE_RE.search(text)
        if m:
            c.add(ln.no, "L10", f"'{m.group(0)}' in a run: value: workflows fetch nothing by URL")


# The aggregate check and the jobs it may leave out: build-x86, the
# experimental 32-bit Windows job, is allowed to fail (continue-on-error) and
# so is never in its needs.
CI_OK = "ci-ok"
CI_OK_EXEMPT = ("build-x86",)


def _continue_on_error(c: _Ctx, job_id: str, job: Map, check: str = CI_OK) -> None:
    """L12: `continue-on-error` (key matched case-folded, any value) on the
    job or on any of its steps."""
    for key in job:
        if key.casefold() == "continue-on-error":
            c.add(job.key_lines.get(key, job.line), "L12",
                  f"job '{job_id}' sets continue-on-error: {check} would count its failure as a success")
    for st in _steps(job):
        for key in st:
            if key.casefold() == "continue-on-error":
                c.add(st.key_lines.get(key, st.line), "L12",
                      f"a step of job '{job_id}' sets continue-on-error: {check} would not see it fail")


def _step_ifs(c: _Ctx, job_id: str, job: Map, check: str) -> None:
    """L12: an `if:` key (case-folded, any value, an empty one included) on
    any step of a required check's job: a skipped step counts as passed,
    so a skipped check step leaves the job green."""
    for st in _steps(job):
        for key, _ in _folded_get(st, "if"):
            c.add(st.key_lines.get(key, st.line), "L12",
                  f"a step of job '{job_id}' has an if: (a skipped step passes): every step of the "
                  f"{check} job runs unconditionally")


# The only file that may hold the ci-ok job: lint_workflows checks one file
# at a time, so "at most one ci-ok job across all workflow files" is "none
# outside ci.yml, at most one inside it".
CI_OK_FILE = "ci.yml"
# The only condition allowed after `always() &&` on ci-ok: the
# same-repository guard every job of ci.yml carries. Any other conjunct (a
# status function, a ref or event test, `false`) can skip ci-ok, and a
# skipped required check counts as passed.
CI_OK_SAME_REPO = ("github.event_name != 'pull_request' || "
                   "github.event.pull_request.head.repo.full_name == github.repository")
_ANY_EXPR_RE = re.compile(r"\$\{\{.*?\}\}", re.S)


def _squash(text: str) -> str:
    return " ".join(text.split())


def _cond_text(cond: str) -> str:
    """An `if:` value without one surrounding `${{ }}`, runs of whitespace
    as one space."""
    t = cond.strip()
    m = _EXPR_RE.match(t)
    if m:
        t = m.group(1).strip()
    return _squash(t)


def _ci_ok_if(cond: str) -> bool:
    """`always()` alone, or `always() && (<same-repository guard>)`,
    optionally inside one `${{ }}`; runs of whitespace compare as one space."""
    return _cond_text(cond) in ("always()", f"always() && ({CI_OK_SAME_REPO})")


def _may_be_ci_ok(name: str) -> bool:
    """Whether a job `name:` is, or may evaluate to, ci-ok (case-folded,
    surrounding whitespace ignored). A name holding an expression may, unless
    its literal text holds a character that cannot appear in ci-ok (fail
    closed: an unclosed `${{` counts as an expression to the end)."""
    if "${{" not in name:
        return name.strip().casefold() == CI_OK
    literal = _ANY_EXPR_RE.sub("", name)
    literal = literal.split("${{", 1)[0]
    return all(ch.isspace() or set(ch.casefold()) <= set(CI_OK) for ch in literal)


def _folded_get(m: Map, key: str) -> List[Tuple[str, Node]]:
    """Every (key, value) of `m` whose key folds to `key` (the line layer
    keeps keys as written, the parsed layer folds them)."""
    return [(k, v) for k, v in m.items() if k.casefold() == key]


def _rule_l12(c: _Ctx) -> None:
    jobs = _jobs(c.doc)
    if _is_pr_title_file(c.name):
        _check_pr_title(c, jobs)
    # A ci-ok job is one GitHub may report as the check ci-ok: its id folds
    # to ci-ok, or its `name:` (the reported name when present) does or may.
    ci_ok = []
    for job_id, job in jobs:
        names = [(k, _s(v)) for k, v in _folded_get(job, "name")]
        if job_id.casefold() == CI_OK or any(n is not None and _may_be_ci_ok(n) for _, n in names):
            ci_ok.append((job_id, job, names))
    if not ci_ok:
        return
    if c.name != CI_OK_FILE:
        for job_id, job, _ in ci_ok:
            c.add(job.line, "L12", f"job '{job_id}' is or may be reported as {CI_OK}: only {CI_OK_FILE} "
                                   f"may hold the {CI_OK} job (the one required check)")
        return
    if len(ci_ok) > 1:
        for job_id, job, _ in ci_ok:
            c.add(job.line, "L12", f"job '{job_id}' is one of {len(ci_ok)} jobs reported as {CI_OK}: "
                                   "at most one may answer the required check")
    for job_id, job, names in ci_ok:
        _check_ci_ok(c, jobs, job_id, job, names)


def _check_ci_ok(c: _Ctx, jobs: List[Tuple[str, Map]], job_id: str, job: Map,
                 names: List[Tuple[str, Optional[str]]]) -> None:
    # A name other than ci-ok renames the required check away from this job.
    for key, n in names:
        if n is None or n.strip().casefold() != CI_OK:
            c.add(job.key_lines.get(key, job.line), "L12",
                  f"job '{job_id}': the {CI_OK} job must have no name: other than {CI_OK}")
    # always() alone, or with the same-repository guard: anything else can
    # leave ci-ok skipped after a failure, and a skipped required check
    # counts as passed.
    conds = _folded_get(job, "if")
    if len(conds) != 1 or _s(conds[0][1]) is None or not _ci_ok_if(_s(conds[0][1])):
        c.add(job.key_lines.get(conds[0][0] if conds else "if", job.line), "L12",
              f"job '{job_id}': if: must be always() or always() && (<same-repository guard>)")
    # Job ids by their case-folded form, both sides compared folded.
    folded_ids = {k.casefold(): (k, v) for k, v in jobs}
    self_id = job_id.casefold()
    line = job.key_lines.get("needs", job.line)
    got = _list_values(job.get("needs"))
    if got is None or any("${{" in g for g in got):
        c.add(line, "L12", f"{CI_OK}: needs must be a literal list of the job ids it waits for")
        got = []
    got = [g.strip() for g in got]
    folded = {g.casefold() for g in got}
    exempt_ids = {e.casefold() for e in CI_OK_EXEMPT}
    missing = sorted(orig for f, (orig, _) in folded_ids.items()
                     if f != self_id and f not in exempt_ids and f not in folded)
    exempt = [g for g in got if g.casefold() in exempt_ids]
    if missing:
        c.add(line, "L12", f"{CI_OK} must need every job (a job it does not need never blocks a merge); "
                           f"missing: {', '.join(missing)}")
    if exempt:
        c.add(line, "L12", f"{CI_OK} must not need {', '.join(exempt)} (allowed to fail)")
    # ci-ok itself (chosen unattended: the most direct bypass) and every job
    # it needs, through the same folded ids.
    for f in sorted({self_id} | folded):
        if f in folded_ids:
            _continue_on_error(c, folded_ids[f][0], folded_ids[f][1])
    _ci_ok_steps(c, job_id, job)


# ci-ok's check step: the one step with this id, fed the needed jobs'
# results only through this env value (whitespace runs as one space).
CI_OK_STEP_ID = "check"
CI_OK_RESULTS = "RESULTS"
CI_OK_RESULTS_VALUE = "${{ toJSON(needs) }}"


def _results_in(c: _Ctx, where: str, holder: Map) -> None:
    """A job- or workflow-level env that defines RESULTS (case-folded), or
    that is not a mapping (an expression may define it), is refused: the
    check step must read the needed jobs' results from its own env only."""
    for key, env in _folded_get(holder, "env"):
        line = holder.key_lines.get(key, holder.line)
        if isinstance(env, Map):
            for k, _ in _folded_get(env, CI_OK_RESULTS.casefold()):
                c.add(env.key_lines.get(k, line), "L12",
                      f"{where} env defines {CI_OK_RESULTS}: only the {CI_OK} check step's own env may")
        elif env is not None:
            c.add(line, "L12", f"{where} env is not a mapping: it may define {CI_OK_RESULTS}")


# The check step's script, exactly (lines compared with trailing whitespace
# and surrounding blank lines dropped; indentation is significant). Its env
# holds RESULTS only and its keys are name, id, env and run: anything else
# (a GITHUB_ENV or GITHUB_PATH write, another env name, a shell or
# working-directory) could change what the release-hold step after it runs.
CI_OK_CHECK_KEYS = ("name", "id", "env", "run")
CI_OK_CHECK_RUN = """\
set -euo pipefail
python3 -I - <<'PY'
import json, os, sys
needs = json.loads(os.environ["RESULTS"])
if not isinstance(needs, dict) or not needs:
    print("::error::no needed job results")
    sys.exit(1)
bad = {}
for k, v in needs.items():
    r = v.get("result") if isinstance(v, dict) else None
    print(f"{k}: {r if isinstance(v, dict) else 'not a job result object'}")
    if r != "success":
        bad[k] = r
if bad:
    print("::error::not successful: " + ", ".join(f"{k}={r}" for k, r in bad.items()))
    sys.exit(1)
PY
"""
# Runner command files: a write to one in any ci-ok run persists into the
# later steps (env, PATH) or the job's outputs. Refused anywhere in a ci-ok
# run body, any letter case (a second guard beside the pinned scripts).
CI_OK_RUNNER_FILES = ("GITHUB_ENV", "GITHUB_PATH", "GITHUB_OUTPUT")


def _script_lines(text: str) -> List[str]:
    lines = [ln.rstrip() for ln in text.replace("\r\n", "\n").replace("\r", "\n").split("\n")]
    while lines and not lines[0]:
        lines.pop(0)
    while lines and not lines[-1]:
        lines.pop()
    return lines


def _ci_ok_check_pinned(c: _Ctx, job_id: str, st: Map) -> None:
    where = f"job '{job_id}': the {CI_OK_STEP_ID} step"
    for key in st:
        if key.casefold() not in CI_OK_CHECK_KEYS:
            c.add(st.key_lines.get(key, st.line), "L12",
                  f"{where} may hold only {', '.join(CI_OK_CHECK_KEYS)} (found {key})")
    envs = _folded_get(st, "env")
    if len(envs) == 1 and isinstance(envs[0][1], Map):
        for k in envs[0][1]:
            if k.casefold() != CI_OK_RESULTS.casefold():
                c.add(envs[0][1].key_lines.get(k, st.line), "L12",
                      f"{where}'s env may define only {CI_OK_RESULTS} (found {k})")
    runs = [_s(v) for _, v in _folded_get(st, "run")]
    if len(runs) != 1 or runs[0] is None or _script_lines(runs[0]) != _script_lines(CI_OK_CHECK_RUN):
        c.add(st.line, "L12", f"{where} must run exactly the pinned results check (CI_OK_CHECK_RUN)")


def _ci_ok_no_runner_files(c: _Ctx, job_id: str, job: Map) -> None:
    for st in _steps(job):
        for key, v in _folded_get(st, "run"):
            text = (_s(v) or "").casefold()
            for name in CI_OK_RUNNER_FILES:
                if name.casefold() in text:
                    c.add(st.key_lines.get(key, st.line), "L12",
                          f"a run of job '{job_id}' names {name}: a {CI_OK} step may not write "
                          "runner command files")


def _ci_ok_steps(c: _Ctx, job_id: str, job: Map) -> None:
    """No step of ci-ok has an if:; exactly one step has id: check, and its
    env holds RESULTS: ${{ toJSON(needs) }}; neither the job's nor the
    workflow's env defines RESULTS."""
    _step_ifs(c, job_id, job, CI_OK)
    checks = [st for st in _steps(job)
              if any(_s(v) is not None and _s(v).strip().casefold() == CI_OK_STEP_ID
                     for _, v in _folded_get(st, "id"))]
    if len(checks) != 1:
        c.add(job.key_lines.get("steps", job.line), "L12",
              f"job '{job_id}': exactly one step of {CI_OK} must have id: {CI_OK_STEP_ID} "
              f"(found {len(checks)})")
    else:
        st = checks[0]
        envs = _folded_get(st, "env")
        values = []
        if len(envs) == 1 and isinstance(envs[0][1], Map):
            values = [_s(v) for _, v in _folded_get(envs[0][1], CI_OK_RESULTS.casefold())]
        if len(values) != 1 or values[0] is None or _squash(values[0]) != CI_OK_RESULTS_VALUE:
            c.add(st.key_lines.get(envs[0][0], st.line) if envs else st.line, "L12",
                  f"job '{job_id}': the {CI_OK_STEP_ID} step's env must hold "
                  f"{CI_OK_RESULTS}: {CI_OK_RESULTS_VALUE}")
        _ci_ok_check_pinned(c, job_id, st)
    _ci_ok_no_runner_files(c, job_id, job)
    _results_in(c, f"job '{job_id}'", job)
    if isinstance(c.doc, Map):
        _results_in(c, "the workflow", c.doc)
    _ci_ok_hold_step(c, job_id, job)
    _ci_ok_shape(c, job_id, job)
    _ci_ok_inherited(c, job_id, job)


# ci-ok's steps, in order: the results check, a checkout for the hold's
# script (no credentials, no submodules, the run's own commit) and the hold.
CI_OK_STEP_ORDER = ("check", "checkout", "release-hold")
CI_OK_CHECKOUT_KEYS = ("name", "uses", "with")
CI_OK_CHECKOUT_WITH = (("persist-credentials", "false"), ("submodules", "false"))
# Keys a ci-ok job may hold: anything else (defaults, container, services,
# strategy, environment, ...) changes what its steps inherit or where they
# run.
CI_OK_JOB_KEYS = ("name", "needs", "if", "runs-on", "timeout-minutes", "permissions", "env", "steps")
# Env names the ci-ok job, or the workflow, may define (inherited by every
# ci-ok step: BASH_ENV, ENV, PATH, GH_*, *_PROXY and the like would change
# what the steps run or where gh connects). None today.
CI_OK_INHERITED_ENV_ALLOWED: Tuple[str, ...] = ()


def _is_checkout_uses(v: Optional[str]) -> bool:
    return v is not None and v.strip().casefold().startswith("actions/checkout@")


def _ci_ok_shape(c: _Ctx, job_id: str, job: Map) -> None:
    """ci-ok's steps are exactly check, checkout, release-hold in that order;
    the checkout holds only name, uses and with, and its with is exactly
    persist-credentials: false and submodules: false (no ref, no repository,
    no path: the hold runs the script of the commit under test)."""
    steps = _steps(job)
    kinds = []
    for st in steps:
        ids = [_s(v) for _, v in _folded_get(st, "id")]
        uses = [_s(v) for _, v in _folded_get(st, "uses")]
        if len(ids) == 1 and ids[0] is not None and ids[0].strip().casefold() in ("check", CI_OK_HOLD_ID):
            kinds.append(ids[0].strip().casefold())
        elif not ids and len(uses) == 1 and _is_checkout_uses(uses[0]):
            kinds.append("checkout")
        else:
            kinds.append("other")
    if tuple(kinds) != CI_OK_STEP_ORDER:
        c.add(job.key_lines.get("steps", job.line), "L12",
              f"job '{job_id}': the steps of {CI_OK} must be exactly {', '.join(CI_OK_STEP_ORDER)}, "
              f"in that order (found {', '.join(kinds) or 'none'})")
    # One checkout action for the whole file: ci-ok's may not pin another.
    pins = sorted({_squash(_s(u) or "").casefold() for _, s_ in _all_steps(c.doc)
                   for _, u in _folded_get(s_, "uses") if _is_checkout_uses(_s(u))})
    for st, kind in zip(steps, kinds):
        if kind != "checkout":
            continue
        where = f"job '{job_id}': the {CI_OK} checkout step"
        if len(pins) > 1:
            c.add(st.line, "L12", f"{where}: every actions/checkout in the file must pin the same commit "
                                  f"(found {', '.join(pins)})")
        for key in st:
            if key.casefold() not in CI_OK_CHECKOUT_KEYS:
                c.add(st.key_lines.get(key, st.line), "L12",
                      f"{where} may hold only {', '.join(CI_OK_CHECKOUT_KEYS)} (found {key})")
        withs = _folded_get(st, "with")
        got = {}
        if len(withs) == 1 and isinstance(withs[0][1], Map):
            got = {k.casefold(): _s(v) for k, v in withs[0][1].items()}
        want = dict(CI_OK_CHECKOUT_WITH)
        if (set(got) != set(want)
                or any(got[k] is None or got[k].strip().casefold() != v for k, v in want.items())):
            c.add(st.key_lines.get(withs[0][0], st.line) if withs else st.line, "L12",
                  f"{where}'s with must be exactly "
                  + ", ".join(f"{k}: {v}" for k, v in CI_OK_CHECKOUT_WITH))


def _env_allowed(c: _Ctx, where: str, holder: Map) -> None:
    for key, env in _folded_get(holder, "env"):
        if not isinstance(env, Map):
            continue  # refused by _results_in
        for k in env:
            if k.casefold() == CI_OK_RESULTS.casefold():
                continue  # refused by _results_in
            if k.casefold() not in {a.casefold() for a in CI_OK_INHERITED_ENV_ALLOWED}:
                c.add(env.key_lines.get(k, holder.key_lines.get(key, holder.line)), "L12",
                      f"{where} env defines {k}: every {CI_OK} step would inherit it")


def _ci_ok_inherited(c: _Ctx, job_id: str, job: Map) -> None:
    """What every ci-ok step inherits: the job holds only CI_OK_JOB_KEYS (no
    defaults, container, ...); neither the job's nor the workflow's env
    defines a name outside CI_OK_INHERITED_ENV_ALLOWED; the workflow's
    defaults hold at most run.shell, and only bash."""
    for key in job:
        if key.casefold() not in CI_OK_JOB_KEYS:
            c.add(job.key_lines.get(key, job.line), "L12",
                  f"job '{job_id}': the {CI_OK} job may hold only {', '.join(CI_OK_JOB_KEYS)} (found {key})")
    _env_allowed(c, f"job '{job_id}'", job)
    if not isinstance(c.doc, Map):
        return
    _env_allowed(c, "the workflow", c.doc)
    for key, d in _folded_get(c.doc, "defaults"):
        line = c.doc.key_lines.get(key, 1)
        bad = "the workflow's defaults may hold only run.shell: bash (inherited by every ci-ok step)"
        if not isinstance(d, Map):
            c.add(line, "L12", bad)
            continue
        for dk, run in d.items():
            if dk.casefold() != "run" or not isinstance(run, Map):
                c.add(d.key_lines.get(dk, line), "L12", bad)
                continue
            for rk, rv in run.items():
                if rk.casefold() != "shell" or _s(rv) is None or _squash(_s(rv)) != CI_OK_HOLD_SHELL:
                    c.add(run.key_lines.get(rk, line), "L12", bad + f" (found run.{rk})")


# ci-ok's release-hold step: on a release-please branch it fails while the
# repository has a release-hold label. Pinned whole: its id, its keys, its
# shell, its exact command and its exact env (a changed command such as
# `... || true`, a dropped or literal env value, another shell or a
# working-directory with another script would each let a held release pass).
CI_OK_HOLD_ID = "release-hold"
CI_OK_HOLD_KEYS = ("name", "id", "shell", "env", "run")
CI_OK_HOLD_SHELL = "bash"
CI_OK_HOLD_RUN = "/usr/bin/python3 -I ci/release_hold.py"
CI_OK_HOLD_ENV = (("HEAD_REF", "${{ github.head_ref }}"),
                  ("REF_NAME", "${{ github.ref_name }}"),
                  ("REPOSITORY", "${{ github.repository }}"),
                  ("GH_TOKEN", "${{ github.token }}"))


def _ci_ok_hold_step(c: _Ctx, job_id: str, job: Map) -> None:
    """Exactly one step of ci-ok has id: release-hold; it holds only the keys
    name, id, shell, env and run; shell is bash, run is exactly the script
    call and env exactly CI_OK_HOLD_ENV (runs of whitespace as one space).
    Env names are case-sensitive in the line layer (a process sees them as
    written); the parsed layer folds keys, so it compares them folded."""
    holds = [st for st in _steps(job)
             if any(_s(v) is not None and _s(v).strip().casefold() == CI_OK_HOLD_ID
                    for _, v in _folded_get(st, "id"))]
    if len(holds) != 1:
        c.add(job.key_lines.get("steps", job.line), "L12",
              f"job '{job_id}': exactly one step of {CI_OK} must have id: {CI_OK_HOLD_ID} "
              f"(found {len(holds)})")
        return
    st = holds[0]
    where = f"job '{job_id}': the {CI_OK_HOLD_ID} step"
    for key in st:
        if key.casefold() not in CI_OK_HOLD_KEYS:
            c.add(st.key_lines.get(key, st.line), "L12",
                  f"{where} may hold only {', '.join(CI_OK_HOLD_KEYS)} (found {key})")
    shells = [_s(v) for _, v in _folded_get(st, "shell")]
    if len(shells) != 1 or shells[0] is None or _squash(shells[0]) != CI_OK_HOLD_SHELL:
        c.add(st.line, "L12", f"{where} must set shell: {CI_OK_HOLD_SHELL}")
    runs = [_s(v) for _, v in _folded_get(st, "run")]
    if len(runs) != 1 or runs[0] is None or _squash(runs[0]) != CI_OK_HOLD_RUN:
        c.add(st.line, "L12", f"{where} must run exactly: {CI_OK_HOLD_RUN}")
    envs = _folded_get(st, "env")
    exact = bool(c.lines)
    want = {(k if exact else k.casefold()): v for k, v in CI_OK_HOLD_ENV}
    got = {}
    if len(envs) == 1 and isinstance(envs[0][1], Map):
        got = {k: _s(v) for k, v in envs[0][1].items()}
    if (set(got) != set(want)
            or any(got[k] is None or _squash(got[k]) != want[k] for k in want)):
        c.add(st.key_lines.get(envs[0][0], st.line) if envs else st.line, "L12",
              f"{where}'s env must be exactly "
              + ", ".join(f"{k}: {v}" for k, v in CI_OK_HOLD_ENV))


# The other required check: the pr-title job of pr-title.yml (every job of
# that file, fail closed). Its only allowed job-level if: is the
# same-repository guard (or none: an absent if: never skips it).
PR_TITLE = "pr-title"


def _is_pr_title_file(name: str) -> bool:
    p = Path(name)
    return p.stem.casefold() == PR_TITLE and p.suffix.casefold() in (".yml", ".yaml")


def _check_pr_title(c: _Ctx, jobs: List[Tuple[str, Map]]) -> None:
    for job_id, job in jobs:
        conds = _folded_get(job, "if")
        if len(conds) > 1 or (conds and (_s(conds[0][1]) is None
                                         or _cond_text(_s(conds[0][1])) != CI_OK_SAME_REPO)):
            c.add(job.key_lines.get(conds[0][0], job.line), "L12",
                  f"job '{job_id}': the {PR_TITLE} job's if: may only be the same-repository guard")
        _continue_on_error(c, job_id, job, PR_TITLE)
        _step_ifs(c, job_id, job, PR_TITLE)


# Fuzz crash inputs, corpora and fuzzer output stay on the runner. The
# repository is public, so a workflow artifact, a cache entry, a release asset
# and the job log are all readable by anyone, and a crash input is a ready
# reproducer for a memory-safety bug that may be unfixed.
#
# L13 refuses a step that publishes (upload-artifact, upload-pages-artifact,
# actions/cache and cache/save, or a gh release upload / gist / api call):
#   - anywhere in a job that has to do with fuzzing, whatever its id (any
#     string of the job, a key included, containing "fuzz");
#   - anywhere, when its path, name or key (or the gh command) mentions fuzz,
#     crash or corpus;
#   - anywhere, when a path starts at the runner's temp directory itself or
#     globs its first component (the whole of $RUNNER_TEMP, or f*-artifacts).
# L14 pins how the fuzz job runs a fuzzer: the one step that does is
# `exec bash ci/run_fuzz.sh` (a test reads that script and checks that every
# fuzzer's stdout and stderr go to a file; exec'd, so a cancel signals the
# script, which stops its target), and no other run of such a job executes
# anything out of a bin/ directory.
_FUZZ_WORD_RE = re.compile(r"(?i)fuzz|crash|corpus|corpora")
_PUBLISH_USES = ("actions/upload-artifact", "actions/upload-pages-artifact", "actions/cache",
                 "actions/cache/save")
_TEMP_RE = re.compile(r"(?i)(?:\$\{\{\s*(?:runner\.temp|env\.runner_temp)\s*\}\}|\$\{RUNNER_TEMP\}|"
                      r"\$RUNNER_TEMP|%RUNNER_TEMP%|\$env:RUNNER_TEMP)")
_GH_PUBLISH_RE = re.compile(r"(?i)(?<![A-Za-z0-9_-])gh(?:\.exe)?\s+(?:release\s+upload|gist|api)(?![A-Za-z0-9_-])")
FUZZ_STEP_RUN = "exec bash ci/run_fuzz.sh"
# The fuzz step's command in each workflow that has one (FUZZ_STEP_RUN in
# any other file). The nightly drivers are exec'd: a cancel or the job's
# timeout signals the driver itself, which stops its children.
FUZZ_STEP_RUNS = {"nightly-fuzz.yml": "exec python3 -I ci/nightly_fuzz.py",
                  "fuzz-minimise.yml": "exec python3 -I ci/fuzz_minimise.py"}


def nightly_key(name: str) -> Optional[str]:
    """The nightly workflow a file name spells, in any letter case and
    with either extension (nightly-fuzz.yml, fuzz-minimise.yml), or None."""
    n = name.casefold()
    if n.endswith(".yaml"):
        n = n[:-5] + ".yml"
    return n if n in FUZZ_STEP_RUNS else None


def fuzz_step_run(name: str) -> str:
    return FUZZ_STEP_RUNS.get(nightly_key(name) or "", FUZZ_STEP_RUN)


def _all_text(node: Node) -> Iterator[str]:
    if isinstance(node, Map):
        for k, v in node.items():
            yield k
            yield from _all_text(v)
    elif isinstance(node, Seq):
        for v in node:
            yield from _all_text(v)
    elif isinstance(node, Scalar):
        yield str(node)


def _fuzz_job(job_id: str, job: Map) -> bool:
    return "fuzz" in job_id.casefold() or any("fuzz" in t.casefold() for t in _all_text(job))


def _temp_root_path(text: str) -> bool:
    """True when `text` names the runner's temp directory itself or a glob
    in its first path component."""
    for m in _TEMP_RE.finditer(text):
        rest = text[m.end():].lstrip("/\\")
        first = re.split(r"[/\\\s\"']", rest, maxsplit=1)[0] if rest else ""
        if first == "" or re.search(r"[*?\[]", first):
            return True
    return False


def _folded_steps(job: Map) -> List[Map]:
    out: List[Map] = []
    for _, v in _folded_get(job, "steps"):
        if isinstance(v, Seq):
            out += [x for x in v if isinstance(x, Map)]
    return out


def _step_text(st: Map, key: str) -> str:
    return " ".join(_s(v) or "" for _, v in _folded_get(st, key))


def _rule_l13(c: _Ctx) -> None:
    for job_id, job in _jobs(c.doc):
        fuzzy = _fuzz_job(job_id, job)
        for st in _folded_steps(job):
            uses = _step_text(st, "uses").split("@")[0].strip().casefold()
            if uses in _PUBLISH_USES:
                paths = []
                for _, w in _folded_get(st, "with"):
                    if isinstance(w, Map):
                        for k in ("path", "name", "key", "restore-keys"):
                            paths += [_s(v) or "" for _, v in _folded_get(w, k)]
                text = "\n".join(paths)
                if fuzzy or _FUZZ_WORD_RE.search(text) or _temp_root_path(text):
                    c.add(st.key_lines.get("uses", st.line), "L13",
                          f"job '{job_id}': {uses} must not publish fuzz crash inputs, "
                          "corpora or the runner's temp directory")
            run = _step_text(st, "run")
            if _GH_PUBLISH_RE.search(run) and (fuzzy or _FUZZ_WORD_RE.search(run) or _temp_root_path(run)):
                c.add(st.key_lines.get("run", st.line), "L13",
                      f"job '{job_id}': gh release upload/gist/api must not publish fuzz data "
                      "or the runner's temp directory")


def _fuzz_run_job(job_id: str, job: Map) -> bool:
    """A job that has to do with running fuzzers: its id, or any string or
    key of it other than `needs` and `runs-on`, mentions fuzz (a job that
    only waits for the fuzz job, or only runs on the fuzz runner, is not
    one)."""
    if "fuzz" in job_id.casefold():
        return True
    return any("fuzz" in t.casefold()
               for k, v in job.items() if k.casefold() not in ("needs", "runs-on")
               for t in [k, *_all_text(v)])


def _runs_fuzz_binary(run: str) -> bool:
    """True when a command word of `run` is a path through a bin/ directory
    whose file name is a fuzz target (fuzz_*), or a variable (a target named
    by $t, ${t}, $FUZZ_TARGETS). /usr/bin/python3 and a `bin/` directory
    passed as a value are not."""
    for word in re.split(r"\s+", run.replace('"', "").replace("'", "")):
        m = re.search(r"(?:^|[/\\])bin[/\\]([^/\\]*)$", word)
        if m and (m.group(1).casefold().startswith("fuzz") or m.group(1).startswith("$")):
            return True
    return False


def _local_uses(v: Optional[str]) -> bool:
    return v is not None and v.strip().startswith(".")


def _rule_l14(c: _Ctx) -> None:
    want = fuzz_step_run(c.name)
    nightly = nightly_key(c.name) is not None
    for job_id, job in _jobs(c.doc):
        fuzz_run = _fuzz_run_job(job_id, job)
        if fuzz_run and any(_local_uses(_s(v)) for _, v in _folded_get(job, "uses")):
            c.add(job.key_lines.get("uses", job.line), "L14",
                  f"job '{job_id}': a job that runs fuzzers must not call a local workflow")
        if not fuzz_run and not nightly:
            continue
        steps = _folded_steps(job)
        pinned = [st for st in steps
                  if any((_s(v) or "").casefold() == "fuzz" for _, v in _folded_get(st, "id"))]
        if fuzz_run and len(pinned) != 1:
            c.add(job.line, "L14",
                  f"job '{job_id}': exactly one step must have the id 'fuzz' (found {len(pinned)}) "
                  f"and run '{want}'")
        for st in steps:
            if fuzz_run and _local_uses(_step_text(st, "uses") or None):
                c.add(st.key_lines.get("uses", st.line), "L14",
                      f"job '{job_id}': a step of a job that runs fuzzers must not use a local "
                      "(composite) action: its output is not the fuzz step's")
            run = _step_text(st, "run")
            if not run:
                continue
            if st in pinned and fuzz_run:
                if " ".join(run.split()) != want:
                    c.add(st.key_lines.get("run", st.line), "L14",
                          f"job '{job_id}': the fuzz step's run must be exactly '{want}' "
                          "(the script sends each fuzzer's output to a file on the runner)")
            elif _runs_fuzz_binary(run):
                c.add(st.key_lines.get("run", st.line), "L14",
                      f"job '{job_id}': only the fuzz step may run a fuzz target "
                      "(its output would go to the public job log)")


# L15: the nightly fuzz and weekly minimise workflows. Their fuzz job runs
# on a fuzz runner (their shared cache holds the corpus) and must show nothing
# that points at a target; every key that decides what the job runs, what
# reaches the log and whether a red result can be hidden is pinned.
NIGHTLY_TIMEOUTS = {"nightly-fuzz.yml": 240, "fuzz-minimise.yml": 120}
FUZZ_RUNNER_LABEL = "blfx-fuzz"
GATE_JOB = "gate"
TRIPWIRE_RUN = "python3 -I ci/env_tripwire.py"
_TARGET_NAME_RE = re.compile(r"(?i)fuzz_\w")
_CHECKOUT = "<a pinned actions/checkout>"
_RUNS_ON = ["self-hosted", "Linux", FUZZ_RUNNER_LABEL]
_SCAN_ENV = {"GH_TOKEN": "${{ github.token }}", "REPOSITORY": "${{ github.repository }}",
             "RUN_ID": "${{ github.run_id }}", "RUN_ATTEMPT": "${{ github.run_attempt }}"}


def _checkout_step(name: str, submodules: str) -> dict:
    return {"name": name, "uses": _CHECKOUT, "with": {"persist-credentials": "false", "submodules": submodules}}


_TRIPWIRE_STEP = {"name": "Environment tripwire", "id": "tripwire", "run": TRIPWIRE_RUN}


def _gate_job() -> dict:
    return {"runs-on": _RUNS_ON, "timeout-minutes": "10", "permissions": {"contents": "read"},
            "steps": [_checkout_step("Checkout", "false"), _TRIPWIRE_STEP]}


def _scan_job(needs: str, kind: str) -> dict:
    return {"needs": needs, "if": "always()", "runs-on": _RUNS_ON, "timeout-minutes": "15",
            "permissions": {"actions": "read", "contents": "read"},
            "steps": [_checkout_step("Checkout", "false"),
                      {"name": "Tools", "run": "/usr/bin/python3 -I ci/check_tools.py nightly-scan"},
                      {"name": "Scan the log", "id": "scan", "env": dict(_SCAN_ENV),
                       "run": f"/usr/bin/python3 -I ci/nightly_scan.py {kind}"}]}


# The whole of each file but comments and the checkout's commit (L2 pins it).
NIGHTLY_FILES = {
    "nightly-fuzz.yml": {
        "name": "Nightly fuzz",
        "on": {"schedule": [{"cron": "17 */2 * * *"}], "workflow_dispatch": None},
        "concurrency": {"group": "nightly-fuzz-${{ github.event_name == 'workflow_dispatch' "
                                 "&& github.ref != 'refs/heads/main' && github.ref || 'schedule' }}", "cancel-in-progress": "false"},
        "permissions": {"contents": "read"},
        "defaults": {"run": {"shell": "bash"}},
        "jobs": {
            "gate": _gate_job(),
            "fuzz": {"needs": "gate", "runs-on": _RUNS_ON, "timeout-minutes": "240",
                     "permissions": {"contents": "read"}, "env": {"TZ": "Europe/Bucharest"},
                     "steps": [_checkout_step("Checkout with the vendored submodules", "recursive"),
                               _TRIPWIRE_STEP,
                               {"name": "Fuzz", "id": "fuzz", "run": FUZZ_STEP_RUNS["nightly-fuzz.yml"]},
                               {"name": "Infrastructure", "id": "infra", "if": "always()",
                                "env": {"FUZZ_OUTCOME": "${{ steps.fuzz.outcome }}",
                                        "INFRA": "${{ steps.fuzz.outputs.infra }}"},
                                "run": "python3 -I ci/nightly_count.py infra"},
                               {"name": "Count", "id": "count", "if": "always()",
                                "env": {k.upper(): "${{ steps.fuzz.outputs." + k + " }}"
                                        for k in ("mode", "state", "reason", "count", "total_s")},
                                "run": "python3 -I ci/nightly_count.py report"}]},
            "scan": _scan_job("fuzz", "nightly"),
        },
    },
    "fuzz-minimise.yml": {
        "name": "Weekly fuzz corpus minimisation",
        "on": {"schedule": [{"cron": "17 4,8,12 * * 3"}, {"cron": "17 4 * * 5"}]},
        "concurrency": {"group": "fuzz-minimise", "cancel-in-progress": "false"},
        "permissions": {"contents": "read"},
        "defaults": {"run": {"shell": "bash"}},
        "jobs": {
            "gate": _gate_job(),
            "minimise": {"needs": "gate", "runs-on": _RUNS_ON, "timeout-minutes": "120",
                         "permissions": {"contents": "read"}, "env": {"TZ": "Europe/Bucharest"},
                         "steps": [_checkout_step("Checkout with the vendored submodules", "recursive"),
                                   _TRIPWIRE_STEP,
                                   {"name": "Minimise", "id": "fuzz", "run": FUZZ_STEP_RUNS["fuzz-minimise.yml"]}]},
            "scan": _scan_job("minimise", "minimise"),
        },
    },
}


def _plain(node: Node, key: str = "") -> object:
    """A node as plain values: scalars with their whitespace runs folded,
    runs-on as its list of labels, a checkout's uses as one token."""
    if key == "runs-on":
        return _runs_on_items(node)
    if isinstance(node, Map):
        return {k: _plain(v, k) for k, v in node.items()}
    if isinstance(node, Seq):
        return [_plain(v) for v in node]
    if isinstance(node, Scalar):
        text = " ".join(str(node).split())
        if key == "uses" and _is_checkout_uses(text):
            return _CHECKOUT
        if text in ("", "~", "null", "Null", "NULL"):
            return None
        return text
    return None


def _pin_diff(got: object, want: object, where: str) -> Optional[str]:
    """Where `got` first differs from `want`, or None."""
    if isinstance(want, dict):
        if not isinstance(got, dict):
            return f"{where} must be a mapping"
        # Keys compare case-folded (the parsed layer folds them).
        got = {str(k).casefold(): v for k, v in got.items()}
        want = {str(k).casefold(): v for k, v in want.items()}
        extra = sorted(set(got) - set(want))
        if extra:
            return f"{where}: no key {extra[0]!r} here"
        for k in want:
            if k not in got:
                return f"{where}: key {k!r} is missing"
            d = _pin_diff(got[k], want[k], f"{where}.{k}")
            if d:
                return d
        return None
    if isinstance(want, list):
        if not isinstance(got, list) or len(got) != len(want):
            return f"{where} must hold exactly {len(want)} item(s)"
        for i, (g, w) in enumerate(zip(got, want)):
            d = _pin_diff(g, w, f"{where}[{i}]")
            if d:
                return d
        return None
    return None if got == want else f"{where} must be {want!r}"


def _needs_of(job: Map) -> List[str]:
    out: List[str] = []
    for _, v in _folded_get(job, "needs"):
        vals = _list_values(v)
        out += [x.strip().casefold() for x in (vals or [])]
    return out


def _rule_l15(c: _Ctx) -> None:
    key = nightly_key(c.name)
    if key is None:
        # The fuzz label serves the nightly files only.
        for job_id, job in _jobs(c.doc):
            for _, v in _folded_get(job, "runs-on"):
                if FUZZ_RUNNER_LABEL in (_runs_on_items(v) or []):
                    c.add(job.key_lines.get("runs-on", job.line), "L15",
                          f"job '{job_id}': the {FUZZ_RUNNER_LABEL} runner serves nightly-fuzz.yml and "
                          "fuzz-minimise.yml only")
        return
    if isinstance(c.doc, Map):
        d = _pin_diff(_plain(c.doc), NIGHTLY_FILES[key], "the workflow")
        if d:
            c.add(1, "L15", f"{c.name} is pinned whole (ci/lint_workflows.py NIGHTLY_FILES): {d}")
    jobs = {k.casefold(): (k, v) for k, v in _jobs(c.doc)}
    gate = jobs.get(GATE_JOB)
    if gate is None:
        c.add(1, "L15", f"{c.name} must have a job '{GATE_JOB}' (checkout, then the environment tripwire)")
    else:
        steps = _folded_steps(gate[1])
        ok = (len(steps) == 2 and _is_checkout_uses(_step_text(steps[0], "uses") or None)
              and not _step_text(steps[0], "run")
              and " ".join(_step_text(steps[1], "run").split()) == TRIPWIRE_RUN
              and not _step_text(steps[1], "uses"))
        if not ok:
            c.add(gate[1].line, "L15", f"job '{GATE_JOB}': its steps must be exactly a checkout and "
                                       f"'{TRIPWIRE_RUN}'")
    for f, (job_id, job) in jobs.items():
        line = job.line
        # Reaches the gate through needs (a cycle or an unknown id does not).
        if f != GATE_JOB:
            seen, todo, reached = set(), list(_needs_of(job)), False
            while todo:
                n = todo.pop()
                if n == GATE_JOB:
                    reached = True
                    break
                if n in seen or n not in jobs:
                    continue
                seen.add(n)
                todo += _needs_of(jobs[n][1])
            if not reached:
                c.add(line, "L15", f"job '{job_id}' must need '{GATE_JOB}' (directly or through the jobs it needs)")
        items = None
        for _, v in _folded_get(job, "runs-on"):
            items = _runs_on_items(v)
        if not items or FUZZ_RUNNER_LABEL not in items:
            c.add(job.key_lines.get("runs-on", line), "L15",
                  f"job '{job_id}': runs-on must name the fuzz runner label {FUZZ_RUNNER_LABEL}")
        tos = _folded_get(job, "timeout-minutes")
        to = _s(tos[0][1]) if len(tos) == 1 else None
        if to is None or not re.fullmatch(r"[0-9]+", to.strip()):
            c.add(line, "L15", f"job '{job_id}': timeout-minutes must be a literal number of minutes")
        elif any((_s(v) or "").casefold() == "fuzz" for st in _folded_steps(job) for _, v in _folded_get(st, "id")):
            want = NIGHTLY_TIMEOUTS[key]
            if int(to.strip()) != want:
                c.add(job.key_lines.get("timeout-minutes", line), "L15",
                      f"job '{job_id}': the fuzz job's timeout-minutes must be {want}")
        if _folded_get(job, "strategy"):
            c.add(line, "L15", f"job '{job_id}': no strategy or matrix (a matrix value names the job in the log)")
        if _folded_get(job, "continue-on-error") or any(_folded_get(st, "continue-on-error")
                                                         for st in _folded_steps(job)):
            c.add(line, "L15", f"job '{job_id}': no continue-on-error (a red result must stay red)")
        names = [job_id] + [_s(v) or "" for _, v in _folded_get(job, "name")]
        for st in _folded_steps(job):
            names += [_s(v) or "" for k in ("name", "id") for _, v in _folded_get(st, k)]
        if any(_TARGET_NAME_RE.search(n) for n in names):
            c.add(line, "L15", f"job '{job_id}': a job or step name or id holds a fuzz target name")
        if any("${{" in n for n in names):
            c.add(line, "L15", f"job '{job_id}': no expression in a job or step name")


# L16: a traced shell prints every command line, paths and target names
# included, to the public log. Checked word by word: `set` with an option
# word holding x, a shell (bash, sh, ...) whose options before its script
# hold x (long options and -o/+o values skipped), the word xtrace anywhere
# (set -o xtrace, shopt -os xtrace, bash -o xtrace), and the variables that
# turn tracing on from outside (SHELLOPTS, BASHOPTS, BASH_ENV, ENV) in a
# run value or in any env of the workflow, the job or a step.
_SHELL_NAMES = {"bash", "sh", "dash", "ksh", "mksh", "zsh", "rbash"}
_CMD_WRAPPERS = {"exec", "command", "builtin", "nohup", "time", "nice", "env", "sudo", "!", "if", "then",
                 "else", "elif", "do", "while", "until"}
_CMD_SPLIT_RE = re.compile(r"\n|;|&&|\|\||\||&|\(|\)|\{|\}|`|\$\(")
_ASSIGN_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*=.*")
_X_CLUSTER_RE = re.compile(r"[-+][A-Za-z]*x[A-Za-z]*")
_XTRACE_WORD_RE = re.compile(r"(?i)(?<![A-Za-z0-9_])xtrace(?![A-Za-z0-9_])")
_TRACE_VARS = ("SHELLOPTS", "BASHOPTS", "BASH_ENV", "ENV")
_TRACE_VAR_RE = re.compile(r"(?<![A-Za-z0-9_])(?:" + "|".join(_TRACE_VARS) + r")(?![A-Za-z0-9_])")


def traces(text: str) -> bool:
    """True when the shell text `text` (a run value or a shell value) can
    turn on xtrace."""
    if _XTRACE_WORD_RE.search(text) or _TRACE_VAR_RE.search(text):
        return True
    for part in _CMD_SPLIT_RE.split(text):
        words = [w.strip("\"'") for w in part.split()]
        i = 0
        while i < len(words):
            w = words[i]
            if _ASSIGN_RE.fullmatch(w) or w in _CMD_WRAPPERS or (w.startswith("-") and i > 0
                                                                  and words[i - 1] in _CMD_WRAPPERS):
                i += 1
                continue
            break
        if i >= len(words):
            continue
        cmd, args = words[i].rsplit("/", 1)[-1], words[i + 1:]
        if cmd == "set" and any(_X_CLUSTER_RE.fullmatch(a) for a in args):
            return True
        if cmd in _SHELL_NAMES:
            j = 0
            while j < len(args):
                a = args[j]
                if a == "--" or not a.startswith(("-", "+")):
                    break
                if a in ("-o", "+o", "-O", "+O"):
                    j += 2
                    continue
                if not a.startswith("--") and _X_CLUSTER_RE.fullmatch(a):
                    return True
                j += 1
    return False


def _trace_env(holder: Map) -> Optional[str]:
    for _, env in _folded_get(holder, "env"):
        if isinstance(env, Map):
            for k in env:
                if k.strip().upper() in _TRACE_VARS:
                    return k
    return None


def _rule_l16(c: _Ctx) -> None:
    nightly = nightly_key(c.name) is not None
    wf_shell = _default_shell(c.doc) or ""
    wf_env = _trace_env(c.doc) if isinstance(c.doc, Map) else None
    for job_id, job in _jobs(c.doc):
        if not (nightly or _fuzz_run_job(job_id, job)):
            continue
        if wf_env:
            c.add(1, "L16", f"job '{job_id}': no {wf_env} in the workflow's env (it can turn on xtrace)")
        if _trace_env(job):
            c.add(job.line, "L16", f"job '{job_id}': no {_trace_env(job)} in the job's env (it can turn on xtrace)")
        shells = [wf_shell, _default_shell(job) or ""]
        for st in _folded_steps(job):
            run = _step_text(st, "run")
            if traces(run):
                c.add(st.key_lines.get("run", st.line), "L16",
                      f"job '{job_id}': no xtrace (set -x) in a fuzz job: it prints command lines to the log")
            if _trace_env(st):
                c.add(st.line, "L16", f"job '{job_id}': no {_trace_env(st)} in a step's env (it can turn on xtrace)")
            shells.append(_step_text(st, "shell"))
        if any(traces(sh) for sh in shells if sh):
            c.add(job.line, "L16", f"job '{job_id}': no shell with -x in a fuzz job")


# L17: the documentation site is deployed from release.yml only, by one job
# holding the Pages and OIDC permissions and nothing that runs repository
# code. The github-pages environment allows main only; this keeps a second
# path to Pages out of every workflow file.
PAGES_FILE = "release.yml"
PAGES_UPLOAD_JOB = "docs-assemble"
PAGES_DEPLOY_JOB = "docs-deploy"
# Each Pages action and the one job of PAGES_FILE that may use it.
PAGES_ACTIONS = {"actions/configure-pages": PAGES_DEPLOY_JOB,
                 "actions/upload-pages-artifact": PAGES_UPLOAD_JOB,
                 "actions/deploy-pages": PAGES_DEPLOY_JOB}
PAGES_ENVIRONMENT = "github-pages"
PAGES_DEPLOY_PERMISSIONS = {"pages": "write", "id-token": "write"}
# The jobs of PAGES_FILE that may request an OIDC token: the attestation
# and the Pages deploy.
ID_TOKEN_JOBS = ("attach", PAGES_DEPLOY_JOB)
RELEASE_LINUX_LABELS = ["self-hosted", "release", "release-linux"]
# Scalar permissions that grant no write.
_NO_WRITE_SCALARS = ("read-all", "{}")
# What the jobs holding pages or id-token write may hold: nothing that
# changes what their actions run (env such as NODE_OPTIONS, a container,
# services, defaults) and nothing that lets them fail unnoticed.
TOKEN_JOB_KEYS = {"attach": ("name", "needs", "if", "runs-on", "timeout-minutes", "permissions", "steps"),
                  PAGES_DEPLOY_JOB: ("name", "needs", "if", "runs-on", "timeout-minutes", "environment",
                                     "permissions", "steps")}
# The only env names attach's steps may set.
ATTACH_STEP_ENV = ("GH_TOKEN", "GH_REPO", "TAG")
# docs-deploy's steps: the wrong-OS guard and the two Pages actions.
PAGES_GUARD_KEYS = ("name", "if", "shell", "run")
PAGES_ACTION_KEYS = ("name", "id", "if", "uses")


def _pages_action(uses: Optional[str]) -> Optional[str]:
    u = (uses or "").split("@")[0].strip().casefold()
    for a in PAGES_ACTIONS:
        if u == a or u.startswith(a + "/"):
            return a
    return None


def _grants_write(perms: Node, key: str) -> bool:
    """True when a `permissions` value may grant `key` write: write-all (or
    any scalar but read-all and {}), or the key with a value other than
    read or none."""
    if isinstance(perms, Scalar):
        return str(perms).strip().casefold() not in _NO_WRITE_SCALARS
    if isinstance(perms, Map):
        return any((_s(v) or "").strip().casefold() not in ("read", "none") for _, v in _folded_get(perms, key))
    return perms is not None


def _rule_l17(c: _Ctx) -> None:
    pages_file = c.name == PAGES_FILE
    if isinstance(c.doc, Map) and pages_file:
        # Workflow-level env and defaults would reach the token jobs.
        for key in ("env", "defaults"):
            for k, _ in _folded_get(c.doc, key):
                c.add(c.doc.key_lines.get(k, 1), "L17", f"{PAGES_FILE} has no workflow-level {key} "
                                                        "(it would reach the jobs holding an OIDC token)")
    if isinstance(c.doc, Map):
        for k, perms in _folded_get(c.doc, "permissions"):
            for key in ("pages", "id-token"):
                if _grants_write(perms, key):
                    c.add(c.doc.key_lines.get(k, 1), "L17",
                          f"the workflow's permissions must not grant {key} write (give it to one job)")
    for job_id, job in _jobs(c.doc):
        jid = job_id.casefold()
        for k, perms in _folded_get(job, "permissions"):
            line = job.key_lines.get(k, job.line)
            if _grants_write(perms, "pages") and not (pages_file and jid == PAGES_DEPLOY_JOB):
                c.add(line, "L17", f"job '{job_id}': pages write only in {PAGES_FILE}'s {PAGES_DEPLOY_JOB}")
            if _grants_write(perms, "id-token") and not (pages_file and jid in ID_TOKEN_JOBS):
                c.add(line, "L17", f"job '{job_id}': id-token write only in {PAGES_FILE}'s "
                                   f"{' and '.join(ID_TOKEN_JOBS)}")
        uses = [(job.key_lines.get(k, job.line), _s(v)) for k, v in _folded_get(job, "uses")]
        uses += [(st.key_lines.get(k, st.line), _s(v)) for st in _folded_steps(job) for k, v in _folded_get(st, "uses")]
        for line, u in uses:
            action = _pages_action(u)
            if action is not None and not (pages_file and jid == PAGES_ACTIONS[action]):
                c.add(line, "L17", f"job '{job_id}': {action} only in {PAGES_FILE}'s job {PAGES_ACTIONS[action]}")
        if pages_file and jid in TOKEN_JOB_KEYS:
            _token_job(c, job_id, job, TOKEN_JOB_KEYS[jid])
        if pages_file and jid in (PAGES_UPLOAD_JOB, PAGES_DEPLOY_JOB):
            for holder in [job] + _folded_steps(job):
                for k, _ in _folded_get(holder, "continue-on-error"):
                    c.add(holder.key_lines.get(k, holder.line), "L17", f"job '{job_id}': no continue-on-error")
        if pages_file and jid == PAGES_DEPLOY_JOB:
            _pages_deploy_job(c, job_id, job)


def _token_job(c: _Ctx, job_id: str, job: Map, allowed: Tuple[str, ...]) -> None:
    for k in job:
        if k.casefold() not in allowed:
            c.add(job.key_lines.get(k, job.line), "L17",
                  f"job '{job_id}': no key {k} in a job holding an OIDC token (only {', '.join(allowed)})")
    if job_id.casefold() != "attach":
        return
    for st in _folded_steps(job):
        for k, _ in _folded_get(st, "continue-on-error"):
            c.add(st.key_lines.get(k, st.line), "L17", f"job '{job_id}': no continue-on-error")
        for _, env in _folded_get(st, "env"):
            names = list(env) if isinstance(env, Map) else [str(env)]
            for n in names:
                if n.casefold() not in {e.casefold() for e in ATTACH_STEP_ENV}:
                    c.add(st.line, "L17", f"job '{job_id}': a step's env holds only {', '.join(ATTACH_STEP_ENV)}")


def _pages_deploy_job(c: _Ctx, job_id: str, job: Map) -> None:
    where = f"job '{job_id}'"
    envs = _folded_get(job, "environment")
    names = []
    for _, env in envs:
        if isinstance(env, Map):
            names += [_s(v) for _, v in _folded_get(env, "name")]
        else:
            names.append(_s(env))
    if len(envs) != 1 or names != [PAGES_ENVIRONMENT]:
        c.add(job.line, "L17", f"{where}: environment must be exactly {PAGES_ENVIRONMENT} (a scalar, or a block "
                               "mapping whose name is that)")
    perms = _folded_get(job, "permissions")
    got = {k.casefold(): (_s(v) or "").strip() for k, v in perms[0][1].items()} \
        if len(perms) == 1 and isinstance(perms[0][1], Map) else None
    if got != PAGES_DEPLOY_PERMISSIONS:
        c.add(job.line, "L17", f"{where}: permissions must be exactly pages: write and id-token: write")
    runs_on = [_list_values(v) for _, v in _folded_get(job, "runs-on")]
    if runs_on != [RELEASE_LINUX_LABELS]:
        c.add(job.line, "L17", f"{where}: runs-on must be exactly {RELEASE_LINUX_LABELS}")
    if _folded_get(job, "uses"):
        c.add(job.line, "L17", f"{where}: must not call a workflow")
    # Nothing from the repository runs here: no checkout, no run: but the
    # wrong-OS guard, and no action but the two Pages actions, each step
    # with its few keys only (no env, with or continue-on-error).
    for st in _folded_steps(job):
        line = st.line
        uses = _step_text(st, "uses")
        keys = PAGES_GUARD_KEYS if _folded_get(st, "run") else PAGES_ACTION_KEYS
        for k in st:
            if k.casefold() not in keys:
                c.add(st.key_lines.get(k, line), "L17", f"{where}: no step key {k} (only {', '.join(keys)})")
        if _folded_get(st, "run"):
            if uses or not wrong_os_guard(_step_text(st, "if") or None, _step_text(st, "run")):
                c.add(line, "L17", f"{where}: no run: step but the wrong-OS guard")
        elif _is_checkout_uses(uses):
            c.add(line, "L17", f"{where}: no checkout (nothing from the repository runs here)")
        elif _pages_action(uses) not in ("actions/configure-pages", "actions/deploy-pages"):
            c.add(line, "L17", f"{where}: no step but the wrong-OS guard, configure-pages and deploy-pages")


RULES =(_rule_l0, _rule_l1, _rule_l2, _rule_l3, _rule_l4, _rule_l5, _rule_l6, _rule_l7, _rule_l8,
         _rule_l9, _rule_l10, _rule_l12, _rule_l13, _rule_l14, _rule_l15, _rule_l16, _rule_l17)


# --------------------------------------------------------------------------
# L11: the parsed layer. The rules above read raw text, and each new YAML
# spelling (escapes, aliases, explicit keys, other line breaks, ...) was a
# new way past them. This layer lets a real YAML parser (PyYAML) decode the
# file and checks the decoded values, so a spelling that hides `${{`, a
# fetch word, a forbidden name or a key from the text cannot hide it from
# the parser.
# --------------------------------------------------------------------------

try:
    import yaml as _yaml
except ImportError:          # a Python without PyYAML
    _yaml = None

_yaml_notice_given = False

_CORE_SCHEMA = (
    ("tag:yaml.org,2002:null", r"^(?:~|null|Null|NULL|)$", ["~", "n", "N", ""]),
    ("tag:yaml.org,2002:bool", r"^(?:true|True|TRUE|false|False|FALSE)$", list("tTfF")),
    ("tag:yaml.org,2002:int", r"^(?:[-+]?[0-9]+|0o[0-7]+|0x[0-9a-fA-F]+)$", list("-+0123456789")),
    ("tag:yaml.org,2002:float",
     r"^(?:[-+]?(?:\.[0-9]+|[0-9]+(?:\.[0-9]*)?)(?:[eE][-+]?[0-9]+)?"
     r"|[-+]?\.(?:inf|Inf|INF)|\.(?:nan|NaN|NAN))$", list("-+.0123456789")),
)


def _make_strict_loader(base):
    """A safe loader whose plain-scalar typing is YAML 1.2's core schema
    (what GitHub's parser applies), not PyYAML's YAML 1.1: `on`, `no` and
    `off` stay strings, booleans are only true/True/TRUE/false/False/FALSE,
    and `<<` is a plain key. Anchors, aliases and tags are refused before
    composing (_events_ok); merge, duplicate and non-string keys while
    walking (_to_node)."""
    cls = type("_StrictLoader", (base,), {"yaml_implicit_resolvers": {}})
    for tag, rx, first in _CORE_SCHEMA:
        cls.add_implicit_resolver(tag, re.compile(rx), first)
    return cls


if _yaml is not None:
    # The libyaml-backed loader when PyYAML was built with it.
    _StrictLoader = _make_strict_loader(getattr(_yaml, "CSafeLoader", None) or _yaml.SafeLoader)

STR_TAG = "tag:yaml.org,2002:str"
BOOL_TAG = "tag:yaml.org,2002:bool"


class _ParsedError(Exception):
    def __init__(self, line: int, text: str) -> None:
        super().__init__(text)
        self.line = line


def _mark_line(obj) -> int:
    mark = getattr(obj, "start_mark", None)
    return mark.line + 1 if mark is not None else 1


def _events_ok(text: str) -> None:
    """Refuse every anchor, alias and explicit tag: an alias pulls a value
    written elsewhere into a key, and a tag changes how a value is typed."""
    for ev in _yaml.parse(text, Loader=_StrictLoader):
        if isinstance(ev, _yaml.AliasEvent):
            raise _ParsedError(_mark_line(ev), "YAML alias refused")
        if getattr(ev, "anchor", None) is not None:
            raise _ParsedError(_mark_line(ev), "YAML anchor refused")
        if isinstance(ev, (_yaml.ScalarEvent, _yaml.MappingStartEvent, _yaml.SequenceStartEvent)) \
                and ev.tag is not None:
            raise _ParsedError(_mark_line(ev), f"explicit YAML tag {ev.tag!r} refused")


def _to_node(n, findings: List[Tuple[int, str]]) -> Node:
    """A composed YAML node as the Map/Seq/Scalar the rules above read.
    Keys are case-folded (an action's inputs, and possibly GitHub's own
    keywords, match case-insensitively); a key that is not a string, the
    merge key `<<`, and two keys equal after folding are findings."""
    if isinstance(n, _yaml.MappingNode):
        m = Map()
        m.line = _mark_line(n)
        for kn, vn in n.value:
            line = _mark_line(kn)
            if not (isinstance(kn, _yaml.ScalarNode) and kn.tag == STR_TAG):
                findings.append((line, "mapping key that is not a string"))
                continue
            key = kn.value.casefold()
            if key == "<<":
                findings.append((line, "merge key '<<' refused"))
                continue
            if key in m:
                findings.append((line, f"duplicate key '{kn.value}'"))
                continue
            m[key] = _to_node(vn, findings)
            m.key_lines[key] = line
        return m
    if isinstance(n, _yaml.SequenceNode):
        s = Seq()
        s.line = _mark_line(n)
        s.extend(_to_node(x, findings) for x in n.value)
        return s
    if n.tag == "tag:yaml.org,2002:null":
        return None
    sc = Scalar(n.value.lower() if n.tag == BOOL_TAG else n.value)
    sc.line = _mark_line(n)
    sc.tag = n.tag
    return sc


def _uses_ok(v: str) -> bool:
    """L2's predicate: a local path or a full 40-hex commit pin."""
    return v.startswith("./") or SHA_RE.fullmatch(v) is not None


def _strings(node: Node, line: int = 1) -> Iterator[Tuple[int, str]]:
    """Every decoded key and scalar under `node`, with its line."""
    if isinstance(node, Map):
        for key, val in node.items():
            kl = node.key_lines.get(key, node.line)
            yield kl, key
            yield from _strings(val, kl)
    elif isinstance(node, Seq):
        for x in node:
            yield from _strings(x, node.line)
    elif isinstance(node, Scalar):
        yield node.line or line, str(node)


def _walk(node: Node, path: Tuple[str, ...], findings: List[Tuple[int, str]]) -> None:
    """L3 and L10 on every `run`, L2 on every `uses` and L6 on every
    `secrets` key anywhere (an env variable or action input of that name
    included: fail closed), except the mapping `defaults.run` at the
    workflow root or under a job."""
    if isinstance(node, Seq):
        for x in node:
            _walk(x, path + ("[]",), findings)
        return
    if not isinstance(node, Map):
        return
    for key, val in node.items():
        line = node.key_lines.get(key, node.line)
        is_defaults_run = key == "run" and isinstance(val, Map) and (
            path == ("defaults",) or (len(path) == 3 and path[0] == "jobs" and path[2] == "defaults"))
        if key == "run" and not is_defaults_run:
            if not (isinstance(val, Scalar) and val.tag == STR_TAG):
                findings.append((line, "run: value is not a string"))
            else:
                if "${{" in val:
                    findings.append((line, "'${{' inside the decoded run: value (L3)"))
                m = _FETCH_RE.search(val) or _GIT_CLONE_RE.search(val)
                if m:
                    findings.append((line, f"'{m.group(0)}' in the decoded run: value (L10)"))
        elif key == "shell" and isinstance(val, Scalar) and "${{" in val:
            # Any `shell` string (a step's, defaults.run's, fail closed
            # elsewhere): GitHub expands expressions there too.
            findings.append((line, "'${{' inside the decoded shell: value (L3)"))
        elif key == "uses":
            if not (isinstance(val, Scalar) and val.tag == STR_TAG):
                findings.append((line, "uses: value is not a string"))
            elif not _uses_ok(str(val)):
                findings.append((line, f"decoded 'uses: {val}' is neither ./local nor pinned "
                                       "to a 40-hex commit SHA (L2)"))
        elif key == "secrets" and isinstance(val, Scalar) and val.strip().casefold() == "inherit":
            findings.append((line, "decoded 'secrets: inherit' is refused (L6)"))
        _walk(val, path + (key,), findings)


def _decoded_names(doc: Node, findings: List[Tuple[int, str]]) -> None:
    """L1 and L9 on every decoded key and string (comments are the line
    layer's: the parser drops them)."""
    for line, s in _strings(doc):
        for trig in FORBIDDEN_TRIGGERS:
            if re.search(r"(?<![A-Za-z0-9_])" + trig + r"(?![A-Za-z0-9_])", s):
                findings.append((line, f"forbidden trigger or context '{trig}' (L1)"))
        up = s.upper()
        for name in FORBIDDEN_NAMES:
            if name in up:
                findings.append((line, f"{name} must not appear in a workflow file (L9)"))


def _decoded_vcpkg(name: str, doc: Node, findings: List[Tuple[int, str]]) -> None:
    """L5 on decoded strings: a release file, or a job calling
    release-build.yml, names ensure_vcpkg nowhere."""
    if name in RELEASE_FILES:
        scopes = [doc]
    else:
        scopes = [job for _, job in _jobs(doc) if _calls_release_build(job)]
    for scope in scopes:
        for line, s in _strings(scope):
            if "ensure_vcpkg" in s:
                findings.append((line, "decoded ensure_vcpkg where release builds use no vcpkg (L5)"))


def _steps_typed(doc: Node, findings: List[Tuple[int, str]]) -> None:
    """At step level: shell must be a string (run and uses are checked by
    _walk anywhere)."""
    for _, st in _all_steps(doc):
        if "shell" in st and not (isinstance(st["shell"], Scalar) and st["shell"].tag == STR_TAG):
            findings.append((st.key_lines.get("shell", st.line), "shell: value is not a string"))


def lint_parsed(name: str, text: str) -> List[Finding]:
    """The parsed layer (L11) alone: PyYAML decodes the file; L1, L2, L3,
    L5, L6, L9, L10 and the step value types are checked on the decoded
    values, and L4, L7, L8, L12, L13, L14, L15, L16 and L17 run on the decoded document. Without PyYAML:
    one finding when GITHUB_ACTIONS is true (fail closed in CI), else one
    notice on stderr and no findings."""
    global _yaml_notice_given
    out: List[Finding] = []
    if _yaml is None:
        if os.environ.get("GITHUB_ACTIONS") == "true":
            return [Finding(name, 1, "L11", "PyYAML is not importable: the parsed layer cannot run")]
        if not _yaml_notice_given:
            print("lint_workflows: PyYAML not importable; the parsed layer (L11) is skipped",
                  file=sys.stderr)
            _yaml_notice_given = True
        return out
    found: List[Tuple[int, str]] = []
    try:
        _events_ok(text)
        root = _yaml.compose(text, Loader=_StrictLoader)
    except _ParsedError as e:
        return [Finding(name, e.line, "L11", str(e))]
    except _yaml.YAMLError as e:
        mark = getattr(e, "problem_mark", None)
        first = str(e).strip().splitlines()[0] if str(e).strip() else type(e).__name__
        return [Finding(name, mark.line + 1 if mark is not None else 1, "L11",
                        f"YAML parse error: {first}")]
    doc = _to_node(root, found) if root is not None else None
    _walk(doc, (), found)
    _decoded_names(doc, found)
    _decoded_vcpkg(name, doc, found)
    _steps_typed(doc, found)
    ctx = _Ctx(name, [], doc)
    _rule_l4(ctx)
    _rule_l7(ctx)
    _rule_l8(ctx)
    _rule_l12(ctx)
    _rule_l13(ctx)
    _rule_l14(ctx)
    _rule_l15(ctx)
    _rule_l16(ctx)
    _rule_l17(ctx)
    for f in ctx.findings:
        found.append((f.line, f"{f.text} ({f.rule})"))
    for line, text_ in found:
        out.append(Finding(name, line, "L11", text_))
    return out


def lint_text(name: str, text: str) -> List[Finding]:
    doc, unread = parse_yaml_unread(text)
    ctx = _Ctx(name, _split_lines(text), doc, unread)
    for rule in RULES:
        rule(ctx)
    return sorted(ctx.findings + lint_parsed(name, text), key=lambda f: (f.line, f.rule))


def lint_paths(paths: List[Path]) -> List[Finding]:
    files: List[Path] = []
    for p in paths:
        if p.is_dir():
            files += sorted(list(p.glob("*.yml")) + list(p.glob("*.yaml")))
        else:
            files.append(p)
    out: List[Finding] = []
    for f in files:
        out += lint_text(f.name, f.read_text(encoding="utf-8"))
    return out


def main(argv: List[str]) -> int:
    if not argv:
        print(__doc__.strip().splitlines()[-3], file=sys.stderr)
        return 2
    paths = [Path(a) for a in argv]
    missing = [str(p) for p in paths if not p.exists()]
    if missing:
        print(f"lint_workflows: not found: {', '.join(missing)}", file=sys.stderr)
        return 2
    findings = lint_paths(paths)
    for f in findings:
        print(f)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
