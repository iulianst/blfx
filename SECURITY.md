# Security policy

## Supported versions

blfx is before 1.0.0. Security fixes go into the next release of the
latest minor version (the newest `0.Y.x`); older minor versions are not
updated.

| Version              | Supported |
| -------------------- | --------- |
| latest `0.Y.x`       | yes       |
| older minor versions | no        |

## Reporting a vulnerability

Please report vulnerabilities privately through GitHub's private
vulnerability reporting: open the repository's **Security** tab and choose
**Report a vulnerability**. Do not open a public issue or pull request for
a vulnerability, and do not include confidential measurement logs in a
report: a small synthetic file that shows the problem is enough.

There is no e-mail address for reports.

## Scope

In scope:

- the library reading untrusted BLF input: memory-safety errors (reads or
  writes out of bounds, use after free, uninitialised memory), unbounded
  memory or disk use driven by a file (decompression included), and
  crashes or hangs on hostile or damaged files;
- the C interface (the binlog-compatible functions and structures);
- the release archives and the workflows that build, check and publish
  them.

Out of scope:

- the project's self-hosted CI runners: they are not a reporting target,
  and testing against them is not permitted;
- vulnerabilities in third-party dependencies (zlib, GoogleTest, ...):
  please report them to their upstream projects. A note that blfx is
  affected by one is still welcome here.

## What to expect

Reports are handled on a best-effort basis; there is no fixed response
time. A report is acknowledged, assessed, and, when confirmed, fixed in a
release, with a GitHub security advisory where appropriate. Reporters are
credited in the advisory if they wish.
