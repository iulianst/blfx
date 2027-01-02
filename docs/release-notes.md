# Release notes

What each release of blfx means for the programs that use it, newest first:
what is new, what got faster, what was fixed and what you have to change. The
[changelog](https://github.com/iulianst/blfx/blob/main/CHANGELOG.md) lists
every single change with its commit.

Before 1.0, a new minor version (0.3 to 0.4) may contain incompatible
changes; each is listed under "What you have to change".

| Version | Date | In short |
|---|---|---|
| [0.4.0](#040-not-released-yet) | not released yet | Python package, zlib-ng by default, much faster with small messages |
| [0.3.0](#030-10-december-2026) | 10 December 2026 | Object types of the 2026 format documents, seek index and metadata on writing |
| [0.2.0](#020-7-december-2026) | 7 December 2026 | Faster reading and writing, zlib-ng as an option |
| [0.1.1](#011-6-december-2026) | 6 December 2026 | Faster seeking and header reading |
| [0.1.0](#010-6-december-2026) | 6 December 2026 | First release |

## 0.4.0 (not released yet)

This section describes what is on the `main` branch since 0.3.0 and grows
until the release.

### What you have to change

- **Building blfx from source: check out zlib-ng.** A plain build now uses the
  zlib-ng in `vendors/zlib-ng` instead of looking for an installed zlib. Run
  `git submodule update --init vendors/zlib-ng`, or keep your installed zlib
  with `-DBLFX_USE_VENDORED_ZLIB_NG=OFF`. Without the submodule the
  configuration stops and says so. An existing build directory keeps the
  library it has.
- **If you write at compression level 1, try level 6.** zlib-ng's level 1
  files are 23 to 44 % larger than zlib's. Level 6 files are about as large as
  before, or a little smaller.

### New

- **Python package.** `blfx` reads and writes BLF files from CPython 3.9 on,
  with no dependency at run time. `Reader` gives one object at a time, lists of
  objects, or whole columns that NumPy uses without a copy; `Writer` writes
  new files and changed copies of old ones. Build it from the source tree: it
  is not on PyPI. See the [Python guide](guide-python.md).
- **Guides and examples.** A [getting-started page](getting-started.md),
  guides for [C++](guide-cpp.md), [C](guide-c.md) and
  [Python](guide-python.md), and 20 small complete programs.
- **Help in finding misuse.** A build with `BLFX_DEBUG_VIEWS` reports two
  threads that use one reader or writer at the same time. The guides and
  header comments say what each kind of misuse of the C interface does.
- `reader::check_tail()` checks the end of a file on request (see "Good to
  know").

### Faster

The times below are from one PC in everyday use, before and after the change
named, so take them as a guide.

- **Opening large files:** a recorded log of about 5 GB opens in 0.09 ms
  instead of 798 ms.
- **Small messages in C++:** reading a CAN message from an uncompressed file
  takes about a third less time on Windows and Linux (76 to 49 ns and 42 to
  28 ns), skipping it less than half. Writing one takes about a third less on
  Windows and a fifth less on Linux; a later change cuts the work of a write,
  without the time for the disk, by about a further half on Windows. The
  two newest changes together take another 28 % off uncompressed CAN messages
  (59 to 42 ns) and 21 % off CAN FD (104 to 82 ns) on a laptop with Windows.
- **Small messages through the C interface:** finding the handle, locking it
  and reading were each made cheaper. The last of these changes alone halves
  the time to read a CAN message on Windows (94 to 45 ns). Writing one to an
  uncompressed file takes 28 % less time on a laptop with Windows (61 to
  44 ns), a CAN FD frame 15 % less.
- **Ethernet and other objects with data of any length through the C
  interface:** about a third less time on Windows for an uncompressed frame
  (463 to 301 ns).
- **Compressed files** gain less, since most of the time goes into
  compression. zlib-ng, the new default, is faster there than zlib.
- **Writing large uncompressed files on Windows** takes a little less time: up
  to 9 % on a laptop, up to 15 % on a faster PC. CAN FD frames written from C++ gain
  most, CAN frames least. While such a file is open it may take up to 16 MiB
  more disk space than its size. Windows takes that back when the last program
  closes the file.
- **Several threads:** calls on different C handles no longer wait for each
  other. A thread that shares a handle with a busy one gets its turn sooner.

### Fixed

- A shared library built with clang on Linux could export none of its
  functions, so no program could link to it.
- `BLFreeObject` could free more than it should after a read whose record
  could not be kept because memory ran out.

### Good to know

- **Opening no longer checks the end of the file.** The first
  `seek_time()`, `tail()` or call for a comment attribute does, and takes the
  time that opening took before. Until then `info().tail` is provisional. An
  I/O error among the container headers is now reported by the call that meets
  it, not by opening.
- **Threads that share one C handle** still take turns, call by call. Give each
  thread a handle of its own where you can: those do not wait for each other.
- **Freeing a C object twice** was always an error. It now does more harm: if
  the handle has read another object in between, the second call mostly
  releases that newer one's data.

## 0.3.0 (10 December 2026)

### What you have to change

- **C interface: `BL_OBJ_TYPE_reserved_4` to `_7` have new numbers** (115, 116,
  117 and 135), as in binlog 5.9.2. Number 108 is now
  `BL_OBJ_TYPE_VIDEOSYNC`. Programs that use the reserved names must be
  checked and compiled again.
- **Times of 2^63 nanoseconds or more are refused.** Writing an object whose
  time since the start of the measurement is that large used to succeed; it
  now fails, writes nothing, and the writer stays usable.
- **C interface: a `BL_WCHAR` of your own** must have the right width; a wrong
  one is refused when compiling.

### New

- **Object types of the 2026 format documents:** CAN XL frames and error
  frames, video sync, MACsec, 10BASE-T1S and tunnel decoder objects.
- **Complete files on writing.** blfx now writes the seek index at the end of
  a file, so that programs can seek in it quickly, and can write metadata
  documents and comment attributes.
- **Reading them:** metadata documents and comment attributes can be listed,
  also where the end of a file spans several containers.
- **Start of the measurement** with nanoseconds and time zone, for writing and
  in the file statistics.
- **Closing without waiting for the disk.** A writer can skip the sync at
  close: faster, but a power failure right after it can lose data. In C:
  `blfx_set_sync_on_close`.
- **C interface:** `BLCreateFileEx3W`, and the object type and application
  constants of binlog 5.9.2.

### Fixed

- A use of freed memory when `write(object_view)` was given the sink's own
  memory.
- Each container is compressed at the level in force when it is written.
- When writing the end of a file fails, no half-written part of it is ever
  read as data.
- The time of a last object that has no time unit.

## 0.2.0 (7 December 2026)

### What you have to change

- **No writer calls from inside an encode or a sink.** A type's own
  `encode_to`, or a sink, that calls the writer it is working for now gets an
  error. Collect what you want to write and write it after the call.

### New

- **zlib-ng as an option** for faster compression, and release archives built
  with it beside those with zlib.
- **`encode_with`:** a type of your own can give its size and its bytes in one
  call.

### Faster

- Reading and writing take less work for every object, in C++ and in C. The
  files written are byte for byte the same.

## 0.1.1 (6 December 2026)

### Faster

- Seeking uses the whole index of a file.
- Object headers are copied in one piece.

## 0.1.0 (6 December 2026)

The first release.

- **Reading and writing** of CAN, CAN FD, Ethernet, FlexRay, LIN, MOST, TPDiag,
  AFDX, A429 and general objects. An object of any other type is given as its
  header and bytes, and can be written back unchanged.
- **C++20 interface:** readers, writers, typed objects, and sources and sinks
  of your own.
- **C interface** with binlog's own names, so that programs written for
  binlog compile against blfx.
- **Seeking by time**, file statistics and comment attributes.
- **Damaged and hostile files:** every length and count in a file is checked
  before it is used, and reading can go on after a damaged part.
- **Windows and Linux**, with MSVC, GCC and Clang; 32-bit Windows as an
  experiment.
