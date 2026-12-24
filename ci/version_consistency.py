#!/usr/bin/env python3
"""Check that blfx's version has one source and release-please can bump it
(stdlib only).

release-please keeps the version in .release-please-manifest.json and
rewrites it in CMakeLists.txt on the line annotated for its generic updater.
This refuses any state in which the two could drift or a second version
source could appear:

- the VERSION of the one `project(blfx ...)` call equals the manifest's
  "." entry, and the manifest holds no other entry;
- that project() line carries the `# x-release-please-version` annotation,
  and no other line of CMakeLists.txt holds an x-release-please annotation
  (the updater would rewrite every version on such a line);
- release-please-config.json lists CMakeLists.txt as a generic extra file
  of its one package "." and its bootstrap-sha is 40 lower-case hex digits;
- there is no version.txt, and vcpkg.json has no version field
  (`version`, `version-string`, `version-semver`, `version-date`, ...);
- pyproject.toml has no project.version: it is dynamic, read from the
  project() line of CMakeLists.txt.

Usage: version_consistency.py [<repository root>]   (default: .)
Exit 0 when consistent, 1 with one `::error::` line per finding, 2 on a
usage error.
"""

from __future__ import annotations

import json
import re
import sys
import tomllib
from pathlib import Path
from typing import List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))

import project_version  # noqa: E402

ANNOTATION = "x-release-please-version"
_PROJECT_LINE = re.compile(r"(?i)^\s*project\s*\(\s*blfx\s+VERSION\s+\d+\.\d+\.\d+[\s)]")
_ANNOTATED = re.compile(r"#\s*" + re.escape(ANNOTATION) + r"\s*$")
_SHA = re.compile(r"[0-9a-f]{40}")
_VERSION = re.compile(r"\d+\.\d+\.\d+")
_VERSION_IN_TEXT = re.compile(r"(?<![0-9])(?<![0-9]\.)[0-9]+\.[0-9]+\.[0-9]+(?![0-9])")


def _load_json(path: Path, findings: List[str]) -> Optional[object]:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, ValueError) as e:
        findings.append(f"{path.name}: cannot be read as JSON ({e.__class__.__name__})")
        return None


def check(root: Path) -> List[str]:
    findings: List[str] = []

    cmake = root / "CMakeLists.txt"
    version = None
    try:
        text = cmake.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as e:
        findings.append(f"CMakeLists.txt: cannot be read ({e.__class__.__name__})")
        text = None
    if text is not None:
        try:
            version = project_version.read_version(text)
        except project_version.VersionError as e:
            findings.append(f"CMakeLists.txt: {e}")
        lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
        annotated = [i for i, ln in enumerate(lines) if "x-release-please" in ln]
        project = [i for i, ln in enumerate(lines) if _PROJECT_LINE.match(ln)]
        if len(project) != 1 or not _ANNOTATED.search(lines[project[0]]):
            findings.append(f"CMakeLists.txt: the project(blfx VERSION X.Y.Z ...) line must end with "
                            f"`# {ANNOTATION}`, so release-please bumps it")
        if [i for i in annotated if i not in project]:
            findings.append("CMakeLists.txt: an x-release-please annotation on a line other than "
                            "project(): release-please would rewrite the versions on it")

    manifest = _load_json(root / ".release-please-manifest.json", findings)
    if manifest is not None:
        if not isinstance(manifest, dict) or sorted(manifest) != ["."]:
            findings.append(".release-please-manifest.json: must hold exactly the one entry \".\"")
        elif not isinstance(manifest["."], str) or not _VERSION.fullmatch(manifest["."]):
            findings.append(".release-please-manifest.json: \".\" must be X.Y.Z")
        elif version is not None and manifest["."] != version:
            findings.append(f".release-please-manifest.json says {manifest['.']}, "
                            f"CMakeLists.txt says {version}")

    config = _load_json(root / "release-please-config.json", findings)
    if config is not None:
        if not isinstance(config, dict):
            findings.append("release-please-config.json: not a JSON object")
        else:
            sha = config.get("bootstrap-sha")
            if not isinstance(sha, str) or not _SHA.fullmatch(sha):
                findings.append("release-please-config.json: bootstrap-sha must be 40 lower-case hex digits")
            pkgs = config.get("packages")
            extra = pkgs.get(".", {}).get("extra-files") if isinstance(pkgs, dict) and \
                isinstance(pkgs.get("."), dict) else None
            if not isinstance(pkgs, dict) or sorted(pkgs) != ["."] or not isinstance(extra, list) or \
                    {"type": "generic", "path": "CMakeLists.txt"} not in extra:
                findings.append("release-please-config.json: the one package \".\" must list CMakeLists.txt "
                                "as a generic extra file")

    if (root / "version.txt").exists():
        findings.append("version.txt: a second version source; the version lives in CMakeLists.txt only")

    vcpkg = _load_json(root / "vcpkg.json", findings)
    if vcpkg is not None:
        if not isinstance(vcpkg, dict):
            findings.append("vcpkg.json: not a JSON object")
        else:
            for key in sorted(k for k in vcpkg if k.lower().startswith("version")):
                findings.append(f"vcpkg.json: field {key!r} is a second version source")

    findings += _python_findings(root, text or "", version)
    findings += _docs_findings(root)
    return findings


def _python_findings(root: Path, cmake: str, version: Optional[str]) -> List[str]:
    findings: List[str] = []
    pyproject = root / "pyproject.toml"
    try:
        doc = tomllib.loads(pyproject.read_text(encoding="utf-8"))
        project = doc["project"]
        source = doc["tool"]["scikit-build"]["metadata"]["version"]
        if "version" in project or "version" not in project["dynamic"]:
            findings.append("pyproject.toml: project.version is a second version source; it must be dynamic")
        m = re.search(source["regex"], cmake, re.MULTILINE)
        if source["input"] != "CMakeLists.txt" or m is None or m.group("value") != version:
            findings.append("pyproject.toml: the version is not read from CMakeLists.txt's project() line")
    except (OSError, UnicodeDecodeError, tomllib.TOMLDecodeError, KeyError, TypeError, IndexError, re.error) as e:
        findings.append(f"pyproject.toml: no version read from CMakeLists.txt ({e.__class__.__name__})")
    return findings


def _docs_findings(root: Path) -> List[str]:
    """The documentation build takes its version from CMakeLists.txt (it
    passes BLFX_DOCS_VERSION to doxygen), so neither of its configs may
    hold one."""
    findings: List[str] = []
    doxyfile = root / "Doxyfile"
    if doxyfile.exists():
        try:
            lines = doxyfile.read_text(encoding="utf-8").splitlines()
        except (OSError, UnicodeDecodeError) as e:
            return [f"Doxyfile: cannot be read ({e.__class__.__name__})"]
        numbers = [ln.split("=", 1)[1].strip() for ln in lines
                   if re.match(r"\s*PROJECT_NUMBER\s*\+?=", ln)]
        if numbers != ["$(BLFX_DOCS_VERSION)"]:
            findings.append("Doxyfile: PROJECT_NUMBER must be set once, to $(BLFX_DOCS_VERSION): the docs "
                            "build passes the version from CMakeLists.txt")
    toml = root / "zensical.toml"
    if toml.exists():
        try:
            doc = tomllib.loads(toml.read_text(encoding="utf-8"))
        except (OSError, UnicodeDecodeError, tomllib.TOMLDecodeError) as e:
            return findings + [f"zensical.toml: cannot be read as TOML ({e.__class__.__name__})"]

        def walk(value, where):
            if isinstance(value, dict):
                for key, sub in value.items():
                    path = f"{where}.{key}" if where else key
                    if key == "version":
                        if path != "project.extra.version":
                            findings.append(f"zensical.toml: key {path} is a second version source")
                        elif not isinstance(sub, dict) or not set(sub) <= {"provider", "default"}:
                            findings.append("zensical.toml: project.extra.version may hold only provider "
                                            "and default")
                    walk(key, path + " (key)")
                    walk(sub, path)
            elif isinstance(value, list):
                for sub in value:
                    walk(sub, where)
            elif isinstance(value, str) and _VERSION_IN_TEXT.search(value):
                findings.append(f"zensical.toml: {where} holds a version number")

        walk(doc, "")
    return findings


def main(argv: Optional[List[str]] = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    if len(args) > 1 or (args and args[0].startswith("-")):
        print("usage: version_consistency.py [<repository root>]", file=sys.stderr)
        return 2
    root = Path(args[0] if args else ".")
    findings = check(root)
    for f in findings:
        print("::error::version_consistency: " + f)
    if findings:
        return 1
    print("version_consistency: one version source, annotated for release-please")
    return 0


if __name__ == "__main__":
    sys.exit(main())
