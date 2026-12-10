#!/usr/bin/env python3
"""The guide checks of ci/docs_build.py, run under the pinned docs venv
(Python-Markdown and the pinned extensions), without network.

Usage: docs_md_checks.py <payload.json>
The payload names the staged root, the guide files (relative paths) and
the pinned extension table. Each finding is printed as
`<path>: <rule>: <text>`; exit 0 when there is none, 1 otherwise.

guide-front-matter  strict UTF-8, no byte-order mark, first line `# `
guide-raw-html      Python-Markdown, with the site's extensions, stashes
                    no raw HTML block and matches no inline HTML tag
guide-headings      no `<`, `>` or `&` in any heading's table-of-contents
                    text (the theme prints some of it unescaped)
"""

import json
import os
import sys

import markdown
from markdown.inlinepatterns import HtmlInlineProcessor


def extensions(table):
    names, configs = [], {}
    for name, conf in table.items():
        if name == "pymdownx":
            for sub, c in conf.items():
                names.append("pymdownx." + sub)
                configs["pymdownx." + sub] = dict(c)
        else:
            names.append(name)
            configs[name] = dict(conf)
    return names, configs


class Recorder:
    def __init__(self):
        self.raw = []


def probe(text, table):
    """(raw HTML seen, toc tokens) for one guide."""
    names, configs = extensions(table)
    md = markdown.Markdown(extensions=names, extension_configs=configs)
    rec = Recorder()

    block = md.preprocessors["html_block"]
    run = block.run

    def recording_run(lines):
        before = len(md.htmlStash.rawHtmlBlocks)
        result = run(lines)
        for item in md.htmlStash.rawHtmlBlocks[before:]:
            rec.raw.append(str(item)[:80])
        return result

    block.run = recording_run

    inline = md.inlinePatterns["html"]

    class RecordingInline(HtmlInlineProcessor):
        def handleMatch(self, m, data):
            rec.raw.append(m.group(0)[:80])
            return super().handleMatch(m, data)

    md.inlinePatterns.register(RecordingInline(inline.pattern, md), "html", 90)
    md.convert(text)
    return rec.raw, getattr(md, "toc_tokens", [])


def toc_names(tokens):
    for t in tokens:
        yield t.get("name", "")
        yield from toc_names(t.get("children", []))


def check(root, files, table):
    out = []
    for rel in files:
        with open(os.path.join(root, rel), "rb") as fh:
            data = fh.read()
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError as e:
            out.append(f"{rel}: guide-front-matter: not UTF-8 ({e.reason} at byte {e.start})")
            continue
        if text.startswith("\ufeff"):
            out.append(f"{rel}: guide-front-matter: starts with a byte-order mark")
            continue
        if not text.startswith("# "):
            out.append(f"{rel}: guide-front-matter: the first line must be a `# ` heading (no front matter)")
        raw, tokens = probe(text, table)
        for r in raw:
            out.append(f"{rel}: guide-raw-html: raw HTML {r!r}")
        for name in toc_names(tokens):
            # toc names are HTML-escaped: a source `&` reads `&amp;`.
            if any(c in name for c in "<>&"):
                out.append(f"{rel}: guide-headings: heading {name[:60]!r} holds <, > or &")
    return out


def main(argv):
    if len(argv) != 2:
        print("usage: docs_md_checks.py <payload.json>", file=sys.stderr)
        return 2
    with open(argv[1], encoding="utf-8") as fh:
        payload = json.load(fh)
    findings = check(payload["root"], payload["files"], payload["extensions"])
    for f in findings:
        print(f)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
