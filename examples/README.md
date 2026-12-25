# Examples

Small complete programs, one task each, in C++, C and Python. The
[guides](../docs/getting-started.md) explain what they do. No example file is
stored here: `write_log` makes one, and the others read it.

| Task | C++ | C | Python |
|---|---|---|---|
| Write a log | [write_log.cpp](cpp/write_log.cpp) | [write_log.c](c/write_log.c) | [write_log.py](python/write_log.py) |
| Read it, each object as its type | [read_log.cpp](cpp/read_log.cpp) | [read_log.c](c/read_log.c) | [read_log.py](python/read_log.py) |
| Count the objects of each type | [list_types.cpp](cpp/list_types.cpp) | | |
| Show the start time, attributes and metadata | [file_info.cpp](cpp/file_info.cpp) | [file_info.c](c/file_info.c) | [file_info.py](python/file_info.py) |
| Read a time window | [seek_time.cpp](cpp/seek_time.cpp) | [seek_time.c](c/seek_time.c) | [seek_time.py](python/seek_time.py) |
| Copy one channel into a new file | [filter_log.cpp](cpp/filter_log.cpp) | [filter_log.c](c/filter_log.c) | [filter_log.py](python/filter_log.py) |
| Read a damaged file | [damaged_log.cpp](cpp/damaged_log.cpp) | | [damaged_log.py](python/damaged_log.py) |
| Many objects as columns | | | [columns.py](python/columns.py), [columns_numpy.py](python/columns_numpy.py) |

## Build and run

The C++ and C programs are built against an installed blfx, a release archive
or your own build
([Getting started](../docs/getting-started.md#get-the-library) says how to get
one):

```sh
cmake -S examples -B build-examples -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/blfx
cmake --build build-examples
```

The C programs get the prefix `c_`. The Python ones need the `blfx` package,
and `columns_numpy.py` needs NumPy.

Each program replaces the file it writes. The output below is that of the
programs run in the order shown. The sizes in bytes, and with them the numbers
of the damaged file, depend on the compression library; this blfx was built
with zlib-ng.

## C++

```text
$ write_log demo.blf
demo.blf: 10013 objects, 66838 bytes

$ read_log demo.blf
0.000000 text   "<session>demo</session>"
0.000000 text   "engine started"
0.001000 CAN    channel 1 id 100 data 00000000
0.001500 CAN FD channel 1 id 200 data 000000000000000000000000
0.002000 CAN    channel 2 id 101 data 01000000
0.003000 CAN    channel 1 id 102 data 02000000
10.001000 type 200, body 00000000
10000 CAN, 10 CAN FD, 2 texts, 1 others

$ list_types demo.blf
  65 VBLAppText               2
  86 VBLCANMessage2           10000
 101 VBLCANFDMessage64        10
 200                          1

$ file_info demo.blf
closed        yes
objects       10013 (as the writer counted them)
size          66838 bytes, 562446 uncompressed
start         2026-12-15 10:00:00.000
last object   2026-12-15 10:00:10.001
time zone     UTC+60 minutes
attribute     Location = Test bench 3
metadata      type 1: <session>demo</session>

$ seek_time demo.blf 5 5.1
seek index in the file: yes
101 objects, first 5.000000 s, last 5.099000 s

$ filter_log demo.blf part.blf 1
read 10013 objects, wrote 5010

$ damaged_log demo.blf
cut off at 60%, strict mode
  error after 4672 objects: container of 15424 bytes is cut by the data end
    (code data ends early, file offset 31110, object 4672)
  4672 objects read
16 bytes overwritten, strict mode
  error after 4672 objects: container at 0x7986: its zlib stream is damaged
    (code corrupt log container, file offset 31110, object 4672)
  4672 objects read
16 bytes overwritten, recover mode
  error after 4672 objects: container at 0x7986: its zlib stream is damaged
    (code corrupt log container, file offset 31110, object 4672)
  7674 objects read
```

The first text is the metadata document: it is stored as a text object among
the others. In the damaged file, recover mode loses the objects of the one
broken block and reads the rest.

## C

```text
$ c_write_log demo.blf
wrote demo.blf

$ c_read_log demo.blf
0.000000 text   "<session>demo</session>"
0.000000 text   "engine started"
0.001000 CAN    channel 1 id 100 data 00000000
0.001500 CAN FD channel 1 id 200 data 000000000000000000000000
0.002000 CAN    channel 2 id 101 data 01000000
0.003000 CAN    channel 1 id 102 data 02000000
10.001000 type 200, 36 bytes
10000 CAN, 10 CAN FD, 2 texts, 1 others

$ c_file_info demo.blf
objects      10013
size         66838 bytes, 562446 uncompressed
start        2026-12-15 10:00:00.000
last object  2026-12-15 10:00:10.001
time zone    UTC+60 minutes
attribute    Location = Test bench 3
metadata     type 1: <session>demo</session>

$ c_seek_time demo.blf 5 5.1
101 objects, first 5.000000 s, last 5.099000 s
progress was reported: yes

$ c_filter_log demo.blf part.blf 1
wrote 5000 CAN messages
```

## Python

`python python/write_log.py demo.blf`, and so on. Python cannot write a
metadata document, so this file has one object less.

```text
$ python write_log.py demo.blf
demo.blf: 10012 objects, 66770 bytes

$ python read_log.py demo.blf
0.000000 text   'engine started'
0.001000 CAN    channel 1 id 100 data 00000000
0.001500 CAN FD channel 1 id 200 data 000000000000000000000000
0.002000 CAN    channel 2 id 101 data 01000000
0.003000 CAN    channel 1 id 102 data 02000000
10.001000 type 200, body 00000000
  65 APP_TEXT             1
  86 CAN_MESSAGE2         10000
 101 CAN_FD_MESSAGE64     10
 200 (no name)            1

$ python file_info.py demo.blf
closed       True
objects      10012 (as the writer counted them)
size         66770 bytes, 562356 uncompressed
start        2026-12-15 10:00:00+01:00
closing tail VALID
attribute    Location = Test bench 3

$ python seek_time.py demo.blf 5 5.1
seek index in the file: True
50 frames on channel 2, first 5.000000 s, last 5.098000 s

$ python filter_log.py demo.blf part.blf 1
wrote 5010 frames

$ python damaged_log.py demo.blf
cut off at 60%, recover=False
  after 4673 objects: TRUNCATED: container of 15431 bytes is cut by the data end [TRUNCATED, file offset 31066, object 4673]
  4673 objects read
16 bytes overwritten, recover=False
  after 4673 objects: CORRUPT_CONTAINER: container at 0x795a: its zlib stream is damaged [CORRUPT_CONTAINER, file offset 31066, object 4673]
  4673 objects read
16 bytes overwritten, recover=True
  after 4673 objects: CORRUPT_CONTAINER: container at 0x795a: its zlib stream is damaged [CORRUPT_CONTAINER, file offset 31066, object 4673]
  7675 objects read

$ python columns.py demo.blf
id 100: 2500 frames
id 101: 2500 frames
id 102: 2500 frames
id 103: 2500 frames
CAN FD: 120 data bytes

$ python columns_numpy.py demo.blf
2500 values, dtypes uint64 and uint32
times (ms): [2.0, 6.0, 10.0, 14.0]
counter:    [1, 5, 9, 13]
```
