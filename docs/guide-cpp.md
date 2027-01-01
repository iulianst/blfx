# C++ guide

How to do things with blfx from C++. If you have not built a program with it
yet, begin with [Getting started](getting-started.md). The exact rules of each
function are in the [API reference](api/index.html).

Everything is in the namespace `blfx`, behind one header:

```cpp
#include <blfx/blfx.hpp>
```

The snippets below leave out `main()`. In them, `log` is an open
`blfx::reader` and `out` an open `blfx::writer`. Complete programs are in the
[examples](https://github.com/iulianst/blfx/tree/main/examples).

## Errors

Nearly every call returns a `blfx::result<T>`: either the value or a
`blfx::error`. You can look at it:

```cpp
auto opened = blfx::reader::open("missing.blf");
if (!opened) {
  const blfx::error& e = opened.error();
  std::printf("%s\n", e.message.c_str());  // what happened; it does not name the file
  if (e.code == blfx::errc::not_blf) {
    // the file is there, but is not a BLF file
  }
}
```

or let it throw. `value()` gives the value, or throws an exception derived
from `std::exception`:

```cpp
try {
  auto log = blfx::reader::open("missing.blf").value();
} catch (const std::exception& e) {
  std::printf("%s\n", e.what());
}
```

That exception is `blfx::exception`, whose `err()` is the `blfx::error`. If
blfx was built with `BLFX_CXX_STANDARD=23`, `result` is `std::expected` and
the exception is `std::bad_expected_access<blfx::error>`.

An `error` has a `code`, a `message`, and where it is about a place in a
file, a `file_offset`, a `stream_offset` and an `object_index`. The offsets
and the index count from the start, except when `index_relative` is true: after
a seek they count from the place the seek started at.

A result you ignore is an error you do not hear about. That matters most for
`write()` and `close()`.

Two kinds of exception come through blfx unchanged: `std::bad_alloc`, and
whatever your own source or sink throws.

## Read a log

```cpp
auto log = blfx::reader::open("demo.blf").value();
unsigned long count = 0;
while (const auto object = log.next().value()) {
  ++count;  // *object is a blfx::object_view
}
std::printf("%lu objects\n", count);
```

`next()` gives a `result` holding an `optional`. An empty optional is the end
of the file. Damage is an error, never the end.

An `object_view` shows one object where it lies in the reader's memory:

| Call | Gives |
|---|---|
| `type()` | the type number |
| `header()` | the decoded header: flags, timestamp, sizes |
| `body()` | the bytes after the header |
| `bytes()` | the whole object |
| `anomalies()` | what blfx noticed about it, see [Odd objects](#odd-objects) |

### Look before you read

`peek()` gives the header of the next object without moving on, and `skip()`
passes over it. If you want only a few types, this is the way to find them:

```cpp
while (const auto header = log.peek().value()) {
  if (header->object_type_raw != static_cast<std::uint32_t>(blfx::object_type::can_message2)) {
    log.skip().value();
    continue;
  }
  const auto object = log.next().value();
  // ...
}
```

`blfx::name()` turns a type into text, `"VBLCANMessage2"` for this one, and
gives an empty text for a type it does not know.
[list_types.cpp](https://github.com/iulianst/blfx/blob/main/examples/cpp/list_types.cpp)
counts a file's objects by type like this.

## Typed objects

blfx has a struct for every object type in Vector's published documents.
There are two ways to get one.

**`decode<T>()`** when you know the type:

```cpp
while (const auto object = log.next().value()) {
  if (object->type() != static_cast<std::uint32_t>(blfx::object_type::can_message2)) {
    continue;
  }
  auto m = blfx::decode<blfx::can_message2>(*object);
  if (!m) {
    continue;  // the bytes do not fit the type
  }
  const auto data = m.value().valid_data();  // as many bytes as the DLC says
  // ...
}
```

**`visit()`** when you handle several types. It decodes the object and calls
your function with the struct. Here that is a class with an overload per type
(outside of any function, because of the template in it), and then the loop:

```cpp
struct counter {
  unsigned long can = 0, texts = 0, others = 0;
  void operator()(const blfx::can_message2&) { ++can; }
  void operator()(const blfx::app_text&) { ++texts; }
  void operator()(const blfx::object_view&) { ++others; }  // no struct, or it does not decode
  void operator()(const auto&) { ++others; }               // every other struct
};
```

```cpp
counter c;
while (const auto object = log.next().value()) {
  blfx::visit(*object, c);
}
```

All overloads must return the same type. The overload for `object_view` is
needed: objects of a type without a struct arrive there, and so do objects
whose bytes do not decode. The second kind carries the flag
`object_flags::typed_decode_failed`.
[read_log.cpp](https://github.com/iulianst/blfx/blob/main/examples/cpp/read_log.cpp)
is a whole program around `visit()`, with lambdas.

### Members may be missing

Older files hold shorter versions of some objects. A member the object is too
short for is an empty `std::optional`, so that you can tell "0" from "not in
the file". Use `value_or()` when you do not care.

### Which CAN structs are there

A CAN log can hold several generations of messages. Look at least for these:

| Type | Object | Struct |
|---|---|---|
| 1 | CAN message | `can_message` |
| 86 | CAN message | `can_message2` |
| 100 | CAN FD message | none, it arrives as an `object_view` |
| 101 | CAN FD message | `can_fd_message64` |
| 139 | CAN XL, CAN FD or CAN frame | `can_xl_channel_frame` |

In an identifier, bit 31 marks an extended (29-bit) one. blfx hands it to you
as the file has it, so mask it off before you compare:
`id & 0x1FFFFFFF`.

A few structs stand for more than one type number, such as
`environment_variable` for 6 to 9. Their member `kind` says which.

### Text

`app_text` and most other texts are bytes as the file has them, in no stated
encoding. Wide texts are a `blfx::wide_text`, with `to_utf8()` and
`to_utf16()`.

## Timestamps

A timestamp counts from the start of the measurement. The file stores it in
nanoseconds or in units of 10 microseconds, and a bit in the header's flags
says which. Do not look at the raw `timestamp`. Ask for nanoseconds:

```cpp
const auto object = log.next().value();
if (const std::optional<std::uint64_t> ns = object->header().timestamp_ns()) {
  std::printf("%.6f s\n", static_cast<double>(*ns) / 1e9);
}
```

It is empty for an object without a timestamp, which are those shorter than
32 bytes.

The start itself is in `log.info().measurement_start`, as a date and time
without a zone. If the file states a zone, `log.info().time_zone` has it.

## How long things live

This is the rule to remember: **an `object_view` is good until you use the
reader again.** The next `next()`, `peek()`, `skip()`, `seek_time()` or
`rewind()` may reuse the memory, and so do moving and destroying the reader.

The same holds for what you take out of a view. A decoded struct holds copies
of its numbers and of fixed arrays, but members of any length are
`std::span`s into the object: the `data` of `can_fd_message64`, the `text` of
`app_text`, the `name` of `system_variable`, and `trailing` in every struct.

To keep an object, copy it into a `blfx::object`:

```cpp
std::vector<blfx::object> kept;
while (const auto view = log.next().value()) {
  if (view->type() == static_cast<std::uint32_t>(blfx::object_type::can_fd_message64)) {
    kept.emplace_back(*view);
  }
}
for (const blfx::object& object : kept) {
  const auto m = blfx::decode<blfx::can_fd_message64>(object.view()).value();
  // m.data points into `object`, which we own
}
```

A build of blfx with `BLFX_DEBUG_VIEWS=ON` checks this and stops the program
with "blfx: stale object_view" when a view is used too late. It is on in
builds with a sanitizer.

`valid_data()` returns a span into the struct itself, so the struct must stay
alive. The compiler refuses the call on a temporary.

## Jump to a time

```cpp
if (log.seek_time(5'000'000'000).value()) {  // 5 s
  const auto object = log.next().value();    // the first object at or after 5 s
}
```

`false` means that no object is that late. `rewind()` goes back to the first
object.

A file that was closed properly has an index at its end, and the seek uses it
to start near the target. Without an index it reads from the beginning, and
finds the same object. `log.tail().index_decoded()` says whether there is one.

The index assumes a log in ascending order of time. If yours is not, or if you
do not trust the file, ask for the slow and exact way:
`log.seek_time(ns, {.exact = true})`.

To read a window, seek to its start and stop at the first timestamp past its
end:
[seek_time.cpp](https://github.com/iulianst/blfx/blob/main/examples/cpp/seek_time.cpp).

## What the file says about itself

`log.info()` is the file header, decoded: `object_count`,
`measurement_start`, `last_object_time`, `uncompressed_size`, the application
that wrote it. The counts are what the writer claimed. Two members are blfx's
own: `actual_file_size`, and `closed`, which is false for a log whose program
stopped before finishing it. `objects_read` counts what you have read so far.

Comment attributes are named texts for the whole file:

```cpp
for (const blfx::comment_attribute& a : log.tail().comment_attributes()) {
  std::printf("%s = %s\n", a.name_utf8().c_str(), a.value_utf8().c_str());
}
```

The first `tail()` of a reader, like the first `seek_time()`, looks at the
header of every container in the file, which opening the file leaves out: on a
log of several gigabytes that takes seconds. `log.check_tail()` does the same
and returns an error if the file could not be read.

Metadata documents are longer texts, usually XML. They are read with a
function of their own, which opens the file itself and does not touch your
reader:

```cpp
blfx::for_each_metadata("demo.blf", [](const blfx::metadata_document& d) {
  std::printf("type %u, %zu bytes\n", static_cast<unsigned>(d.type), d.data.size());
  return true;  // false stops
}).value();
```

`d.data` is valid only inside the function.

## Write a log

```cpp
blfx::writer_options options;
options.measurement_start = blfx::system_time{2026, 12, 2, 15, 10, 0, 0, 0};  // year, month, weekday, day, h, m, s, ms
options.time_zone = blfx::time_zone_info{60, false};                          // UTC+1, no daylight saving

auto out = blfx::writer::create("new.blf", options).value();  // empties a file that is there

blfx::can_message2 m;
m.header.flags = 2;              // nanoseconds
m.header.timestamp = 1'000'000;  // 1 ms after the start
m.channel = std::uint16_t{1};
m.flags = blfx::can_flags(0, false);
m.dlc = std::uint8_t{8};
m.id = 0x123u;
m.data.emplace();
m.frame_length = 0u;
m.bit_count = std::uint8_t{0};
m.reserved1 = std::uint8_t{0};
m.reserved2 = std::uint16_t{0};
out.write(m).value();

out.close().value();
```

What to know about filling a struct:

- **Set `header.flags`.** 2 means nanoseconds, 1 means units of 10
  microseconds. With 0 the number is still read as nanoseconds, but the file
  header's time of the last object does not count it.
- **You need not set sizes, the signature or the type.** blfx fills them in.
- **Set all members, at least to 0.** An empty optional means "the object
  ends here", so a struct is written up to its last member that is set.
- **Lengths of data given as a span follow the span**, for example
  `valid_data_bytes` in `can_fd_message64` and `text_length` in `app_text`.
  The DLC does not follow: it is yours to set.

Objects are written in the order you give them. blfx does not sort, so write
in ascending order of time if others are to seek in the file.

An object that came from a file is written back byte for byte with
`out.write(view)`. That works for every type, known to blfx or not. For an
object you have as bytes, use `blfx::object_view::from_bytes()`.

### Finish the file

`close()` writes the last objects, the index and the final header, and waits
until the file is on the disk. **Call it and check it.** The destructor closes
too, but has no way to tell you that the disk was full.

Closing without waiting for the disk is `out.set_sync_on_close(false)`, any
time before `close()`.

If your program dies before `close()`, the file still opens. It holds the
objects of every finished block (about 128 KiB of objects before compression),
and `info().closed` is false. To limit what a crash can cost, call
`out.flush(blfx::flush_mode::both)` now and then. Each flush ends a block, so
very frequent ones make the file larger.

After an I/O error the writer has failed for good: every later call returns
the error. An object it merely refuses leaves it usable. `write()` refuses:

- a log container (type 10), unless `allow_container_objects` is set;
- a timestamp of 2^63 ns or more;
- an object above 64 MiB, or one whose own size field is wrong.

### Compression

`options.compression_level` goes from 0 (store) to 9; the default is 6.
`out.set_compression_level()` changes it for what follows. Level 6 is also the
one we recommend: with zlib-ng, which blfx is built with by default, level 1
writes clearly larger files. The README compares the
[compression libraries](https://github.com/iulianst/blfx#compression-library).

### Attributes, metadata, application

```cpp
out.set_comment_attribute(u"Location", u"Test bench 3").value();
out.write_metadata("<session>demo</session>", blfx::metadata_type::general).value();
out.set_application(4, 1, 0, 0).value();  // id, major, minor, build
```

These can be called at any time before `close()`. An attribute set twice keeps
the second value. A metadata document is stored as `app_text` objects of
source 2 among the others, so you will meet it when you read the file object
by object.

## Copy and filter

`blfx::copy(log, out)` copies all objects from where the reader is. To choose
or change objects, write the loop yourself:

```cpp
while (const auto object = log.next().value()) {
  if (object->type() == static_cast<std::uint32_t>(blfx::object_type::can_message2)) {
    auto m = blfx::decode<blfx::can_message2>(*object).value();
    m.channel = std::uint16_t{9};
    out.write(m).value();
  } else {
    out.write(*object).value();
  }
}
```

Neither way takes over the file header or the comment attributes. Pass the
start time on, or the timestamps lose their meaning:
[filter_log.cpp](https://github.com/iulianst/blfx/blob/main/examples/cpp/filter_log.cpp)
shows how.

## Damaged files

By default the reader is *strict*: it returns the first damage as an error and
is then at its end. Everything before the damage has been read.

In *recover* mode it reports each damage once and goes on behind it:

```cpp
blfx::reader_options options;
options.recovery = blfx::recovery_mode::recover;
auto log = blfx::reader::open("demo.blf", options).value();
unsigned long objects = 0;
for (;;) {
  auto next = log.next();
  if (!next) {
    std::printf("skipped: %s\n", next.error().message.c_str());
    continue;
  }
  if (!next.value()) {
    break;
  }
  ++objects;
}
```

The loop always ends. After an I/O error, or when the file simply stops, the
next call says "end". It is safe in strict mode as well.

A file that was cut off, for example by a crash or a full disk, gives
`errc::truncated`. One with overwritten bytes gives `errc::corrupt_container`
or `errc::corrupt_object`. `seek_time()` in recover mode passes over damage
without telling you.
[damaged_log.cpp](https://github.com/iulianst/blfx/blob/main/examples/cpp/damaged_log.cpp)
breaks a file both ways and shows what each mode reads.

### Odd objects

Some files are readable but not quite right: a DLC above 8, padding that is
not there. blfx reads such objects and flags them. The flags are in
`view.anomalies()`, and what the typed decode finds in the struct's
`anomalies`:

```cpp
const auto object = log.next().value();
if (has(object->anomalies(), blfx::object_flags::header_mismatch)) {
  // ...
}
```

You can ignore them all and still read the file.

### Limits

`reader_options::max_object_size` (64 MiB) and `max_container_payload`
(16 MiB) bound what a file can make blfx allocate. A file that asks for more
gives an error. Raise them if you have larger objects.

## Read and write memory

A reader can take its bytes from memory, and a writer can write there:

```cpp
auto sink = std::make_unique<blfx::memory_sink>();
const blfx::memory_sink* memory = sink.get();
auto out = blfx::writer::create(std::move(sink)).value();
// ... out.write(...)
out.close().value();
std::vector<std::byte> file = memory->bytes();  // while `out` lives: it owns the sink

auto log = blfx::reader::open(blfx::make_memory_source(std::move(file))).value();
```

For anything else, such as a network store, derive from `blfx::byte_source`
or `blfx::byte_sink`. The README has the
[rules for them](https://github.com/iulianst/blfx#c-interface-notes): they
may throw, except from `size()`, and a sink must not call its own writer.

Paths are `std::filesystem::path`. Only regular files are accepted, no pipes.

## Threads

Different readers and writers are independent: use one per thread without a
thought. One reader or one writer must not be used by two threads at the same
time, unless you lock around it. Only calls to `const` functions, such as
`info()`, may overlap each other.
