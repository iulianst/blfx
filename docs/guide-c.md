# C guide

How to do things with blfx from C. If you have not built a program with it
yet, begin with [Getting started](getting-started.md).

The C interface has the functions, constants and structures of Vector's binlog
library, under the same names, so that code written for it can move over. If
that is what you are here for, read
[Moving over from binlog](#moving-over-from-binlog). If you are starting
fresh, read on from here.

There are two headers:

```c
#include <blfx/binlog_compat.h> /* binlog's functions */
#include <blfx/blfx_ext.h>      /* blfx's own C functions; includes the first */
```

In the snippets below, `file` is an open handle: for reading in the parts
about reading, for writing in the parts about writing. Complete programs are
in the [examples](https://github.com/iulianst/blfx/tree/main/examples).

## The basics

You open a file and get a `BLHANDLE`. Nearly all functions take it, and return
1 when they worked and 0 when they did not. There is no error code and no
message. If you need to know *why* something failed, use the
[C++ interface](guide-cpp.md#errors).

```c
BLHANDLE h = BLCreateFile("demo.blf", GENERIC_READ);
if (h == BLINVALID_HANDLE_VALUE) {
  /* not there, not readable, or not a BLF file */
  return;
}
/* ... */
BLCloseHandle(h);
```

`GENERIC_READ` reads. `GENERIC_WRITE` creates the file, and **empties one that
is already there**. On Linux the header defines these names itself.

On Windows a `char` file name is in the system's ANSI code page. For names
outside it, use `BLCreateFileW` with a `wchar_t` name.

`BLHANDLE` is a macro for `void*`, so declare one handle per line:
`BLHANDLE a, b;` does not do what it looks like.

A handle that was closed, or never existed, is safe to pass: the call returns
0.

## Read a log

Reading goes in two steps. `BLPeekObject` announces the next object and fills
in its 16-byte base header. You then read that object or skip it:

```c
VBLObjectHeaderBase base;
unsigned long frames = 0;
while (BLPeekObject(file, &base)) {
  if (base.mObjectType == BL_OBJ_TYPE_CAN_MESSAGE2) {
    VBLCANMessage2 m;
    m.mHeader.mBase = base; /* says which object you mean */
    if (!BLReadObjectSecure(file, &m.mHeader.mBase, sizeof m)) break;
    ++frames;
  } else {
    if (!BLSkipObject(file, &base)) break;
  }
}
printf("%lu frames\n", frames);
```

The rules:

- After a peek you must read or skip. A second peek before that returns 0.
- Copy the peeked header into your structure before the read. The read
  compares it with the announced object and fails if they differ.
- Give the size of your structure. blfx writes exactly that many bytes. If the
  object is shorter, the rest is zeros, so an older, shorter object reads as
  if its missing members were 0.
- A read that fails leaves the object announced. You can still skip it.
- `BLReadObject`, the read without a size, always returns 0. Use
  `BLReadObjectSecure`.

[read_log.c](https://github.com/iulianst/blfx/blob/main/examples/c/read_log.c)
is a whole program with several types in a `switch`.

### Objects with pointers

Some structures have pointer members: the text in `VBLAppText`, the name and
data of a system variable, the bytes of a long Ethernet frame. blfx allocates
that memory during the read, and you give it back with `BLFreeObject`:

```c
VBLObjectHeaderBase base;
while (BLPeekObject(file, &base)) {
  if (base.mObjectType == BL_OBJ_TYPE_APP_TEXT) {
    VBLAppText t;
    t.mHeader.mBase = base;
    if (!BLReadObjectSecure(file, &t.mHeader.mBase, sizeof t)) break;
    printf("%.*s\n", (int)t.mTextLength, t.mText);
    BLFreeObject(file, &t.mHeader.mBase);
  } else if (!BLSkipObject(file, &base)) {
    break;
  }
}
```

Free each read once, and before you use the structure for the next read. The
memory belongs to the handle, so closing the handle frees it too: copy what
you want to keep. For a structure without pointers `BLFreeObject` does
nothing and returns 1, so you may call it always.

### Types without a structure

For a type that has no structure, read into your own buffer of
`base.mObjectSize` bytes. Begin the buffer with the peeked header, as with a
structure. The size comes from the file, so check it before you allocate; blfx
never announces an object above 64 MiB.

```c
VBLObjectHeaderBase base;
while (BLPeekObject(file, &base)) {
  if (base.mObjectType == 200) {
    unsigned char* bytes = (unsigned char*)malloc(base.mObjectSize);
    if (bytes == NULL) break;
    memcpy(bytes, &base, sizeof base);
    if (BLReadObjectSecure(file, (VBLObjectHeaderBase*)bytes, base.mObjectSize)) {
      printf("type 200, %u bytes\n", (unsigned)base.mObjectSize);
    }
    free(bytes);
  } else if (!BLSkipObject(file, &base)) {
    break;
  }
}
```

### The end or damage

`BLPeekObject` returns 0 at the end of the file, and also where the file is
damaged. To tell them apart, compare two counts when you are done:

```c
VBLFileStatistics s;
memset(&s, 0, sizeof s);
s.mStatisticsSize = sizeof s;
if (BLGetFileStatistics(file, &s) && s.mObjectsRead < s.mObjectCount) {
  printf("read %u of %u objects\n", (unsigned)s.mObjectsRead, (unsigned)s.mObjectCount);
}
```

`mObjectsRead` counts the objects you read or skipped, `mObjectCount` is what
the file's writer noted at the end. A file that was never finished has 0
there, so the check says nothing about it. After a seek it does not work
either, because the seek passes over objects without counting them.

The C interface always stops at the first damage. To read on behind it, use
C++ or Python.

## CAN frames

Look for several types: `BL_OBJ_TYPE_CAN_MESSAGE` (`VBLCANMessage`),
`BL_OBJ_TYPE_CAN_MESSAGE2` (`VBLCANMessage2`), `BL_OBJ_TYPE_CAN_FD_MESSAGE`
(`VBLCANFDMessage`) and `BL_OBJ_TYPE_CAN_FD_MESSAGE_64`
(`VBLCANFDMessage64`).

- Bit 31 of `mID` marks an extended (29-bit) identifier. Mask it off before
  you compare.
- `mDLC` and `mValidDataBytes` come from the file. Limit them to the size of
  `mData` before you use them as a length.
- `CAN_MSG_DIR(f)` and `CAN_MSG_RTR(f)` take the direction and the
  remote-frame bit out of `mFlags` of the two classic types.
- For the extra bit timing of a `VBLCANFDMessage64`, test
  `BLHasExtFrameData(&m)` first and then use `BLExtFrameDataPtr(&m)`.

## Timestamps

A timestamp counts from the start of the measurement, in nanoseconds or in
units of 10 microseconds, as `mObjectFlags` says. `BLPeekTimestamp` does the
conversion and always gives nanoseconds. Call it between the peek and the
read:

```c
VBLObjectHeaderBase base;
uint64_t ns;
if (BLPeekObject(file, &base) && BLPeekTimestamp(file, &base, &ns)) {
  printf("%.6f s\n", (double)ns / 1e9);
}
```

It returns 0, and leaves `ns` alone, for an object that has no timestamp.

The start is in the [file's statistics](#what-the-file-says-about-itself).

## Jump to a time

```c
if (BLSeekTime(file, 5000000000u, NULL, NULL, 0)) {
  /* the next peek gives the first object at or after 5 s */
}
```

0 means that no object is that late. The three last arguments are for a
progress callback, a value passed to it and the shortest time between two
calls in milliseconds. The callback returns 0 to go on and anything else to
cancel. It must not use the handle that is seeking. In
[seek_time.c](https://github.com/iulianst/blfx/blob/main/examples/c/seek_time.c)
there is one.

There is no rewind. Seek to 0, or open the file again.

## What the file says about itself

```c
VBLFileStatisticsEx s;
memset(&s, 0, sizeof s);
s.mStatisticsSize = sizeof s; /* how much blfx may fill in: do not forget it */
if (BLGetFileStatisticsEx(file, &s)) {
  printf("%u objects, started %u-%02u-%02u\n", (unsigned)s.mObjectCount, s.mMeasurementStartTime.wYear,
         s.mMeasurementStartTime.wMonth, s.mMeasurementStartTime.wDay);
}
```

Comment attributes are named texts for the whole file.
`BLGetNumCommentAttributes` counts them, `BLGetCommentAttributeName` gives the
name at an index and `BLGetCommentAttributeString` the value for a name. The
two getters work in two steps: call them with a null buffer to learn the size
**in bytes** (this call returns 0), then again with a buffer of that size.

Metadata documents are longer texts, usually XML. `BLEnumMetadata` calls your
function once per document. Your function returns 1 to go on and 0 to stop,
which is the other way round than in the seek's callback.

[file_info.c](https://github.com/iulianst/blfx/blob/main/examples/c/file_info.c)
does all of this.

## Write a log

You fill in a structure, its header included, and hand it over:

```c
VBLCANMessage2 m;
memset(&m, 0, sizeof m);
m.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
m.mHeader.mBase.mHeaderSize = sizeof m.mHeader;
m.mHeader.mBase.mHeaderVersion = 1;
m.mHeader.mBase.mObjectSize = sizeof m;
m.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE2;
m.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS; /* nanoseconds */
m.mHeader.mObjectTimeStamp = 1000000;               /* 1 ms after the start */
m.mChannel = 1;
m.mDLC = 8;
m.mID = 0x123;
if (!BLWriteObject(file, &m.mHeader.mBase)) {
  printf("not written\n");
}
```

- Clear the structure first, so that no old memory gets into the file.
- `mObjectSize` is the size of the object. blfx reads that many bytes from
  your address, so it must not be larger than what is there. For a structure
  with pointers, blfx works the size out from the members; any value from 16
  up will do.
- For a text or data behind a pointer, set the pointer and its length member,
  such as `mText` and `mTextLength`. The memory stays yours.
- Objects are written in the order you give them. Write in ascending order of
  time if others are to seek in the file.

The remaining calls work at any time between creating and closing the file:

```c
SYSTEMTIME start = {2026, 12, 2, 15, 10, 0, 0, 0}; /* year, month, weekday, day, h, m, s, ms */
BLSetApplication(file, BL_APPID_UNKNOWN, 1, 0, 0);
BLSetWriteOptions(file, 6, 0); /* compression level 0 to 9; the last argument is ignored */
BLSetMeasurementStartTime2(file, &start, 0, 1, 60, 0); /* UTC+1, no daylight saving */
BLSetCommentAttributeString(file, L"Location", L"Test bench 3");
BLWriteMetadata(file, "<session>demo</session>", 23, 1);
```

Use compression level 6 unless you measured another: with zlib-ng, which blfx
is built with by default, level 1 gives files 23-44% larger than zlib's level 1.

`BLSetMeasurementStartTime` sets the start without a time zone. A metadata
document is stored as text objects among the others, so a program that reads
the file object by object meets it as a `VBLAppText` of source 2.

### Finish the file

`BLCloseHandle` writes the last objects, the index and the final header, and
waits until the file is on the disk. **Check what it returns**: a full disk
often shows only here.

```c
if (!BLCloseHandle(file)) {
  printf("the file is not complete\n");
}
```

If your program dies first, the file still opens and holds the objects of
every finished block. `BLFlushFileBuffers(file, BL_FLUSH_STREAM |
BL_FLUSH_FILE)` ends the block and puts everything so far on the disk. Very
frequent calls make the file larger.

Not waiting for the disk at close is blfx's own addition, in
`blfx/blfx_ext.h`:

```c
blfx_set_sync_on_close(file, 0);
```

After an I/O error every later write on the handle returns 0.

## Copy and filter

Read with one handle and write with another. A structure that you read can be
passed to `BLWriteObject` as it is, changed or not. Take the start time over
yourself, or the timestamps lose their meaning.
[filter_log.c](https://github.com/iulianst/blfx/blob/main/examples/c/filter_log.c)
shows both.

## Threads

You may use one handle from several threads: blfx lets one call at a time
through. But a peek and the read after it are two calls, so if two threads
read from one handle, put your own lock around the pair. Different handles are
independent.

After a `fork()`, the child must not use handles it inherited.

## Moving over from binlog

For most programs:

1. Replace the include of binlog's header with
   `#include <blfx/binlog_compat.h>`.
2. Link `blfx::blfx` instead of the binlog library. In a C project, enable
   both languages: `project(name LANGUAGES C CXX)`.
3. Rebuild everything that includes the header. blfx is not a replacement for
   the binary library: programs have to be compiled against its header.

Names, constants, structures and their layouts are the same. These are the
places to check:

- **`BLReadObject` always returns 0.** Change it to `BLReadObjectSecure` with
  the size of the structure.
- **Structures of undocumented object types are missing**, for example of
  serial, K-Line and J1708 objects. The constants exist, and such objects can
  be read and written [as bytes](#types-without-a-structure).
- **Logging providers are not supported.** A create call with a non-empty
  provider string fails, and callback objects given to the `Ex2` functions are
  never called.
- **Text of type 118 on Linux** is `wchar_t`, 4 bytes wide, in blfx's header.
- **The return value of the attribute getters with a null buffer** is 0, with
  the size filled in.

On files that are damaged or were not closed, blfx reads more than binlog did:
every complete object up to the damage. On misuse it returns 0 and stays
usable. The README lists every
[difference from binlog](https://github.com/iulianst/blfx#differences-from-binlog)
and has further [notes on the C interface](https://github.com/iulianst/blfx#c-interface-notes-1).
