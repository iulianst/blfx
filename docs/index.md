# blfx

blfx is a standalone C++20 library that reads and writes BLF (Binary
Logging Format) files, the measurement log format of Vector's CANoe and
CANalyzer tools. It offers a C++20 API and a C interface that uses binlog's
own identifiers, on Windows and Linux, and a Python package that reads and
writes files (see the README in the repository).

- [Format notes](format-notes.md): how blfx reads and writes each object
  type, with the observations behind each fact.
- [API reference](api/index.html): the C++ and C headers, generated from
  their documentation comments.
- The source code, releases and issues are in the repository at
  <https://github.com/iulianst/blfx>.

This site is versioned per minor release: the version selector at the top
switches between them, and `latest` is the newest release.
