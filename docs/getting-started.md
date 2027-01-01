# Getting started

This page takes you from nothing to a first BLF file, written and read back,
in C++, C and Python. Pick your language: the sections do not depend on each
other. The guides go on from there:

- [C++ guide](guide-cpp.md)
- [C guide](guide-c.md)
- [Python guide](guide-python.md)

A BLF file is a file header and a list of *objects*. An object is one thing
that was logged: a CAN message, an Ethernet frame, a text. Every object has a
type number, and nearly all have a timestamp, counted from the start of the
measurement. That is all you need to know about the format to use blfx.

## What you need

- Windows x64 with Visual Studio's C++ compiler, or Linux x86_64 with GCC or
  Clang. The compiler must know C++20, also for the C interface and the Python
  package: blfx is a C++ library underneath.
- CMake 3.21 or later, and Ninja.
- For Python: CPython 3.9 or later.

## C++

### Get the library

There are three ways. Choose one.

**A release archive** is the quickest. Each
[release](https://github.com/iulianst/blfx/releases) has archives for Windows
x64 (MSVC) and Linux x86_64 (GCC) with the library, the headers and the CMake
files in them. The names, the zlib and zlib-ng variants and how to check a
download are described in the README under
[Versioning and releases](https://github.com/iulianst/blfx#versioning-and-releases).
Unpack one and remember the directory it unpacks to, `blfx-X.Y.Z`.

**Build and install it yourself** when no archive fits your compiler:

```sh
git clone https://github.com/iulianst/blfx.git
cd blfx
git submodule update --init vendors/zlib-ng
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBLFX_BUILD_TESTS=OFF
cmake --build build
cmake --install build --prefix ../blfx-install
```

On Windows, run this in the "x64 Native Tools Command Prompt" of Visual
Studio. The compression library, zlib-ng, comes with the submodule and is
compiled in, so neither you nor a project that uses this blfx needs anything
else. To build with zlib instead, for example because your program has a
zlib-ng of its own, see
[Compression library](https://github.com/iulianst/blfx#compression-library) in
the README, which also lists
[all options](https://github.com/iulianst/blfx#building).

**Let your project fetch it**, so that it is built together with your code:

```cmake
include(FetchContent)
set(BLFX_USE_VENDORED_ZLIB_NG ON)  # 0.3.0 needs this line, later versions do it by default
FetchContent_Declare(blfx
  GIT_REPOSITORY https://github.com/iulianst/blfx.git
  GIT_TAG v0.3.0
  GIT_SUBMODULES vendors/zlib-ng)
FetchContent_MakeAvailable(blfx)
```

`add_subdirectory(path/to/blfx)` on a checkout with its `vendors/zlib-ng`
submodule works the same way. In both cases blfx's tests and install rules are
off.

### Write and read a file

Two files make the project. `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.21)
project(first LANGUAGES CXX)

find_package(blfx CONFIG REQUIRED)  # or the FetchContent lines above

add_executable(first first.cpp)
target_link_libraries(first PRIVATE blfx::blfx)
```

and `first.cpp`:

```cpp
#include <blfx/blfx.hpp>

#include <cstdint>
#include <cstdio>
#include <exception>

int main() {
  try {
    // Write three CAN messages, one millisecond apart.
    auto out = blfx::writer::create("first.blf").value();
    for (std::uint8_t i = 0; i < 3; ++i) {
      blfx::can_message m;
      m.header.flags = 2;                    // the timestamp is in nanoseconds
      m.header.timestamp = i * 1'000'000u;   // from the start of the measurement
      m.channel = std::uint16_t{1};
      m.flags = std::uint8_t{0};
      m.dlc = std::uint8_t{2};
      m.id = 0x123u;
      m.data.emplace();                      // eight zero bytes
      (*m.data)[0] = std::byte{i};
      out.write(m).value();
    }
    out.close().value();

    // Read them back.
    auto log = blfx::reader::open("first.blf").value();
    while (const auto object = log.next().value()) {
      if (object->type() != static_cast<std::uint32_t>(blfx::object_type::can_message)) {
        continue;
      }
      const auto m = blfx::decode<blfx::can_message>(*object).value();
      std::printf("%.3f s  channel %u  id %x  first byte %u\n",
                  static_cast<double>(m.header.timestamp_ns().value_or(0)) / 1e9,
                  static_cast<unsigned>(m.channel.value_or(0)), static_cast<unsigned>(m.id.value_or(0)),
                  std::to_integer<unsigned>(m.valid_data()[0]));
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}
```

Build it, telling CMake where blfx is, and run it:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/blfx-install
cmake --build build
./build/first
```

It prints:

```text
0.000 s  channel 1  id 123  first byte 0
0.001 s  channel 1  id 123  first byte 1
0.002 s  channel 1  id 123  first byte 2
```

Two things in that program are worth a word. blfx reports errors as a
`result`, and `.value()` turns an error into an exception; the
[C++ guide](guide-cpp.md#errors) shows the other way. And the members of a
struct are `std::optional`, because an object in a file can be too short to
hold them all.

## C

Get the library as for C++. The C interface is part of it, unless it was
built with `BLFX_WITH_C_ABI=OFF`. If you have code written for Vector's
binlog library, read [Moving over from binlog](guide-c.md#moving-over-from-binlog)
next.

`CMakeLists.txt` differs in one point. blfx is C++ inside, so the project
needs both languages and CMake then links your C program with the C++ runtime:

```cmake
cmake_minimum_required(VERSION 3.21)
project(first LANGUAGES C CXX)

find_package(blfx CONFIG REQUIRED)

add_executable(first first.c)
target_link_libraries(first PRIVATE blfx::blfx)
```

`first.c`:

```c
#include <blfx/binlog_compat.h>

#include <stdio.h>
#include <string.h>

int main(void) {
  VBLObjectHeaderBase base;
  VBLCANMessage m;
  BLHANDLE file;
  uint8_t i;
  int ok = 1;

  /* Write three CAN messages, one millisecond apart. */
  file = BLCreateFile("first.blf", GENERIC_WRITE);
  if (file == BLINVALID_HANDLE_VALUE) return 1;
  for (i = 0; i < 3; ++i) {
    memset(&m, 0, sizeof m);
    m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
    m.mHeader.mBase.mHeaderSize = sizeof m.mHeader;
    m.mHeader.mBase.mHeaderVersion = 1;
    m.mHeader.mBase.mObjectSize = sizeof m;
    m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE;
    m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
    m.mHeader.mObjectTimeStamp = i * 1000000u;
    m.mChannel = 1;
    m.mDLC = 2;
    m.mID = 0x123;
    m.mData[0] = i;
    ok = BLWriteObject(file, &m.mHeader.mBase) && ok;
  }
  ok = BLCloseHandle(file) && ok;
  if (!ok) return 1;

  /* Read them back: peek at the next object, then read or skip it. */
  file = BLCreateFile("first.blf", GENERIC_READ);
  if (file == BLINVALID_HANDLE_VALUE) return 1;
  while (BLPeekObject(file, &base)) {
    if (base.mObjectType != BL_OBJ_TYPE_CAN_MESSAGE) {
      BLSkipObject(file, &base);
      continue;
    }
    m.mHeader.mBase = base;
    if (!BLReadObjectSecure(file, &m.mHeader.mBase, sizeof m)) break;
    printf("%.3f s  channel %u  id %x  first byte %u\n", (double)m.mHeader.mObjectTimeStamp / 1e9,
           (unsigned)m.mChannel, (unsigned)m.mID, (unsigned)m.mData[0]);
  }
  BLCloseHandle(file);
  return 0;
}
```

It is built like the C++ program and prints the same three lines.

## Python

The package is not on PyPI. Install it from a checkout, which compiles it, so
the compiler, CMake and Ninja from [What you need](#what-you-need) must be
there:

```sh
git clone https://github.com/iulianst/blfx.git
cd blfx
git submodule update --init vendors/zlib-ng
python -m pip install .
```

`first.py`:

```python
import blfx

with blfx.Writer("first.blf", overwrite=True) as out:
    for i in range(3):
        out.write(blfx.CanMessage(timestamp_ns=i * 1_000_000, channel=1, id=0x123, data=bytes([i, 0])))

with blfx.Reader("first.blf") as log:
    for msg in log:
        print(f"{msg.timestamp_ns / 1e9:.3f} s  channel {msg.channel}  id {msg.id:x}  first byte {msg.data[0]}")
```

`python first.py` prints the same three lines as the C++ program. The package
needs nothing else at run time. NumPy is optional.

## When it does not work

**`Could not find a package configuration file provided by "blfx"`** (CMake).
CMake does not know where blfx is. Pass
`-DCMAKE_PREFIX_PATH=` with the directory that has `lib` and `include` in it,
as an absolute path, and use a fresh build directory.

**`the submodule vendors/zlib-ng is not checked out`** (CMake or pip, building
blfx). Run `git submodule update --init vendors/zlib-ng`. The same about
`vendors/zlib` means that blfx's tests are on: add `-DBLFX_BUILD_TESTS=OFF`.

**`Could NOT find ZLIB`** (CMake, building blfx). This build is set to use an
installed zlib. For zlib-ng instead, add `-DBLFX_USE_VENDORED_ZLIB_NG=ON`.

**`this project already has a target zlib-ng`**, or duplicate symbols from
zlib-ng at link time. Your program has a zlib-ng of its own: build blfx with
zlib, as
[Compression library](https://github.com/iulianst/blfx#compression-library) in
the README says.

**`LNK2038: mismatch detected for '_ITERATOR_DEBUG_LEVEL'`** (Visual Studio).
A Debug program was linked with a Release blfx. MSVC does not allow the mix,
and the release archives hold Release builds. Build your program as `Release`
or `RelWithDebInfo`, or install a Debug build of blfx for it.

**The file is not a BLF file**, or not there:

```text
cannot open the file for reading (Windows error 2)
the file does not start with "LOGG"
```

The end of the first one comes from the operating system and differs on Linux.
Python puts the file's name in front, C++ does not. `BLCreateFile` gives no
text: it returns `BLINVALID_HANDLE_VALUE` for both.

**`FileExistsError`** (Python). `blfx.Writer` does not replace a file unless
you say `overwrite=True`. The C++ and C interfaces do not ask: creating a file
empties one that is already there.

**The program reads fewer objects than you expect**, without an error. In C a
damaged file looks like the end of the file; the C guide shows
[how to tell](guide-c.md#the-end-or-damage). In C++ and Python, damage is
always an error.

## Next

The [examples](https://github.com/iulianst/blfx/tree/main/examples) are small
complete programs, one task each, in all three languages: write a log, read
it, seek to a time, filter a log into a new one, handle a damaged file.
