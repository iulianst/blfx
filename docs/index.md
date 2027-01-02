# blfx

blfx is a standalone C++20 library that reads and writes BLF (Binary
Logging Format) files, the measurement log format of Vector's CANoe and
CANalyzer tools. It offers a C++20 API and a C interface that uses binlog's
own identifiers, on Windows and Linux, and a Python package that reads and
writes files.

- [Getting started](getting-started.md): get the library, then write and read
  a first file in C++, C or Python.
- [C++ guide](guide-cpp.md), [C guide](guide-c.md) and
  [Python guide](guide-python.md): how to do things, task by task. The C guide
  covers moving over from Vector's binlog library.
- [Examples](https://github.com/iulianst/blfx/tree/main/examples): small
  complete programs in the three languages.
- [Format notes](format-notes.md): how blfx reads and writes each object
  type, with the observations behind each fact.
- [API reference](api/index.html): the C++ and C headers, generated from
  their documentation comments.
- [Release notes](release-notes.md): what each release brings and what you
  have to change.
- The source code, releases and issues are in the repository at
  <https://github.com/iulianst/blfx>.

This site is versioned per minor release: the version selector at the top
switches between them, and `latest` is the newest release.
