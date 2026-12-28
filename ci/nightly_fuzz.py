#!/usr/bin/env python3
"""The nightly fuzz run: build, then each target for its share of the night,
every output kept on the runner (stdlib only).

The repository and its job logs are public, and a fuzzer's output (the
crash input as text, hex and Base64, the sanitizer report, the stack) is a
reproducer for a bug that may be unfixed in a released version. So this
script sends the output of everything it starts (the tool check, the vcpkg
provisioning, configure, build and every fuzzer) to files on the runner,
and prints nothing but a few fixed lines and the result template of
ci/nightly_count.py; every printed line is checked against that allow-list
first. Its step outputs (mode, state, reason, count, total_s, infra) take
values from the same fixed vocabulary.

Nor does a target's name reach the log another way: each target runs
through a neutral hard link (or copy), <RUNNER_TEMP>/t/target, so its
process name is never a target name (the runner lists the names of
processes it has to end when a job is cancelled). On SIGTERM, SIGINT or
SIGHUP (a cancelled or timed-out job) the script kills the running child's
process group, starts nothing more, prints one fixed line and exits 1; a
child it started also gets SIGKILL if the script dies first (Linux).

Modes:
  night  a scheduled run (or a dispatch of main): runs only when its real
         start is in the nightly window (ci/nightly_window.py), at most once
         per local date (the date guard), with the persistent corpus and
         crash files under $BLFX_CI_CACHE/blfx-nightly-fuzz/
  proof  a workflow_dispatch of any other ref: no window, no date guard,
         60 s per target, a fresh corpus and crash directory under
         $RUNNER_TEMP removed at the end; for proving the workflow red

The runs are in ci/nightly_fuzz_targets (<preset> <target> per line); each
preset is configured and built once (vcpkg manifest mode at the pinned
commit, as ci.yml's fuzz job), the targets and their seed corpus only.
Each target runs in-process from its persistent corpus plus the build's
seeds, with the flags and sanitizer options of ci/nightly_count.py, for
min(15 min, its share of the time left before the end); a target that
would get less than 5 min is not started and the night does not count.

Time: the end is 05:00 local (night mode) or JOB_BUDGET_S after the
script started, whichever is first. Every child has a wall-clock limit
that stops at the end: each build command, and each fuzzer (its time plus
GRACE_S, cut at the end). So a night ends by 05:00 local, and a run ends
before the job's own timeout (240 minutes; JOB_BUDGET_S leaves room for
the steps around this one).

Environment: GITHUB_EVENT_NAME, GITHUB_REF, RUNNER_TEMP, BLFX_CI_CACHE
(night mode), GITHUB_OUTPUT (optional).
Exit 0 with the result in the step outputs; 1 when the result cannot be
reported or a signal stopped the run.
"""

from __future__ import annotations

import sys

try:
    import json
    import os
    import shutil
    import signal
    import subprocess
    import time
    import traceback
    from datetime import datetime, timedelta, timezone
    from pathlib import Path
    from typing import Callable, Dict, List, Mapping, Optional, Sequence, Tuple

    sys.path.insert(0, str(Path(__file__).resolve().parent))

    import nightly_count as nc  # noqa: E402
    import nightly_window as nw  # noqa: E402
except BaseException:           # never a traceback in the public log
    if __name__ == "__main__":
        print("nightly: internal error")
        sys.exit(1)
    raise

REPO = Path(__file__).resolve().parents[1]
TARGETS_FILE = REPO / "ci" / "nightly_fuzz_targets"
CACHE_DIR = "blfx-nightly-fuzz"
PROOF_DIR = "blfx-nightly-proof"
NEUTRAL_DIR = "t"
NEUTRAL_NAME = "target"
MAIN_REF = "refs/heads/main"
SYMBOLIZER = "/usr/bin/llvm-symbolizer-18"
# Variables a child must not see: it could write the job's outputs,
# environment or summary (all public), past this script's checks.
RUNNER_FILES = ("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE")
# A target's wall-clock limit beyond its -max_total_time (cut at the end):
# a fuzzer still running then is killed and counts as an infrastructure
# failure.
GRACE_S = 15 * 60
# The fuzz job's timeout is 240 minutes; checkout, the tripwire and the
# two report steps run in the rest.
JOB_BUDGET_S = 225 * 60
# The merge leaves a corpus aside while it swaps the new one in.
FRESH_SUFFIX = ".merge-new"
ASIDE_SUFFIX = ".merge-old"

PROGRESS = ("nightly: checking the window", "nightly: building", "nightly: fuzzing", "nightly: minimising",
            "nightly: done")
STOPPED_LINE = "nightly: stopped by a signal; nothing more was started"


class Emitter:
    """The only way this script writes to the job log: a line that is not
    one of the fixed progress lines and does not match the result template
    is replaced by a fixed refusal line."""

    def __init__(self, write: Callable[[str], None] = None, extra: Sequence = ()):
        self._write = write or (lambda s: (sys.stdout.write(s + "\n"), sys.stdout.flush()))
        self._extra = tuple(extra)

    def __call__(self, text: str) -> None:
        if text in PROGRESS or text == STOPPED_LINE or nc.LINE_RE.fullmatch(text) or any(
                r.fullmatch(text) for r in self._extra):
            self._write(text)
        else:
            self._write("nightly: (a line outside the template was withheld)")


def read_targets(path: Path = TARGETS_FILE) -> List[Tuple[str, str]]:
    runs: List[Tuple[str, str]] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        ln = raw.strip()
        if not ln or ln.startswith("#"):
            continue
        parts = ln.split()
        if len(parts) != 2:
            raise ValueError("a line of the target list is not '<preset> <target>'")
        runs.append((parts[0], parts[1]))
    if not runs or len(set(runs)) != len(runs):
        raise ValueError("the target list is empty or repeats a run")
    return runs


# Not passed to a child: the runner's command files, and debuginfod (with
# DEBUGINFOD_URLS set, as Ubuntu's login profile does, llvm-symbolizer asks
# a remote server about every crash's binaries: slow, and off the runner).
CHILD_DROPS = RUNNER_FILES + ("DEBUGINFOD_URLS",)
# The longest a target may overrun its budget: even with no cap at the end,
# a hung last target started just before 05:00 is killed well before 05:30.
MAX_GRACE_S = 15 * 60


def child_env(base: Mapping[str, str], extra: Optional[Mapping[str, str]] = None) -> Dict[str, str]:
    env = {k: v for k, v in base.items() if k not in CHILD_DROPS}
    env.update(extra or {})
    return env


# --- children: started in their own process group, stopped on a signal ------

class Stopped(BaseException):
    """A signal asked the run to stop (a cancelled or timed-out job)."""


def _die_with_parent() -> None:
    """In the child before exec: SIGKILL when this script dies (Linux)."""
    try:
        import ctypes
        ctypes.CDLL(None, use_errno=True).prctl(1, signal.SIGKILL)      # PR_SET_PDEATHSIG
    except Exception:
        pass


def _on_signal(signum, frame) -> None:
    for s in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        try:
            signal.signal(s, signal.SIG_IGN)        # one stop; cleanup is not interrupted
        except (OSError, ValueError):
            pass
    raise Stopped()


def install_stop_handlers() -> None:
    for name in ("SIGTERM", "SIGINT", "SIGHUP"):
        s = getattr(signal, name, None)
        if s is not None:
            try:
                signal.signal(s, _on_signal)
            except (OSError, ValueError):
                pass


def run_logged(cmd: Sequence[str], log: Path, env: Mapping[str, str], cwd: Path,
               timeout: Optional[float] = None) -> Optional[int]:
    """Run `cmd` with stdin closed and stdout and stderr appended to `log`.
    The exit status, or None when it could not start or was killed. A
    signal (Stopped) kills the child's process group and goes on up."""
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "ab") as out:
        out.write(("$ " + " ".join(cmd) + "\n").encode("utf-8", "replace"))
        out.flush()
        if timeout is not None and timeout <= 0:
            out.write(b"not started: no time left\n")
            return None
        p: Optional[subprocess.Popen] = None
        try:
            try:
                p = subprocess.Popen(list(cmd), stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                                     env=dict(env), cwd=str(cwd), start_new_session=True,
                                     preexec_fn=_die_with_parent if sys.platform.startswith("linux") else None)
            except OSError as e:
                out.write(f"could not start: {e}\n".encode("utf-8", "replace"))
                return None
            return p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            _kill(p)
            out.write(b"killed: wall-clock limit\n")
            return None
        except BaseException:
            if p is not None:
                _kill(p, wait_s=10)
            raise


def _kill(p: subprocess.Popen, wait_s: float = 60) -> None:
    try:
        if hasattr(os, "killpg"):
            os.killpg(p.pid, 9)
        else:
            p.kill()
    except OSError:
        pass
    try:
        p.wait(timeout=wait_s)
    except subprocess.TimeoutExpired:
        pass


class Infra(Exception):
    """An infrastructure failure; its reason is one of nightly_count.REASONS."""

    def __init__(self, reason: str):
        super().__init__(reason)
        self.reason = reason


def build(runs: Sequence[Tuple[str, str]], btemp: Path, logs: Path, env: Mapping[str, str],
          run: Callable = run_logged, left: Callable[[], Optional[float]] = lambda: None,
          repo: Path = REPO, py: str = sys.executable) -> Dict[str, Path]:
    """Check the tools, provision vcpkg, configure and build each preset's
    targets and seed corpus, each command limited to the time `left()`.
    The build directory of each preset."""
    if run([py, "-I", "ci/check_tools.py", "fuzz"], logs / "tools.log", child_env(env), repo, left()) != 0:
        raise Infra("tools")
    out_file = logs / "vcpkg.outputs"
    out_file.unlink(missing_ok=True)
    if run([py, "-I", "ci/ensure_vcpkg.py", "--manifest", "vcpkg.json"], logs / "vcpkg.log",
           child_env(env, {"GITHUB_OUTPUT": str(out_file)}), repo, left()) != 0:
        raise Infra("vcpkg")
    outs: Dict[str, str] = {}
    try:
        for ln in out_file.read_text(encoding="utf-8").splitlines():
            k, sep, v = ln.partition("=")
            if sep:
                outs[k] = v
    except OSError:
        raise Infra("vcpkg")
    if not all(outs.get(k) for k in ("root", "toolchain", "binary_sources")):
        raise Infra("vcpkg")
    vcpkg_env = {"VCPKG_ROOT": outs["root"], "VCPKG_BINARY_SOURCES": outs["binary_sources"]}
    dirs: Dict[str, Path] = {}
    for preset in dict.fromkeys(p for p, _ in runs):
        b = btemp / preset
        shutil.rmtree(b, ignore_errors=True)
        if run(["cmake", "--preset", preset, "-B", str(b), "-DVCPKG_MANIFEST_MODE=ON",
                f"-DCMAKE_TOOLCHAIN_FILE={outs['toolchain']}", f"-DVCPKG_INSTALLED_DIR={b / 'vcpkg_installed'}"],
               logs / f"configure-{preset}.log", child_env(env, vcpkg_env), repo, left()) != 0:
            raise Infra("configure")
        targets = [t for p, t in runs if p == preset]
        if run(["cmake", "--build", str(b), "--target", *targets, "blfx_fuzz_corpus"],
               logs / f"build-{preset}.log", child_env(env, vcpkg_env), repo, left()) != 0:
            raise Infra("build")
        dirs[preset] = b
    return dirs


def neutral_copy(binary: Path, neutral_dir: Path) -> Path:
    """`binary` under the neutral name NEUTRAL_NAME in `neutral_dir` (a
    hard link, else a copy): the process name of a run is then never a
    target name."""
    neutral_dir.mkdir(parents=True, exist_ok=True)
    dest = neutral_dir / NEUTRAL_NAME
    dest.unlink(missing_ok=True)
    try:
        os.link(binary, dest)
    except OSError:
        shutil.copy2(binary, dest)
    return dest


def recover_corpus(corpus: Path) -> None:
    """Finish a corpus swap a stopped merge left half done: with the corpus
    missing or empty the old one comes back from aside; with a corpus in
    place, aside is what is left of the old one and goes. A fresh merge
    directory is never kept."""
    aside = corpus.with_name(corpus.name + ASIDE_SUFFIX)
    fresh = corpus.with_name(corpus.name + FRESH_SUFFIX)
    if aside.is_dir():
        if not corpus.is_dir() or not any(corpus.iterdir()):
            if corpus.is_dir():
                corpus.rmdir()
            aside.rename(corpus)
        else:
            shutil.rmtree(aside, ignore_errors=True)
    shutil.rmtree(fresh, ignore_errors=True)


def fuzz_one(binary: Path, seconds: int, corpus: Path, seeds: Path, artifacts: Path, log: Path,
             env: Mapping[str, str], run: Callable = run_logged, limit: Optional[float] = None,
             neutral_dir: Optional[Path] = None) -> Dict[str, object]:
    if not binary.is_file() or not seeds.is_dir():
        return {"class": "infrastructure", "reason": "binary", "status": None, "seconds": 0}
    recover_corpus(corpus)
    corpus.mkdir(parents=True, exist_ok=True)
    artifacts.mkdir(parents=True, exist_ok=True)
    exe = neutral_copy(binary, neutral_dir if neutral_dir is not None else log.parent / NEUTRAL_DIR)
    started = time.monotonic()
    cmd = [str(exe), *nc.fuzzer_flags(seconds, str(artifacts) + os.sep), str(corpus), str(seeds)]
    wall = seconds + GRACE_S if limit is None else min(seconds + GRACE_S, limit)
    try:
        status = run(cmd, log, nc.fuzzer_env(child_env(env, {"ASAN_SYMBOLIZER_PATH": SYMBOLIZER})), REPO,
                     timeout=wall)
    finally:
        exe.unlink(missing_ok=True)
    took = int(time.monotonic() - started)
    cls = nc.classify(status)
    res: Dict[str, object] = {"class": cls, "status": status, "seconds": took}
    if cls == "infrastructure":
        res["reason"] = "killed" if status is None else "status"
    return res


def write_outputs(env: Mapping[str, str], fields: Mapping[str, object]) -> None:
    path = env.get("GITHUB_OUTPUT", "")
    if not path:
        return
    with open(path, "a", encoding="utf-8") as f:
        for k in ("mode", "state", "reason", "count", "total_s", "infra"):
            v = fields[k]
            f.write(f"{k}={str(v).lower() if isinstance(v, bool) else v}\n")


def mode_of(env: Mapping[str, str]) -> str:
    if env.get("GITHUB_EVENT_NAME") == "workflow_dispatch" and env.get("GITHUB_REF") != MAIN_REF:
        return "proof"
    return "night"


def end_of(started_utc: datetime, proof: bool) -> datetime:
    """When the run must be over: JOB_BUDGET_S after its start, and in
    night mode no later than the night's deadline."""
    budget = started_utc + timedelta(seconds=JOB_BUDGET_S)
    return budget if proof else min(budget, nw.deadline(started_utc))


def nightly(env: Mapping[str, str], emit: Callable[[str], None], now: Callable[[], datetime],
            runs: Sequence[Tuple[str, str]], build_fn: Callable = build,
            fuzz_fn: Callable = fuzz_one) -> Dict[str, object]:
    """One run. The result fields; every failure but a stop is caught here."""
    mode = mode_of(env)
    proof = mode == "proof"
    start = time.monotonic()
    root: Optional[Path] = None
    logs: Optional[Path] = None

    def done(state: str, reason: str, count: int = 0, infra: bool = False) -> Dict[str, object]:
        return {"mode": mode, "state": state, "reason": reason, "count": count,
                "total_s": int(time.monotonic() - start), "infra": infra}

    try:
        temp = env.get("RUNNER_TEMP", "")
        if not temp or not os.path.isabs(temp):
            raise Infra("no-cache")
        started_utc = now()
        if proof:
            root = Path(temp) / PROOF_DIR
            shutil.rmtree(root, ignore_errors=True)
            stamp = "proof"
        else:
            cache = env.get("BLFX_CI_CACHE", "")
            if not cache or not os.path.isabs(cache):
                raise Infra("no-cache")
            root = Path(cache) / CACHE_DIR
            emit("nightly: checking the window")
            night = nw.night_date(started_utc)
            if nw.guard_exists(root, night):
                return done("skipped", "guard" if nw.clean_path(root, night).exists() else "unclean")
            if not nw.in_window(started_utc):
                return done("skipped", "missed")
            stamp = night.isoformat()
        end = end_of(started_utc, proof)

        def left() -> float:
            return (end - now()).total_seconds()

        logs = root / "logs" / f"{stamp}-{started_utc:%H%M%S}"
        logs.mkdir(parents=True, exist_ok=True)
        emit("nightly: building")
        dirs = build_fn(runs, Path(temp) / "b", logs, env, left=left)
        if not proof and not nw.write_guard(root, night):
            return done("skipped", "guard")
        emit("nightly: fuzzing")
        results: List[Dict[str, object]] = []
        trimmed = False
        for i, (preset, target) in enumerate(runs):
            if proof:
                seconds: Optional[int] = nw.PROOF_S if left() > nw.PROOF_S else None
            else:
                seconds = nw.target_seconds(now(), end, len(runs) - i)
            if seconds is None:
                trimmed = True
                break
            b = dirs[preset]
            res = fuzz_fn(b / "bin" / target, seconds, root / "corpus" / preset / target,
                          b / "tests" / "fuzz" / "corpus" / "generated" / target,
                          root / "crashes" / stamp / f"{preset}.{target}", logs / f"{preset}.{target}.log", env,
                          limit=left(), neutral_dir=Path(temp) / NEUTRAL_DIR)
            res.update({"preset": preset, "target": target, "budget": seconds})
            results.append(res)
        (root / "results").mkdir(parents=True, exist_ok=True)
        (root / "results" / f"{stamp}.json").write_text(json.dumps(results, indent=1), encoding="utf-8")
        o = nc.outcome(results, trimmed, proof)
        if o["state"] == "counted":
            nw.clean_path(root, night).touch()
        return done(str(o["state"]), str(o["reason"]), int(o["count"]), bool(o["infra"]))
    except Infra as e:
        return done("infrastructure", e.reason, infra=True)
    except Stopped:
        raise
    except BaseException:
        if logs is not None:
            try:
                with open(logs / "internal-error.log", "a", encoding="utf-8") as f:
                    f.write(traceback.format_exc())
            except OSError:
                pass
        return done("infrastructure", "internal", infra=True)
    finally:
        if proof and root is not None:
            shutil.rmtree(root, ignore_errors=True)


def main(env: Mapping[str, str] = os.environ, emit: Optional[Callable[[str], None]] = None,
         now: Callable[[], datetime] = lambda: datetime.now(timezone.utc),
         build_fn: Callable = build, fuzz_fn: Callable = fuzz_one) -> int:
    emit = emit or Emitter()
    install_stop_handlers()
    try:
        try:
            runs = read_targets()
        except (OSError, ValueError):
            runs = []
        if runs:
            fields = nightly(env, emit, now, runs, build_fn, fuzz_fn)
        else:
            fields = {"mode": mode_of(env), "state": "infrastructure", "reason": "internal", "count": 0,
                      "total_s": 0, "infra": True}
    except Stopped:
        emit(STOPPED_LINE)
        return 1
    try:
        write_outputs(env, fields)
    except OSError:
        emit("nightly: done")
        return 1
    emit(nc.line(str(fields["mode"]), str(fields["state"]), str(fields["reason"]), int(fields["count"]),
                 int(fields["total_s"])))
    emit("nightly: done")
    return 0


if __name__ == "__main__":
    try:
        rc = main()
    except BaseException:       # never a traceback in the public log
        rc = 1
    sys.exit(rc)
