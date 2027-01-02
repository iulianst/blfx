# blfx

A standalone C++20 library for reading and writing BLF (Binary Logging
Format) files, the measurement log format used by Vector's CANoe and
CANalyzer tools. blfx aims to be a drop-in, open alternative to Vector's
proprietary `binlog.dll` / `libbinlog.so`.

**The goal: a safer and faster BLF library.** Safety comes first: where the two
conflict, it wins over speed.

- **Safer:** a log file is untrusted input. Every length, offset and count in it
  is checked before it is used, damage is reported as an error and never as the
  end of the file, and the objects that can still be read are returned. The
  tests also run under AddressSanitizer, UndefinedBehaviorSanitizer and
  ThreadSanitizer, and scheduled fuzzing feeds damaged input to the readers and
  writers.
- **Faster:** little work per object, with as few copies and allocations as the
  interface allows, and measured against binlog. See
  [Performance](#performance).

What it does:

- read **and** write every object type described in Vector's published BLF
  format documents (CAN and general objects, Ethernet, FlexRay, LIN, MOST,
  TPDiag);
- read any other object type as an opaque object (header plus raw bytes),
  so nothing in a file is refused or lost, and write it back unchanged;
- a modern C++20 API, plus a C interface that uses binlog's own
  identifiers, so source code written against binlog compiles against
  blfx's `blfx/binlog_compat.h` unchanged apart from the include line
  (with one exception, under "C interface notes");
- a [Python package](#python) that reads and writes files, written directly on
  CPython's C API;
- zlib-compressed containers, using zlib-ng, which is compiled in, or zlib
  if you prefer it ([Compression library](#compression-library));
- Windows and Linux (MSVC, GCC, Clang), little-endian hosts; 32-bit
  Windows (MSVC, x86) as an experimental target.

**Status:** usable. The version is the one `CMakeLists.txt` states;
releases are listed on the repository's Releases page (see "Versioning
and releases"). 32-bit Windows is experimental: it is
built only when configured with `-DBLFX_EXPERIMENTAL_WIN32=ON` (presets
`win-msvc-x86` and `win-msvc-x86-release`, from a 32-bit MSVC developer
environment) and stays experimental until promoted
([format notes](docs/format-notes.md) §20).

Licence: [Apache-2.0](LICENSE).

## Contents

- [Documentation](#documentation)
- [Building](#building)
  - [Compression library](#compression-library)
- [Performance](#performance)
- [Python](#python)
- [C++ interface notes](#c-interface-notes)
- [C interface notes](#c-interface-notes-1)
- [Differences from binlog](#differences-from-binlog)
- [Local checks](#local-checks)
- [Versioning and releases](#versioning-and-releases)
- [Contributing](#contributing)
- [How the format was reverse-engineered](#how-the-format-was-reverse-engineered)
- [Third-party code](#third-party-code)
- [Trademarks](#trademarks)

## Documentation

- [Getting started](docs/getting-started.md): get the library, then write and
  read a first file in C++, C or Python;
- [C++ guide](docs/guide-cpp.md), [C guide](docs/guide-c.md) (with moving over
  from binlog) and [Python guide](docs/guide-python.md): how to do things, task
  by task;
- [Examples](examples/): small complete programs in the three languages;
- [Release notes](docs/release-notes.md): what each release brings and what you
  have to change.

The documentation is published at <https://iulianst.github.io/blfx/>:

- [Latest release](https://iulianst.github.io/blfx/latest/): the guides,
  including the [format notes](https://iulianst.github.io/blfx/latest/format-notes/);
- [API reference](https://iulianst.github.io/blfx/latest/api/), generated
  from the comments of the public headers in `include/blfx/`.

Each minor release has its own copy under `/X.Y/`, starting with 0.3. The
site is deployed when a release is published; in the repository the same
guides are in [`docs/`](docs/). "Versioning and releases" describes how the
site is built, and "Local checks" how to build it locally.

---

## Building

blfx builds with a C++20 compiler (and its C compiler), CMake 3.21 or later
and Ninja. The library needs nothing else: its compression library, zlib-ng,
is a git submodule.

```sh
git clone https://github.com/iulianst/blfx.git
cd blfx
git submodule update --init vendors/zlib-ng
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBLFX_BUILD_TESTS=OFF
cmake --build build
cmake --install build --prefix ../blfx-install
```

GitHub's source archives hold no submodules: clone the repository, or build
with an installed zlib ([Compression library](#compression-library)).

**To work on blfx** and run its tests, use the presets. The tracked
`CMakePresets.json` takes the vcpkg toolchain from `VCPKG_ROOT` and puts
each build in `../blfx-build/<preset>`, beside the source tree. The tests
need GoogleTest. Each preset also says which compression library it builds
with: the presets with `zlib-ng` in their name zlib-ng, the other
`*-vendored` ones the zlib in `vendors/zlib`, and the rest, those below
among them, the zlib from vcpkg. The `*-vendored` presets need both
submodules (`git submodule update --init`): the tests make and check zlib
streams with a zlib of their own.

The tracked `vcpkg.json` lists the two vcpkg packages, `zlib` and `gtest`,
and pins vcpkg's port versions (`builtin-baseline`), so by default vcpkg
installs them per build directory (manifest mode), as CI does; that needs a
vcpkg checkout holding the pinned commit. To build against packages
installed with `vcpkg install` instead (classic mode), configure a new build
directory with `-DVCPKG_MANIFEST_MODE=OFF`.

```sh
# Windows, from an x64 MSVC developer command prompt
cmake --preset win-msvc-debug
cmake --build --preset win-msvc-debug
ctest --preset win-msvc-debug

# Linux (configure presets only: build and test by directory)
cmake --preset linux-gcc-debug
cmake --build ../blfx-build/linux-gcc-debug
ctest --test-dir ../blfx-build/linux-gcc-debug
```

Options that matter:

- `BLFX_WITH_C_ABI` (ON): the binlog-style C interface and its two
  headers, `blfx/binlog_compat.h` and `blfx/blfx_ext.h`.
- `BLFX_BUILD_SHARED` (OFF): a shared library instead of a static one.
- `BLFX_USE_VENDORED_ZLIB_NG` (ON unless `BLFX_USE_VENDORED_ZLIB` is ON) and
  `BLFX_USE_VENDORED_ZLIB` (OFF): the compression library, see
  [below](#compression-library).
- `BLFX_CXX_STANDARD` (20): 20 or 23.
- `BLFX_EXPERIMENTAL_WIN32` (OFF): allow the 32-bit Windows build.
- `BLFX_SANITIZE` (empty): the sanitizers to build with, `address;undefined`
  with GCC and Clang or `address` with MSVC.
- `BLFX_DEBUG_VIEWS` (ON with a sanitizer, else OFF): check object views
  for use after the reader has moved on, and that a typed decode finds a
  view's header unchanged (a view's header is decoded once, when the view
  is made; changing its bytes under a live view is not supported); and stop
  the program when a call that changes a reader or writer, or its move or
  destruction, starts while another thread is inside such a call on the
  same reader or writer. In every build such calls must not run at the
  same time: for a reader, every non-const call (`tail()` included); for a
  writer, every call but its const ones such as `statistics()`. Const
  calls may run at the same time only as each other, never beside a call
  that changes the same reader or writer.
- `BLFX_WARNINGS_AS_ERRORS` (OFF): treat compiler warnings as errors.
- `BLFX_BUILD_TESTS` and `BLFX_INSTALL` (ON when blfx is the top-level
  project, OFF when a parent project adds it with `add_subdirectory`):
  blfx's tests (with `BUILD_TESTING`) and its install rules.

An installed blfx is used with `find_package(blfx CONFIG REQUIRED)` and the
target `blfx::blfx`. The C++ API is in `blfx/blfx.hpp`, the C interface in
`blfx/binlog_compat.h` (binlog's functions) and `blfx/blfx_ext.h` (blfx's
own C functions).

### Compression library

blfx is built with one of these. Only the last needs a zlib on the machine,
and then so do the programs that use this blfx.

| Library | Configure with | Needs |
|---|---|---|
| zlib-ng, the default | nothing | `git submodule update --init vendors/zlib-ng` |
| zlib from `vendors/zlib` | `-DBLFX_USE_VENDORED_ZLIB=ON` | `git submodule update --init vendors/zlib` |
| an installed zlib | `-DBLFX_USE_VENDORED_ZLIB_NG=OFF` | zlib 1.2.12 or later |

A configure never changes the library by itself: when a submodule is
missing it stops and says what to do. Asking for both vendored libraries is
an error. A build folder from before zlib-ng was the default keeps the zlib
it was configured with; `-DBLFX_USE_VENDORED_ZLIB_NG=AUTO` gives it the
default.

zlib-ng is a separate implementation of the zlib format. Its compressed
bytes differ from zlib's, but the files are the same format: each build
reads what the other writes.

**Speed and size.** On Linux (gcc 13), compressed writes were about 40%
and reads about 15% faster with zlib-ng in blfx's benchmarks (that much
less time for the same objects at compression level 6). zlib-ng's level 1
trades size for speed: its files were 23-44% larger than zlib's level 1
on the same objects, while at level 6 they were 2-6% smaller.

**Which level.** Level 6, blfx's default, is the one to use with zlib-ng.
Code that sets level 1, as it may have done for speed with zlib, writes
larger files with zlib-ng: give it level 6, or build with zlib.

**When to build with zlib instead.** blfx uses zlib-ng through its native
API (`zng_` names), so it never clashes with a zlib in your program, but it
can clash with a zlib-ng of your own:

- *Duplicate symbols at link time*: a program links a static blfx and also
  its own static zlib-ng, whose internal functions carry no prefix. Build
  blfx with zlib, or as a shared library (`-DBLFX_BUILD_SHARED=ON`), which
  keeps zlib-ng inside it.
- *"already has a target"*, or an error about a target that exists when you
  add your zlib-ng after blfx: a project adds blfx with `add_subdirectory` or
  `FetchContent` and builds its own zlib-ng in the same CMake tree. Both
  define the global target names `zlib-ng`, `zlib-ng::zlib`,
  `zlib-ng-static` and `zlib-ng::zlibstatic`. Build blfx with zlib
  (`set(BLFX_USE_VENDORED_ZLIB ON)` before you add it), or install blfx and
  use `find_package(blfx)`.

zlib-ng is configured by its own CMake inside blfx's configure, as a static
library only (no tests, downloads, gz file functions or install rules of
its own); the configure fails if it adds anything else. The vendored zlib
is built with `Z_PREFIX`, so it clashes with no other zlib.

---

## Performance

blfx against binlog 5.9.2 (the latest in January 2027) on one laptop from 2015
(Intel Core i7-6920HQ), one thread: the time per message, and in brackets the time
relative to binlog's. **Below 1.00 blfx is faster**: 0.50 is half the time.

In short:

- **With zlib-ng, the default,** blfx takes 45 to 78 % of binlog's time on
  compressed files, on Windows and on Linux.
- **With zlib** it is faster on Windows in all these message tests but one, which
  is equal; reading a recorded log from C took 3 % longer. On Linux it is between
  22 % faster and 3 % slower on compressed files.
- **Uncompressed files** are read in 29 to 98 % of binlog's time. Writing them is
  6 to 19 % faster on Windows, except for CAN messages from C, which are equal; on
  Linux it is about equal to 10 % faster.

### Uncompressed files

The compression library plays no part here. **Windows:**

| Message | binlog | blfx, C++ / C |
|---|---|---|
| CAN, read | 128 ns | 82 / 73 ns (0.64 / 0.57) |
| CAN, skip | 117 ns | 44 / 50 ns (0.37 / 0.42) |
| CAN, write | 44 ns | 42 / 44 ns (0.94 / 1.00) |
| CAN FD, read | 249 ns | 125 / 99 ns (0.50 / 0.40) |
| CAN FD, skip | 234 ns | 70 / 75 ns (0.30 / 0.32) |
| CAN FD, write | 91 ns | 79 / 77 ns (0.87 / 0.84) |
| Ethernet, read | 1.1 µs | 333 / 377 ns (0.29 / 0.34) |
| Ethernet, skip | 1.1 µs | 241 / 248 ns (0.23 / 0.23) |
| Ethernet, write | 458 ns | 370 / 394 ns (0.81 / 0.86) |

**Linux:**

| Message | binlog | blfx, C++ / C |
|---|---|---|
| CAN, read | 75 ns | 58 / 50 ns (0.77 / 0.67) |
| CAN, skip | 63 ns | 31 / 33 ns (0.49 / 0.52) |
| CAN, write | 36 ns | 33 / 32 ns (0.92 / 0.90) |
| CAN FD, read | 91 ns | 89 / 61 ns (0.98 / 0.68) |
| CAN FD, skip | 77 ns | 41 / 43 ns (0.53 / 0.55) |
| CAN FD, write | 66 ns | 65 / 59 ns (0.98 / 0.90) |
| Ethernet, read | 244 ns | 176 / 237 ns (0.72 / 0.97) |
| Ethernet, skip | 178 ns | 113 / 116 ns (0.64 / 0.65) |
| Ethernet, write | 357 ns | 329 / 358 ns (0.93 / 1.01) |

### Compressed files

Level 6, the default. **Windows:**

| Message | binlog | blfx with zlib, C++ / C | blfx with zlib-ng, C++ / C |
|---|---|---|---|
| CAN, read | 175 ns | 158 / 149 ns (0.90 / 0.86) | 120 / 117 ns (0.69 / 0.67) |
| CAN, skip | 153 ns | 119 / 126 ns (0.78 / 0.82) | 82 / 93 ns (0.53 / 0.61) |
| CAN, write | 1.1 µs | 1.0 / 1.0 µs (0.94 / 0.94) | 512 / 516 ns (0.48 / 0.48) |
| CAN FD, read | 476 ns | 426 / 401 ns (0.90 / 0.84) | 306 / 294 ns (0.64 / 0.62) |
| CAN FD, skip | 449 ns | 371 / 377 ns (0.82 / 0.84) | 265 / 257 ns (0.59 / 0.57) |
| CAN FD, write | 5.0 µs | 4.7 / 4.7 µs (0.95 / 0.95) | 2.3 / 2.3 µs (0.46 / 0.46) |
| Ethernet, read | 3.6 µs | 3.2 / 3.2 µs (0.87 / 0.88) | 2.3 / 2.4 µs (0.64 / 0.66) |
| Ethernet, skip | 3.5 µs | 3.1 / 3.1 µs (0.87 / 0.87) | 2.2 / 2.2 µs (0.63 / 0.64) |
| Ethernet, write | 50.2 µs | 48.9 / 48.9 µs (0.97 / 0.98) | 22.8 / 22.8 µs (0.45 / 0.45) |

**Linux:**

| Message | binlog | blfx with zlib, C++ / C | blfx with zlib-ng, C++ / C |
|---|---|---|---|
| CAN, read | 158 ns | 139 / 133 ns (0.88 / 0.84) | 102 / 95 ns (0.65 / 0.60) |
| CAN, skip | 146 ns | 113 / 115 ns (0.78 / 0.79) | 76 / 78 ns (0.52 / 0.54) |
| CAN, write | 1.0 µs | 1.0 / 1.0 µs (0.99 / 0.99) | 528 / 526 ns (0.52 / 0.52) |
| CAN FD, read | 410 ns | 410 / 383 ns (1.00 / 0.94) | 300 / 274 ns (0.73 / 0.67) |
| CAN FD, skip | 396 ns | 361 / 365 ns (0.91 / 0.92) | 252 / 255 ns (0.63 / 0.64) |
| CAN FD, write | 4.6 µs | 4.7 / 4.7 µs (1.03 / 1.03) | 2.4 / 2.4 µs (0.53 / 0.53) |
| Ethernet, read | 3.1 µs | 3.1 / 3.2 µs (0.99 / 1.01) | 2.4 / 2.4 µs (0.76 / 0.78) |
| Ethernet, skip | 3.0 µs | 3.0 / 3.0 µs (1.00 / 1.00) | 2.3 / 2.3 µs (0.75 / 0.76) |
| Ethernet, write | 47.8 µs | 48.8 / 48.8 µs (1.02 / 1.02) | 23.9 / 23.9 µs (0.50 / 0.50) |

### A recorded log

About 5 GB with 67 million objects, compressed, from start to end:

| Task | binlog | blfx with zlib, C++ / C | blfx with zlib-ng, C++ / C |
|---|---|---|---|
| Windows, read | 82 s | 81 / 85 s (0.99 / 1.03) | 43 / 46 s (0.53 / 0.56) |
| Windows, skip | 75 s | 71 / 73 s (0.95 / 0.98) | 32 / 35 s (0.43 / 0.46) |
| Linux, read | 81 s | 72 / 76 s (0.89 / 0.94) | 39 / 42 s (0.48 / 0.52) |
| Linux, skip | 74 s | 63 / 64 s (0.85 / 0.87) | 29 / 31 s (0.40 / 0.42) |

### About these figures

- "Read" gives the program every message as a struct, "skip" passes over it.
- **Closing a written file is not included, and blfx is slower there.** By
  default it waits until the data is on the disk, which took about 20 to 220 ms
  per file on this laptop with Windows; binlog closed such files in under 3 ms.
  `set_sync_on_close(false)` in C++ and `blfx_set_sync_on_close(h, 0)` in C turn
  the wait off.
- The files were in the operating system's cache, so the figures show the work of
  the libraries, not the speed of the disk.
- CAN messages carry 8 bytes, CAN FD messages 64, Ethernet frames 60 to 1459. Half
  of each payload was random: the files were 24, 72 and 74 MB uncompressed and 6,
  25 and 44 MB compressed. Other data compresses differently and takes other
  times.
- Each message figure is the median of 15 runs over 500,000 messages (90,000 for
  Ethernet), in random order, and all libraries read the same files. Differences
  of a few percent mean little; on Linux the uncompressed CAN FD and Ethernet
  writes varied by up to 12 %.
- Measured on 2 January 2027 with the `main` branch after 0.3.0, Release builds:
  Windows 11 with MSVC 19.52, and Ubuntu 24.04 under WSL2 on the same laptop with
  GCC 13.3.
- The recorded log is the median of 3 runs. Its read times include a checksum the
  test program computes over every object. The Windows runs used blfx as it was
  earlier that day, before the last changes to writing.

---

## Python

The Python package `blfx` reads and writes BLF files on CPython 3.9 or later. It is
one extension module written on CPython's C API, with blfx and zlib-ng
compiled in and no dependency at run time. It is not on PyPI: build it from
a checkout, which needs a C++20 compiler, CMake and Ninja:

```sh
git submodule update --init vendors/zlib-ng
python -m pip install .
```

```python
import blfx

with blfx.Reader("log.blf", types=[blfx.CanMessage2, blfx.CanFdMessage64], channels=1) as log:
    for msg in log:
        print(msg.timestamp_ns, hex(msg.id), msg.data.hex())
```

**Objects.** Iterating a `Reader` gives the file's objects in file order.
Each object type blfx has a C++ struct for has a class of the struct's name
in CapWords (`can_message2` is `CanMessage2`), with the struct's members
under their C++ names; the [API reference](https://iulianst.github.io/blfx/latest/api/)
describes them. A member the object is too short to hold is `None`. Byte
members are `bytes`, wide texts `str`, nested structs tuples with
named fields (as `os.stat_result` is). Any
other type comes as a plain `blfx.Object`. Every object has `type`,
`timestamp_ns`, `channel`, `header`, `anomalies` (what blfx noticed about
it), `body` (the bytes after the header) and `to_dict()`; `bytes(obj)` is
the whole object and `memoryview(obj)` the same without a copy. An object
owns its bytes, so it stays valid after the next one is read and after the
file is closed.

**Selecting.** `types` and `channels` pick objects before a Python object
is made, which is much cheaper than an `if` in the loop. `channels` leaves
out the types that have no channel. It never leaves out an object whose
channel blfx cannot tell: one too short to hold it, or one of a type
without a class of its own (type 100, `CAN_FD_MESSAGE`, is one). Add
`types` to leave those out.

**Moving.** `log.seek_time(ns)` moves to the first object at or after a
time and `log.rewind()` to the start, also inside a loop. `log.info` holds
the file header's fields and `log.tail` the comment attributes.

**Errors.** Damage in the file is a `BlfError` with a `code`, a `message`
and the place (`file_offset`, `object_index`); the end of the file is the
end of the loop, never an error, and an error is raised even when only
objects you did not select are affected. By default the read ends there.
With `recover=True` it can go on after the damage:

```python
with blfx.Reader("damaged.blf", recover=True) as log:
    while True:
        try:
            obj = next(log, None)
        except blfx.BlfError as error:
            print("skipped:", error)
            continue
        if obj is None:
            break
```

A `for` loop ends at the first exception, so it cannot do this. A member
of an object whose bytes do not decode raises `BlfError` too; its `header`,
`body` and bytes stay readable. A call on a closed `Reader` is a
`ValueError`.

### Many objects at a time

`log.read()` gives the next objects as a list, up to `max_objects` (4096)
and about `max_bytes` (16 MiB) of them. It may give fewer than asked; only
an empty list means the end:

```python
while objects := log.read():
    ...
```

`log.columns()` goes through the file in batches of columns, without a
Python object for each object in the file. It is the fast way to numbers:

```python
import numpy as np

with blfx.Reader("log.blf", types=[blfx.CanMessage2, blfx.CanFdMessage64]) as log:
    for batch in log.columns():
        frames = batch[blfx.CanMessage2]          # a Table: one row per object
        t = np.asarray(frames.timestamp_ns)       # uint64, not copied
        ids = np.asarray(frames["id"])            # uint32, not copied
        data = np.asarray(frames["data"])         # uint8, shape (rows, 8)
```

NumPy is not needed: a column has the buffer protocol, so `memoryview`
takes it too, and `to_list()` gives plain Python values.

**Batches.** A `Batch` holds up to `max_rows` (65536) objects and about
`max_bytes` (16 MiB), but always at least one. `batch[cls]` is the `Table`
of a class, with no rows when the batch has none of it (a class that the
`Reader`'s `types` leave out is a `KeyError`). Iterating gives the tables
that have rows, and `batch.others` the objects of types without a class. A
batch may be shorter than asked, also in the middle of a file, so go on
until the loop ends.

**Tables.** `table["dlc"]` is the column of a member and `table.names` lists
them all: the header's fields as `header.flags`, then the members, those of
a nested struct as `ext_frame_data.btr_ext_arb`. A column is made when it
is first asked for. Some facts have the same name in every table:

| Attribute | Content |
|---|---|
| `index` | the object's place in the batch, which restores the order across tables |
| `type`, `timestamp_ns`, `anomalies` | as an object has them |
| `channel` | the channel |
| `id` | the identifier of a CAN, LIN or FlexRay frame, as the file holds it |
| `flags` | the frame's flag word; what its bits mean differs by type |
| `payload`, `length` | the frame's data bytes the object holds, and how many they are |

The last five are `None` for a type without them. `payload` is also `None`
where the format does not tell which bytes are a whole frame's data, as for
FlexRay type 41, some error types and MOST fragments: look in the type's
own members there. A remote frame in a `CanMessage` or `CanMessage2` has a
payload of 0 bytes.

**Rows without a value.** An object too short to hold a member has no value
in its column, never a 0. `column.valid` tells which rows have one, and
`to_list()` gives `None` for the others. NumPy and `memoryview` get a
`BufferError` from such a column; `column.filled(0)` is the same column
with a value of your choice there. An object whose bytes do not decode keeps
its row, without members; `table.failed` counts these.

**Bytes of any length.** `payload`, and members like the `data` of a CAN FD
message, differ in length from row to row. Such a `BlobColumn` has `blob`,
the bytes of all rows end to end, and `offsets`, which says where each row
starts and ends. `to_list()` gives a list of `bytes`.

```python
payload = frames.payload
blob, offsets = memoryview(payload.blob), memoryview(payload.offsets.filled())
for i in range(len(payload)):
    row = blob[offsets[i]:offsets[i + 1]]
```

`offsets.filled()` takes no value: a row without one has 0 bytes there, and
`payload.valid` tells it from an empty row.

A column owns its memory and stays valid whatever happens to the batch and
the `Reader`. A table keeps the bytes of its whole batch in memory.

Iteration, `read()` and `columns()` share the `Reader`'s one position and
its selection, and can be mixed. An error met after a batch's first object
ends the batch there; the next reading call raises it, once.

### Writing

```python
from datetime import datetime

with blfx.Writer("new.blf", measurement_start=datetime.now()) as out:
    out.write(blfx.CanMessage2(timestamp_ns=1_000_000, channel=1, id=0x123, data=b"\x01\x02\x03"))

with blfx.Reader("log.blf", types=blfx.CanMessage2) as log, blfx.Writer("part.blf", like=log.info) as out:
    for msg in log:
        out.write(msg.replace(channel=2) if msg.channel == 1 else msg)
```

**The file.** `Writer` refuses a path that exists (`FileExistsError`) unless
`overwrite=True`. `measurement_start` is the time that timestamp 0 stands
for: a `datetime`, whose time zone is kept too, or a `SystemTime`.
`like=log.info` takes it and the application's numbers from another file.
`compression_level` is 0 to 9. `out.set_comment_attribute(name, value)` sets
a text of the file; a copy does not get those of the file it is made from
by itself. `out.flush()` puts everything so far on the disk.

**Whole or not.** A file is marked as closed (`Reader.info.closed`) only when
its `Writer` was closed without an error. When the `with` block ends in an
exception, Ctrl-C included, when a write failed (a full disk), or when the
`Writer` was never closed, the file keeps the objects written and can be
read, but says that it was not closed. An I/O error is a `BlfError`; after
one, every later call raises it again, `close()` too. The last object of
such a file may be cut off, and reading it raises a `BlfError`.

**Objects.** `write()` takes any object, also of a type without a class or
one that does not decode, and writes its bytes as they are. The timestamps
are written as given and in the order given; `seek_time()` expects them in
ascending order. A log container, a timestamp of 2**63 ns or more and an
object above 64 MiB are a `ValueError`, after which the `Writer` goes on.

**New objects.** Each class takes its members as keywords, `timestamp_ns`,
and `header` for the header's other fields:

- A member that is not given is 0, or empty. `CanFdMessage64` has no
  `ext_frame_data` unless it is given.
- The lengths and counts follow the data: `CanMessage(data=b"abc")` has a
  `dlc` of 3, and the array is filled up with zeros. For CAN FD data of a
  length without a code, and for CAN XL data, give `dlc` as well. To make a
  frame from the data of another, use its `valid_data`.
- A value that the object could not hold as given is refused: one out of
  range is an `OverflowError`; one of the wrong type a `TypeError` (a `bool`
  or a `float` for an `int` too); a length that does not fit the data, data
  too long, or a number a double cannot hold exactly, a `ValueError`. Nothing
  is cut or rounded to fit.
- A nested struct is given as a tuple of all its fields or as a dict of
  some: `ext_frame_data={"btr_ext_arb": 5}`. Bytes are anything with the
  buffer protocol.
- A class that stands for several object types needs `type`:
  `EnvironmentVariable`, `EthernetFrameEx` and `EthernetErrorEx`.

`obj.replace(...)` gives a copy with some members changed and everything
else kept; where the object holds bytes that no member shows and the change
would lose them, it is a `ValueError`. `replace(timestamp_ns=...)` works for
every object that has a timestamp. `blfx.Object.from_bytes(data)` makes an
object of any type from its bytes.

---

## C++ interface notes

- **Sync at close.** `writer::close` has the operating system write the
  file to disk (`fsync` on POSIX, `FlushFileBuffers` on Windows) before it
  returns. `writer::set_sync_on_close(false)` skips that sync for blfx's
  own file sinks: the file `writer::create(path)` opens, and a sink from
  `create_file_sink` given to `writer::create`. Every byte still reaches
  the file, but when `close` returns the file may not be on disk yet (a
  crash or power loss can lose it), and an error the operating system meets
  writing it back later (a full disk, an I/O error) is not reported by
  `close`. Any other sink, including a caller's own wrapper around a
  `create_file_sink` sink, is flushed with its `flush` at close either way,
  and `flush(flush_mode::file)` always syncs. blfx recognises its own file
  sinks without RTTI, so a caller's sink built with `-fno-rtti` (or `/GR-`)
  is safe to pass.
- **Typed writes encode in place.** `writer::write` of a typed struct
  encodes it straight into the current log container when it fits there,
  else into a buffer the writer keeps; a typed write allocates only for an
  object larger than every one before it.
- **`writer::write(object_view)` reads the object before the sink runs.**
  The object may lie in memory the sink changes or frees when it is
  written to, such as a `memory_sink`'s own `bytes()`: an object that does
  not fit the current log container has the part past it copied into a
  buffer the writer keeps before the container is written, so such a write
  allocates only for an object larger than every earlier object that did
  not fit.
- **A caller's own encodable type** (any type with `encoded_size` and
  `encode_to`, as `blfx/writer.hpp` names them) is held to this contract:
  - the span given to `encode_to` is exactly the encoded size, zeroed
    before the call, and valid during the call only: a span kept past the
    call is undefined behaviour (writing through it can corrupt objects
    already accepted or the file, and is a use after free once the
    writer's buffer regrows; `BLFX_DEBUG_VIEWS` builds catch it);
  - bytes `encode_to` leaves unwritten are written as zeros;
  - an error or exception from it writes nothing and leaves the writer as
    it was;
  - it must not call the writer, nor may a sink callback during the write:
    every call but `statistics()` returns `errc::invalid_state`, and
    destroying, assigning to or moving from the writer there aborts the
    program.

  Builds with `BLFX_DEBUG_VIEWS` encode each typed write into an
  allocation of its own, freed when the write returns, so a span kept past
  the call is reported by AddressSanitizer.
- **A sink must not call its writer.** While `write`, `flush` or `close`
  (the destructor's and an assignment's included) runs, a call on the same
  writer from any callback of its `byte_sink` returns
  `errc::invalid_state`, except `statistics()`, and destroying, assigning
  to or moving from the writer there aborts the program: such a write
  would land in the container the sink is being given and be lost. The
  same holds for the sink's `size()` while `statistics()` asks it.
  `statistics()` calls may still run at the same time as each other, on
  other threads too, so the sink's `size()` must allow concurrent calls
  then; like any const call, `statistics()` must not run beside a call
  that changes the writer.
- **One size-and-encode call.** A type may also have `encode_with(options,
  output)`, taking a `blfx::output_provider` (`blfx/options.hpp`) by const
  reference and returning `result<void>`, declared in the same class as
  its `encoded_size` and `encode_to` (none of the three overloaded);
  `writer::write` then calls it instead of `encoded_size` and
  `encode_to`. (A type deriving from a blfx struct that overrides
  `encoded_size` or `encode_to`, or brings the struct's `encode_with` in
  with a using-declaration, keeps the two calls: the `encode_with` it
  inherits would encode the base struct.) Every blfx typed struct has
  one: it computes its size once, asks the provider once for exactly that
  many bytes and encodes into them, giving the same bytes as `encode_to`;
  a span of any other size, or without data, is `errc::invalid_argument`
  and nothing is written. The struct and the bytes it views must not
  change during the call, the provider included. A caller can build a
  provider (a context pointer and a function) to encode a struct into its
  own buffer in one call. For a
  caller's own type, `writer::write` holds `encode_with` to this contract:
  - it calls `output.request(size)` once, `size` being the whole object
    (16 bytes to 64 MiB; otherwise the request returns the error and no
    span); the span is exactly `size` bytes, zeroed, and the object
    written there says `size` in its size field;
  - the provider and the span are valid during the call only, as above
    (`BLFX_DEBUG_VIEWS` builds give both an allocation of their own);
  - a second request, a refused request, or a return without a request
    writes nothing, as do an error or exception from it, or from its
    request (a `std::bad_alloc` taking the span), and the writer is left
    as it was; calls on the writer from it are refused as from
    `encode_to`.
- **A source or sink that throws.** A caller's own `byte_source` or
  `byte_sink` may throw from any function but `size()`: the exception
  leaves the reader's or writer's call (the writer's destructor and move
  assignment swallow it). `size()` is `noexcept`, so a throw from it ends
  the program. A reader's `next()`, `peek()`, `seek_time()` and `rewind()`
  leave the reader as it was (views excepted, a pending skip they finished
  stays finished, and what they learnt about the file stays learnt), so
  the call can be made again; a `skip()` that throws stays pending and the
  next call finishes it, passing over one object, not two; `reader::open`
  destroys the source. A writer whose sink throws during `write`, `flush`
  or `close` is failed, as after an I/O error: the sink is cut back to the
  last container written whole, later writes, flushes and closes return
  `errc::io_error` naming the exception, and a `close` that threw leaves
  the writer unclosed, so the next `close` finishes it (`blfx/io.hpp`,
  `blfx/reader.hpp`, `blfx/writer.hpp`).
- **`copy()` copies objects, not the closing tail's lists.** The source's
  metadata documents reach the copy as their chunks, plain type-65
  objects the copy's closing tail does not list, so the copy lists no
  document; the source's comment attributes are not set on the copy. It
  stops at the first object the writer refuses (a type-10 object unless
  allowed, an object whose time offset reaches 2^63 nanoseconds: see
  `blfx/writer.hpp`), the objects before it written.

---

## C interface notes

- **Identifiers and layouts.** The C header declares binlog's functions,
  constants, structures and structure members under binlog's own names,
  so binlog source compiles against it unchanged apart from the include
  line, and the structures have binlog's in-memory layout (sizes, member
  offsets, alignment).
- **The one exception: undocumented object types.** binlog's API also
  names object types that Vector's published documents do not describe
  (serial and K-Line, J1708, real-time clock, driver overrun,
  communication and function-bus objects, distributed objects, attribute
  events). blfx defines their constants, with binlog's values, but does
  not declare their structures, whose members are not known. binlog source
  that uses those structures does not compile against blfx. Objects of
  those types are read and written as opaque objects. (A few undocumented
  types whose layout was measured do have structures: format notes
  §12.7.)
- **The reserved object type constants have binlog 5.9.2's numbers.**
  `BL_OBJ_TYPE_reserved_4` to `_7` are 115, 116, 117 and 135, as in
  binlog 5.9.2's header (binlog 5.5.6: 108, 115, 116, 117), so none shares
  a value with a named type (108 is `BL_OBJ_TYPE_VIDEOSYNC`) and a
  `switch` over them and the named types beside them compiles. Code that
  uses a reserved_N name gets 5.9.2's number (format notes §17).
- **Free each read once, through one structure.** `BLFreeObject` releases
  the memory a read's pointer members name. blfx knows that memory by its
  address, so a second free of the same structure, after a later read was
  given memory at the same address (the next read usually is), releases
  the newer read's memory. That is a double free on the caller's side;
  blfx's own memory stays sound, but the newer structure is left pointing
  at released memory ([format notes](docs/format-notes.md) §18).
- **Rules the C interface cannot check** (format notes §16, §18):
  - a read into a structure whose earlier read was not freed leaves the
    earlier blocks held by the handle until the handle closes (or a copy
    of the earlier structure is freed): free each read before reusing its
    buffer;
  - pointer members point at released memory after the free or the close:
    using them is a use after free, and the memory may hold a later
    object by then (a handle keeps one small freed block for its next
    read, but not under AddressSanitizer, which reports such a use);
  - every size the caller states (a read's buffer size, an object's size
    field given to `BLWriteObject`, the statistics size, the attribute
    getters' sizes) is taken as the size of the memory behind its
    pointer: a smaller buffer is overrun;
  - a seek's progress callback, and an enumeration's callback, must
    return normally: a throw or `longjmp` out of it is undefined
    behaviour, and one that never returns keeps the handle locked for
    good: calls on it from other threads wait for ever, and so does a
    close from another thread (the handle is already gone for later
    calls, which return 0);
  - after `fork()` the child shares the parent's open files and holds a
    copy of every blfx lock, one held by another thread at the fork never
    released: a child must not use, close or destroy a handle, reader or
    writer it inherited, and a child of a process with other threads
    must not call any blfx function before an exec.

  What it does check, the create functions refuse before touching any
  file: a null name, an access mode other than read, read-write or write,
  a name that is not valid text (a wide name, or a narrow name on
  Windows), and a non-empty provider string (§18).
- **blfx's own C functions** live in `blfx/blfx_ext.h` (which includes
  `blfx/binlog_compat.h`), so the binlog-compatible header stays exactly
  binlog's surface. `blfx_set_sync_on_close(handle, on)` turns the sync to
  disk at `BLCloseHandle` off (`on` 0) or on (any other value) for a write
  handle, as `writer::set_sync_on_close` does (C++ interface notes). It
  returns 1, also for a handle whose writer has failed (the close still
  applies the setting; 1 says nothing about the writer's health), and 0 for
  a null, closed or never-issued handle and for a read handle (the handle a
  seek's callback runs on is a read handle; other handles can be used from
  the callback). Installed and built only with the C interface.
- **The Ex2 callback is accepted but never called.** `BLCreateFileEx2`,
  `BLCreateFileEx2W` and `BLCreateFileEx3W` (C++ only, as in binlog
  5.9.2; Vector's library manual, §2.8) take a callback object; blfx
  keeps the pointer while the handle is open and never calls, deletes or
  releases it. `BLCreateFileEx3W`'s provider-info pointer is never read.
  binlog was observed to make no callback call in any operation tried,
  failures included; its callbacks evidently serve the external
  logging-provider path, which blfx does not have (§19).
- **The test structure's text type, `BL_WCHAR`.** On Windows a program
  may define `BL_WCHAR` as a 2-byte type, such as `char16_t`, before it
  includes the header (a C program includes `<uchar.h>` first, for
  `char16_t`): the test structure's text members and `BL_LPWSTR` then use
  it. Undefined, it is `wchar_t`. In C++ `char16_t` and `wchar_t`
  are distinct types, so code written for binlog 5.9.2 that assigns a
  `char16_t*` to a text member compiles against blfx's header only with
  `BL_WCHAR` defined as `char16_t`, or with a cast (the same 2-byte units
  and layout); C accepts either. A `BL_WCHAR` of another width fails to
  compile. On Linux the text stays the 4-byte `wchar_t`, and the header
  refuses to compile unless `BL_WCHAR` and `wchar_t` are both 4 bytes
  (Differences from binlog, item 17).
- **The extended statistics structure has both binlog versions' members.**
  From +64, `VBLFileStatisticsEx` holds binlog 5.5.6's `mReserved[18]`
  and binlog 5.9.2's start-time-2 members (`mMeasurementStartTimeNs`,
  `mTimezoneInfoValid`, `mIsDST`, `mUTCOffset`, `mLastObjectTimeNs`) in
  one anonymous union, so source written for either compiles; 5.9.2's
  trailing reserved array is `blfx_reserved_tail` (Vector's library
  manual, §3.4). `{0}` and `{}` zero all of it. Code written for 5.9.2
  that indexes `mReserved` reads 12 bytes earlier, over the five members. A
  positional initializer written for 5.5.6 that reaches the array draws
  `-Wmissing-braces`. Writing one spelling and reading the other is
  outside ISO C++ (C allows it), though GCC, Clang and MSVC support it.
  blfx fills the five members from the file header as binlog 5.9.2 does,
  for files blfx writes too (§17, §18).
- **`BLSetMeasurementStartTime2`** sets the start with its nanoseconds
  and time zone, as binlog 5.9.2 does (the C++ writer's
  `set_measurement_start(start, ns, zone)` and its `measurement_start_ns`
  and `time_zone` options do the same). The nanoseconds are written as
  given, any 32-bit value: Vector's library manual calls them the part
  below the millisecond, but binlog 5.9.2 stores larger values and adds
  them to the last-object time when the last object has a time offset,
  and so does blfx (§2, §3).
- **`BLWriteMetadata`** writes a metadata document in binlog's form, in
  chunks of at most 2048 bytes listed in the closing tail, but refuses
  one of 2^24 bytes or more, a writer whose version field is below
  4010600, and a document that would make the closing tail larger than
  blfx's own reader accepts by default (about 962,000 documents in all),
  which binlog accepts (the C++
  writer's `write_metadata` does the same; `blfx/metadata.hpp` names the
  document types).
- **`BLEnumMetadata`** lists the documents as the reference library
  finds them: the closing tail's entries in their order (all of them, not
  only the first 124 the reference library reads), else the type-65
  objects of source 2 at the start of the data, up to the first object of
  another type. It refuses entries that name no document, bounds the
  work a hostile file can cause, and returns 1 for any file it could open
  (C++: `blfx::for_each_metadata` returns the error) (§12.1, §15, §18).
- **External logging providers** are not supported: a create function
  given a non-empty provider string fails, and the host string is ignored
  (§18).
- **The file header's version field** defaults to 5050600. That is a
  compatibility value, the number the observed binlog library wrote, kept
  so that readers which look at it accept blfx's files. It does not claim
  that binlog wrote the file. The C++ writer's `version_field` option sets
  another value.
- **The closing tail** is written at every clean close, as binlog writes
  it: a seek index and the list of metadata documents, then the final
  container(s) holding the comment attributes (§8, §15).
- **`BLSetCommentAttributeString`** stores an attribute as binlog 5.9.2
  does: one per name (a later set replaces the value), written at close
  in ascending order of the names' UTF-16 code units, in 2-byte units on
  every platform; on a read handle it returns 1 and lists the attribute
  for that handle only, the file untouched; the attribute getters answer
  on write handles too. A set is refused (0) for a 4-byte `wchar_t` unit
  with no 2-byte form, a version field below 4010600, attributes past
  what blfx's own reader accepts (about 8 MiB of text), or a failed
  writer. The C++ writer's
  `set_comment_attribute` does the same; its `wide_char_width = 4` option
  writes 4-byte text instead, for files meant for binlog 5.5.6 on Linux,
  which reads attribute text only in 4-byte units (binlog 5.9.2 on Linux
  only in 2-byte units) (§15, §18).

---

## Differences from binlog

Where blfx behaves differently from the binlog library on purpose, mostly
on damaged input or misuse. Each is described, with the experiment that
showed binlog's behaviour, in the [format notes](docs/format-notes.md)
section given.

1. **Damaged or unclosed files.** blfx returns every complete object it
   can read and reports what it could not read. binlog returned no object
   at all from a file whose tail pointer was wrong or whose pad bytes were
   missing (§5).
2. **A container object inside the object stream** (type 10) is handed out
   as an ordinary object and reading goes on; binlog stopped there (§5).
3. **What the writer refuses.** blfx refuses, writing nothing, an object
   shorter than 16 bytes, one without the "LOBJ" signature, one whose size
   field disagrees with its bytes, a type-10 object (the C++ writer's
   `allow_container_objects` option writes that one), and an object whose
   time offset reaches 2^63 nanoseconds (item 19). binlog wrote objects
   with a wrong signature, 16-byte objects and type-10 objects, and
   reported success for an object of size 0 while writing
   nothing (§8).
4. **The size field of a variable-length object given to `BLWriteObject`.**
   binlog takes each such object with one value there only and refuses any
   other; for some types it first wrote part of the object, leaving the
   file malformed. blfx builds the object from its members, writes it
   well-formed and returns 1 whatever the field holds, from 16 up (§18).
5. **Errors in the C interface's reads do not break the stream.** A sized
   read without a pending peek, with a header that does not name the
   pending object, or with a size below 16 returns 0 and leaves the stream
   usable. `BLReadObject` (the read without a size) returns 0 and leaves
   the pending object pending. A skip whose header does not name the
   pending object fails and leaves it pending. binlog does not promise a
   usable stream after such calls (§18).
6. **Statistics with an unexpected size field.** blfx fills the members
   that fit in the stated size; binlog returned success with counts of 0
   (§18).
7. **Comment attribute sizes.** An attribute call given no buffer sets the
   caller's size to the bytes needed for a known name or index, where
   binlog left the size as it was (for an unknown one both leave it). For
   a value holding characters above U+FFFF the value call gives the exact
   size; binlog 5.9.2 on Linux gave one unit more than the text (§15,
   §18).
8. **Unknown container compression methods** are refused as corrupt, not
   read as stored data (§5).
9. **Objects shorter than 32 bytes have no timestamp.** For such an object
   `BLPeekTimestamp` returns 0 and leaves its output unchanged, and a seek
   (in either API) never stops on it. binlog returned a value there that
   is not the object's, and its seek could stop on such an object. For
   objects of 32 bytes or more both give the same results (§16).
10. **`BLSkipObject` without a pending peek** skips exactly the next
    object, returns 1 if there was one, keeps the stream usable, and
    neither compares nor writes the header argument. binlog used that
    header there: with a size of 0 it returned 0, and with the next
    object's size it returned 1 but the next peek failed (§18).
11. **The last-object time in the file header, at the extremes.** blfx
    computes it as the Windows library does, on every platform. The Linux
    library gives other results for results before 1970, for a start on
    1601-01-01 or outside the range the Windows library accepts, and for
    invalid start fields, which it normalises where the Windows library
    gives zeros. The two also differ for time offsets of 2^63 nanoseconds
    or more, which blfx does not write (item 19). For ordinary values the
    two agree (§3).
12. **A last object shorter than 32 bytes** adds nothing to the start time
    in that header field, not even the start's nanoseconds, and gives 0 as
    that time's nanoseconds, as an object with flags 0 does; blfx reads
    nothing past the object. binlog's result there is not determined by the
    object (§3).
13. **`BLReadObjectSecure` on a malformed variable-length object** (shorter
    than its fixed part, a length member reaching past the object, or a
    wide-text object whose text fits neither character width exactly)
    returns 0, writes nothing and leaves the object pending, so it can be
    skipped and reading goes on. binlog does not make this check (§18).
14. **A pointer member cut by the size given to `BLReadObjectSecure`**
    holds zeros, and no memory is allocated for it. binlog wrote the
    leading bytes of a pointer there, which are of no use to the caller
    (§18).
15. **A file closed with no object** gets the start time as its
    last-object time (zeros for an invalid start), every time, without
    the start's nanoseconds, and 0 as that time's nanoseconds. binlog's
    value there varied from run to run (§3).
16. **Type 118's text written through the C interface on Linux** is
    stored in 2-byte units, as on Windows. binlog 5.5.6's Linux build
    stores 4-byte units; binlog 5.9.2's Linux build stores 2-byte units,
    as blfx does. The caller's 4-byte `wchar_t` text is converted, and a
    unit that is not a valid character fails the write. blfx reads either
    width; a file meant to hold 4-byte units is written with blfx's C++
    writer set to them (§14, §18).
17. **Type 118's text in the C interface on Linux** is the 4-byte
    `wchar_t`, as in binlog 5.5.6; binlog 5.9.2's header makes it a 2-byte
    type. A program built against binlog 5.9.2's header passes 2-byte
    text: linked to blfx, it would make blfx read 4 bytes per character
    from a 2-byte buffer, past its end. Such a program must be rebuilt
    against blfx's header, with its test-structure text changed to 4-byte
    `wchar_t` text. blfx's header refuses to compile unless `BL_WCHAR`
    and `wchar_t` are both 4 bytes, so a predefined 2-byte `BL_WCHAR`, or
    a 2-byte `wchar_t` (`-fshort-wchar`), cannot reach it; assigning a
    pointer to 2-byte text to a text member without it is, in C,
    typically a warning (an error by default on GCC 14 and later). In the other direction, such a program reading type 118
    through blfx gets 4-byte units it takes for 2-byte ones: wrong text,
    not a read out of bounds, since blfx writes only within the stated
    sizes. Files are unaffected: blfx writes 2-byte text (§14, §17).
18. **A seek index entry whose container is real but names no object**
    (an offset past the container's payload or inside an object, or at
    the end of the last data container) is not used for the reader's
    life: a seek that picks it scans from the first object and lands where
    the exact scan lands. binlog's seek then returned 0 with no object to
    peek, also for later targets whose search passed that entry. An entry
    at the end of a container whose next data container starts with an
    object is used by both (§16).
19. **Objects whose time offset reaches 2^63 nanoseconds are refused on
    write.** The offset is the one the header's last-object time takes:
    with bit 0 of the flags set, the timestamp times 10000 ns, judged
    exactly (a product past 2^64 is refused too, though 64-bit arithmetic
    would wrap it to a small value); else, with bit 1 set, the timestamp in
    ns; with neither bit there is no offset and the object is written, as
    is an object shorter than 32 bytes, which has no timestamp. The write
    fails with `errc::invalid_object` (`BLWriteObject` returns 0), writes
    nothing and leaves the writer usable; `copy()` stops at such an object.
    binlog wrote such objects, and its libraries (Windows against Linux,
    and its two versions) then disagreed on the header's last-object time
    (§3, §8, §14).
20. **A read whose buffer is larger than the object** gets zeros after the
    object's bytes, up to the size given. binlog 5.9.2 did not always write
    zeros there for an object shorter than 32 bytes (§14, §18).
21. **A compression level set right after a container is filled
    exactly.** blfx writes that container at once, at the level in force
    when it filled; binlog held it until its next write, flush or the
    close and compressed it at the new level. That container's method and
    size then differ, and with its size every later file offset: the later
    containers', the tail's (0x48) and the seek index entries naming a
    later container. blfx reads either form (§8).
22. **Metadata documents on write.** blfx refuses a document of 2^24 bytes
    or more (its length does not fit the format's 24 bits), a document on a
    writer whose version field is below 4010600 (binlog accepted it; no
    reader looks for a closing tail in such a file), and a document that
    would make the closing tail larger than blfx's reader accepts by
    default (about 962,000 documents in all). A file with 125 or more
    documents is written in binlog's own form for that many and read back
    whole by blfx, but neither binlog 5.5.6 nor 5.9.2 opens it (§8, §15).
23. **Metadata entries that would be read past their object.** The
    enumeration (`BLEnumMetadata`, `blfx::for_each_metadata`) delivers no
    document for an entry whose chunk states a text running past its
    object or is too short for its text, or that names a type-65 object of
    a source other than 2 (binlog, for sources 0 and 3, delivered the next
    document instead); it reads only the entries that lie inside a list
    object whose count claims more, where binlog differs; it delivers no
    chain of chunks reaching 2^24 bytes; and it bounds the work a hostile
    file can cause: past that bound the call ends (C++: `errc::too_large`;
    C: returns 1) after the documents found before it (§15).
24. **The closing tail's own fields.** blfx writes 0 in every field binlog
    leaves unspecified (a container's bytes +28, each index
    entry's last 4 bytes, an attribute object's +44 to +47), where binlog's
    values vary. An object of 16 to 31 bytes adds no seek-index key, and
    the tail objects' headers then keep the flags and timestamp of the last
    object of 32 bytes or more; binlog's values there are not determined by
    the object. The header's object count (0x20) counts every object the
    writer accepted, type-115 objects and application-text objects of
    source 0 written with `BLWriteObject` included; binlog did not count
    those two (§8, §15).
25. **No closing tail after a failure or with an old version field.** A
    writer that has failed (an I/O error or an exception while writing),
    or whose version field is below 4010600, writes no closing tail and so
    no comment attributes: attributes set before a failure are lost, and
    `close()` names them. A comment attribute set on such a writer is
    refused (`BLSetCommentAttributeString` returns 0), so that none is
    lost without an error; binlog in these cases was not observed (§8,
    §15).
26. **Comment attributes refused on set.** On Linux a set whose 4-byte
    `wchar_t` text holds a unit with no UTF-16 form (a surrogate value or
    a value above U+10FFFF) returns 0 and stores nothing; binlog 5.9.2
    does not return normally from such a call. A name or value holding
    U+0000 is refused, and so are attributes past about 8 MiB of text in
    all, which blfx's reader would refuse by default (binlog wrote and read
    them) (§15, §18).
27. **Comment attributes and binlog 5.5.6 on Linux.** blfx writes
    attribute text in 2-byte units and orders the names by their UTF-16
    code units at every width, as binlog 5.9.2 does. binlog 5.5.6 on Linux
    holds 4-byte text and orders by code point, so for names that mix
    characters U+E000 to U+FFFF with characters above U+FFFF blfx lists
    that library's attributes in another order than it does. The two
    binlog versions on Linux do not read each other's attributes (5.5.6
    reads 2-byte text as 4-byte units, giving wrong text and reading past
    it; 5.9.2 reads 4-byte text as 2-byte units); blfx reads both widths,
    and the C++ writer's `wide_char_width = 4` option writes attributes
    for binlog 5.5.6 on Linux (§14, §15).

Two cautions that are not differences (§21): the C interface's
`BLExtFrameDataPtr(p)` macro adds the CAN FD extension offset to the
structure's address without a check, as binlog's does, so it can point
past the structure or past the buffer it was read into; test
`BLHasExtFrameData(p)` first, and even then the pointer stays within the
object's stated size, not necessarily within a buffer read with a smaller
size. And the callback interfaces have no virtual destructor, as binlog's
have none: never delete a callback through them.

---

## Local checks

These run on a developer's machine. The documentation build also runs in
CI and in every release; the others never run there.

**Documentation** (Linux). The site combines the guides in `docs/` with
an API reference that doxygen generates from the header comments of
`include/blfx` (`Doxyfile`, `zensical.toml`). The build checks every
public declaration for a doc comment and refuses a broken reference, a
local path or an off-site script in any page:

```sh
python3 -I ci/check_tools.py docs
python3 -I ci/docs_build.py build --out ../blfx-build/docs
```

It builds the committed `HEAD` (commit first) and needs the pinned tools under
`/opt/blfx-docs`: doxygen 1.9.8 from `ci/docs-doxygen.lock` and a Python
3.12 virtual environment holding exactly `ci/docs-requirements.txt`,
installed as root by `ci/docs_tools_install.sh` (its header gives the
steps); `ci/check_tools.py docs` checks them. That check also needs
`/usr/bin/gh` 2.45.0 or newer, the sandbox the tools run in (as the
user: new user, mount, network and PID namespaces and a `pivot_root`
into a private root, which it tries), and none of `latex`, `pdflatex`, `dvips`, `dvisvgm`, `gs`,
`dot`, `makeindex` or `bibtex` in `/usr/bin` or `/bin`, so the build is
best run in a distribution or container set up for it alone. The site is
written to the `--out` directory, which must not exist yet.

**Fuzzing** (Linux, Clang). The preset `linux-clang-fuzz` builds six
libFuzzer targets (`fuzz_reader`, `fuzz_decode`, `fuzz_cabi`,
`fuzz_zlib_container`, and `fuzz_writer` and `fuzz_cabi_write`, which write
their input as objects and read the file back) with AddressSanitizer and
UBSan, and a seed corpus
(files written by blfx's own writer, and input scripts for the two write
targets) into the build tree, with the zlib from vcpkg (the preset
`linux-clang-fuzz-zlib-ng-vendored` builds the same targets with zlib-ng):

```sh
cmake --preset linux-clang-fuzz -DBUILD_TESTING=OFF
cmake --build ../blfx-build/linux-clang-fuzz
cd ../blfx-build/linux-clang-fuzz
mkdir -p work/fuzz_reader artifacts
bin/fuzz_reader -max_total_time=60 -rss_limit_mb=2048 -artifact_prefix=artifacts/ \
    work/fuzz_reader tests/fuzz/corpus/generated/fuzz_reader
```

The same targets build for AFL++ without code changes: configure the same
preset into another directory with AFL++'s compilers and run `afl-fuzz`
on the generated corpus (`-V` limits the run, in seconds; depending on the
host's settings `afl-fuzz` may ask for `AFL_SKIP_CPUFREQ=1` or
`AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1` in the environment):

```sh
cmake --preset linux-clang-fuzz -B ../blfx-build/afl -DBUILD_TESTING=OFF \
    -DCMAKE_C_COMPILER=afl-clang-fast -DCMAKE_CXX_COMPILER=afl-clang-fast++
cmake --build ../blfx-build/afl
cd ../blfx-build/afl
afl-fuzz -V 60 -i tests/fuzz/corpus/generated/fuzz_reader -o afl-out -- bin/fuzz_reader
```

**Differential test** (optional). Where a licensed binlog library is
available locally, `tests/oracle` compares blfx's C interface with it:
each library reads what the other wrote, and the same calls on both give
the same results, apart from the differences listed above. The library
is loaded at run time from a path the user gives; nothing links to it and
no Vector header is used. Every file the test writes goes to a temporary
directory of its own, removed at the end. It needs a 64-bit static build
without sanitizers, with the C interface; it is refused in CI and never
built by default:

```sh
cmake --preset linux-gcc-release -B ../blfx-build/oracle -DBLFX_ORACLE_TESTS=ON
cmake --build ../blfx-build/oracle --target blfx_oracle_tests
BLFX_ORACLE_LIBRARY=/path/to/the/licensed/library \
    ctest --test-dir ../blfx-build/oracle -R blfx_oracle_tests --output-on-failure
```

On Windows use the `win-msvc-release` preset and set `BLFX_ORACLE_LIBRARY`
to the DLL's path. Without that variable the test fails, saying the
library is not available.

**Real-log structure check** (optional). Real measurement logs are often
confidential, so this check prints counts only: objects per file (files
named by number, never by name), objects per type, and PASS or the
numbers of a failing file, object and type. For every `.blf` file in the
directory named by `BLFX_REALFILE_DIR` (not recursive) it checks the file
and container structure, decodes every object and encodes it back to the
same bytes, and writes a copy with blfx, reads it back and compares it.
The copy is written to a private temporary directory outside the source
and build trees and deleted as soon as it has been compared, pass or
fail. It needs a build without sanitizers; it is refused in CI and never
built by default:

```sh
cmake --preset linux-gcc-release -B ../blfx-build/realfile -DBLFX_REALFILE_TESTS=ON
cmake --build ../blfx-build/realfile --target blfx_realfile_tests
BLFX_REALFILE_DIR=/path/to/logs ctest --test-dir ../blfx-build/realfile -R blfx_realfile_tests
```

In such a build a plain `ctest` runs it too; `ctest -LE realfile` leaves
it out.

---

## Versioning and releases

blfx follows [Semantic Versioning](https://semver.org/). Before 1.0.0 a
minor release may change the API: a new feature or an incompatible change
raises the minor version, a fix or a performance change the patch
version. 1.0.0 will be chosen deliberately. Only `X.Y.Z` versions are
released, with no pre-release suffix.

The version is the `VERSION` of `project(blfx ...)` in `CMakeLists.txt`.
It is not edited by hand: [release-please](https://github.com/googleapis/release-please)
keeps an open release pull request that collects the Conventional Commits
merged into `main` since the last release, and proposes the next version
from them. That pull request updates `CMakeLists.txt`,
`.release-please-manifest.json` and `CHANGELOG.md`; CI checks that the
first two agree and that no other version source exists. Merging it tags
the release `vX.Y.Z` and starts the release build. The GitHub Release stays
a draft until all four archives are built, checked, attested and attached;
it is then published. A failed build leaves the draft, which is rebuilt (re-run only
the failed jobs of that run, or start the release workflow by hand with the
tag) or replaced by the next release; re-running all jobs of the run builds
nothing, because the release was already created. A published release is
never changed.

The installed package checks versions with CMake's `SameMinorVersion`
rule: `find_package(blfx 0.2 CONFIG)` accepts any 0.2.x and nothing else.
`blfx/version.hpp` defines `BLFX_VERSION_MAJOR`, `BLFX_VERSION_MINOR` and
`BLFX_VERSION_PATCH`.

A release ships:

- `blfx-X.Y.Z-windows-x64-msvc-md.zip`: Windows x64, built with MSVC
  against the `/MD` runtime, with zlib;
- `blfx-X.Y.Z-linux-x86_64-gccN.tar.gz`: Linux x86_64, built with GCC N,
  with zlib;
- `blfx-X.Y.Z-windows-x64-msvc-md-zlib-ng.zip` and
  `blfx-X.Y.Z-linux-x86_64-gccN-zlib-ng.tar.gz`: the same two builds with
  zlib-ng, as blfx is built by default;
- `SHA256SUMS`: the SHA-256 of the four archives;
- GitHub's source archives of the tag (without the optional differential
  test's sources, and without the submodules: see [Building](#building)).

Each archive holds the release build of blfx as a static library, built
for C++20 with the C interface, the headers, the CMake package files and
the licences: blfx's and that of the compression library built into it.
In the zlib archives that is the vendored zlib, built with `Z_PREFIX`, so
its symbols cannot clash with another zlib a program links. In the zlib-ng
archives it is the vendored zlib-ng, used through its native API (`zng_`
names), which cannot clash with a zlib either; a program that also links
its own static zlib-ng cannot use them
([Compression library](#compression-library)): use a zlib archive. Neither
variant installs the compression library's headers. The archive's own
`README.md` names the compiler, its version, (on Linux) the glibc it was
built with and the compression library: a static C++ library needs a
compatible toolchain. Shared libraries and 32-bit builds are not released.

Choosing a variant: take a zlib-ng archive, which is faster, unless your
program links its own static zlib-ng or writes at level 1 and the files must
stay small; [Compression library](#compression-library) has the numbers. Each
build reads what the other writes. Both variants unpack to the same
directory, `blfx-X.Y.Z/`: unpack them into separate directories, or one
overwrites the other.

To use an archive, check it against `SHA256SUMS`, unpack it and point CMake
at the unpacked directory:

```sh
sha256sum -c --ignore-missing SHA256SUMS
tar -xf blfx-X.Y.Z-linux-x86_64-gccN.tar.gz
cmake -S . -B build -DCMAKE_PREFIX_PATH=$PWD/blfx-X.Y.Z
```

```cmake
find_package(blfx CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE blfx::blfx)
```

Releases after 0.1.0 also carry a GitHub build provenance attestation for
the archives and `SHA256SUMS`, made by the release workflow before the
release is published. With the GitHub CLI, check that a file was built by
that workflow from this repository:

```sh
gh attestation verify blfx-X.Y.Z-linux-x86_64-gccN.tar.gz -R iulianst/blfx
```

The documentation is published at <https://iulianst.github.io/blfx/>, one
version per minor release (`/X.Y/`, from that minor's newest published
release) and `/latest/` for the newest; the API reference of each is under
`api/`. Releases before 0.3 have none. Every release rebuilds the whole site
from the published releases' tags and deploys it to GitHub Pages once the
release is published; a failed deploy leaves the previous site, and the
release workflow started by hand with `docs_only` deploys it again.

---

## Contributing

Contributions are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) says how to
build and test, what a change must bring (memory safety, a test shown to
fail without the change, the source of every format fact), the
clean-room rules, and how pull requests, commit messages and merges work.
Report security vulnerabilities privately, as [SECURITY.md](SECURITY.md)
describes.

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

Vector also publishes a manual for its BLF access library, describing
each library function, its parameters and return values, and the file
statistics structures. It is used as a source like the format documents.
Where the manual and observation of the library differ, blfx follows
the observation, and the format notes record both. Like the format
documents, the manual is Vector's and is not included in this
repository.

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
way is recorded, with the experiment that established it, in the
[format notes](docs/format-notes.md) that accompany the code.

### 3. Testing

blfx's own tests use small synthetic files that the tests write. Where a
licensed binlog library is available locally, an optional comparison test
checks that each library reads what the other wrote and that both give
the same results through the C interface. Its source is part of this
repository (`tests/oracle`), off by default: it loads the library at run
time and calls it through blfx's own C declarations, so no Vector header
is included and nothing links to it. That test is never part of CI or a
release, and blfx never ships or links binlog.

No open-source BLF implementation or its documentation was consulted.

---

## Third-party code

- **zlib** 1.3.1 ([madler/zlib](https://github.com/madler/zlib), tag
  v1.3.1), vendored as the git submodule `vendors/zlib` and built into
  blfx with `BLFX_USE_VENDORED_ZLIB=ON` only (the tests of a build with
  zlib-ng use it too), is distributed under the zlib licence
  (`vendors/zlib/LICENSE`).
- **zlib-ng** 2.3.3 ([zlib-ng/zlib-ng](https://github.com/zlib-ng/zlib-ng),
  release tag 2.3.3, commit 12731092979c6d07f42da27da673a9f6c7b13586),
  vendored as the git submodule `vendors/zlib-ng` and built into blfx by
  default and into the Python package, is distributed under the zlib licence
  (`vendors/zlib-ng/LICENSE.md`), whose text goes with every binary that
  holds it. The submodule moves only to a zlib-ng release tag.

An install puts blfx's licence at `share/licenses/blfx/LICENSE` under the
prefix and beside it that of the vendored library built in: zlib-ng's as
`share/licenses/blfx/zlib-ng-LICENSE`, or zlib's as
`share/licenses/blfx/zlib-LICENSE`. The release
archives carry the one that matches the library built into them.

---

## Trademarks

Vector, CANoe and CANalyzer are trademarks of Vector Informatik GmbH. blfx
is an independent project. It is not affiliated with, endorsed by or
supported by Vector Informatik.
