#!/usr/bin/env python3
"""The page checks of ci/docs_build.py, run under the pinned docs venv
(html5lib, which parses as a browser does), without network.

Usage: docs_html_checks.py <payload.json>
The payload names the site root, each page (path, kind, version root), the
allowlisted inline script texts, the policy, the site origin, the theme
bundle path, the __config keys, the raw http-equiv count per page kind and
each version root's API tab row ([text, href] pairs).
Each finding is printed as `<path>: <rule>: <text>`; exit 0 when there is
none, 1 otherwise.

csp-control-chars     strict UTF-8; no C0 control but TAB, LF, FF, CR
csp-http-equiv-count  the raw `http-equiv` count equals the kind's count
csp-link-count        the raw `<link` count equals the parsed link elements
csp-prefix            head's first element is the policy meta, the only one
csp-http-equiv        every other http-equiv meta is doxygen's pair or the
                      root redirect
csp-refused-element   no noscript, template or select
csp-scripts           srcless scripts only allowlisted (one __config JSON
                      per guide page, exact keys); src only the bundle; no
                      script at all on an API page; no on* attribute, no
                      script URL scheme, no style element
doc-urls              absolute URLs only as a href, link canonical/alternate
                      to the site, or a w3.org xmlns; no backslash in a URL;
                      no absolute url() or @import in a style attribute
api-link              relative href/src of a guide page resolve in the site;
                      each version root holds api/index.html; on an API
                      page each <link href>, and each relative <a href>
                      leaving the page's directory, resolves inside its
                      version root (absolute ones: doc-urls, api-template)
api-template          each API page: one header.bx-header holding one
                      nav.bx-tabs whose (text, href) pairs are its version
                      root's tab row, one footer.bx-footer, the blfx-api.css
                      stylesheet linked and present; no absolute URL (a
                      scheme, // or a backslash) in the header or footer
"""

import json
import os
import posixpath
import re
import sys
from urllib.parse import unquote

import html5lib

NS = "{http://www.w3.org/1999/xhtml}"
URL_ATTRS = {"href", "src", "action", "formaction", "poster", "data", "cite", "background", "manifest",
             "srcset", "imagesrcset", "ping", "xlink:href", "{http://www.w3.org/1999/xlink}href", "codebase", "longdesc",
             "usemap", "icon", "profile", "archive", "classid", "lowsrc", "dynsrc"}
SCHEME = re.compile(r"^([A-Za-z][A-Za-z0-9+.-]*):")
DOXYGEN_META = {("content-type", "text/xhtml;charset=UTF-8"), ("x-ua-compatible", "IE=11")}


def preprocess(value):
    """A URL as a browser reads it: leading/trailing C0 and space stripped,
    tab and newline removed."""
    value = value.strip("".join(chr(c) for c in range(0x21)))
    return re.sub(r"[\t\n\r]", "", value)


def local(tag):
    """The local name in any namespace: an SVG or MathML script, style or
    href is matched like an HTML one."""
    return tag.rsplit("}", 1)[1] if tag.startswith("{") else tag


def check_page(root, page, cfg, out):
    rel, kind, vroot = page["path"], page["kind"], page["root"]

    def add(rule, text):
        out.append(f"{rel}: {rule}: {text}")

    with open(os.path.join(root, rel), "rb") as fh:
        data = fh.read()
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError as e:
        add("csp-control-chars", f"not UTF-8 ({e.reason} at byte {e.start})")
        return
    bad = sorted({hex(ord(c)) for c in text if ord(c) < 0x20 and c not in "\t\n\x0c\r"})
    if bad:
        add("csp-control-chars", f"C0 controls {bad}")
    want = cfg["counts"][kind]
    got = text.lower().count("http-equiv")
    if got != want:
        add("csp-http-equiv-count", f"{got} http-equiv, {want} expected for a {kind} page")
    tree = html5lib.HTMLParser(tree=html5lib.getTreeBuilder("etree"), namespaceHTMLElements=True).parse(
        text, scripting=True)
    elements = list(tree.iter())
    links = [e for e in elements if e.tag == NS + "link"]
    if text.lower().count("<link") != len(links):
        add("csp-link-count", f"{text.lower().count('<link')} raw <link, {len(links)} parsed")
    head = tree.find(NS + "head")
    first = next(iter(head), None) if head is not None else None
    if first is None or first.tag != NS + "meta" or \
            (first.get("http-equiv") or "").lower() != "content-security-policy" or \
            first.get("content") != cfg["policy"]:
        add("csp-prefix", "head's first element is not the policy meta")
    configs = 0
    for e in elements:
        tag = local(e.tag) if isinstance(e.tag, str) else ""
        if tag in ("noscript", "template", "select"):
            add("csp-refused-element", f"<{tag}>")
        if tag == "style":
            add("csp-scripts", "a <style> element")
        if tag == "meta" and e.get("http-equiv") is not None:
            name = e.get("http-equiv").lower()
            content = e.get("content") or ""
            if name == "content-security-policy":
                if e is not first:
                    add("csp-prefix", "a second or misplaced policy meta")
            elif kind == "api" and (name, content) in DOXYGEN_META:
                pass
            elif kind == "root-index" and name == "refresh" and content == "0; url=latest/":
                pass
            else:
                add("csp-http-equiv", f"http-equiv {name!r} content {content[:60]!r}")
        if tag == "script" and kind == "api":
            # The API pages load no script (doxygen's are deleted).
            add("csp-scripts", "a <script> on an API page")
        elif tag == "script":
            src = e.get("src")
            body = "".join(e.itertext())
            attrs = dict(e.attrib)
            if src is not None:
                if body.strip():
                    add("csp-scripts", "a script with both src and text")
                ok = kind == "guide" and attrs == {"src": src} and posixpath.normpath(
                    posixpath.join(posixpath.dirname(rel), src)) == vroot + cfg["bundle"]
                if not ok:
                    add("csp-scripts", f"script src {src[:80]!r} with attributes {sorted(attrs)}")
            elif attrs and attrs != {"id": "__config", "type": "application/json"}:
                add("csp-scripts", f"an inline script with attributes {sorted(attrs)}")
            elif attrs and kind == "guide":
                configs += 1
                try:
                    keys = sorted(json.loads(body))
                except (ValueError, TypeError):
                    keys = None
                if keys != sorted(cfg["config_keys"]):
                    add("csp-scripts", f"__config keys {keys}")
            elif body not in cfg["scripts"]:
                add("csp-scripts", f"inline script not on the allowlist: {body[:60]!r}")
        for name, value in e.attrib.items():
            lname = name.lower()
            if local(lname).startswith("on"):
                add("csp-scripts", f"<{tag} {name}=...> handler")
            v = preprocess(value)
            m = SCHEME.match(v)
            if m and m.group(1).lower() in ("javascript", "vbscript", "livescript", "mocha"):
                add("csp-scripts", f"<{tag} {name}> holds a script URL")
            if lname == "style":
                low = v.lower()
                if "\\" in low:
                    # A CSS escape (\\75 rl) can spell url( or @import.
                    add("doc-urls", f"<{tag} style> holds a backslash")
                elif "@import" in low or re.search(r"url\(\s*['\"]?\s*([a-z][a-z0-9+.-]*:|//)", low):
                    add("doc-urls", f"<{tag} style> loads a URL")
            name_l = local(lname)
            if name_l in ("srcset", "imagesrcset"):
                # Comma-separated candidates, each a URL then a descriptor.
                for cand in value.split(","):
                    words = cand.split()
                    if words:
                        check_url(rel, kind, vroot, tag, e, name_l, preprocess(words[0]), cfg, root, add)
            elif name_l == "ping":
                for word in value.split():
                    check_url(rel, kind, vroot, tag, e, name_l, preprocess(word), cfg, root, add)
            elif name_l in URL_ATTRS or lname == "xmlns" or lname.startswith("xmlns:"):
                check_url(rel, kind, vroot, tag, e, name_l, v, cfg, root, add)
    if kind == "guide" and configs > 1:
        add("csp-scripts", f"{configs} __config scripts")
    if kind == "api":
        check_template(root, rel, vroot, elements, cfg, add)


def classes(e):
    return (e.get("class") or "").split()


def absolute_url(name, value):
    """Whether an attribute value is (or, for a list attribute, holds) an
    absolute URL: a scheme, // or a backslash, as a browser reads it."""
    if name in ("srcset", "imagesrcset"):
        words = [c.split()[0] for c in value.split(",") if c.split()]
    elif name == "ping":
        words = value.split()
    else:
        words = [value]
    for w in words:
        v = preprocess(w)
        if SCHEME.match(v) or v.startswith("//") or "\\" in v:
            return True
    return False


def check_template(root, rel, vroot, elements, cfg, add):
    """api-template: the blfx header, tab row and footer on an API page."""
    headers = [e for e in elements if e.tag == NS + "header" and "bx-header" in classes(e)]
    footers = [e for e in elements if e.tag == NS + "footer" and "bx-footer" in classes(e)]
    navs = [e for e in elements if e.tag == NS + "nav" and "bx-tabs" in classes(e)]
    if len(headers) != 1 or len(footers) != 1 or len(navs) != 1:
        add("api-template", f"{len(headers)} header.bx-header, {len(navs)} nav.bx-tabs, {len(footers)} "
            "footer.bx-footer (one of each expected)")
    if len(headers) == 1 and len(navs) == 1 and navs[0] not in list(headers[0].iter()):
        add("api-template", "the tab nav is not inside the header")
    want = cfg.get("tabs", {}).get(vroot)
    if want is None:
        add("api-template", f"no API tab row is known for version root {vroot or '(build)'!r}")
    elif len(navs) == 1:
        got = [["".join(a.itertext()), a.get("href")] for a in navs[0].iter(NS + "a")]
        if got != want:
            add("api-template", f"tab row {got} is not this version's {want}")
    sheets = [e for e in elements if e.tag == NS + "link" and e.get("href") == "blfx-api.css" and
              (e.get("rel") or "").lower().split() == ["stylesheet"]]
    if not sheets:
        add("api-template", "blfx-api.css is not linked as a stylesheet")
    elif not os.path.isfile(os.path.join(root, *posixpath.dirname(rel).split("/"), "blfx-api.css")):
        add("api-template", "blfx-api.css is linked but not in the page's directory")
    for part in headers + footers:
        for e in part.iter():
            if not isinstance(e.tag, str):
                continue
            for name, value in e.attrib.items():
                lname = local(name.lower())
                if (lname in URL_ATTRS or name.lower() in URL_ATTRS) and absolute_url(lname, value):
                    add("api-template", f"<{local(e.tag)} {lname}={value[:60]!r}> in the blfx header or footer is "
                        "an absolute URL")


def check_url(rel, kind, vroot, tag, e, name, v, cfg, root, add):
    if "\\" in v:
        add("doc-urls", f"<{tag} {name}> holds a backslash")
        return
    absolute = bool(SCHEME.match(v)) or v.startswith("//")
    if name == "xmlns" or name.startswith("xmlns:"):
        if not v.startswith(("http://www.w3.org/", "https://www.w3.org/")):
            add("doc-urls", f"xmlns {v[:80]!r}")
        return
    if absolute:
        rels = set((e.get("rel") or "").lower().split())
        if tag == "a" and name == "href" and re.match(r"(?i)(https?://|mailto:)", v):
            return
        if tag == "link" and name == "href" and rels and rels <= {"canonical", "alternate"} and \
                v.startswith(cfg["origin"]):
            return
        if tag == "img" and name == "src" and v.startswith("data:"):
            return
        add("doc-urls", f"<{tag} {name}={v[:80]!r}> is an absolute URL")
        return
    if kind == "api" and name == "href" and tag in ("a", "link"):
        check_api_link(rel, vroot, tag, v, root, add)
        return
    if kind != "guide" or name not in ("href", "src"):
        return
    path = unquote(v.split("#", 1)[0].split("?", 1)[0])
    if not path:
        return
    target = posixpath.normpath(posixpath.join(posixpath.dirname(rel), path))
    if target.startswith("../") or target == "..":
        add("api-link", f"{v[:80]!r} leaves the site")
        return
    full = os.path.join(root, *target.split("/"))
    if path.endswith("/") or os.path.isdir(full):
        full = os.path.join(full, "index.html")
    if not os.path.isfile(full):
        add("api-link", f"{v[:80]!r} does not resolve in the site")


def check_api_link(rel, vroot, tag, v, root, add):
    """An API page's relative <link href>, and its relative <a href>
    leaving the page's directory, resolve to a site file inside the page's
    version root (check_url has already judged absolute URLs)."""
    path = unquote(v.split("#", 1)[0].split("?", 1)[0])
    if not path:
        return
    here = posixpath.dirname(rel)
    if path.startswith("/"):
        add("api-link", f"{v[:80]!r} is root-relative (it leaves the version)")
        return
    target = posixpath.normpath(posixpath.join(here, path))
    if tag == "a" and posixpath.dirname(target) == here and not path.endswith("/"):
        return                  # inside api/: unchecked, as before
    if target == ".." or target.startswith("../") or not (target + "/").startswith(vroot):
        add("api-link", f"{v[:80]!r} leaves the version root {vroot or '(build)'!r}")
        return
    full = os.path.join(root, *target.split("/"))
    if path.endswith("/") or os.path.isdir(full):
        full = os.path.join(full, "index.html")
    if not os.path.isfile(full):
        add("api-link", f"{v[:80]!r} does not resolve in the site")


def main(argv):
    if len(argv) != 2:
        print("usage: docs_html_checks.py <payload.json>", file=sys.stderr)
        return 2
    with open(argv[1], encoding="utf-8") as fh:
        cfg = json.load(fh)
    out = []
    for page in cfg["pages"]:
        check_page(cfg["root"], page, cfg, out)
    for vroot in sorted({p["root"] for p in cfg["pages"] if p["kind"] == "guide"}):
        if not os.path.isfile(os.path.join(cfg["root"], vroot, "api", "index.html")):
            out.append(f"{vroot or '.'}: api-link: api/index.html is missing")
    for f in out:
        print(f)
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
