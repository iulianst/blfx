# Python guide

How to do things with blfx from Python. If you have not installed it yet,
begin with [Getting started](getting-started.md).

```python
import blfx
```

The package has two classes you open files with, `blfx.Reader` and
`blfx.Writer`, and a class for every object type. In the snippets below, `log`
is an open `Reader`. Complete programs are in the
[examples](https://github.com/iulianst/blfx/tree/main/examples).

The package comes with type hints, so your editor can complete names and show
the members of each class. What the members mean is described with the C++
structs in the [API reference](api/index.html): `CanMessage2` in Python is
`can_message2` there.

## Read a log

```python
with blfx.Reader("demo.blf") as log:
    for obj in log:
        print(obj.timestamp_ns, obj.type)
        break
```

The loop gives every object of the file, in file order. Each is of the class
of its type: `blfx.CanMessage2`, `blfx.EthernetFrameEx`, `blfx.AppText` and so
on. A type blfx has no class for comes as a plain `blfx.Object`.

All objects have these:

| Attribute | Content |
|---|---|
| `type` | the type number, as a `blfx.ObjectType` where it has a name |
| `timestamp_ns` | nanoseconds since the start of the measurement, or `None` |
| `channel` | the channel, or `None` |
| `header` | the header's fields |
| `body` | the bytes after the header |
| `anomalies` | what blfx noticed about the object, see [Odd objects](#odd-objects) |

`bytes(obj)` is the whole object and `obj.to_dict()` its members as a `dict`.
A member is `None` when the object in the file is too short to hold it, which
older files have.

You can keep objects as long as you like. Each owns its bytes, also after the
file is closed. They cannot be changed; [`replace()`](#change-an-object) makes
a changed copy.

### Only what you need

Say what you want when you open the file. blfx then leaves the rest out before
it makes a Python object, which is much cheaper than an `if` in the loop:

```python
with blfx.Reader("demo.blf", types=[blfx.CanMessage2, blfx.CanFdMessage64], channels=1) as log:
    for msg in log:
        print(f"{msg.id:x} {msg.data.hex()}")
        break
```

`types` takes classes, `ObjectType` values or numbers. `channels` takes a
number or several. An object whose channel blfx cannot tell is kept, so give
`types` as well if you want frames only.

### CAN frames

A log can hold several generations of CAN objects. To get them all, ask for
`CanMessage`, `CanMessage2`, `CanFdMessage64` and `CanXlChannelFrame`. Type
100, an older CAN FD message, has no class and comes as a plain `Object`.

- `data` of the classic messages is always 8 bytes long. `valid_data` is as
  long as the DLC says.
- Bit 31 of `id` marks an extended (29-bit) identifier. Take the number with
  `msg.id & 0x1FFFFFFF`.

## Many objects at a time

If you want numbers rather than objects, do not loop over objects. Ask for
columns:

```python
import numpy as np

with blfx.Reader("demo.blf", types=blfx.CanMessage2) as log:
    for batch in log.columns():
        frames = batch[blfx.CanMessage2]
        t = np.asarray(frames.timestamp_ns)   # uint64
        ids = np.asarray(frames["id"])        # uint32
        data = np.asarray(frames["data"])     # uint8, one row of 8 bytes per frame
        print(len(frames), t[-1], data[ids == 0x101][:, 0].max())
```

`log.columns()` goes through the file in batches of up to 65536 objects. In a
batch there is a table per class, and in a table a column per member. NumPy
uses the columns' memory without copying it.

Do not expect one batch per file, or full batches. Collect the pieces and join
them after the loop, as in
[columns_numpy.py](https://github.com/iulianst/blfx/blob/main/examples/python/columns_numpy.py).

You do not need NumPy. `to_list()` gives Python values, and `memoryview` takes
a column too:
[columns.py](https://github.com/iulianst/blfx/blob/main/examples/python/columns.py).

Three things to know:

- **`table["name"]` is a member of the class, `table.name` is a fact all
  tables share**: `timestamp_ns`, `channel`, `id`, `flags`, `length`,
  `payload` and a few more. `table.names` lists the members.
- **A missing value is never a 0.** If some object is too short for a member,
  NumPy gets a `BufferError` from that column. Choose a value for the gaps with
  `column.filled(0)`. `column.valid` says which rows are real, and `to_list()`
  has `None` there.
- **Data of any length** is a different kind of column: `payload`, or the
  `data` of a CAN FD message. `to_list()` gives a list of `bytes`. For NumPy it
  has `blob`, all bytes end to end, and `offsets`, where each row begins:

```python
with blfx.Reader("demo.blf", types=blfx.CanFdMessage64) as log:
    for batch in log.columns():
        payload = batch[blfx.CanFdMessage64].payload
        blob = np.asarray(payload.blob)
        offsets = np.asarray(payload.offsets.filled())
        second = blob[offsets[1]:offsets[2]]   # the data of the second frame
        print(second)
```

Between the two there is `log.read()`, which gives a list of up to 4096
objects at a time and an empty list at the end.

The README has the
[full description of batches and tables](https://github.com/iulianst/blfx#many-objects-at-a-time).

## Timestamps

`timestamp_ns` is an `int` and counts from the start of the measurement. blfx
has already converted it from whatever unit the file uses. The start is in
`log.info.measurement_start`. It is a tuple of year, month, day and so on, not
a `datetime`; `start_of()` in
[file_info.py](https://github.com/iulianst/blfx/blob/main/examples/python/file_info.py)
turns it into one. With that:

```python
from datetime import datetime, timedelta

start = datetime(2026, 12, 15, 10, 0)
obj = next(log)
print(start + timedelta(microseconds=obj.timestamp_ns / 1000))
```

A `datetime` has microseconds only. Keep the `int` if you need every
nanosecond.

## Jump to a time

```python
if log.seek_time(5_000_000_000):   # 5 s
    obj = next(log)                # the first object at or after 5 s
log.rewind()                       # back to the start
```

`False` means that no object is that late. The seek looks at all objects,
whatever `types` and `channels` say; the loop after it gives only those you
selected.

A file that was closed properly has an index, which makes the seek quick. The
index assumes a log in ascending order of time. For one that is not, there is
`log.seek_time(ns, exact=True)`, which looks at every object from the start.

To read a window, seek and then stop at the first object past the end:
[seek_time.py](https://github.com/iulianst/blfx/blob/main/examples/python/seek_time.py).

## What the file says about itself

```python
info = log.info
print(info.object_count, info.closed, info.uncompressed_size)
for attribute in log.tail.comment_attributes:
    print(attribute.name, "=", attribute.value)
```

`log.info` is the file header. `closed` is `False` for a log whose program
stopped before finishing it. Comment attributes are named texts for the whole
file. The first `log.tail`, like the first `seek_time()`, looks at the header
of every container in the file, which opening the file leaves out: on a log of
several gigabytes that takes seconds.

Metadata documents have no function of their own in Python. You meet them as
`AppText` objects with `source` 2, in pieces of up to 2048 bytes.

## Write a log

```python
from datetime import datetime

with blfx.Writer("new.blf", measurement_start=datetime.now().astimezone(), overwrite=True) as out:
    out.set_comment_attribute("Location", "Test bench 3")
    out.write(blfx.CanMessage2(timestamp_ns=1_000_000, channel=1, id=0x123, data=bytes([1, 2, 3])))
    out.write(blfx.AppText(timestamp_ns=2_000_000, text=b"engine started"))
```

- `measurement_start` is what timestamp 0 stands for. A time zone in the
  `datetime` is stored too.
- Without `overwrite=True`, a file that is already there is a
  `FileExistsError`.
- `compression_level` goes from 0 (none) to 9; the default is 6, which
  we recommend: level 1 files are 23-44% larger with zlib-ng, which blfx is
  built with by default, than with zlib.
- Objects are written in the order you give them. Write in ascending order of
  time if others are to seek in the file.

Make an object from its class with keywords. What you leave out is 0 or empty.
Lengths follow the data: above, `dlc` becomes 3. Only where the length does
not tell the DLC, as for 13 bytes of CAN FD data, do you have to give `dlc`.
A value that does not fit is refused, never cut:

```python
try:
    blfx.CanMessage2(id=2**40)
except OverflowError as error:
    print(error)   # id must be 0 to 4294967295, not 1099511627776
```

### Finish the file

Use `with`. At its end the last objects, the index and the final header are
written. If an exception leaves the block, the objects written so far are kept,
but the file is not marked as closed, so a reader can tell that it is not
whole.

Without `with`, call `out.close()`. If you forget it, Python warns with a
`ResourceWarning` and the file stays unfinished.

`out.flush()` puts everything so far on the disk, which limits what a crash
can cost. Each flush ends a block of the file, so very frequent ones make it
larger.

## Change an object

```python
msg = next(blfx.Reader("demo.blf", types=blfx.CanMessage2))
moved = msg.replace(channel=9, timestamp_ns=msg.timestamp_ns + 1_000_000)
```

`replace()` gives a copy with these members changed and everything else kept.

Any object can be written to another file, also one of a type without a class.
Copying while choosing is a short loop:

```python
with blfx.Reader("demo.blf", types=blfx.CanMessage2) as log, \
        blfx.Writer("part.blf", like=log.info, overwrite=True) as out:
    for msg in log:
        if msg.id == 0x101:
            out.write(msg)
```

`like=log.info` takes over the start time and the application's numbers.
Comment attributes are not copied; set them again if you want them.

## Damaged files

Damage in the file is a `blfx.BlfError`. The end of the file is the end of the
loop, so a loop that ends without an exception has read everything:

```python
try:
    for obj in log:
        pass
except blfx.BlfError as error:
    print(error.code.name, error.message, error.object_index)
```

By default the reading ends there. With `recover=True` the `Reader` goes on
behind the damage, but a `for` loop cannot, because an exception ends it. Take
the objects one at a time:

```python
with blfx.Reader("demo.blf", recover=True) as log:
    while True:
        try:
            obj = next(log, None)
        except blfx.BlfError as error:
            print("skipped:", error)
            continue
        if obj is None:
            break
```

`log.read()` and `log.columns()` work the same way: you first get what was
read before the damage, and the next call raises the error. `seek_time()` with
`recover=True` passes over damage without telling you.
[damaged_log.py](https://github.com/iulianst/blfx/blob/main/examples/python/damaged_log.py)
breaks a file in two ways and shows what each mode reads.

Other mistakes are ordinary Python exceptions: a `ValueError` for a call on a
closed `Reader` or an object that cannot be written, a `TypeError` for a wrong
type. A missing file is a `BlfError` with the code `IO_ERROR`, not a
`FileNotFoundError`.

### Odd objects

Some files are readable but not quite right. `obj.anomalies` says what blfx
noticed, as `blfx.ObjectFlags`; for most objects it is `NONE`. An object whose
bytes do not fit its type raises a `BlfError` when you ask for one of its
members. Its `header`, `body` and bytes can still be read.

### Limits

`max_object_size` (64 MiB) and `max_container_payload` (16 MiB) bound the
memory a file can make blfx use. Raise them, when you open the file, if you
have larger objects.

## Threads

You can use one `Reader` or `Writer` from several threads. Each object goes to
one of them. But blfx holds Python's global lock while it works, so threads do
not make reading faster. To read several files at the same time, use
processes.

## What only C++ and C can do

Python has no `peek()` or `skip()`; `types` does their work. It cannot read or
write in memory instead of a file, write metadata documents, or skip the wait
for the disk at close. See the [C++ guide](guide-cpp.md) for these.
