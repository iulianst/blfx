# Contributing to blfx

Thank you for your interest in blfx! Whether you found a bug, are missing
an object type, want faster reads, or spotted a confusing sentence in the
docs, your help is welcome, and small contributions count as much as big
ones.

blfx reads and writes files that come from other people's systems, so its
first rule is memory safety. It is also a clean-room implementation of a
proprietary format, so where a fact comes from matters as much as the code.
This page explains how to get started, what a change needs, and how it
reaches `main`.

## Ways to help

- **Report a bug.** Something read wrongly, a file refused that another
  tool accepts, a crash, a build problem on your platform: open an issue
  with the bug template.
- **Suggest a feature.** An object type blfx does not decode yet, an
  interface that would make your code simpler: open an issue with the
  feature template and describe your use.
- **Test on your files, privately.** The real-log structure check in
  [Local checks](README.md#local-checks) runs blfx over your own logs and
  prints counts only, never names or contents. A failure it reports
  (file, object and type numbers) makes a useful bug report.
- **Fuzz.** The fuzz targets in [Local checks](README.md#local-checks) run
  on any Linux machine with Clang. A crash they find is a security report
  (see below).
- **Improve the documentation.** The README, the
  [format notes](docs/format-notes.md) and the header comments all benefit
  from a reader who found something unclear.
- **Pick up an issue.** Issues labelled `good first issue` or `help wanted`
  are a good place to start; say in the issue that you are working on it.

## Where blfx is heading

- documentation pages with an API reference, built from each release;
- more performance work, never at the cost of memory safety;
- packages for C++ package managers.

If you want to work on one of these, open an issue first so the work can
be shared out.

## Getting in touch

- Questions, bugs and ideas: [GitHub issues](https://github.com/iulianst/blfx/issues).
- Security vulnerabilities: privately, as [SECURITY.md](SECURITY.md)
  describes, never in a public issue or pull request.

There is no mailing list or chat; issues keep the discussion where
everyone can find it.

## Before you start

- For a bug, include a small synthetic file or a few lines of code that
  show it. Never attach a real measurement log (see
  [Clean room](#clean-room)).
- For a larger change (a new object type, a new interface, a behaviour
  change), open an issue first so the approach can be agreed before you
  write it.

## Building and testing

[Building](README.md#building) in the README gives the requirements and
the commands. The presets in `CMakePresets.json` cover the configurations
CI runs. Those with `zlib-ng` in the name build with zlib-ng, as blfx does by
default, `*-gcc-vendored` and `win-msvc-vendored` with the zlib in `vendors/`,
and the others with the zlib from vcpkg:

- Linux: `linux-gcc-debug`, `linux-gcc-release`, `linux-gcc-cxx23`,
  `linux-gcc-vendored`, `linux-gcc-zlib-ng-vendored`, and the sanitizer
  builds `linux-gcc-asan`, `linux-clang-asan` and
  `linux-gcc-zlib-ng-asan-vendored` (AddressSanitizer and UBSan);
- Windows: `win-msvc-debug`, `win-msvc-release`, `win-msvc-shared`,
  `win-msvc-vendored`, `win-msvc-zlib-ng-vendored`, `win-msvc-asan`,
  `win-clang-cl-debug`, and the 32-bit `win-msvc-x86` and
  `win-msvc-x86-release`.

Run the test suite of at least one ordinary and one sanitizer build
before opening a pull request. A change to the reader, the decoders, the
C interface or the container code should also get a short fuzzing run
(see [Local checks](README.md#local-checks)).

The scripts under `ci/` have their own tests:

```sh
python3 -I -m unittest discover -s ci/tests
```

`python/make_typed.py` writes the Python classes' table and type stubs from
the public headers. Run it after changing a struct, an object type or an
error code in `include/blfx` (the tests above fail when it was not), then
build the package and run its tests:

```sh
python python/make_typed.py
python ci/python_build.py --out ../blfx-build/python
python ci/wheel_smoke.py ../blfx-build/python/dist
```

## What a change must bring

- **Memory safety first, then speed.** Every size, count, offset or
  length read from a file is untrusted: check it against every bound it
  is used with before using it, check before you subtract, never size an
  allocation from an unchecked field (decompressed data included), and
  never let a view, span or pointer outlive the buffer it points into.
  A faster version that weakens one of these is not accepted.
- **A test for each change, shown to fail without it.** A fix comes with
  a test that fails on the code before the fix; a new check comes with
  the hostile input it refuses (a truncated object, a length at the
  boundary, a damaged container). Tests write their own small synthetic
  files.
- **Facts with their source.** An object layout, flag or value cites the
  section of Vector's published format documents it comes from, or the
  black-box observation recorded in the [format notes](docs/format-notes.md).
  Where neither settles a question, raise it in the issue or pull request
  rather than guessing.
- **The C interface stays compatible.** Changes to `blfx/binlog_compat.h`
  keep its names, values and layouts as they are; the layout tests pin
  them. [Differences from binlog](README.md#differences-from-binlog)
  lists where blfx deliberately behaves differently, and a new difference
  is added there.
- **Documentation with the code.** A change to public behaviour updates
  the header comments and the README in the same pull request. Every
  public declaration in `include/blfx` has a doc comment (`///` or `/** */`
  before it, `///<` or `/**< */` after a member); the API reference is generated from them,
  and CI's documentation build (the `package / docs` job, see
  [Local checks](README.md#local-checks)) fails on a missing comment or a
  broken reference.

## Clean room

blfx must stay a clean-room implementation:

- Do not copy, decompile or disassemble Vector's binlog library, its
  headers or any other Vector software, take code or text from them, or
  consult another BLF implementation, whatever its licence.
- Format facts come from Vector's published format documents or from
  black-box observation (writing files through a documented interface and
  inspecting the files it writes), recorded in the
  [format notes](docs/format-notes.md) in your own words.
- Do not commit measurement logs or other files from real systems: they
  are often confidential. Do not paste their names, paths or contents
  into an issue, pull request, commit message or code comment either.
- Do not commit Vector's documents, libraries or headers, or any other
  third-party file whose licence does not allow it.

## Pull requests

Every change reaches `main` through a pull request, and CI must pass (the
`ci-ok` and `pr-title` checks). Keep a pull request to one topic.

CI runs on the project's own machines, so it does not run automatically
for pull requests from forks. A maintainer reviews such a pull request
and runs CI on it by pushing its branch into the repository.

### Commit messages and titles

Commits and pull request titles use
[Conventional Commits](https://www.conventionalcommits.org/): `type: description`
or `type(scope): description`, with a type among `feat`, `fix`, `perf`,
`refactor`, `test`, `build`, `ci`, `docs`, `chore` and `revert`, a
lower-case scope, and `!` after the type or scope for an incompatible
change (`feat!: ...`). `feat`, `fix`, `perf`, `refactor`, `build` and
`revert` entries appear in the changelog. The body says why the change
is made.

A change that users notice (something new, faster, fixed or incompatible)
also gets a line in the top section of the
[release notes](docs/release-notes.md), in the same pull request.

### Merging

Every pull request is squash-merged, so the title becomes the commit
subject on `main`. Because a squashed pull request may hold several
changes, its description ends with a commit-override block, which
release-please reads instead of the squashed message: one Conventional
Commit subject per line, between the two marker lines, and nothing after
the block. For example:

```text
BEGIN_COMMIT_OVERRIDE
feat: read the LIN wake-up object
fix: refuse a truncated container header
END_COMMIT_OVERRIDE
```

The marker words appear in that block only, never elsewhere in the
description. A release at a chosen version (1.0.0, for instance) is asked
for with a `Release-As: X.Y.Z` line as the block's last line, after a
blank line. A CI check holds every description to these rules, and it
fails a pull request labelled `rebase-merge`: rebase merging is not used.
Dependabot and release-please pull requests whose descriptions hold no
marker are exempt from the block rule.

By convention, no line outside the block reads like a Conventional Commit
subject (a type, an optional scope or `!`, and a colon) or mentions a
breaking change in any spelling, so the block is the only text that looks
like a commit instruction.

Releases are made from `main` as [Versioning and
releases](README.md#versioning-and-releases) describes; nobody changes the
version by hand.

## Licence

blfx is licensed under the [Apache License 2.0](LICENSE). Unless you
state otherwise, a contribution you submit is licensed under the same
terms, as section 5 of the licence says.
