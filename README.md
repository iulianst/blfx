# blfx

A standalone C++20 library for reading and writing BLF (Binary Logging
Format) files, the measurement log format used by Vector's CANoe and
CANalyzer tools. blfx aims to be a drop-in, open alternative to Vector's
proprietary `binlog.dll` / `libbinlog.so`:

- read **and** write every object type described in Vector's published BLF
  format documents (CAN and general objects, Ethernet, FlexRay, LIN, MOST,
  TPDiag);
- read any other object type as an opaque object (header plus raw bytes),
  so nothing in a file is refused or lost, and write it back unchanged;
- a modern C++20 API, plus a C ABI with binlog-style function names, so code
  written against binlog can switch with minimal changes;
- zlib-compressed containers, using a system/vcpkg zlib (1.2.12 or later)
  or a vendored fallback;
- Windows and Linux (MSVC, GCC, Clang), little-endian hosts; 32-bit
  Windows (MSVC, x86) as an experimental target.

**Status:** in design. Nothing is usable yet. 32-bit Windows is
experimental: it is built only when configured with
`-DBLFX_EXPERIMENTAL_WIN32=ON` (presets `win-msvc-x86` and
`win-msvc-x86-release`, from a 32-bit MSVC developer environment) and
stays experimental until promoted (docs/format-notes.md §20).

Licence: [Apache-2.0](LICENSE).

---

## How the format was reverse-engineered

BLF is a proprietary format. blfx is written as a **clean-room
implementation**: no Vector source code, header file or binary was copied,
decompiled or disassembled. Everything blfx knows about the format comes
from the two sources below, and each fact in the code can be traced to one
of them.

### 1. Vector's published format documents

Vector publishes "BLF Logging Format" documents for CAN and general
objects, Ethernet, FlexRay, LIN, MOST and TPDiag. They describe each
object's header and fields: names, types, units, flag bits and enum values.
blfx implements those descriptions. Every object layout in the code cites
the document and section it comes from. The documents themselves are
Vector's and are **not** included in this repository.

### 2. Black-box observation, for what the documents leave out

The documents describe objects, but not the file around them: the header at
the start of a file, the containers objects are packed into, their
compression, padding, and the numeric code of each object type. These
facts were established by **observing files**, never by looking inside
Vector's software:

- A small test program, kept outside this repository, used a licensed copy
  of Vector's binlog library **only through its documented public API** to
  write files with known contents: one object of each documented type,
  different compression levels, different start times and object counts.
- The resulting files were inspected byte by byte, and the layout was
  inferred by comparing files that differ in one known input. Files
  damaged on purpose (truncated, corrupted, unknown object types) showed
  how the library behaves on bad input.
- The structure, but not the contents, of real measurement logs was used to
  confirm the findings.
- Object-type codes are the numbers the binlog library writes into files.
  For types whose layout the library rearranges, or that appear in real
  logs, the code was confirmed independently. For plain fixed-size types the
  library writes back whatever code it is given, so their codes are the
  values its API supplies for each named type, taken as bare numbers needed
  for interoperability.
- For the binlog-compatible C interface, the observer also recorded the
  sizes, field offsets and alignment of the library's in-memory structures,
  as plain facts, so that blfx's C structures match them in binary form,
  and the names of the constants, functions, structures and structure
  members its API defines, so that
  code written for binlog compiles against blfx's compatibility header
  unchanged. The callback interface taken by the binlog "Ex2" file-creation
  functions was measured the same way (method order and argument kinds),
  its method names were taken over as identifiers, and the signatures an
  override must have were established by yes/no compile probes.
  The library's helper macros were characterised the same way: their
  results on a set of test inputs were measured, and blfx's own macros
  are written to give the same results.
  Only identifiers and measured numbers crossed over; no declaration text,
  comments or macro bodies were copied.
- The binlog library itself was never disassembled, decompiled or
  inspected, and no part of it, its headers or their text is used,
  distributed or linked by blfx.

The work was split into two roles. The **observer** ran the experiments
and wrote down facts only: offsets, sizes, values and behaviours, in its
own words. The **implementers** and **reviewers** wrote and checked blfx
from those facts and Vector's published documents alone. They never saw
Vector's headers or the observer's test program. Every fact obtained this
way is recorded, with the experiment that established it, in the format
notes that accompany the code.

### 3. Testing

blfx's own tests use small synthetic files that the tests write. Where a
licensed binlog library is available locally, an optional comparison test
checks that each library reads what the other wrote. That test is never
part of a release, and blfx never ships or links binlog.

No open-source BLF implementation or its documentation was consulted.

---

## Trademarks

Vector, CANoe and CANalyzer are trademarks of Vector Informatik GmbH. blfx
is an independent project. It is not affiliated with, endorsed by or
supported by Vector Informatik.
