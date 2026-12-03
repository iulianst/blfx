# blfx format notes

These notes record every fact about the BLF format that blfx relies on and
that Vector's published BLF format documents do not state. Each fact is
written in blfx's own words, together with the experiment that established
it. Facts are numbered by section so that the code can cite them as
`format-notes §n`; the section numbers are fixed and never renumbered.
Sections that are not yet written name the part of the work that fills them.

Facts that the published documents do state are not repeated here: the code
cites those documents directly, by document and section.

## 1. Method, roles and evidence classes

blfx is a clean-room implementation. It knows the BLF format from two
sources only.

**Vector's published format documents.** The "BLF Logging Format" documents
for CAN and general objects, Ethernet, FlexRay, LIN, MOST and TPDiag describe
each object's header and fields: names, types, units, flag bits and enum
values. blfx implements those descriptions and cites the document and section
for each layout. The documents are Vector's and are not part of this
repository.

**Black-box observation.** For what the documents leave out (the header at
the start of a file, the containers objects are packed into and their
compression, padding, the numeric code of each object type, and the in-memory
form of the binlog-compatible C interface), facts were established by
observing behaviour from the outside:

- A small program, kept outside this repository, called a licensed copy of
  Vector's binlog library only through its documented public API. It wrote
  files with known contents (for example one object of each documented type,
  different compression levels, different start times and object counts) and
  read files back.
- The resulting files were inspected byte by byte, and each layout was
  inferred by comparing files that differ in one known input. Files damaged
  on purpose (truncated, corrupted, carrying unknown object types) showed how
  the library behaves on bad input.
- The structure, never the contents, of real measurement logs was used to
  confirm findings.
- For the C interface, the program measured the sizes, member offsets and
  alignment of the library's in-memory structures, the results of its helper
  macros on test inputs, and the shape of its callback interface. Only
  identifiers and measured numbers were taken over.

What is never used: disassembly or decompilation of the library, the text,
comments or macro bodies of Vector's header files, real log contents, and any
open-source BLF implementation or its documentation.

**Roles.** The work is split between two roles. The *observer* runs the
experiments and hands over facts only: offsets, sizes, values and behaviours,
in its own words. The *implementers* and *reviewers* write and check blfx from
those facts and the published documents alone; they never see Vector's
headers or the observer's program. Every entry below names the experiment
behind its fact, using synthetic values only.

**Evidence classes of object-type numbers.** Each object-type number recorded
in §10 carries one or more of these classes, saying how the number was
established:

- **W**: when writing, the library changed or refused the object in a way
  that depends on its type (it recomputed the object size, removed or zeroed
  pointer members, or checked the size). This shows the library ties this
  number to this object's layout.
- **R**: when reading, the library rebuilt the object's pointer members,
  handing back its own memory holding exactly the variable parts that were
  written. This also shows the library ties the number to the layout.
- **L**: the number was seen in real measurement logs, by structure only.
- **C**: the number is the value of the library API's named constant for the
  object, and the library wrote and read it back unchanged, as it would any
  number. It is the number that constant carries, not one the library
  confirmed on its own; it is accepted as a file fact because it is what
  files written through the library contain.

## 2. File statistics header

Every BLF file starts with a 144-byte header. All integers are
little-endian. A time is eight 16-bit fields: year, month, day of week
(0 = Sunday), day, hour, minute, second, millisecond.

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | signature, the ASCII bytes "LOGG" |
| 0x04 | 4 | header length, 144 |
| 0x08 | 4 | library version number: major × 1000000 + minor × 10000 + build × 100 + patch |
| 0x0C | 1 | application id |
| 0x0D | 1 | compression level: the last level set before closing, at most 9 |
| 0x0E | 1 | application major version |
| 0x0F | 1 | application minor version |
| 0x10 | 8 | file length in bytes |
| 0x18 | 8 | uncompressed size: 144 plus, for every container, 32 plus the container's uncompressed payload length; the padding after a container is not counted |
| 0x20 | 4 | number of objects the caller wrote (containers and the writer's own closing objects not counted) |
| 0x24 | 1 | application build number; 0x25..0x27 are zero |
| 0x28 | 16 | measurement start time |
| 0x38 | 16 | last object time (§3) |
| 0x48 | 8 | file offset of the tail container (§15) |
| 0x50 | 4 | length of the tail container, its padding included |
| 0x54 | 4 | length of the final container, its padding included |
| 0x58 | 56 | zero |

Established by: files were written through the documented API with known
inputs (no objects up to many thousands, every compression level, start
times set and not set, application values such as id 5, major 1, minor 2,
build 3, and 255, 254, 253, 252) and their headers compared byte by byte.
Each field moved with exactly one input: the application values appeared at
0x0C, 0x0E, 0x0F and 0x24, the level set last at 0x0D, the object count at
0x20, the start time at 0x28. 0x10 always equalled the actual file length.
0x18 matched the sum above in every file; a file whose single container was
followed by two padding bytes had 0x10 two bytes larger than 0x18. 0x48 +
0x50 + 0x54 equalled the file length in every closed file. The bytes
0x25..0x27 and 0x58..0x8F were zero in every file written. The library
version number 5050600 is the value the observed library wrote.

**What blfx reads.** The signature must be "LOGG" and the file must hold
144 bytes, else the file is not a BLF file. The header length must be at
least 144 and must not reach past the file's end, else the header is bad
(the observed library, given a file whose header length was changed to 160,
read garbage, and changed to 128, read no object). The file length, uncompressed size and
object count are reported but never trusted: files whose writer did not
close them hold zeros there (below). The start and last object times are
reported as the file holds them, invalid values included. 0x25..0x27 and
0x58..0x8F are not read. blfx always writes header length 144; a longer
length read from a file is reported but never written back.

**Provisional header.** The observed library writes nothing until it
writes its first container. The header it writes then holds only the
signature, the header length, the version number and the compression level
(0x00..0x0B and 0x0D); every other byte is zero, the application values
too, even when they were already set. At close it rewrites the whole
header. Application values and the compression level set after objects were
written still reach the closed file's header. A file whose writer never
closed it keeps the provisional header. blfx writes its provisional header
when the writer is created, so that a file left behind by a crash before
the first container is still a valid, empty BLF file; it holds the same
fields plus the application values known at that time.

Established by: the first 144 bytes and the length of a file were read
after its creation, after each setter, after the first object, after
thousands of objects, after a flush and after closing, and from a run that
ended without closing the file.

## 3. Last-object time

The 16 bytes at 0x38 hold the measurement start time plus the timestamp of
the **last object written**: not the largest timestamp, and not the last
object that has one. blfx computes it as the observed Windows library does,
on every platform.

**Arithmetic.** Every quantity is an unsigned 64-bit count of 100-ns units
since 1601-01-01 00:00:00.000 in the proleptic Gregorian calendar.

1. S is the start time in these units. It is computed only for a start that
   passes the start check below; a start that fails gives zeros.
2. The offset comes from the last object's flags, by **bits** (bit 0 =
   10 µs, bit 1 = ns (CAN_and_General §3.1.4)): bit 0 set gives the raw
   timestamp × 100 (10 µs units), modulo 2^64; otherwise bit 1 set gives
   the raw timestamp / 100, rounded down (nanoseconds); with neither bit
   the offset is 0. Flags 3 and 0xFFFFFFFF behave as 1, 0x80000002 as 2,
   and 4 and 0x80000000 add nothing.
3. T = (S + offset) modulo 2^64.
4. If T is 2^63 or more, the field is all zeros. Otherwise it is the
   calendar date of T truncated to whole milliseconds (⌊T / 10000⌋ ms after
   the epoch), with the day of week computed from the date.

The offset and the sum wrap on purpose; they feed only this field.
Consequences: sub-millisecond remainders are dropped (0.5 and 0.999999 ms
add nothing, 1.5 and 1.999999 ms add 1 ms, 2.5 ms adds 2 ms); a 10-µs
timestamp whose nanosecond value would pass 2^64 is still exact (raw
1844674407370956 lands on 2605-09-28 12:48:49.387 from 2021-03-09
13:14:15.678); a raw value of 2^64 − 1 in 10-µs units wraps to start
− 10 µs and shows as start − 1 ms; nanosecond timestamps from 2^63 up are
unsigned and land centuries ahead. The result's year is at most 30828.

**Start check.** The start passes when its year is 1601 to 30827, its
month 1 to 12, its day 1 to the length of that month (leap years by the
Gregorian rule), its hour 0 to 23, minute and second 0 to 59 and
millisecond 0 to 999. Its day of week is neither checked nor used. A start
that fails gives zeros at 0x38 whatever the offset, an offset of 0
included; 0x28 still holds the start exactly as set. The check is on the
start's fields, not on S: 30828-09-14 02:48:05.000 is below 2^63 units and
still fails, while a sum that lands in year 30828 below 2^63 is written
(30827-12-31 23:59:59.999 plus 1 ms gives 30828-01-01, a Saturday).

**The epoch** is reasoning, not an observation: the observed values fix
steps 2 to 4, and every epoch gives the same results as long as S and T
stay below 2^63. 1601-01-01 is chosen because it is the Windows file-time
epoch, the earliest start the library accepted, and the epoch that puts the
observed zeros where they fall. It lies 134774 days before 1970-01-01: the
369 years 1601..1969 have 369 × 365 days plus 89 leap days (the 92 years
divisible by 4 from 1604 to 1968, less 1700, 1800 and 1900).

**Short last object.** If the last object is shorter than 32 bytes, it
carries no timestamp: the offset is 0 and nothing past the object's own
bytes is read. This is blfx's rule. The observed library instead took the
flags and timestamp from the caller's memory past the object, whatever its
size, so its result for such an object depends on bytes that are not part
of the file.

**Header version.** The last object's header version field is not looked
at: versions 0, 4 and 0xFFFF gave the same result as version 1.

**No object written.** blfx computes the field as for a last object with
offset 0: the start with its day of week recomputed, or zeros when the
start fails the check. Without a start time 0x28 and 0x38 both stay zero.
The observed library added an offset left over in memory it never
initialised here (sometimes a previous file's last offset, sometimes
arbitrary values), so its result is not determined by the file; blfx
writes the case where that memory held zero.

Established by: files were written with a start time of 2021-03-09
13:14:15.678 (a Tuesday) or a start at the edges of the accepted range,
one or two objects with chosen flags, raw timestamps, sizes and header
versions, or no object at all, and 0x38 was read back. Examples:
objects at 1, 2 and 3 ms in nanoseconds gave .681; raw 3000000 in 10-µs
units gave start + 30 s; 23:59:59.500 plus 1 s gave the next day,
day of week 3, 00:00:00.500; flags 3 with raw 1500000 gave 13:14:30.678;
raw 10^17 in 10-µs units gave zeros, raw 9 × 10^16 gave 30541-01-19; starts
in year 1600, 1500, 0 and 30828, month 13, February 30, hour 24 and
millisecond 1000 gave zeros, and 1601-01-01 00:00:00.000 plus 1.5 ms gave
1601-01-01 00:00:00.001, a Monday; a start with day of week 7 gave day of
week 2. The 64-bit Windows and 32-bit Windows libraries wrote identical
bytes. The Linux library agreed for ordinary values but computed the field
as a signed 64-bit nanosecond sum, so it differs at the extremes (very large
timestamps, starts outside the accepted range, invalid fields, which it
normalises); blfx follows the Windows arithmetic.

## 4. Log containers

To be filled by T3: framing, methods, levels and zlib headers, the split size,
top-level padding.

## 5. How the reference reader treats damaged and unclosed files

To be filled by T3 and T4.

## 6. Object base header and framing

To be filled by T4, including that the header size and version are not used
for framing.

## 7. Inner padding by type number

To be filled by T4.

## 8. Writer behaviour

To be filled by T5: provisional header, rewrite at close, the counted fields,
flushing, pad timing.

## 9. Header versions, timestamps and flags

To be filled by T6.

## 10. Object type numbers and their evidence class

To be filled by T6.

## 11. Disk and memory forms

To be filled by T6 and T11c: variable parts, short objects, versioned
layouts.

## 12. Per-type notes

To be filled by the per-type tasks.

### 12.1 CAN and general objects

To be filled by T7a-T8b.

### 12.2 Ethernet

To be filled by T10.

### 12.3 FlexRay

To be filled by T11a.

### 12.4 LIN

To be filled by T11b and T11c.

### 12.5 MOST

To be filled by T12a and T12b.

### 12.6 TPDiag

To be filled by T12b.

### 12.7 Types without a documented layout

To be filled by T14b, T14c and T14d.

## 13. CAN FD 64

To be filled by T9: data length, extension block offset, full and compact
forms.

## 14. Wide characters

To be filled by T8b: widths, length units, attribute text detection.

## 15. Tail container, seek index and comment attributes

To be filled by T13a and T13b.

## 16. Seeking and timestamp peeking

To be filled by T13b and T15a.

## 17. C interface: identifiers, constants, struct layouts, macros

To be filled by T14a-T14d.

## 18. C interface: pointer members, reads, freeing and statistics

To be filled by T14e, T14f, T15a, T15a2 and T15b.

## 19. Ex2 callback interface

To be filled by T20.

## 20. 32-bit Windows (experimental)

To be filled by T21.

## 21. Cautions

To be filled by T19.
