# blfx format notes

These notes record every fact about the BLF format that blfx relies on and
that Vector's published BLF format documents do not state. Each fact is
written in blfx's own words, together with the experiment that established
it. Facts are numbered by section so that the code can cite them as
`format-notes §n`; the section numbers are fixed and never renumbered.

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

The notes cite the February 2026 editions: CAN and General version 1.58
(the version its title gives, §22), Ethernet 1.12, FlexRay 1.8, LIN 1.14
and TPDiag 1.1. The 2026 set holds no MOST document, so MOST citations are
to its version 1.9 of 2020. Every section the earlier editions held (CAN
and General 1.51 of 2021, Ethernet 1.5 of 2021, and the 2020 copies of
FlexRay, LIN and TPDiag) keeps its number in 2026; the new editions add
sections after them (CAN and General §3.38 to §3.42, Ethernet §3.10 to
§3.13 and §4). Where text that blfx relies on
changed between the editions, the note says so; text that only an earlier
edition printed is cited as that edition's ("the 2021 edition").

Vector also publishes a manual for its BLF access library (the "BINLOG
Manual", version 1.16), describing each library function, its parameters
and return values, and the file statistics structures. It is used as a
source like the format documents and cited as "manual §n". Where the
manual and observation of the library differ, blfx follows the
observation, and these notes record both (§22). Like the format
documents, the manual is Vector's and is not part of this repository.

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
| 0x24 | 1 | application build number |
| 0x25 | 1 | time zone flags: bit 0 the time zone is valid, bit 1 daylight saving (start time 2, below) |
| 0x26 | 2 | UTC offset in minutes, signed, east positive (start time 2) |
| 0x28 | 16 | measurement start time |
| 0x38 | 16 | last object time (§3) |
| 0x48 | 8 | file offset of the tail region (§15) |
| 0x50 | 4 | length of the tail region: the sum over its containers, their padding included |
| 0x54 | 4 | length of the final region: the sum over its containers, their padding included |
| 0x58 | 4 | nanoseconds of the start time below its millisecond (start time 2) |
| 0x5C | 4 | nanoseconds of the last object time below its millisecond (start time 2) |
| 0x60 | 48 | zero |

Established by: files were written through the documented API with known
inputs (no objects up to many thousands, every compression level, start
times set and not set, application values such as id 5, major 1, minor 2,
build 3, and 255, 254, 253, 252) and their headers compared byte by byte.
Each field moved with exactly one input: the application values appeared at
0x0C, 0x0E, 0x0F and 0x24, the level set last at 0x0D, the object count at
0x20, the start time at 0x28. 0x10 equalled the actual file length in
every closed file. 0x18 matched the sum above in every file; a file in which
only its one data container (object size 230) was followed by pad bytes, two
of them, had 0x10 two bytes larger than 0x18. 0x48 + 0x50 + 0x54 equalled
the file length in every closed file. The bytes 0x25..0x27 and 0x58..0x8F
were zero in every file the library writing 5050600 wrote, and in every
file the library writing 5090200 wrote without its start-time-2 call
(below). The library version number 5050600 is the value the observed
library wrote. A structure-only check of real
measurement logs agreed: 0x10 equal to the file length, 0x18 not below it,
0x48 + 0x50 + 0x54 equal to the file length, and the zero bytes zero.

**Start time 2.** The library writing 5090200 has a second start-time call,
BLSetMeasurementStartTime2 (manual §2.20), which takes a nanosecond count,
a time-zone-valid flag, a UTC offset in minutes and a daylight-saving flag
besides the start time. Observed on Linux x86-64 and 64-bit Windows (the
same bytes on both): bit 0 of 0x25 held the valid flag, and bit 1 the
daylight-saving flag only when the time zone was valid (valid 0 with
daylight saving 1 gave 0x25 = 0); 0x26..0x27 held the offset as a signed
16-bit value only when valid (120 gave 78 00, -60 c4 ff, 330 4a 01; with
the flag 0 always 0); 0x58 held the nanosecond count as given (123456789,
999999, 1000000 and 2500000000 were all stored as is); 0x5C held the
nanoseconds below the millisecond of the last object time. The nanoseconds
were also added to the start time in the last object time at 0x38: with
123456789 and an object at 1 ms, a start of .678 gave .802 at 0x38 and
456789 at 0x5C. The library writing 5050600 read such a file normally.
For (123456789, valid, 120, daylight saving) the bytes 0x24..0x27 were
`00 03 78 00` (application build 0). Bits 2 to 7 of 0x25 were never seen
set.

A second experiment with that library (Linux x86-64 and 64-bit Windows,
one CAN object at 1 ms in nanoseconds unless said, the two platforms
byte-identical except for the month-13 rows) established the rest:

- Any non-zero flag byte counts as set: a valid flag of 2, 0x80 or 0xFF
  gave bit 0, and a daylight-saving flag of 2 or 0xFF bit 1 (with a valid
  time zone); the call returned 1.
- The offset is stored as given, unclamped, as a signed 16-bit value at
  0x26..0x27, so 0x27 is its high byte: -32768 gave `00 80`, -1441 `5f fa`,
  1441 `a1 05`, 32767 `ff 7f`, and statistics +70 reported each as given.
- The nanosecond count is any 32-bit value: 0x7FFFFFFF, 0x80000000 and
  0xFFFFFFFF were stored at 0x58 and moved 0x38 by whole seconds (§3).
- A call after objects returned 1 and applied to the whole file at close.
  Two calls: the later one won entirely (start, nanoseconds and time
  zone). BLSetMeasurementStartTime after it set the start and cleared the
  nanoseconds and the time zone (0x25..0x27, 0x58 and 0x5C zero); it after
  BLSetMeasurementStartTime set all of them.
- A null start returned 0 and stored nothing (the later file had zeros at
  0x24..0x27, 0x28, 0x38, 0x58 and 0x5C); a read handle returned 0 and left
  the file as it was.
- An invalid start (month 13, year 1600) returned 1 and was stored at 0x28
  as given, with the time zone and 0x58; for year 1600 both platforms
  wrote zeros at 0x38 and 0x5C, for month 13 the 64-bit Windows library
  did too, while the Linux library carried the month into the next year
  (the split §3 records for the older call).

**What blfx reads.** The signature must be "LOGG" and the file must hold
144 bytes, else the file is not a BLF file. The header length must be at
least 144 and must not reach past the file's end, else the header is bad
(the observed library, given a file whose header length was changed to 160,
read one garbage object, and changed to 128, read no object). The file length, uncompressed size and
object count are reported but never trusted: files whose writer did not
close them hold zeros there (below). The start and last object times are
reported as the file holds them, invalid values included. 0x25, 0x26,
0x58 and 0x5C are reported as the file holds them (blfx::file_info's
time_zone_flags, utc_offset_minutes, measurement_start_ns and
last_object_time_ns), not validated, and the time zone is derived from
them once, for the C++ and the C interface alike: it is present when bit 0
of 0x25 is set, with 0x26's offset and bit 1 of 0x25 as daylight saving;
bits 2 to 7 of 0x25 are ignored. 0x60..0x8F are not read.

**What blfx writes.** The start's nanoseconds and time zone come from the
C++ writer's `measurement_start_ns` and `time_zone` options, or its
`set_measurement_start(start, ns, zone)`, or BLSetMeasurementStartTime2
(§18), as observed above: 0x25 = 1 with a time zone, plus 2 with daylight
saving; 0x26..0x27 the offset as given, with a time zone only; 0x58 the
nanoseconds as given; 0x5C as §3 computes it, written also when no
start-time-2 call was made. The later of the two start calls wins whole,
as above. Without a start the C++ options refuse nanoseconds or a time
zone (no library call sets them without one). blfx
always writes header length 144; a longer length read from a file is
reported but never written back.

**Provisional header.** The observed library writes nothing to the file
until it writes its first container (after the first object the file was
still empty). The header it writes then holds only the
signature, the header length, the version number and the compression level
(0x00..0x0B and 0x0D); every other byte is zero, the application values
too, even when they were already set. At close it rewrites the whole
header. Application values and the compression level set after objects were
written still reach the closed file's header. A file whose writer never
closed it keeps the provisional header. blfx's provisional header holds the
same fields plus the application values known when it is made; when blfx's
writer writes it is recorded with the writer (§8).

Established by: the first 144 bytes and the length of a file were read
after its creation, after each setter, after the first object, after
thousands of objects, after a flush and after closing, and from a run that
ended without closing the file.

## 3. Last-object time

The 16 bytes at 0x38 hold the measurement start time plus the timestamp of
the **last object written**: not the largest timestamp, and not the last
object that has one. blfx computes it as the observed Windows library does,
on every platform.

**Arithmetic.** The steps below are a reading of the observed results, not
an observation of how the library computes them: they reproduce every
result observed, the extreme ones included. Every quantity is an unsigned
64-bit count of 100-ns units since 1601-01-01 00:00:00.000 in the proleptic
Gregorian calendar.

1. S is the start time in these units. It is computed only for a start that
   passes the start check below; a start that fails gives zeros.
2. The offset comes from the last object's flags, by **bits** (bit 0 =
   10 µs, bit 1 = ns (CAN_and_General §3.1.4)): bit 0 set gives the raw
   timestamp × 10000 ns (10 µs units); otherwise bit 1 set gives the raw
   timestamp in ns; with neither bit there is no offset. Flags 3 and
   0xFFFFFFFF behave as 1, 0x80000002 as 2, and 4 and 0x80000000 add
   nothing. A last object with no offset (neither bit, or shorter than 32
   bytes) is treated as no object at all: 0x38 is S alone, without the
   start's nanoseconds, and 0x5C is 0 (steps 3 and 5 do not apply).
3. T = (S + ⌊(N + offset) / 100⌋) modulo 2^64, N being the start's
   nanoseconds (0x58, 0 when none were set): the start's nanoseconds join
   the offset in nanoseconds **before** the division. Taken apart so that
   nothing overflows: ⌊N / 100⌋ + the offset's 100-ns units + 1 when the
   two remainders below 100 ns reach 100; under bit 0 the offset's units
   are raw × 100 modulo 2^64 and its remainder 0, under bit 1 raw / 100
   rounded down and raw mod 100.
4. If T is 2^63 or more, the field is all zeros. Otherwise it is the
   calendar date of T truncated to whole milliseconds (⌊T / 10000⌋ ms after
   the epoch), with the day of week computed from the date.
5. 0x5C = (N + offset) mod 10^6, the nanoseconds below 0x38's millisecond
   (S is whole milliseconds). Under bit 0 it is (N + (raw mod 100) × 10000)
   mod 10^6, exact. It is 0 wherever 0x38 is zero. Where bit 0's units wrap
   modulo 2^64, 0x5C (from the exact product) and 0x38 (from the wrapped
   units) can disagree; that region was not observed.

The offset and the sum wrap on purpose; they feed only these two fields.
Consequences: sub-millisecond remainders are dropped (0.5 and 0.999999 ms
add nothing, 1.5 and 1.999999 ms add 1 ms, 2.5 ms adds 2 ms); a 10-µs
timestamp whose nanosecond value would pass 2^64 is still exact (raw
1844674407370956 lands on 2605-09-28 12:48:49.387 from 2021-03-09
13:14:15.678); a raw value of 2^64 − 1 in 10-µs units wraps to start
− 10 µs and shows as start − 1 ms; nanosecond timestamps from 2^63 up are
unsigned and land centuries ahead. The result's year is at most 30828.

**Offsets of 2^63 ns and more are not written.** blfx's writer refuses an
object of 32 bytes or more whose offset, as step 2 takes it and computed
exactly, reaches 2^63 ns (§8): under bit 0 a raw value above
922337203685477 (whose × 10000 product reaches 2^63 or passes 2^64), under
bit 1 a raw value of 2^63 or more. An object with neither bit is not
refused, whatever its raw value: it has no offset. This is where the
libraries disagree (the Windows and Linux results below, and the two
versions, §14), and it takes the wrap of step 3 and step 5's disagreement
out of the files blfx writes: every offset it writes is below 2^63 ns, so
bit 0's units stay below 2^64. Step 4's zeros remain reachable through
the start alone: with an offset below 2^63 ns and any start nanoseconds,
T reaches 2^63 only for a start from 30536-06-05 on (S at least 2^63
minus ⌊(2^32 − 1 + 2^63 − 1) / 100⌋), late in the range the start check
accepts. The steps above, and the observations below with larger
offsets, still describe what the observed library wrote.

**The start's nanoseconds** (start time 2, §2), from the library writing
5090200, with a start of 13:14:15.678 (the same on Linux x86-64 and
64-bit Windows): with 999950 ns and an object at 50 ns in nanoseconds,
0x38 was .679 and 0x5C 0, so the two reached the next millisecond
together (⌊999950 / 100⌋ + ⌊50 / 100⌋ units would have stayed at .678);
at 49 ns, .678 and 999999; at 149 ns, .679 and 99; 99 ns and an object at
1 ns gave .678 and 100; 999950 ns and five 10-µs units gave .679 and
49950. 0x5C held (N + offset) mod 10^6 in every case with a unit bit,
also in files without the start-time-2 call: an object at 1 ms + 123 ns
gave 123, 123 10-µs units 230000, 100 of them 0; with 123456789 ns, an
object at 1 ms
gave .802 and 456789, at 1 ms + 123 ns 456912, at 123 10-µs units 686789,
at 2^40 + 123 ns 13:32:35.313 and 84688, and with 0xFFFFFFFF ns at 1 ms
13:14:19.973 and 967295. With 123456789 ns (time zone valid, UTC+120, no
daylight saving) and one 56-byte object with flags 0 at raw 1000000, 0x38
was the start alone, 13:14:15.678, and 0x5C 0, on both platforms, in a
fresh process and inside one process after other handles had written
objects: the start's nanoseconds were not added. Flags 4 and 0x80000000
gave the same bytes. With no start set, 0x38 and 0x5C were zero; with an
invalid start (year 1600) both were zero. Offsets of 2^63 ns and more were
not tried with start nanoseconds; blfx's 0x5C under bit 0 is computed from
the exact product. Short last objects were not tried with start
nanoseconds; blfx gives them the flags-0 result, since they carry no
offset either.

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
carries no timestamp: there is no offset (0x38 is the start alone, 0x5C
0, as for flags 0) and nothing past the object's own bytes is read. This
is blfx's rule. The observed library instead took the
flags and timestamp from the caller's memory past the object, whatever its
size, so its result for such an object depends on bytes that are not part
of the file.

**Header version.** The last object's header version field is not looked
at: versions 0, 4 and 0xFFFF gave the same result as version 1.

**No object written.** blfx writes the start alone at 0x38, its day of
week recomputed, or zeros when the start fails the check, and 0 at 0x5C:
the start's nanoseconds are not added. Without a start time 0x28 and 0x38
both stay zero.
The observed library's result here varied between runs: sometimes the
start, sometimes the start plus the last offset of a file written earlier
by the same process, sometimes unrelated dates. The reading that fits is
an offset left over in memory the library never initialised for this file,
so its result is not determined by the file; blfx writes the case where
that offset is zero. The library writing 5090200 behaved the same with
start nanoseconds: in a fresh process it wrote the start alone and 0 at
0x5C; after another handle of the same process had written objects, it
wrote the start plus that handle's last offset plus the nanoseconds, and
the matching 0x5C, at every try.

**Last object with no offset.** A last object with neither unit bit gets
the no-object answer: the start alone at 0x38 and 0 at 0x5C. Unlike the
no-object case, this did not vary: the library writing 5090200, with
123456789 start nanoseconds, wrote the bare start and 0 for a flags-0
object in a fresh process and inside one process after other handles had
written objects, and flags 4 and 0x80000000 gave the same bytes. blfx
gives a last object shorter than 32 bytes the same answer (not observed
with start nanoseconds; see the short last object above).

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
bytes. The Linux library agreed for ordinary values but differed at the
extremes (very large timestamps, starts outside the accepted range, invalid
fields, which it normalises); its results fit a signed 64-bit nanosecond
sum. blfx follows the Windows results.

**Where the two libraries agree.** Reading the Linux results as that sum
(the offset in nanoseconds: raw × 10000 modulo 2^64 under bit 0, else the
raw value under bit 1, else 0, taken as signed and added to the start's
nanoseconds since 1970-01-01, the sum truncated to milliseconds), they
equal the Windows results whenever the start passes the start check and
falls on a day after 1601-01-01 (the Linux library gave zeros for that day
itself), the × 10000 product stays below 2^64, the offset itself is below
2^63 (not negative when taken as signed), and the offset plus the start's
nanoseconds since 1970 lies from 0 up to below 2^63, so that the result is
on or after 1970-01-01 (earlier results came out with a negative
millisecond field). So a raw value of 2^64 - 1 under bit 1, or a × 10000
product just below 2^64 under bit 0, lies outside the range, though the
signed sum would land just before the start. Outside that range some results still agree, by
coincidence of the wrap; others do not (raw 10^17 in 10-µs units: zeros on
Windows, a date in 2144 on Linux). The differential test compares 0x38
with the Linux library only inside that range. A short last object (with
zeros in the caller's memory past it) and the flag bits gave the same
results on both.

## 4. Log containers

After the file header, a BLF file is a sequence of log containers. The
objects a caller writes are not stored at the top level of the file: they
are packed, one after the other, into the payloads of these containers.

**Framing.** A container is an object of type 10 with the usual 16-byte base
header (signature "LOBJ", header size 16, header version 1, object size,
type), followed by:

| Offset | Size | Field |
|---|---|---|
| +16 | 2 | compression method: 0 stored, 2 zlib |
| +18 | 2 | zero |
| +20 | 4 | zero |
| +24 | 4 | uncompressed payload length |
| +28 | 4 | unspecified: it differed between two runs that wrote identical inputs |
| +32 | | the payload: stored bytes, or one compressed stream |

The object size is 32 plus the number of payload bytes the container holds
(stored or compressed). blfx writes +18, +20 and +28 as zero.

**Methods and levels.** At compression level 0 the payload is stored
(method 0) and its length field equals the object size − 32. At levels 1 to
9 the payload is one zlib stream (RFC 1950), method 2, which decompresses to
exactly the length field. The stream's first two bytes are 78 01 at level 1,
78 5E at levels 2 to 5, 78 9C at level 6 and 78 DA at levels 7 to 9. A level
above 9 acts as 9. The library manual gives the valid levels as 0 to 10,
10 the maximum compression (manual §2.18); the library wrote a level of 10
or more as 9, and blfx does the same.

**Split size.** Each container holds exactly 131072 uncompressed bytes,
except the last one written before the file is closed or flushed. Objects
are split across containers wherever that boundary falls: a single object of
300067 bytes, of a type followed by osz mod 4 inner pad bytes (§7), takes
300067 + 3 = 300070 bytes of the stream and spans three containers,
131072 + 131072 + 37926 bytes. The payloads, concatenated in file order,
form one stream in which the objects are framed (§6).

**Top-level padding.** After a container of object size N come N mod 4 pad
bytes, not "round up to a multiple of 4": object sizes 14211, 230 and 87 are
followed by 3, 2 and 3 pad bytes, and a size divisible by 4 by none. The
next container starts right after them. The pad bytes are not counted in the
header's uncompressed size (0x18, §2). The observed library does not write
a container's pad bytes together with the container but with what it writes
next: the next container, or the pad bytes alone (a flush that closed no
container grew the file by just the 3 pending pad bytes). A file whose writer
never closed it therefore ends without the pad of its last container.

Established by: files were written through the documented API with known
objects at every compression level, and their bytes were walked container by
container. The object sizes and pad counts above are from such files; the
header's uncompressed size matched 144 plus 32 plus each payload length
with the pads left out. The zlib header bytes were read at each level. An
object of 300067 bytes showed where containers are cut. The same inputs
written twice gave different values at +28. The pad timing comes from
snapshots of the file's length and bytes taken after its creation, after
objects, after a flush and after closing; from a run that ended without
closing the file, whose last container lacked its pad; from runs flushing
with each flush flag, where the flag that closes no container grew the file
by the pending pad alone; and from that never-closed file with its missing
pad bytes appended, which the library then read (§5). A structure-only
check of real measurement logs agreed: thousands of containers, every pad
residue 0 to 3, all following the rule.

**Stream length and mixed methods.** A compressed stream may be longer than
the payload it decompresses to, and how much longer depends on the library
and the data. For one full 131072-byte payload of uniformly random bytes,
zlib-ng 2.3.3 at level 1 made a stream 7160 bytes longer (+7054 to +7141 in
full containers, whose payloads also hold object headers), while zlib 1.3
at levels 1, 6 and 9 made one 46 bytes longer. For random bytes from 0x90
to 0xFF, chosen as a likely worst case for zlib-ng's level 1 but not proven
to be one, zlib-ng's level-1 stream was measured up to 16365 bytes longer
(+16298 in a full container), while zlib's streams of the same data were
18698 to 19197 bytes shorter than the payload (levels 1, 6 and 9). The
bound for a 131072-byte payload is 147465 bytes with zlib-ng and 131125
with zlib. The observed library read
all such containers in full, streams of exactly the payload's length and a
few bytes either side of it, and files that mix stored and compressed
containers whatever the header's level byte says. At levels 1, 6 and 9 it
never falls back to storing (only level 0 writes stored containers): it
wrote each full 131072-byte container of uniformly random bytes as a zlib
stream 46 bytes longer than the payload. blfx's reader takes all of these
(its compressed-size cap, twice the payload cap plus 1024 bytes, is far
above them), and its zlib-ng build writes each container's stream as
zlib-ng makes it, longer or not.

Established by: the size figures came from running zlib-ng 2.3.3 and zlib
1.3 directly on 131072-byte payloads of both kinds of data, and from the
container sizes of the files below. Files written through the documented
API on Linux and Windows were copied with chosen containers' streams
replaced by other streams of the same payload (zlib-ng 2.3.3 at level 1,
stock zlib, and hand-built deflate streams tuned to exact lengths) or by
the stored payload, each container's size and pad and the header's length
and tail fields fixed to match; the library on both platforms read every
object of every such file with the right bytes, while a single byte changed
inside one stream was seen as wrong data. Payloads of uniformly random
bytes written through the API at levels 1, 6 and 9 came out as method-2
containers, and no level other than 0 wrote a stored one.

**What blfx reads.** The scan starts at the header length and accepts a
container only when "LOBJ", header size 16 and type 10 are there; a header
length above 144 is accepted only when such a container starts at its end
(in recovery mode, also when the recovery search finds one after it, §5).
A stored payload is the object size − 32 bytes; its length field is not used
(the observed library ignores it, §5); a mismatch is flagged, not refused,
and the flag is passed on to the objects that start in that container. A zlib payload must fill exactly its
declared length and end there; bytes after the stream's end inside the
container must be zero. Any other method is refused. Before any buffer is
sized from the file: a stored payload must not exceed the payload cap
(16 MiB by default), a compressed payload must not exceed twice the cap plus
1024 bytes, and the declared length must not exceed the cap; decompression
writes into a buffer of exactly the declared length, so no stream can make
blfx allocate more. The next container is looked for at the object size plus
the pad. When that position is exactly the end of the data, the sequence
ends there whatever the pad bytes hold. When the pad reaches past the end
of the data, the bytes left (none, or one or two of its three bytes) are
taken as that container's pad, missing or partly written, and the sequence
ends there too, whatever they hold: the all-zero test below is only for
bytes that are not a container's pad. When no "LOBJ" is at the pad's end but
one is at the end of the object size, the pad between them is taken as
missing. Fewer than 16 bytes left after the last container and its pad end
the sequence when they are all zero, and mean a cut file otherwise.

## 5. How the reference reader treats damaged and unclosed files

How the observed library reacted to files damaged on purpose, and what blfx
does instead. blfx reads every complete object it can and reports what it
could not read; it never crashes on, or hides, bad input.

Containers:

- **Header length changed** to 160: the library read one garbage object;
  to 128: no object. blfx refuses a length below 144, and a longer one unless a
  container starts at its end. In recovery mode a longer length is also
  accepted when the recovery search finds a container at or after the
  header's end inside the data region (a damaged first container): the read
  starts at the header's end, reports the damage there and goes on at the
  container found, as after a damaged first container behind a 144-byte
  header; where the search finds none the header is still bad.
- **Never closed** (provisional header, no pad after the last container):
  the library read no object; with the missing pad bytes appended (header
  still provisional) it read every complete object. blfx reads every
  complete object.
- **A container cut in the middle**, in a file whose header tail offset
  (0x48) was zeroed so that the library scanned the containers: the library
  skipped the cut container and returned the objects of the complete ones
  before it. With 0x48 still pointing at the tail the cut removed, it read
  no object at all. blfx delivers everything before the cut container, then
  reports the file as cut.
- **The second container's signature changed**: the library returned the
  objects before it, including the object split into it, whose missing
  bytes it took from the damaged container anyway (a wrong value), then
  stopped. **A container's type changed to 11**: the library returned one
  garbage object. blfx refuses both as corrupt containers (only "LOBJ",
  header size 16 and type 10 frame a container): strict mode ends there,
  recovery mode searches on for the next container.
- **A container size reaching past the end of the file**: the library
  crashed. blfx reports the file as cut.
- **A wrong length field or flipped bytes in a zlib stream**: the library
  returned partial or silently corrupted data, or stopped. blfx refuses the
  container as corrupt.
- **Method 1 on a stored container**: the library read the payload as
  stored (only that case was tried). Method 3 on a compressed container
  gave no object. blfx refuses every method other than 0 and 2 rather than
  guess.
- **Non-zero pad bytes** and a **stored payload whose length field is
  wrong**: the library ignored both. blfx ignores the pad bytes too, and
  reads the stored bytes, flagging the length mismatch.
- **Missing pad bytes**: the library needs the pad bytes. blfx accepts a
  container that starts where the pad should have begun, and a file that
  ends where the pad should have begun or inside it, whatever the pad bytes
  there hold.

In recovery mode blfx goes on after a damaged container: a container whose
header frames correctly but whose payload fails is skipped by its size
(decompressed at most once); a damaged header, or a size reaching past the
end with more containers after it, is skipped by searching forward, one byte
at a time from the byte after it, for the next container header. Each skip is
reported. Every step moves forward, so the read always ends. Recovery costs
one pass over the file plus at most one decompression per container: no
buffer is cleared when it is sized, and the search keeps the last 4096
bytes it read, so a run of damaged headers is not read again for each one.

**Limitation: a wrong container size that still lies inside the file.**
blfx steps over a container by its size and never searches inside that
span, so the containers inside it are lost (this case was not tried with
the library). A stored container takes them into its payload, with no
error in either mode; its length field then disagrees and is flagged. A
compressed one is refused as corrupt (the bytes after its stream are not
zero), and recovery mode goes on after the span. Searching inside every
failing container would end the guarantee of at most one decompression per
container.

Established by: files written through the documented API were damaged on
purpose (cut at many points, header length, signatures, container types,
object sizes, compression method, length fields and pad bytes changed,
compressed bytes flipped, the header's tail offset zeroed), files whose
writer never closed them were kept, and both were read back through the
documented API, counting the objects it returned and noting where it
failed.

Objects inside the stream:

- **An object's signature changed**: the library stopped reading at that
  object; it did not look for the next one. blfx refuses the object as
  corrupt: strict mode ends there, recovery mode searches on (below).
- **An object size of 0 or 8**: the library crashed. **200000 or
  0x7fffffff** in a short file: the library reported the size when asked
  for the next object's header, then failed or crashed when asked for the
  object, and nothing more could be read. blfx refuses a size below 16, or
  above its object cap (64 MiB by default), as a corrupt object before
  anything is sized from it. A size within the cap whose object runs past
  the end of the stream means a cut file in strict mode; recovery mode
  searches past it (below).
- **A size of 52 or 60 on a 56-byte object**: the library returned the
  object with that size, then could not read the next one. blfx does the
  same: the object is handed out with the size it declares, and the next
  frame, 4 bytes early or late, is refused as a corrupt object.
- **The type changed to 200**: returned as an object of type 200, and
  reading went on. **The type changed to 10**: reading ended there. blfx
  hands out a type-10 object inside the stream as an ordinary object (its
  bytes, not a nested container) and reads on, as it does any type.
- **Header size 0 or 64, header version 7**: ignored by the library; blfx
  ignores them too for framing (§6).

In recovery mode blfx goes on after a damaged object: it searches forward,
one byte at a time from the byte after the damaged object's start, for a
plausible object header: "LOBJ", header size 16, 32 or 40, header version
1, 2 or 3, an object size of at least the header size and within the cap,
and an object that either fits in the bytes the stream still holds or may
go on in a container still to come (none can while a damaged container is
pending: the object must then fit in the bytes before it). After a damaged
container (one that recovery mode skips, §4 and above), the bytes held
before it are searched first when an object ran into it (below), then
dropped, and the search starts at the next payload's first byte. Each
damage is reported once, as an error from the call that met it; the next
call goes on with the search. Every step moves forward.

An object whose size is within the cap but runs past the end of the stream
(a wrong size, or a file cut inside that object) is searched in recovery
mode too, as a container whose size runs past the end is (§4): the bytes
already read for it are kept, and the search runs over them from the byte
after the object's start, at once. When it finds an object, the damage is
reported as a corrupt object and the read goes on there; when it finds
none, the stream was cut: the read ends with the cut reported (or with the
container error that ended the stream). Since the end of the stream is then
known, a later object that cannot fit in the bytes left is searched past at
its frame, so no byte is read into the object buffer or searched twice. The
kept bytes stay in the buffer they were read into; nothing new is
allocated for them. A skip in recovery mode keeps the object's bytes for
the same reason.

The same holds for an object that runs into a damaged container recovery
mode skips: the bytes read for it up to that container are kept and
searched from the byte after its start, and the end of those bytes is a
boundary (an object found in them must fit in them). When an object is
found, the wrong size is reported once as a corrupt object at its own
start, and the read goes on with the complete objects in its bytes; when
none is found, only the container error is reported, since a good object
cut by a damaged container cannot be told from a wrong size. The
container error follows those objects, and the read then goes on at the
next payload. So the order is: the objects before the wrong size, the
corrupt object, the objects in its bytes, the container error, the objects
after the damaged container. The kept bytes are dropped when the read
moves past the damaged container, so at most one object's kept bytes
(never more than the object buffer already held) exist at a time, however
often this happens in a file.

**Limitation: an object size within the cap that is wrong but still lies
inside the stream.** It frames a wrong object, which is handed out, and the
next frame is refused (recovery mode then searches on).

**Memory.** An object's buffer grows only as its bytes arrive: geometrically
(twice the bytes it holds, for linear copying), never past the object's
size, and never past what the file can still give: the bytes already
read (after decompression), plus the file bytes not yet scanned while
every container so far was stored (a stored payload is no longer than its
container). A compressed container can give more than its file bytes, so
once one has been seen the bound is twice the bytes received (never less
than needed); once no container is left, the bytes in memory.

**Peak memory.** A reader holds one compressed container, one decompressed
payload and the current object's buffer, plus the kept tail. A seek (§16)
and the tail claim's deciding read from the first object (§15, §16) read
through a stream of their own while the reader's current stream is kept,
so that a seek that throws leaves the reader where it was (the strong
exception guarantee): while they run, the reader holds about twice that,
two of each buffer, each within the caps above.

## 6. Object base header and framing

Every object in the stream starts with the 16-byte base header of
CAN_and_General §3.1.3: signature "LOBJ", header size (2 bytes), header
version (2 bytes), object size (4 bytes), object type (4 bytes). The object
size counts the object's own bytes only, never the padding after it (§7).

**Framing.** blfx frames the stream by the object size alone:

1. 16 bytes are needed at the frame position. Fewer than 16 bytes left at
   the end of the stream are padding when they are all zero, and mean a cut
   stream otherwise.
2. The signature must be "LOBJ", else the object is corrupt.
3. The object size must be at least 16 and at most the object cap, else the
   object is corrupt.

The header size and header version are not used for framing: an object
whose header size was patched to 0 or 64, or whose version was patched to
7, was still read by the library with every other object of the file, and
the library's writer wrote objects with header size 16, an unexpected
header version, unknown types and a bad signature verbatim. The object
type is not used for framing either, except for the padding after the
object (§7). An object of type 10 inside the stream is an ordinary object.
An object may start in one container's payload and end in another, its
header included; it is read whole.

**Common header blocks.** After the base header, header versions 1 and 3
hold a 16-byte block (header size 32): flags (4 bytes), client index (2
bytes; for version 3 the size of the object's static part), object version
(2 bytes) and the timestamp. Header version 2 holds a 24-byte block (header
size 40): flags (4 bytes), timestamp status (1 byte), a reserved byte,
object version (2 bytes), the timestamp, and the original timestamp. The
timestamps are **8 bytes** on disk: a timestamp of 0x1122334455 was written
as 55 44 33 22 11 00 00 00, and the version-2 original timestamp follows at
+32. The 2026 edition of CAN_and_General prints them as 8-byte members
(§3.1.4 to §3.1.6); the 2021 edition printed 4. Type 128 was seen with
version 3, holding 12 in the static-size field; the 2026 version of the
reference library (binlog 5.9.2) writes types 139 and 140, the CAN XL
objects, with version 3 too, holding 104 and 112 (§12.1).

**What blfx decodes.** blfx decodes the common header by the header
version, from an object size of 32 bytes on: versions 1 and 3 whole, and
version 2 up to its timestamp (flags, timestamp status, object version,
timestamp, all inside the first 32 bytes), with its original timestamp
only when the object size is at least 40 (§9 gives the reason). The
object's body starts after the whole header: at +32 for versions 1 and 3,
at +40 for version 2. Any other version, an object shorter than 32 bytes,
or a version-2 object of 32 to 39 bytes, has its body from +16; only the
base header is decoded for the first two.

Established by: files with objects of each header version written through
the documented API, read byte by byte; objects written with chosen header
fields (flags, client index, object version, 40-bit timestamps); the
library's writer given objects with odd header sizes, versions, types,
signatures and sizes; and library-written files with header fields patched,
read back through the documented API.

## 7. Inner padding by type number

Inside the stream, some object types are followed by **osz mod 4** zero pad
bytes (osz is the object size), and every other type by none. Like the
container pad (§4), this is not "round up to a multiple of 4".

The padded types are 6, 7, 8, 9, 32, 33, 65, 69, 71, 72, 76, 77, 78, 79,
80, 81, 83, 84, 85, 90, 92, 93, 96, 97 and 102. Every other type, documented
or not, is unpadded: among them 115, 118 to 123, 124, 128, 130, 131, 132,
139, 140, the fixed-size types, and unknown types such as 0, 200 and 300.

What was observed and what is extended: the reader's expectation for the
fixed-size types (written verbatim, without padding) was checked only for
types 1 and 86, and is extended from them to every fixed-size type (written
through the documented API a fixed-size type never has an odd size). Type 82
(fixed-size in the published layout) was not exercised for padding; it is
counted as unpadded with the other fixed-size types.

The fixed-size types of the 2026 editions (108, 134, 136, 137, 138, 141)
are unpadded by the same rule, as every fixed-size and unknown type is.
The 2026 version of the reference library (binlog 5.9.2) wrote each of
them verbatim, with no pad after it, at every size it was given: 32, 48
and the structure's size, all multiples of 4, so their padding was not
observable there; they are counted as unpadded by the rule, not by an
observation at an odd size. Types 139 and 140 were observed at odd sizes:
the 2026 version of the reference library wrote a 139 of 141 bytes and a
140 of 149 bytes (5 data bytes each) with the next object directly after
them, no pad.

Examples: osz 69, type 71: 1 pad byte; osz 69, type 120: none; osz 55,
type 8: 3; osz 69, type 90: 1; osz 55, types 124 and 130: none; osz 57,
type 115: none.

Established by: objects of odd sizes were written through the documented
API (each variable-length documented type, and fixed-size and unknown
types written verbatim), and the pad bytes the writer put after each were
counted; for these types the list rests on what the writer wrote. The
reader was checked on files composed from such objects: a type-200 object
followed by 3 pad bytes, a type-71 object without its pad byte and a
type-120 object with 3 pad bytes each stopped the read, while the files as
the writer produced them were read whole. For the types without a published
layout (raw objects of size 45, or the library's own structures with odd
variable lengths) and for type 115 (size 57), each written object was
followed by a CAN message, and each file was then rebuilt with the padding
toggled (pad bytes added where there were none, removed where there were
some) and read back: the library read the next object only with the
padding as its writer produced it. Type 90 is the only padded type among
those without a published layout. A structure-only check of real
measurement logs agreed: types 65, 71 and 72 padded at every residue,
types 119 and 120 never.

**What blfx reads.** blfx skips the type's pad after each object and
expects the next object there; the pad bytes are not checked. When no
"LOBJ" follows the pad but one starts at another of the four positions
right after the object (0 to 3 bytes on), and only zero bytes lie before
it, blfx reads on from there and flags the object whose padding was off
(padding_anomaly): a writer that padded a type the list says is unpadded,
or the reverse, is read whole. The four positions may lie in the next
container. No other position is tried; anything else is a damaged stream
(§5).

## 8. Writer behaviour

What blfx's writer writes, and where it differs from the observed library
on purpose.

**Provisional header.** blfx writes the header as soon as a writer is
created, not with the first container: the signature, header length 144,
the version number, the compression level byte and the application values
known then; every other byte zero (§2). A file whose writer never closes it
is therefore a valid BLF file from the start (blfx reads it as the objects of
its whole containers, and as not closed). The observed library wrote
nothing before its first container and left the application values out of
its provisional header (§2).

**Containers.** The object stream is cut into containers of exactly 131072
uncompressed bytes, except the last one before a flush or the close (§4). A
container is written as soon as it is full, before the call that filled it
returns, and each container is written in one piece together with its
osz mod 4 pad bytes. The observed library wrote a container's pad only with
whatever it wrote next, so a file it never closed lacked its last pad and
its reader could not read it (§4, §5); blfx's unclosed files end with a
whole, padded container. Level 0 stores the payload; levels 1 to 9 write one
zlib stream (zlib's default window and memory level, so the stream's
header bytes follow the level as in §4); a higher level acts as 9. Each
container is compressed at the level in force when it is written, not when
its first byte was placed, as the observed library does: a new level
applies to the container already holding bytes too. The header's level
byte holds the last level set, at most 9 (§2). Observed: 3000 CAN messages
written at level 0, the level then set to 6 and 3000 more written gave a
stored container, then two zlib ones, the first of them holding messages
written before the change; the reverse (level 6, then 0) gave zlib, then
two stored containers; a level set right after the last object applied to
the last data container and to the tail and final containers; the seek
index entries were the same in every case (Windows x64 and Linux x86-64,
both library versions). One case still differs in bytes: blfx writes a
container that an object or its pad fills exactly at once, at the level in
force then, while the observed library holds a full container until its
next write, a flush or the close (observed, see Flushing below), and then
compresses it at the level in force at that moment (observed, both
versions, Linux x86-64 and 64-bit Windows: 1000 objects filling the first
container exactly, the level changed 0 -> 6, 6 -> 0 or 1 -> 9, then a
write, a flush or the close; the library wrote that container at the new
level, blfx at the old one). So a level set right after an exact fill
applies, in blfx, from the next container on. That container's method and
compressed size differ from the observed library's, and with its size
every later file offset: the later containers', 0x48, and the container
offsets of the seek entries naming a later container (an entry naming
that container itself is unchanged). The later containers are at the new level in
both, with the same declared lengths; with the level set back before the
next write both write the same methods. blfx reads either form. blfx needs zlib 1.2.12 or later: blfx resets one
zlib stream and sets the next container's level on it, and zlib 1.2.11,
on such a level change right after a reset, wrote a flush into the
previous container's output, so the streams it made after that did not
inflate (levels 6, 1, 6, 9, 2 in turn: the second, third and fifth were
refused). Inside the stream each object is followed by the inner pad of
its type (§7).

**Close.** close() writes the current container even when it is empty
(payload length 0: 32 bytes at level 0; at levels 1 to 9 the zlib stream
of no bytes, method 2, 40 bytes with zlib at level 6), except right after
a container that ended exactly full, which stands for it. It then writes
the closing tail as the observed library does (§15): the tail region (the
seek index's version-0 objects and the version-1 objects listing the
metadata documents, one of 60 bytes with none, all type 115, at the level
in force at close, cut into containers of 131072 payload bytes as the
data is) and the final region (the comment attributes set, §15, cut the
same way; one empty container with none), and rewrites all 144 header bytes in place: 0x10 the file
length, 0x18 144 plus 32 plus the uncompressed payload length of each
container, the tail's and the final one's included (pads not counted),
0x20 the number of objects the writer accepted (every object it wrote,
unknown types, caller-written type 115 and each chunk of a metadata
document included; an object it refused is not counted; the tail's own
objects are not), the application values
and level byte as last set, 0x28 the start time exactly as set (zeros
when none), 0x38 by §3, 0x48 the tail region's first container, 0x50 and
0x54 the lengths of the tail and final regions with their pads. Every
field the observed library leaves unspecified is written 0 (container
+28; an entry's last 4 bytes; an attribute object's +44..+47). Each tail object's header is
LOBJ, header size 32, version 1, type 115, client 0, with the flags and
timestamp of the last object written of 32 bytes or more (0 and 0 when
none), as the observed library writes them. A file with no object is the
header, an empty data container at 0x90, the tail container (payload
116 bytes: the two objects without entries) and an empty final container,
356 bytes at level 0 (0x10 = 0x18 = 356, 0x48 = 0xB0, 0x50 = 148, 0x54 =
32, 0x20 = 0), the observed library's no-object file. No tail is written
by a writer that failed (below), nor with a version field below 4010600,
whose 0x48 readers ignore (§15); close() then writes no empty container
either and 0x48..0x57 stay zero, as before blfx wrote tails. A failed
writer's comment attributes are therefore not written: those set before
the failure are named in close()'s error (as lost, or, when the tail's
bytes could be neither cut nor zeroed, as not part of the file's closing
tail), and a set after it is refused with the writer's failure; with a
version field below 4010600 a set is refused too (§15). 0x20 is kept
in 64 bits and written saturated at 2^32 - 1 (reasoning; a file of more
objects was not observed).
After the rewrite close() flushes the sink and closes a file the writer
opened itself. For blfx's own file sinks (create_file_sink() and the files
the writer opens) that flush ends with the operating system's sync to
disk, which set_sync_on_close(false) skips. Its error is the writer's first I/O error, else the first
of these steps that failed; every later failed step (the header rewrite,
the flush, closing the file) is named in its message.

**Flushing.** A flush with bit 0 (flag 1) writes the current container
now, with its pad, so the next object starts a new container; an empty one
is written as an empty container, as the observed library does, except
right after a container that ended exactly full (the observed library
holds a full container until its next write, so that flush writes it and
no empty one; blfx writes a full container at once and marks it); with bit 1
(flag 2) it flushes the sink. The observed library, given flag 1, closed the
container but wrote it only with its next write; with flag 2 alone the file
grew only by the pending pad of the previous container; with 1 and 2 it
closed and wrote the container. Writing the container at once differs only
in when the bytes reach the file, not in what the closed file holds,
except after a level change right after an exact fill (above).

**Metadata documents.** write_metadata (C: BLWriteMetadata) writes a
document as the observed library does (§12.1): its bytes in chunks of at
most 2048, each a type-65 object of source 2, placed in the stream like
any object, and the place of its first byte listed once in the tail's
version-1 objects (§15). Each chunk counts in 0x20 (observed: an object,
a 6000-byte document and an object gave 0x20 = 5) and is the last object
written: a document written last gives the bare start time at 0x38 and 0
at 0x5C (its flags 0, §3), and the tail objects' headers then carry flags
0 and timestamp 0 (observed). Chunks are not counted in the seek index's
placement (observed: a three-chunk document between objects shifted no
entry) and add no key (theirs is 0). A document whose first chunk follows
a container that ended exactly full is listed at (that container, 131072),
as an object is (observed with documents of one and of several chunks);
one whose first chunk crosses a container's end at the container of its
first byte (observed: first chunks placed at payload offsets 131040 and
131068 gave (0x90, 131040) and (0x90, 131068)). blfx
refuses, writing nothing: an empty document; one
of 2^24 bytes or more, whose length would reach the type byte of +36 (the
observed library accepted it, kept the low 24 bits of the length, and its
enumeration returned the first 2048 bytes); a writer whose version field
is below 4010600, which writes no tail to list it; and a document that
would make the tail cost more than blfx's reader accepts with its default
options (§15: each tail object's bytes plus 128, at most 16 MiB), counted
with the seek index at its largest (1000 entries in 13 objects, 24,632
bytes and 26,296 with their costs, since later objects may still grow it)
and the version-1 objects exactly (about 962,000 documents). The observed
library writes any number of documents, but neither of its versions opens
a file holding 125 or more (§15); blfx writes such files, and its
reader opens them and reads their objects with the tail found valid,
and lists the documents back (`blfx::for_each_metadata`, §15,
"Enumerating metadata documents").
No other limit applies. A document whose chunks do not fit the room left
in the current container is copied first, into a buffer the writer keeps,
so that its bytes may lie in memory the sink changes when a container is
written (a memory_sink's own bytes); the document list grows by doubling.
An I/O error partway leaves the writer failed and the chunks before it in
the file as data, listed nowhere.

**A failed flush.** When the sink's flush fails, the writer is failed as
after a failed write (later writes and flushes return that error), but
nothing was torn: every container written is whole and the current
container, which a flush with bit 1 alone leaves open, is still held whole
in memory. Nothing is cut, and close() still writes that container before
it rewrites the header, so the file holds and counts every object accepted
before the flush; close() then returns the flush's error, so the caller
learns that the file may not have reached the disk. A throw from the
sink's flush is treated as any exception (below): the held container is
dropped.

**What blfx refuses to write.** The observed library wrote the caller's
bytes as they were for fixed-size and unknown types, a wrong signature and
16-byte objects included, accepted type 10 and type 115, and returned
success with nothing written for an object of size 0. blfx refuses, with
nothing written, an object shorter than 16 bytes, one without the signature
"LOBJ", one whose size field is below 16 or differs from the bytes given,
and type 10 (a container object inside the stream ends the observed
library's read, §6) unless the caller allows container objects. It also
refuses, as an invalid argument, an object larger than 64 MiB, the largest
object blfx's reader reads with its default options, so that every file
blfx writes reads back with them (no observed limit is claimed: the
observed library's handling of such objects was not tried). Type 115 is
written as an ordinary object. The header size and version are written as
given.

blfx also refuses, as an invalid object and with nothing written, an
object of 32 bytes or more whose time offset reaches 2^63 ns. The offset
is the one the header's last-object time takes (§3 step 2, by the flags'
bits; CAN_and_General §3.1.4): with bit 0 set, the raw timestamp × 10000
ns, judged exactly, so a raw value of 10^17 (10^21 ns, which a 64-bit
product would wrap to about 3.9 × 10^18, below 2^63) is refused; else with
bit 1 set, the raw value in ns; with neither bit (flags 0, 4 or
0x80000000, say) there is no offset and nothing is refused. An object
shorter than 32 bytes holds no timestamp and is not looked at; the header
version is not looked at either. This rule is checked last, after the
rules above, on every path: an object written as bytes, a typed struct
after it is encoded, an object `BLWriteObject` builds from its structure
(which returns 0), and each object `copy()` writes (the copy stops there).
The writer is left as it was, so later writes go on. The observed library
wrote such objects; its Windows and Linux builds, and its two versions,
then wrote different last-object times (§3, §14). The seek key (§16)
takes its unit by bit 0 alone, so it is not this rule: an object with
neither bit is written and keyed by its raw value in ns. The writer's own
objects are not checked: metadata chunks and comment attributes carry
flags 0, and the closing tail's objects the flags and timestamp of an
object the writer accepted.

**After a failed write.** If writing a container fails, the bytes after the
last container written whole may hold a container header whose object size
runs past the end of the file, and the observed library crashed on such a
file (§5). blfx therefore cuts the file back to the end of the last
container written whole (with its pad) inside the call that failed, before
it returns the error. The writer then refuses further writes with that
error, and its close() rewrites the header for the file as it was cut: 0x10
that length, 0x18 over the containers kept, 0x20 the number of objects
whose last byte lies in them (an object cut by the lost container is not
counted; one whose pad alone was lost is), and 0x38 from the last of those
objects, or as for no object when none is (§3). An exception thrown by the
sink or by an allocation while a call is writing is treated the same way.
A sink that cannot be cut back keeps the torn container; the error says so.

**A failure while the tail is written.** close() records where the data
ends before it writes the tail. An error or a throw while it writes the
tail or final region, or a failed header rewrite after them, cuts the sink
back to that end, and the header written describes the data alone
(0x48..0x57 zero, 0x10 the data's end, 0x18 over the data containers);
close() names "writing the closing tail" (or the rewrite's error, and, when
writing the tail-less header fails too, "rewriting the file header after
the cut"). A throw after a good header rewrite (from the sink's flush)
keeps the tail. A sink that cannot be cut back has every byte from the
data's end to the furthest byte a region container's write reached for
(its pad included) overwritten with zeros: the containers it wrote whole
and also the one whose write failed, of which any part may have reached
the file (the zeros past the sink's size are appended, so the sink then
ends there; a custom sink that cannot be cut back may so grow by up to one
container of zeros, after which a strict read ends with corrupt_container
at the data's end). blfx's reader then does not return them as data (other
readers: not traced); when that overwrite fails too, 0x10
is written 0, which is informational only (a reader reports the file not
closed and its length 0; the writer's statistics report file_length 0,
closed), and blfx's reader still reads to the end, returning the kept
containers left whole as data: an accepted residual of a sink whose cut
and write_at both fail after a failed close. A destructor or move
assignment whose close() throws calls close() once more, which finishes
the file this way.

Established by: the observed library's side by the snapshots of §2 and §4
(the file's length and first bytes after creation, setters, objects,
flushes with each flag, and close, and a run that never closed its file),
by the writes of damaged and unusual objects of §6 and §7, and by its reader
on a closed file with its two closing containers cut off and 0x48..0x57
zeroed, and on a file with a container whose size runs past the end of the
file (§5). blfx's side by its own tests: every file
blfx writes is walked container by container and read back.

## 9. Header versions, timestamps and flags

**The three common headers.** After the 16-byte base header (§6) an object
carries one of three blocks, chosen by its type (CAN_and_General §3.1.4 to
§3.1.6; the table in §10 names each type's header):

- Version 1, 32 bytes: flags (+16, 4 bytes), client index (+20, 2 bytes),
  object version (+22, 2 bytes), timestamp (+24, 8 bytes).
- Version 2, 40 bytes: flags (+16), timestamp status (+20, 1 byte), a
  reserved byte (+21), object version (+22), timestamp (+24, 8 bytes),
  original timestamp (+32, 8 bytes). The MOST objects of types 33 to 39, 67
  to 70, 76 to 85 and 95 carry it.
- Version 3, 32 bytes: as version 1, but +20 holds the size of the object's
  static part. Types 128, 139 and 140 carry it, with static sizes 12, 104
  and 112.

Both timestamps are 8 bytes on disk (§6 gives the evidence), as the 2026
edition of CAN_and_General prints them (§3.1.4 to §3.1.6, 8-byte members
since its revision 1.52). The 2021 edition printed them as 4-byte members;
the LIN and MOST documents print 8 bytes.

**Flags, client index, object version, timestamp status.** The flags word
is written exactly as the caller gives it; the documents define 1
(timestamp in 10-microsecond units) and 2 (nanoseconds) (CAN_and_General
§3.1.4). The client index and the object version are written and read
unchanged: values 0x1234 and 0x5678 came back as written. The timestamp
status bits of version 2 (bit 0 original timestamp valid, bit 1 software
timestamp, bit 5 protocol specific; CAN_and_General §3.1.5) are reported
as the raw byte.

**The unit rule: bit 0 decides.** The reference library converts a
timestamp to nanoseconds by bit 0 of the flags alone: with bit 0 set the
timestamp is multiplied by 10000, with any other value it is taken as
nanoseconds, including 0, 4 and 0x80000002, which the documents do not
define; 3 and 0xFFFFFFFF act as 1. blfx's object_header::timestamp_ns()
follows that rule, with three differences of its own:

- A product that does not fit 64 bits gives no value, never a wrapped
  one. 1844674407370955 x 10000 = 18446744073709550000 is the largest that
  fits.
- An object shorter than 32 bytes gives no value: it holds no timestamp.
  The reference library reports a value for it anyway, built from bytes
  left on the read handle. A reading that fits every result (a model, not
  itself observed): each timestamp read and each object a seek examines
  copies that object's first 32 bytes (fewer for a short object) into a
  header copy the handle keeps, and the flags and timestamp are taken from
  that copy. A 24-byte object thus gets its own flags and an earlier
  object's timestamp, a 16-byte object both from earlier; before the first
  copy the handle's copy is uninitialised, and the value observed was 0 or
  arbitrary. blfx keeps no such state.
- Every object of 32 bytes or more holds its flags (+16) and timestamp
  (+24), and blfx decodes them for header versions 1, 2 and 3 (§6). So a
  version-2 object of 32 to 39 bytes has a timestamp, although its
  original timestamp (+32) is missing. That the library reads it too
  follows from the model above, which takes the first 32 bytes of any
  object; a version-2 object of 32 to 39 bytes was not itself observed.
- A header version other than 1, 2 or 3 gives no value, as the library's
  timestamp function fails on such an object. Its seek by time still
  compares such an object by the flags and timestamp at +16 and +24 (header
  versions 0, 4 and 0xFFFF). So, for objects of 32 bytes or more, the
  seek's key is the timestamp at +24 by the same bit-0 unit rule, whatever
  the header version, and timestamp_ns() gives that key wherever it gives
  a value. (Shorter objects get no key in blfx; the library's seek uses
  the left-over bytes above for them.)

The last-object time in the file header (§3) uses a different rule (bits
0 and 1); it is not this one.

Established by: files of three objects (one at 1 ms with flags 2, the case
object with raw timestamp 2000000, one at 3 ms with flags 2) written
through the documented API, one file per case: flags 0, 1, 2, 3, 4,
0x80000002 and 0xFFFFFFFF; objects of 16 and 24 bytes; header versions 0, 4
and 0xFFFF. The library's timestamp function and its seek by time were
called on each; the results were the same on Linux x86-64, 64-bit Windows
and 32-bit Windows. Client index, object version and the 8-byte timestamps:
objects written with chosen header fields, read byte by byte (§6).

**Which header the typed layer decodes.** A typed decode (blfx/visit.hpp)
decodes the header its type's objects carry (the table in §10), whatever
the object's own header-version field says, and flags the object
header_mismatch when the field differs; the field itself is reported as it
is. The reference library does not look at the field when it reads (§6).
A typed decode of a type with the version-2 header also flags
header_mismatch when that header's reserved byte (+21, which the MOST
document says must be 0) is not zero: the header has no field for it and a
typed encode writes it as zero (§11). The reader does not look at that
byte; it flags the object_view header_mismatch only for a differing
version field, as does object_view::from_bytes(), for every type whose header the table
names (not for type 90, nor for a number without a row). An object shorter
than its type's header has no typed form: blfx::visit() passes it on as an
object_view flagged typed_unavailable and typed_decode_failed, and
`decode<T>()` fails with corrupt_object. An object_view itself always
decodes the header by its own version field (§6), once, when the view is
made; a typed decode takes that header when the field is its type's
version and decodes the bytes again only for another version. Changing an
object's bytes under a live view is not supported (a build with
BLFX_DEBUG_VIEWS aborts when a typed decode finds them changed).

## 10. Object type numbers and their evidence class

The number at +12 of every object names its type. The published documents
give each object's name and fields, but not its number; the numbers below
are what files written through the reference library hold, each with the
evidence classes of §1. Header is the header version and size the type's
objects carry (§9).

| Type | Object (published name) | Header | Evidence |
|---|---|---|---|
| 1 | VBLCANMessage | 1/32 | C |
| 2 | VBLCANErrorFrame | 1/32 | C |
| 3 | VBLCANOverloadFrame | 1/32 | C |
| 4 | VBLCANDriverStatistic | 1/32 | C, L |
| 5 | VBLAppTrigger | 1/32 | C |
| 6, 7, 8, 9 | VBLEnvironmentVariable (integer, double, string, data) | 1/32 | W, R |
| 10 | log container (no published object) | 1/16 | W, L |
| 11 | VBLLINMessage | 1/32 | C |
| 12 | VBLLINCRCError | 1/32 | C |
| 13 | VBLLINDLCInfo | 1/32 | C |
| 14 | VBLLINReceiveError | 1/32 | C |
| 15 | VBLLINSendError | 1/32 | C |
| 16 | VBLLINSlaveTimeout | 1/32 | C |
| 17 | VBLLINSchedulerModeChange | 1/32 | C |
| 18 | VBLLINSyncError | 1/32 | C |
| 19 | VBLLINBaudrateEvent | 1/32 | C |
| 20 | VBLLINSleepModeEvent | 1/32 | C |
| 21 | VBLLINWakeupEvent | 1/32 | C |
| 22 | VBLMOSTSpy | 1/32 | C |
| 23 | VBLMOSTCtrl | 1/32 | C |
| 24 | VBLMOSTLightLock | 1/32 | C |
| 25 | VBLMOSTStatistic | 1/32 | C |
| 29 | VBLFLEXRAYData (no published layout) | 1/32 | C |
| 30 | VBLFLEXRAYSync (no published layout) | 1/32 | C |
| 31 | VBLCANDriverError | 1/32 | C, L |
| 32 | VBLMOSTPkt (no published layout) | 1/32 | W, R |
| 33 | VBLMOSTPkt2 | 2/40 | W, R |
| 34 | VBLMOSTHWMode | 2/40 | C |
| 35 | VBLMOSTReg | 2/40 | C |
| 36 | VBLMOSTGenReg | 2/40 | C |
| 37 | VBLMOSTNetState | 2/40 | C |
| 38 | VBLMOSTDataLost | 2/40 | C |
| 39 | VBLMOSTTrigger | 2/40 | C |
| 40 | VBLFLEXRAYV6StartCycleEvent | 1/32 | C |
| 41 | VBLFLEXRAYV6Message | 1/32 | C |
| 42 | VBLLINChecksumInfo | 1/32 | C |
| 43 | VBLLINSpikeEvent | 1/32 | C |
| 44 | VBLCANDriverHwSync | 1/32 | C |
| 45 | VBLFLEXRAYStatusEvent (no published layout) | 1/32 | C |
| 46 | VBLGPSEvent | 1/32 | C |
| 47 | VBLFLEXRAYVFrError | 1/32 | C |
| 48 | VBLFLEXRAYVFrStatus | 1/32 | C |
| 49 | VBLFLEXRAYVFrStartCycle | 1/32 | C |
| 50 | VBLFLEXRAYVFrReceiveMsg | 1/32 | C |
| 54 | VBLLINStatisticEvent | 1/32 | C |
| 57 | VBLLINMessage2 | 1/32 | C |
| 58 | VBLLINSendError2 | 1/32 | C |
| 59 | VBLLINSyncError2 | 1/32 | C |
| 60 | VBLLINCRCError2 | 1/32 | C |
| 61 | VBLLINReceiveError2 | 1/32 | C |
| 62 | VBLLINWakeupEvent2 | 1/32 | C |
| 63 | VBLLINSpikeEvent2 | 1/32 | C |
| 64 | VBLLINLongDomSignalEvent | 1/32 | C |
| 65 | VBLAppText | 1/32 | W, R, L |
| 66 | VBLFLEXRAYVFrReceiveMsgEx | 1/32 | C |
| 67 | VBLMOSTStatisticEx | 2/40 | C |
| 68 | VBLMOSTTxLight | 2/40 | C |
| 69 | VBLMOSTAllocTab | 2/40 | W, R |
| 70 | VBLMOSTStress | 2/40 | C |
| 71 | VBLEthernetFrame | 1/32 | W, R, L |
| 72 | VBLSystemVariable | 1/32 | W, R, L |
| 73 | VBLCANErrorFrameExt | 1/32 | C |
| 74 | VBLCANDriverErrorExt | 1/32 | C |
| 75 | VBLLINLongDomSignalEvent2 | 1/32 | C |
| 76 | VBLMOST150Message | 2/40 | W, R |
| 77 | VBLMOST150Pkt | 2/40 | W, R |
| 78 | VBLMOSTEthernetPkt | 2/40 | W, R |
| 79 | VBLMOST150MessageFragment | 2/40 | W, R |
| 80 | VBLMOST150PktFragment | 2/40 | W, R |
| 81 | VBLMOSTEthernetPktFragment | 2/40 | W, R |
| 82 | VBLMOSTSystemEvent | 2/40 | C |
| 83 | VBLMOST150AllocTab | 2/40 | W, R |
| 84 | VBLMOST50Message | 2/40 | W, R |
| 85 | VBLMOST50Pkt | 2/40 | W, R |
| 86 | VBLCANMessage2 | 1/32 | C |
| 87 | VBLLINUnexpectedWakeup | 1/32 | C |
| 88 | VBLLINShortOrSlowResponse | 1/32 | C |
| 89 | VBLLINDisturbanceEvent | 1/32 | C |
| 92 | VBLEventComment | 1/32 | W, R |
| 93 | VBLWlanFrame | 1/32 | W, R |
| 94 | VBLWlanStatistic | 1/32 | C |
| 95 | VBLMOSTEcl | 2/40 | C |
| 96 | VBLGlobalMarker | 1/32 | W, R |
| 97 | VBLAfdxFrame | 1/32 | W, R |
| 98 | VBLAfdxStatistic | 1/32 | C |
| 100 | VBLCANFDMessage (no published layout) | 1/32 | C |
| 101 | VBLCANFDMessage64 | 1/32 | C, L |
| 102 | VBLEthernetRxError | 1/32 | W, R |
| 103 | VBLEthernetStatus | 1/32 | C, L |
| 104 | VBLCANFDErrorFrame64 | 1/32 | C, L |
| 105 | VBLLINShortOrSlowResponse2 | 1/32 | C |
| 106 | VBLAfdxStatus | 1/32 | C |
| 107 | VBLAfdxBusStatistic | 1/32 | C |
| 108 | VBLVideoSync (2026 edition) | 1/32 | C |
| 109 | VBLAfdxErrorEvent | 1/32 | C |
| 110 | VBLA429ErrorEvent | 1/32 | C |
| 111 | VBLA429Status | 1/32 | C |
| 112 | VBLA429BusStatistic | 1/32 | C |
| 113 | VBLA429Message | 1/32 | C |
| 114 | VBLEthernetStatistic | 1/32 | C, L |
| 115 | the library's tail index objects (no published object) | 1/32 | written by the library itself, L |
| 118 | VBLTestStructure | 1/32 | W, R |
| 119 | VBLDiagRequestInterpretation | 1/32 | W, R, L |
| 120 | VBLEthernetFrameEx | 1/32 | W, R, L |
| 121 | VBLEthernetFrameForwarded (the object of 120) | 1/32 | W, R |
| 122 | VBLEthernetErrorEx | 1/32 | W, R |
| 123 | VBLEthernetErrorForwarded (the object of 122) | 1/32 | W, R |
| 125 | VBLDataLostBegin | 1/32 | C, L |
| 126 | VBLDataLostEnd | 1/32 | C, L |
| 127 | VBLWaterMarkEvent | 1/32 | C, L |
| 128 | VBLTriggerCondition | 3/32 | W, R |
| 129 | VBLCANSettingsChanged | 1/32 | C |
| 133 | VBLEthernetPhyState | 1/32 | C, L |
| 134 | VBLMacsecStatus (2026 edition) | 1/32 | C |
| 136 | VBL10BaseT1SStatus (2026 edition) | 1/32 | C |
| 137 | VBL10BaseT1SStatistic (2026 edition) | 1/32 | C |
| 138 | VBLTunnelProtocolDecoderEvent (2026 edition) | 1/32 | C |
| 139 | VBLCANXLChannelFrame (2026 edition) | 3/32 | C, W, R |
| 140 | VBLCANXLChannelErrorFrame (2026 edition) | 3/32 | C, W, R |
| 141 | VBL10BaseT1SCycleStatistic (2026 edition) | 1/32 | C |

Remarks:
- The rows marked 2026 edition are objects the 2026 documents add. Their
  numbers are those of the constants the 2026 version of the reference
  interface (binlog 5.9.2) names for them; that library wrote objects of
  the six fixed-size numbers verbatim with the caller's header and size,
  as for every C row, and built objects of 139 and 140 from their
  structures as for every W row (version-3 header, the size on disk; read
  back through it, R), while the earlier version (5.5.6) knows none of
  them and writes them as unknown numbers.
- The sync status event (VBLSyncStatusEvent, CAN_and_General §3.38,
  available from CANoe/CANalyzer 18.0 by the document) has no row. The
  document names its constant, BL_OBJ_TYPE_SYNC_STATUS_EVENT, but gives it
  no value, and neither version of the reference interface defines that
  constant or the event's structure. An object of whatever number such an
  event is written with is read and written as an opaque object, header
  and bytes as found. No log known to hold such an event was available;
  no number is known.
- For the C rows the header and the object size were equally the
  caller's (the size of the structure the program wrote, echoed by the
  library); where an L mark is added, real logs confirm the size (§11).
- The FlexRay document names no type constants, so every FlexRay row is C.
  CAN_and_General §3.13 names another object's constant in its symbol
  line, and LIN §3.2.7 names the checksum-info constant; the numbers in the
  table are those of the interface's constant for each object itself (129
  and 43). CAN_and_General §3.27 and §3.28 name one constant; the §3.28
  object (VBLAfdxStatus, which holds the §3.27 line status) was written
  with it.
- Type 90 is not in the documents; what was observed of it is only its
  padding (§7), and blfx knows it by that alone. blfx reads it, and every number
  not in the table, as an opaque object.
- Numbers seen nowhere: no other number than 10, 115 and those above
  appeared in the scanned parts of real logs.

Established by: one object of each documented type written through the
documented API (with 3-, 5- and 7-byte variable parts of distinct byte
patterns for the variable-length types), the files inspected byte by byte
and read back through the API, on Linux x86-64 and 64-bit Windows; the
size and pointer handling that gives W and R is described in §11; real
measurement logs scanned for structure only (types, sizes, header fields).

## 11. Disk and memory forms

**Fixed-size objects.** On disk a fixed-size object is byte for byte the
C structure of the reference library's 64-bit interface, tail padding
included; on 32-bit Windows those structures are the same, since they hold
no pointers. Real logs agree: every type-4 object is 64 bytes, 31 is 40,
103 is 56, 114 is 104, 125 is 40, 126 is 56, 127 is 40 and 133 is 40, which
for 4, 114, 125, 127 and 133 differs from a layout without alignment
padding.

**Variable-length objects.** The C structures hold pointers to their
variable parts; files hold no pointers. On disk the object is a fixed part
followed directly by the variable parts, in the order the document lists
the pointer members, with no terminator or padding between them; the inner
pad of §7 follows the whole object. The fixed part is the 32-bit (4-byte
pointer) form of the structure:

- the whole 32-bit structure, its 4-byte pointer slots zero and its tail
  padding included, for types 6 to 9, 32, 33, 65, 69, 71, 72, 76 to 81, 83
  to 85, 92, 93, 96 and 97;
- that structure up to its first pointer member for types 102, 118, 119,
  120 to 123, 128, 139 and 140.

| Types | Variable parts start at | Bytes before the start | Parts, in order |
|---|---|---|---|
| 6 to 9 | 48 | 40..47 zero | name, data |
| 32 | 64 | zero pointer slot | packet data |
| 33, 76, 77, 84, 85 | 72 | zero pointer slot | packet or message data |
| 65 | 48 | 44..47 zero on the documented API path; unspecified in the library's own attribute objects (§15) | text |
| 69 | 48 | zero pointer slot | table data |
| 71 | 64 | 56..63 zero | payload |
| 72 | 64 | 56..63 zero | name, data |
| 78, 81 | 88 | zero pointer slot (78: and 84..87 tail padding) | packet data, first data |
| 79, 80 | 80 | zero pointer slot | first data |
| 83 | 56 | zero pointer slot and 52..55 tail padding | table data |
| 92 | 48 | 40..47 zero | text |
| 93 | 48 | 44..47 zero | frame data |
| 96 | 72 | 60..71 zero | group name, marker name, description |
| 97 | 72 | 66..71 zero | payload |
| 102 | 52 | none | frame data |
| 118 | 60 | none | executing object name, name, text |
| 119 | 56 | none | ECU qualifier, variant qualifier, service qualifier |
| 120 to 123 | 64 | none | frame data |
| 128 | 44 | none | trigger block name, trigger condition |
| 139 | 136 | none | data |
| 140 | 144 | none | data |

The bytes before the start are written as zero by blfx and kept as they
are on read. Each part's length is its length member (bytes; for type 118
characters, §14). The CAN FD 64 objects (101, 104) carry their data and
extension block differently (§13).

Established by: each variable-length type written through the documented
API with 3-, 5- and 7-byte (or 3 + 4) parts of distinct byte patterns,
the files inspected (the parts follow the fixed part directly, and the
fixed part's size equals the 32-bit structure, or its prefix up to the
first pointer, as measured), then read back; the library rewrote the size
of objects of these types from the fixed part and the lengths, or checked
it, and rebuilt the pointers on read (the W and R classes of §10).

**What a typed decode does with the bytes it is given.** The reference
library does not check the size of fixed-size objects when it reads them
(a type-86 object written with 40 or 57 bytes came back with that size),
and files carry shorter, older forms of some objects. So blfx's typed
decode is bounded by the object's size (osz) alone, never by its type's
structure size:

- A member lying wholly inside the object is present; a member lying
  wholly or partly at or past osz is absent. Nothing at or past osz is
  read.
- An object shorter than its type's header (§9) has no typed form.
- A variable-length object shorter than its fixed part has no variable
  parts, is flagged fixed_part_short, and its length members are not used
  (osz minus the start is never formed below the start).
- Otherwise the parts are taken in order from the start; the lengths are
  summed in 64 bits, and if the start plus the sum passes osz the decode
  fails with corrupt_object (the object itself is still read and can be
  skipped or written back).
- When a typed decode fails, for either reason above, blfx::visit() passes
  the object on as an object_view flagged typed_decode_failed (and
  typed_unavailable when it is shorter than its type's header);
  `decode<T>()` returns the error.
- The layout rows a decode or encode uses are blfx's own tables, not file
  data: each length member is 2 or 4 bytes wide, lies inside the fixed
  part and counts units of at least one byte. A row breaking that is an
  internal error that stops the process, whatever the object's size.
- Bytes past the last part (variable-length types) or past the end of the
  last present member (fixed-size types; past the header when no member is
  present) are the object's trailing bytes, kept and written back by the
  encoder right after that member. For a fixed-size type they include the
  structure's tail padding, a short object's partial last member, and any
  bytes past the structure. The reference library writes a fixed-size
  object as the caller's structure bytes, unchanged (§12.1), so non-zero
  tail padding is normal in real files, and a typed decode then encode
  neither drops nor invents a byte there.
- A fixed-size object shorter than its structure is flagged
  fixed_part_short. The encoder writes the decoded extent (the last present
  member, then the trailing bytes), byte for byte, and widens the object
  with zeros to the whole structure only when every member is present and
  the struct does not carry fixed_part_short (a struct built in code).
  A struct whose last members are absent is written up to its last present
  member; an absent member before a present one (which no decode produces)
  is written as zero.
- The trailing bytes always start at the end of the last present member,
  also in a struct built or changed in code, so an encode then decode does
  not always give the same struct back, though the object written is
  well-formed. When the last members are absent and the trailing bytes are
  long enough to cover one of them whole, those bytes are written where the
  absent members belong and a reader reads them back as members: a 40-byte
  type 86 given 16 trailing bytes encodes as 56 bytes and reads back with
  every member present and no trailing bytes. (A decoded short object
  never does this: its trailing bytes end before its first absent member
  does.) When every member is present (no fixed_part_short) and the
  trailing bytes are shorter than the structure's tail padding, they are
  written at the last member's end, not at the structure's end, and the
  zeros that widen the object follow them: a type 2 (members ending at 36)
  given 2 trailing bytes encodes as 40 bytes and reads back with 4 trailing
  bytes, the last two zero.
- An alignment gap between two present members (type 129's byte 35, §12.1)
  is not a member and not trailing: it is written as zero, and a non-zero
  byte there does not survive a decode then encode. The same holds for an
  alignment gap inside a present member that is itself a structure (the
  AFDX line status of type 106, §12.1): that member is decoded as its
  members, and its gap is written as zero. (A byte-for-byte copy of any
  object is the untyped write, which keeps every byte.)

**What a typed encode writes.** The encoder writes each length member from
the size of its part, never from the struct's own length member, and
refuses (invalid_object) a part too long for its length member's width (2
or 4 bytes) and an object that would pass 2^32 - 1 bytes, the largest its
size field holds; all size arithmetic is done in 64 bits. It writes the
header its type's objects carry (§9), zero bytes in the gaps and pointer
slots, and the trailing bytes. The header size and version written are
always the type's, not the fields the decoded object carried, and version
2's reserved byte (+21) is written as zero. A decode then encode reproduces
the input byte for byte when the input was in this canonical form (zero
interior gaps and pointer slots); an object flagged header_mismatch (a
version field other than its type's, or a non-zero byte +21 under the
version-2 header, §9), or one whose header size field or an interior gap
byte was not its canonical value, comes back with those bytes changed. For the fixed-size types the encoder may write into the very
buffer the decoded struct's trailing bytes point into (it moves them first).

**What a variable-length typed decode and encode do.** A variable-length
object is decoded and encoded through the same member rule as a fixed-size
one, plus its parts:

- Its members (length members included) are present when the object holds
  them whole. An object shorter than its fixed part is flagged
  fixed_part_short, has no parts, and its trailing bytes run from the last
  present member's end, as for a fixed-size object; whatever its length
  members hold is not used.
- Otherwise the parts follow the fixed part, and the trailing bytes are
  those after the last part. Type 118 is the exception: its lengths count wide
  characters of a width its size decides, and its texts must end exactly
  at the object's end (§14).
- The encoder writes a struct flagged fixed_part_short as it was decoded:
  the header, the present members (length members as the struct holds them)
  and the trailing bytes; a decode then encode of such an object gives it
  back byte for byte, except a gap between two present members (written as
  zero), the word at +20 of types 128, 139 and 140 (written as 12, 104
  and 112, as below) and, when the
  object holds it, the structure length of types 120 to 123 (written as
  30, §12.2). Such a struct holding a part is refused (invalid_object): the flag
  must be cleared to write parts. So is one whose extent (last present
  member's end plus trailing bytes) reaches the fixed part's size: a reader
  would take it as a whole fixed part and read its length members as parts
  (an event comment, type 92, with both members, a text length of 100 and
  20 trailing bytes would be a 60-byte object whose text runs past its
  end). A decoded short object ends below the fixed part (at fixed part - 1
  at most), so it always re-encodes; one cut at fixed part - 1 and given
  one more trailing byte is refused. (A fixed-size type has no such
  refusal: every object from 32 bytes decodes, so a short struct written
  past its structure reads back well-formed, as above.)
- Any other struct is written as its whole fixed part, gaps, pointer slots
  and absent members zero, each length member from its part's size (an
  absent part is written as empty), the parts back to back, then the
  trailing bytes. Non-zero bytes in a gap or pointer slot therefore come
  back as zero, the word at +20 of types 128, 139 and 140 (the static
  size, §12.1) is written as 12, 104 and 112, and the structure length of
  types 120 to 123 (§12.2) as 30
  whatever was read; everything else comes back as it was.
- The trailing bytes may lie in the output buffer (they are moved first, as
  for the fixed-size types); a part lying in the output buffer is refused
  (invalid_argument) before anything is written.

**Versioned layouts.** Some documents print several versions of one
object, each adding members at the end: the Ethernet status (§12.2) and the
LIN objects 17, 57, 58, 60 and 61 (§12.4). For each of them every member of
every older version sits at the same offset and width in the measured
structure of the newest version (checked member by member against the
document's version tables, laid out by natural alignment), so an older
object is a byte prefix of the newest one. blfx therefore has one struct
per object, the newest layout, and reads an older object by the member
rule above: the members it holds are present, the newer ones absent, and
an object shorter than the newest structure is flagged fixed_part_short
like any short object, so it re-encodes at its own size, byte for byte.
Where an older version's tail padding holds a newer member, the size
cannot tell the two versions apart and that member is present, holding the
older object's padding bytes (§12.4 lists the cases). Where all versions
have one size (LIN type 17), the header's object version decides which of
the later members exist (§12.4); their bytes otherwise stay trailing
bytes. A struct built in code is written by the same extent rule: its
newest form when every member is set, else up to its last present member.
Set to an older version's members, it is written at that version's size
only when that version has no tail padding; otherwise it ends at its last
member (a type-57 struct with version 1's members is 164 bytes, not 168),
unless the newer member lying in that padding is set too (§12.4). Its
object version (+22) is the newest the document names unless the caller
sets another; a decoded object keeps its own.

## 12. Per-type notes

What each published document leaves out for its own objects, one
subsection per document (12.1 to 12.6), and the types no document gives a
member table (12.7).

### 12.1 CAN and general objects

**Fixed-size CAN objects** (types 1 to 5, 31, 44, 73, 74, 86, 129). On disk
each is its 64-bit C structure (§11); the structures hold no pointers, so the
32-bit Windows structures have the same offsets and sizes. Members, in
order, with offset and width in bytes after the 32-byte version-1 header:

| Type | Object (CAN_and_General §) | Members | Size | Bytes that are not members |
|---|---|---|---|---|
| 1 | CAN message (§3.2.1) | channel 32/2, flags 34/1, DLC 35/1, ID 36/4, data 40/8 | 48 | none |
| 2 | CAN error frame (§3.5) | channel 32/2, length 34/2 | 40 | 36..39 tail padding |
| 3 | CAN overload frame (§3.8) | channel 32/2, dummy 34/2 | 40 | 36..39 tail padding |
| 4 | CAN driver statistic (§3.9) | channel 32/2, bus load 34/2, then six 4-byte counters at 36, 40, 44, 48, 52, 56 | 64 | 60..63 tail padding |
| 5 | application trigger (§3.20) | pre-trigger time 32/**8**, post-trigger time 40/**8**, channel 48/2, flags 50/2, reserved 52/4 | 56 | none |
| 31 | CAN driver error (§3.10) | channel 32/2, TX errors 34/1, RX errors 35/1, error code 36/4 | 40 | none |
| 44 | CAN driver hardware sync (§3.12) | channel 32/2, flags 34/1, dummy 35/1 | 40 | 36..39 tail padding |
| 73 | CAN error frame, extended (§3.6) | channel 32/2, length 34/2, flags 36/4, ECC 40/1, position 41/1, DLC 42/1, reserved 43/1, frame length in ns 44/4, ID 48/4, extended flags 52/2, reserved 54/2, data 56/8 | 64 | none |
| 74 | CAN driver error, extended (§3.11) | channel 32/2, TX errors 34/1, RX errors 35/1, error code 36/4, flags 40/4, state 44/1, reserved 45/1, 46/2, 48/16 (four 4-byte values) | 64 | none |
| 86 | CAN message 2 (§3.3) | as type 1 to 47, then frame length 48/4, bit count 52/1, reserved 53/1, 54/2 | 56 | none |
| 129 | CAN settings changed (§3.13) | channel 32/2, change type 34/1, bit timings 36/8 (arbitration 36/4, data 40/4) | 48 | 35 alignment gap, 44..47 tail padding |

Every offset is the natural alignment of the documented member types as
the 2026 edition prints them. In type 5 the 2021 edition printed the two
trigger times as 4-byte members (a 48-byte object); they are 8 bytes wide,
at 32 and 40, and the object is 56 bytes, as measured and as the 2026
edition prints them (§3.20). The documents list every member of these
structures; none is unnamed.

Further facts blfx relies on:

- The flags byte of types 1 and 86 follows the document's bit table (bit 7
  remote frame, bit 6 wake-up, bit 5 single-wire, bits 0 to 3 direction).
  The document's extraction lines for the wake-up and single-wire bits mask
  bit 7 (in the 2026 edition as in the 2021 one, §3.1.1), which contradicts
  that table and the document's own composing line; the reference
  library's helpers take bit 6 and bit 5. The 2026 edition no longer
  defines the composing macro with two arguments (direction and remote
  frame), though its example still calls it; the reference interface
  still has it (§17).
- The identifier of types 1, 73 and 86 is stored as found, all 32 bits.
  The library manual (§4.1) states for the CAN message (type 1,
  VBLCANMessage) that an extended identifier is marked by setting the
  highest bit of the identifier member (its example writes the extended
  identifier 0x100 as 0x80000100); blfx reads types 73 and 86 the same
  way. In all three it neither sets nor clears that bit and gives it no
  meaning of its own.
- The DLC of types 1 and 86 is stored as found; the data member is always 8
  bytes, and blfx's valid_data() gives the first min(DLC, 8) of them (a DLC
  above 8 says nothing about further bytes: the object holds none). The
  document states a maximum for it: it counts the frame's valid data bytes,
  at most 8, beside the 8-byte data array (§3.2.1, §3.3).
  A DLC above 8 flags the decoded struct `exceeds_documented_max`; the data
  array is held whole, the DLC is kept as found, and such a struct is still
  written. A short object that holds the DLC is judged by it; one cut before
  it is not flagged. The table of DLC codes 9 to 15 belongs to the CAN FD 64
  message (§3.4), not to these two types.
- The error code of types 31 and 74 holds the driver error codes of
  §3.1.2. The 2026 edition's tables for them (§3.10, §3.11) say "See 3.12",
  which is the hardware sync event; the 2021 edition referred them to
  §3.1.2.
- Type 73's DLC is described as the DLC of the damaged message (§3.6),
  with no stated maximum and a note that the DLC of a disturbed message may
  not be valid; it is kept as found and not flagged. No other of these
  eleven types has a count with a stated maximum (the documents allow the
  error frame lengths of types 2 and 73 to be zero).
- Type 129's change type is an unsigned byte; the value the document lists
  as -1 for an invalid change is 0xFF.
- Type numbers: all eleven are class C (§10); 4 and 31 are also class L.
- The reference library does not check these objects' sizes on read: a
  type-86 object written with 40 or 57 bytes was read back with that size
  (§11), so blfx decodes shorter objects with the later members absent and
  keeps every byte after the last present member as trailing.
- Tail padding (types 2, 3, 4, 44, 129) is part of the trailing bytes and
  written back as found; a cut inside it (a 38-byte type 2) is written back
  at its own size. Type 129's byte 35 is the only interior alignment gap of
  these eleven structures: it is trailing (kept) while the bit timings at
  36 are absent, and is written as zero once they are present (§11).

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical for
these types, natural alignment throughout); the library writes a fixed-size
object as the caller's structure bytes, unchanged, and the object sizes in
its files equal the structure sizes, tail padding included (§11); real logs
held types 4 and 31 at 64 and 40 bytes in every occurrence; the library's
flag helpers were evaluated on every single-bit input and on mixed values
(the wake-up helper gives bit 6, the single-wire helper bit 5, the remote
helper bit 7, the direction helper bits 0 to 3; the composing helper gives
0xE1 for direction 1 with all three bits set and 0xEF with every argument
0xFF).

**Fixed-size general, AFDX and A429 objects** (types 46, 94, 98, 106 to
113, 125 to 127, 138). As for the CAN objects, each is on disk its 64-bit C
structure (§11), the same on 32-bit Windows (no pointers). Members, in
order, with offset and width in bytes after the 32-byte version-1 header:

| Type | Object (CAN_and_General §) | Members | Size | Bytes that are not members |
|---|---|---|---|---|
| 46 | GPS event (§3.16) | flags 32/4, channel 36/2, reserved 38/2, then five 8-byte doubles at 40, 48, 56, 64, 72 (latitude, longitude, altitude, speed, course) | 80 | none |
| 94 | WLAN statistic (§3.18) | channel 32/2, flags 34/2, then six 4-byte counters at 36 to 56 | 64 | 60..63 tail padding |
| 98 | AFDX statistic (§3.25) | channel 32/2, flags 34/2, then thirteen 4-byte values at 36 to 84 (six counters, three redundancy and integrity counters, average period, average jitter, virtual link ID, duration) | 88 | none |
| 106 | AFDX status (§3.28) | channel 32/2, line A status 36/16, line B status 52/16 | 72 | 34..35 alignment gap, inside each line status its bytes 10..11 (46..47, 62..63), 68..71 tail padding |
| 107 | AFDX bus statistic (§3.26) | channel 32/2, flags 34/2, then twelve 4-byte values at 36 to 80 (duration and counters), line 84/1, link status 85/1, link speed 86/2, link losses 88/2 | 96 | 90..95 tail padding |
| 109 | AFDX error event (§3.29) | channel 32/2, error level 34/2, source identifier 36/4, error text 40/512, error attributes 552/512 | 1064 | none |
| 110 | A429 error event (§3.31) | channel 32/2, error type 34/2, source identifier 36/4, error reason 40/4, error text 44/512, error attributes 556/512 | 1072 | 1068..1071 tail padding |
| 111 | A429 status (§3.32) | channel 32/2, direction 34/1, parity 36/2, minimum gap 40/4, bitrate 44/4, minimum bitrate 48/4, maximum bitrate 52/4 | 56 | 35 and 38..39 alignment gaps |
| 112 | A429 bus statistic (§3.33) | channel 32/2, direction 34/1, bus load 36/4, valid words 40/4, invalid words 44/4, bitrate 48/4, ten 2-byte error counters at 52 to 70, label counts 72/512 (256 2-byte counters, index = label) | 584 | 35 alignment gap |
| 113 | A429 message (§3.30) | A429 data 32/4, channel 36/2, direction 38/1, **unlisted byte 39/1**, bitrate 40/4, error reason 44/4 (**signed**), error position 48/2, frame gap **56/8**, frame length 64/4, message control 68/2, cycle time 72/4, error 76/4, length of the last bit 80/4 | **88** | 50..55 and 70..71 alignment gaps, 84..87 tail padding |
| 125 | data lost, begin (§3.35) | queue identifier 32/4 | 40 | 36..39 tail padding |
| 126 | data lost, end (§3.36) | queue identifier 32/4, first lost object's time stamp **40/8**, number of lost events 48/4 | **56** | 36..39 alignment gap, 52..55 tail padding |
| 127 | water mark event (§3.37) | queue state 32/4 | 40 | 36..39 tail padding |
| 138 | tunnel protocol decoder event (§3.41, 2026 edition) | decoder type 32/4, event type 36/4, device ID 40/4, stream ID 44/4, interface ID 48/4 | 56 | 52..55 tail padding |
| 108 | video sync (§3.42, 2026 edition) | frame number 32/8 | 40 | none |

The AFDX line status (§3.27), held twice by type 106, is a 16-byte structure
of its own: flags 0/2, then link status, Ethernet PHY, duplex, MDI,
connector, clock mode, pairs and a reserved byte at 2 to 9 (one byte each),
an alignment gap at 10..11, and the bitrate at 12/4.

Every offset is the natural alignment of the documented member types except
where the measured structures differ from the documents' tables:

- Type 113: the document lists no member between the direction (38) and the
  bitrate and prints the error reason as unsigned; the 2021 edition also
  printed the frame gap as a 4-byte member (a natural reading of it gives an
  80-byte object with the frame gap at 52), the 2026 edition as an 8-byte
  one. Measured, the structure holds an unlisted byte at 39 (a real member,
  not padding; blfx names it reserved_39 and keeps it), the error reason is
  a signed 4-byte value, the frame gap an 8-byte value at 56, and the
  object is 88 bytes.
- Type 126: the 2021 edition printed the first lost object's time stamp as
  a 4-byte member (a 48-byte object); it is 8 bytes wide, at 40, and the
  object is 56 bytes, which real logs confirm and the 2026 edition prints.

Further facts blfx relies on:

- Type 46's latitude and longitude ranges are printed the other way round
  from the usual convention (latitude -180 to 180, longitude -90 to 90).
  blfx stores both values as found and checks no range; a double's bit
  pattern (a NaN's included) is kept through a decode then encode.
- The direction byte of types 111 and 112 is 0 for Rx and 1 for Tx (§3.32,
  §3.33); the 2021 edition printed the Tx value as the letter "l". blfx
  keeps the byte as found.
- The char[512] text members of types 109 and 110 are kept as their 512 raw
  bytes. Their text is the bytes up to the first NUL, never past the
  member's 512 bytes; files store no terminator beyond the member, so a
  member holding no NUL is all text. The documents name no character
  encoding.
- Type 98's three redundancy and integrity counters (at 60, 64, 68) carry
  the names the document prints; the reference library's interface spells
  two of them differently (§17).
- Type numbers: all fifteen are class C (§10); 125, 126 and 127 are also
  class L.
- Types 108 and 138 come from the 2026 edition (§3.42 and §3.41; the
  document states type 138's objects available from CANoe/CANalyzer 19.0
  and names no version for type 108). Video sync matches
  a video frame number to the time stamp in its header; the tunnel
  protocol decoder event reports errors, warnings or information of a
  tunnel protocol decoder channel, its decoder and event types being
  internal identifiers (§3.41). The document names the header member mBase;
  the interface calls it mHeader, as in every other structure. blfx keeps
  every value as found.
- As for the CAN objects, the reference library does not check these
  objects' sizes on read: shorter objects decode with the later members
  absent, and every byte after the last present member is kept as trailing
  (§11). The alignment gaps above are written as zero once the members
  around them are present (§11); for type 106 that includes each line
  status's bytes 10..11 whenever that line status is present.

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical for
these types, natural alignment over the measured member types, the unlisted
byte of type 113 included); objects of each type written through the
documented interface came back with those sizes; real logs held types 125,
126 and 127 at 40, 56 and 40 bytes in every occurrence (§11). Types 108 and
138 were measured on the 2026 version of the interface (binlog 5.9.2) on
Linux x86-64 and 64-bit Windows, the same on both, with no member at the
tail padding of 138; no 32-bit library of that version exists, so their
32-bit layout is taken to be the same by the rule above (they hold no
pointer), unverified (§20).

**Variable-length general objects** (types 6 to 9, 65, 72, 92, 93, 96, 97
and 128). On disk each is its fixed part, the 32-bit C structure with its
4-byte pointer slots zero (for type 128 that structure up to its first
pointer), then the parts back to back in the order the document lists the
pointer members, without terminators (§11). Members of the fixed part, in
order, with offset and width in bytes after the 32-byte header (version 1;
version 3 for type 128):

| Type | Object (CAN_and_General §) | Members | Fixed part | Bytes that are not members | Parts (length member) |
|---|---|---|---|---|---|
| 6 to 9 | environment variable (§3.14) | name length 32/4, data length 36/4 | 48 | 40..47 pointer slots | name (32), data (36) |
| 65 | application text (§3.21) | source 32/4, reserved 36/4, text length 40/4 | 48 | 44..47 pointer slot | text (40) |
| 72 | system variable (§3.15) | type 32/4, representation 36/4, reserved 40/8 (two 4-byte values), name length 48/4, data length 52/4 | 64 | 56..63 pointer slots | name (48), data (52) |
| 92 | event comment (§3.22) | commented event type 32/4, text length 36/4 | 48 | 40..43 pointer slot, 44..47 the 32-bit structure's tail padding | text (36) |
| 93 | WLAN frame (§3.17) | channel 32/2, flags 34/2, direction 36/1, radio channel 37/1, signal strength 38/2 (signed), signal quality 40/2, frame length 42/**2** | 48 | 44..47 pointer slot | frame data (42) |
| 96 | global marker (§3.23) | commented event type 32/4, foreground colour 36/4, background colour 40/4, relocatable 44/1, group name length 48/4, marker name length 52/4, description length 56/4 | 72 | 45..47 alignment gap, 60..71 pointer slots | group name (48), marker name (52), description (56) |
| 97 | AFDX frame (§3.24) | source address 32/6, channel 38/2, destination address 40/6, direction 46/2, EtherType 48/2, TPID 50/2, TCI 52/2, Ethernet channel 54/1, AFDX flags 56/2, BAG 60/4, payload length 64/**2** | 72 | 55, 58..59 and 66..67 alignment gaps, 68..71 pointer slot | payload (64) |
| 128 | trigger condition (§3.19) | state 32/4, trigger block name length 36/4, trigger condition length 40/4 | 44 | none | trigger block name (36), trigger condition (40) |

On 64-bit targets the C structures are 56, 56, 72, 48, 56, 88, 80 and 64
bytes (type 92's stays 48: its pointer takes the place of the 32-bit
structure's tail padding); their pointers are 8 bytes at 40 and 48 (6 to 9), 48 (65),
56 and 64 (72), 40 (92), 48 (93), 64, 72 and 80 (96), 72 (97), 48 and 56
(128). The disk form follows the 32-bit structure. Every length counts
bytes; the WLAN frame's and the AFDX payload's are 2 bytes wide (at most
65535), the others 4 bytes.

Further facts blfx relies on:

- Types 6, 7, 8 and 9 are one structure; the number says the type of the
  data (integer, double, string, bytes). blfx decodes all four into one
  struct and keeps the number as its kind, which is also the number it
  writes.
- Object sizes: with 3- and 5-byte parts a string environment variable is 56
  bytes and a system variable 72; with 3-, 5- and 7-byte parts a global
  marker is 87. The documents' size notes add the parts to the size of the
  (64-bit) C structure, which would give 64, 80 and 103; files hold the
  fixed part above plus the parts.
- Type 128's header is version 3; its word at +20 is the size of the static
  part (state and the two lengths), 12. blfx reads the field as found and
  always writes 12.
- Type 72's data is held as bytes. Its elements, by the type member: double
  (1) 8 bytes, LONG (2) 4 bytes, LONGLONG (6) 8 bytes, arrays of double
  (4) and LONG (5) multiples of those, string (3) and byte array (7) single
  bytes. "LONG" is 4 bytes on every platform, as its data length shows; a
  data length that is not a whole number of the type's elements is flagged
  malformed, and the bytes are kept. A type the document does not define
  (0, or above 7) is not judged.
- Type 65's reserved member, for source 1 (the database's channel
  information), holds the version of the data in bits 0 to 7, the channel number in
  8 to 15, the bus type in 16 to 23 and a CAN FD flag in bit 24, as the
  2026 edition prints them (§3.21, corrected in its revision 1.53). The
  2021 edition gave the bus type's bits as 15 to 23, which overlaps the
  channel number; bits 16 to 23 is the reading that does not, and the one
  blfx takes. The raw value is kept as well. The 2026 table prints the
  text length member as "TextLength"; it is the mTextLength the interface
  names (§17).
- Type 65 with source 2 (BL_APPTEXT_METADATA, §3.21) is a chunk of a
  metadata document (manual §2.29). The observed library writes a
  document of L bytes as ceil(L / 2048) consecutive objects: chunk k
  (from 0) holds +36 = (L - 2048k) | type << 24 (the bytes from that chunk
  on in the low 24 bits, the document's type in the top byte), +40 =
  min(2048, L - 2048k), +44..+47 not specified (they differed between
  the library versions; blfx writes 0), then that chunk's bytes; header
  size 32, version 1, flags 0, client index 0, object version 0,
  timestamp 0; the osz mod 4 pad after it. So 2047 bytes are one object
  of 2095 bytes, 2048 one of 2096, and 2049 bytes of type 5 two: (+36
  0x05000801, +40 2048, 2096 bytes) and (0x05000001, 1, 49). Every type
  byte is accepted. Only documents its metadata call writes are listed in
  the tail (§15); a type-65 object of source 2 written as an object is
  data, listed nowhere. blfx writes them the same way (§8).
- Text parts (types 65, 92, 96, 128, and the names of 6 to 9 and 72) are 8-bit
  characters of an encoding the documents do not name; blfx keeps them as
  bytes. No terminator is stored: a length does not count one.
- Stated maxima: the WLAN frame holds at most 2342 bytes (§3.17), the AFDX
  payload at most 1500 bytes, by the AFDX specification, raw Ethernet 1582
  (§3.24).
  A longer frame, or a payload longer than 1582, is decoded as it is and
  flagged exceeds_documented_max; such a struct is still written.
- Type 65 objects that the reference library writes itself as comment
  attributes (§15) may hold other bytes than zero in the pointer slot at
  44..47; a typed decode then encode writes them as zero (§11).
- Type numbers: 6 to 9, 92, 93, 96, 97 and 128 are class W and R (§10); 65
  and 72 also class L.

Established by: the C structures' sizes and member offsets were measured on
Windows x64, Linux x86-64 and 32-bit Windows (natural alignment over the
documented member types; the 32-bit structures hold 4-byte pointers); each
type was written through the documented interface with parts of 3, 5 and 7
bytes (3 and 5 for two parts) of distinct byte patterns and the files
inspected: the parts follow the fixed part directly, the fixed part has the
size above, its pointer slots are zero, the object size is the fixed part
plus the parts (the library rewrote a larger size given by the caller for
6 to 9, 65, 72, 92, 93, 96 and 97, and checked it for 128), and type 128's
header held version 3 with 12 at +20. Real logs held system variables with
(type, data length) pairs (1, 8), (2, 4), (6, 8) and byte arrays of 7 to
1000 bytes.

**CAN XL objects** (types 139 and 140, CAN_and_General §3.39 and §3.40,
2026 edition; objects available from CANoe/CANalyzer 19 by the document).
Each has the version-3 header, whose word at +20 is the size of the static
part; the static part follows the header and is the whole fixed part on
disk, then the data (one part, mDataLength bytes, its length member 2
bytes wide), without padding (§7). The C structure holds the static part
and the dynamic part (the data pointer) as members of structure types of
their own, named in §17. Members of the static part, with object offset and
width:

| Type | Object | Members | Fixed part | Bytes that are not members | Part (length member) |
|---|---|---|---|---|---|
| 139 | CAN XL channel frame (§3.39) | channel 32/1, transmission count 33/1, direction 34/1, frame length 36/4 (ns), bit count 40/2, ID 44/4, SDT 48/1, DLC 50/2, data length 52/2, stuff bit count 54/2, preface CRC 56/2, VCID 58/1, acceptance field 60/4, stuff count 64/1, frame CRC 68/4, BRS time offset 72/4, CRC delimiter time offset 76/4, flags 80/4, reserved 84/4, arbitration bit timing 88/16, CAN FD phase bit timing 104/16, CAN XL phase bit timing 120/16 | 136 | 35, 42..43, 49, 59, 65..67 alignment gaps | data (52) |
| 140 | CAN XL channel error frame (§3.40) | channel 32/1, validity flags 36/4, error code 40/2, error position 42/2, message flags 44/4, frame length 48/4, ID 52/4, ADS 56/1, SDT 57/1, DLC 58/2, data length 60/2, stuff bit count 62/2, preface CRC 64/2, VCID 66/1, acceptance field 68/4, frame CRC 72/4, FCP 76/1, DAS 77/1, arbitration-to-data time offset 80/4, data-to-arbitration time offset 84/4, reserved 88/4, arbitration bit timing 96/16, CAN FD phase bit timing 112/16, CAN XL phase bit timing 128/16 | 144 | 33..35, 67, 78..79, 92..95 alignment gaps | data (60) |

Each bit timing block is two 8-byte values: the bit timing configuration
(bits 0 to 15 TSEG1, 16 to 31 TSEG2, 32 to 47 SJW, 48 to 55 internal use)
and the hardware channel settings (bits 0 to 15 the prescaler, 16 to 31
the quartz frequency in MHz); blfx keeps both as found. The C structures
are 144 and 152 bytes, alignment 8, the data pointer at 136 and 144: the
first byte after the static part, the same offset as on disk.

Further facts blfx relies on:

- The static size at +20 is 104 (139) and 112 (140). blfx reads it as found
  and never uses it to find the data, which starts at the fixed part's end;
  it always writes 104 and 112. A header version other than 3 is decoded by
  the type's header and flagged header_mismatch (§9).
- The data holds at most 2048 bytes ("The maximum value is 2048"). More is
  decoded as it is and flagged exceeds_documented_max; such a struct is
  still written, up to 65535 bytes (the length member's width).
- Type 139's relations, checked on decode and flagged, the object decoded
  as it is (frame_inconsistent unless noted). Its kind is read from mFlags:
  a remote frame when bit 4 is set ("only CAN"), whatever the other bits;
  else a CAN XL frame when bit 22 (XLF) is set; else a CAN FD frame when
  bit 12 (FDF) is set; else a CAN frame. A remote frame's data length must
  be 0 whatever its DLC ("The value is 0, if the message was an CAN remote
  frame"), and the FDF or XLF bit beside the remote bit is inconsistent.
  A CAN XL frame's data length must be its DLC + 1 ("valid payload length
  is always mDLC+1"), computed without wrapping, so a DLC of 0xFFFF asks
  for 65536 bytes. A CAN or CAN FD frame's data length must be the one the
  DLC table gives in its column (DLC 0 to 8 that many bytes; 9 to 15 give
  8 for CAN, and 12, 16, 20, 24, 32, 48, 64 for CAN FD). A DLC above 2047
  (CAN XL) or above 15 (the others, remote frames included) is flagged
  exceeds_documented_max; such a DLC has no table length, so the table is
  not checked for it. The relations are checked only when the flags, the
  DLC and the data length are all held by the object.
- Type 140 has no such check: its data length "depends on error position
  if bit error or form error occurs within data field" (§3.40), so any
  length the object holds is legal. Its CAN XL bit is mMessageFlags bit 6;
  it has no remote bit.
- A read through the C interface leaves the data pointer null when the
  data length is 0, as binlog 5.9.2's read does; every other type's empty
  part names the shared empty-part address (§18). A free of such a read
  returns 1, as for an empty part of any other type.
- A data length that runs past the object is corrupt: the typed decode
  fails (corrupt_object) and the C interface's read refuses the object
  (§18), reading nothing past it. The 2026 version of the reference library
  reads these objects by 32 + static part + data length rather than by
  their size field, so it reads past a short object, and a data length one
  past the object makes it take a byte of the next object and lose the
  stream; blfx frames every object by its size field (§6).
- The table of §3.39 leaves the frame length's width blank and §3.40 those
  of the error position and the FCP; the measured widths are above (§22).
- Type numbers: 139 and 140 are class C, W and R (§10).

Established by: the structures' sizes and member offsets were measured on
the 2026 version of the reference interface (binlog 5.9.2) on Linux x86-64
and 64-bit Windows, the same on both; that library wrote each type from its
structure with 5 data bytes as an object of 141 and 149 bytes (the static
part, then the data; +20 104 and 112; header version 3) and read them back
with the size on disk in the size field. It wrote every relation case
above as given (it checks none of them) and read objects whose +20 or
header version had been changed as written, by their fixed static part.
No 32-bit library of that version exists: the 32-bit Windows structures are
taken to be 144 and 152 bytes by natural alignment (a 4-byte pointer, then
4 bytes of tail padding), unverified (§20).

**The test structure** (type 118, CAN_and_General §3.34). Its fixed part is
the 32-bit C structure up to its first pointer, 60 bytes, followed by three
wide-character texts (§14) back to back: the executing object's name, the
element's name and the text, without terminators.

| Member | Offset/width | Note |
|---|---|---|
| executing object identity | 32/4 | |
| type (of the structure element) | 36/2 | 38..39 alignment gap |
| unique number | 40/4 | |
| action | 44/2 | |
| result (verdict) | 46/2 | |
| executing object name length | 48/4 | characters |
| name length | 52/4 | characters |
| text length | 56/4 | characters |

The C structure is 88 bytes on 64-bit targets (its three pointers 8 bytes at
64, 72 and 80) and 72 bytes on 32-bit Windows (4-byte pointers at 60, 64
and 68). blfx names the type member `element_type` and the result member
`verdict` (a member named after the document's "result" would hide blfx's
result type inside the struct).

- The lengths count characters (code units of the writing library's wide
  characters), not bytes; the 2021 edition's size note multiplied each by
  the size of the wide character (the 2026 edition has no size note for
  this type). The object size is the fixed part plus the characters times
  their width, with nothing after the last text: 90 bytes for 15
  characters in 2-byte units, as the Windows libraries of both versions
  write them, and 120 in the 4-byte units of the Linux library writing
  5050600. The Linux figures for 15 characters (90 from the library writing
  5090200, 120 from the one writing 5050600) are computed from the
  23-character observation (106 = 60 + 23 x 2, 152 = 60 + 23 x 4), not
  observed directly (§14).
- The alignment gap 38..39 is written as zero (§11).
- The type number is class W and R (§10).
- The element type values are those of §3.34. The 2026 edition adds 16, a
  concurrent test case, to the list; neither version of the reference
  interface defines a constant for it (§17), and blfx's C interface defines
  none. The C++ structure's `element_type` holds the value as found, 16
  included. The 2026 table prints the action value 3 as "Start" with the
  abort constant beside it; the action values are 1 begin, 2 end and
  3 abort, the values of the reference interface's action constants.
- The verdict values are 0 undefined, 1 none, 2 passed, 3 inconclusive,
  4 failed and 5 error in the test system, as the 2021 edition of
  CAN_and_General §3.34 printed them. The 2026 edition (cover version 1.58)
  numbers the same list from 1, so that 1 would be undefined and 6 an error
  in the test system. That list disagrees with the 2021 edition and with
  the verdict constants of both observed versions of the reference
  interface (0 to 5 in each); blfx follows the observed values, and takes
  the 2026 numbering to be an erratum. The 2026 revision list has a row
  1.59 (2025-12-02) that edits §3.34 ("Extended VBLTestStructure regarding
  concurrent test events") and the section adds element type 16; no
  observed library has a constant for type 16 or for a verdict numbered 6.
  blfx keeps 0 to 5: its C header's verdict constants carry those values,
  and the C++ structure's `verdict` holds the value as found, unchanged.

Established by: the C structure's size and member offsets were measured on
Windows x64, Linux x86-64 and 32-bit Windows; an object with texts of 3, 5
and 7 characters of distinct patterns was written through the documented
interface on Windows and on Linux: the texts followed the 60-byte fixed part
directly, in the document's order, and the object was 90 bytes on Windows
(60 + 15 x 2) and 120 bytes on Linux (60 + 15 x 4) from the libraries
writing 5050600 (the Linux library writing 5090200 uses 2-byte units,
§14); the library replaced a
larger size given by the caller with that size, and reading the object
back returned the texts through the library's own memory. The verdict
values are the values the reference interface's six verdict constants
carry (§17) in both of its versions observed (those of the libraries
writing 5050600 and 5090200 at 0x08, §2): UNDEFINED 0 to
ERRORINTESTSYSTEM 5 in each, the same on Linux x86-64 and Windows x64. In
both versions the element type constants stop at 15 (TESTCASELIST) and the
action constants are BEGIN 1, END 2 and ABORT 3.

### 12.2 Ethernet

**Fixed-size Ethernet objects** (types 103, 114, 133, and 134, 136, 137, 141
of the 2026 edition). On disk each is its
64-bit C structure (§11); the structures hold no pointers, so the 32-bit
Windows structures have the same offsets and sizes. Members, in order, with
offset and width in bytes after the 32-byte version-1 header:

| Type | Object (Ethernet §) | Members | Size | Bytes that are not members |
|---|---|---|---|---|
| 103 | Ethernet status (§3.2) | channel 32/2, flags 34/2, link status 36/1, Ethernet PHY 37/1, duplex 38/1, MDI 39/1, connector 40/1, clock mode 41/1, pairs 42/1, hardware channel 43/1, bit rate 44/4, link-up duration 48/8 | 56 (48 before §3.2's revision 1.5) | none |
| 114 | Ethernet statistic (§3.4) | channel 32/2, then seven 8-byte counters at 40, 48, 56, 64, 72, 80, 88, SQI 96/2 (signed), hardware channel 98/2 | 104 | 34..39 alignment gap, 100..103 tail padding |
| 133 | Ethernet PHY state (§3.3) | channel 32/2, flags 34/2, PHY state 36/1, PHY event 37/1, hardware channel 38/1 | 40 | 39 tail padding |
| 134 | MACsec status (§3.10) | channel 32/2, flags 34/2, link status 36/1, address 37/6, port 44/2, association number 46/1, hardware channel 47/1 | 48 | 43 alignment gap |
| 136 | 10BASE-T1S status (§3.11) | channel 32/2, status field 34/2, hardware channel 36/1 | 40 | 37..39 tail padding |
| 137 | 10BASE-T1S statistic (§3.12) | channel 32/2, remote jabber count 36/4, corrupted transmit count 40/4, hardware channel **44/2** | 48 | 34..35 alignment gap, 46..47 tail padding |
| 141 | 10BASE-T1S cycle statistic (§3.13) | channel 32/2, cycle counter 40/8, observed empty cycles 48/2, observed cycles 50/2, current shortest cycle time 52/4, current longest cycle time 56/4, flags 60/4, hardware channel 64/2 | 72 | 34..39 alignment gap, 66..71 tail padding |

Every offset is the natural alignment of the documented member types,
except type 137's hardware channel: the 2026 edition prints it as uint8_t,
while the measured structure holds a 2-byte member at 44 (and 2 bytes of
tail padding after it); blfx follows the measurement. The
document spells the statistic's Tx byte counter "mtXmitBytes_HW"; blfx keeps
that spelling as the member's name in its layout table and calls the struct
member xmit_bytes_hw. The statistic's SQI is kept as found; the 2026
edition adds the values 7 (outstanding) and 8 (optimal) to its list (§3.4,
revision 1.11).

The link-up duration of type 103 came with revision 1.5 of the Ethernet
document; an object written before it holds every member up to the bit
rate, 48 bytes by natural alignment over that member list (no such object
was observed). The 48-byte form is a byte prefix of the 56-byte one, so one
struct serves both: a 48-byte object decodes with the duration absent and,
being shorter than the structure, is flagged fixed_part_short like any short
object; it re-encodes as the same 48 bytes, and a struct built without the
duration is written in that form.

**Variable-length Ethernet objects** (types 71, 102, 120 to 123). On disk
each is its fixed part, then the frame bytes directly after it (§11):

| Type | Object (Ethernet §) | Members | Fixed part | Bytes that are not members | Part (length member) |
|---|---|---|---|---|---|
| 71 | Ethernet frame (§3.1) | source address 32/6, channel 38/2, destination address 40/6, direction 46/2, EtherType 48/2, TPID 50/2, TCI 52/2, payload length 54/**2** | 64 | 56..59 pointer slot, 60..63 the 32-bit structure's tail padding | payload (54) |
| 102 | Ethernet Rx error (§3.5) | structure length 32/2, channel 34/2, direction 36/2, hardware channel 38/2, FCS 40/4, frame data length 44/**2**, **unlisted 46/2**, error 48/4 | 52 | none | frame data (44) |
| 120, 121 | Ethernet frame ex, frame forwarded (§3.6, §3.7) | structure length 32/2, flags 34/2, channel 36/2, hardware channel 38/2, frame duration 40/8, checksum 48/4, direction 52/2, frame length 54/**2**, frame handle 56/4, reserved 60/4 | 64 | none | frame data (54) |
| 122, 123 | Ethernet error ex, error forwarded (§3.8, §3.9) | as 120, the error code 60/4 in place of the reserved member | 64 | none | frame data (54) |

Type 71's fixed part is its whole 32-bit structure; that of 102 and of 120
to 123 is the structure up to its pointer member, which on 32-bit Windows is
at 52 (102) and 64 (120 to 123). On 64-bit targets the C structures are 64
bytes (71, 102) and 72 (120 to 123), their pointers 8 bytes at 56 (71, 102)
and 64 (120 to 123). Every length counts bytes and is 2 bytes wide (at most
65535).

Further facts blfx relies on:

- Type 102 has a 2-byte member at 46 that the document does not list, between
  the frame data length and the error code; it is a member of the structure
  (it has its own offset), not alignment. blfx calls it reserved_46, reads it
  as found and writes it back.
- Types 121 and 123 use the structures of 120 and 122; blfx decodes 120 and
  121 into one struct and 122 and 123 into another, keeping the number as
  its kind, which is also the number it writes.
- The structure length at +32 (§3.5 to §3.9: the length of the structure
  itself, the header and the data not counted). The reference library writes 30 there
  for types 120 to 123 whatever the caller gave (0 and 99 both came out as
  30), and the caller's value for type 102 (0 stayed 0, 99 stayed 99). The
  observed 30 fits three formulas: the pointer's offset in the 32-bit
  structure less 34 (64 - 34), its offset in the 64-bit structure less 34
  (64 - 34), and the 64-bit structure's size less the header, the pointer
  and the member itself (72 - 32 - 8 - 2). For types 120 to 123 the pointer
  is at 64 in both structures, so the observation cannot tell these readings
  apart: neither 32-bit from 64-bit offsets, nor an offset from the size
  less the pointer. For type 102 they differ: its pointer is at 52 on 32-bit
  Windows and 56 on 64-bit targets (structure 64), so they give 18, 22 and
  22. No type-102 value chosen by the library was observed (none occurs in
  the real logs scanned, and the library writes the caller's value), so the
  default is a choice between 18 and 22; blfx uses 18 (the first formula,
  equal to its fixed part after the header less the member, 52 - 32 - 2).
  blfx reports the
  field as found and never uses it to find anything. For 120 to 123 it
  writes 30 in a whole fixed part, and in a short object (flagged
  fixed_part_short) when the struct holds the member; a short struct
  without it gets zero there, as any absent member before a present one,
  or nothing when no member follows (its trailing bytes may start at +32).
  So a decoded object holding another value comes back with 30 there,
  unflagged, as type 128's static size does. For 102 it writes the
  struct's value, 18 unless set.
- Object sizes: with a 5-byte payload a type-71 object is 69 bytes (then one
  pad byte, §7), and with a 5-byte frame a type-120 object is 69 bytes (no
  pad). The 2021 edition's size notes added the data to the size of the C
  structure, which for type 120 would give 77 (72 + 5). The 2026 edition
  (revision 1.6) adds it to the offset of the data pointer instead and says
  the pointer is not written to the file (§3.6 to §3.9): 64 + 5 = 69, what
  files hold, the fixed part above plus the data. The library rewrote a
  larger size given by the caller for type 71 and checked it for 102 and
  120 to 123 (§11).
- The frame duration of types 120 to 123 (+40, 8 bytes) is in nanoseconds
  and, as the 2026 edition describes it, includes the preamble before the
  frame and the checksum after it (§3.6 to §3.9). blfx keeps it as found.
- Stated maxima: the Ethernet frame's payload holds at most 1582 bytes
  (§3.1), the frame of 120 to 123 at most 1612 (§3.6 to §3.9). A longer one
  is decoded as it is and flagged exceeds_documented_max; such a struct is
  still written. The document states no maximum for type 102's frame data.
- Type numbers: 71 is class W, R and L; 102, 121, 122 and 123 W and R; 120
  W, R and L; 103, 114 and 133 C and L; 134, 136, 137 and 141 C (§10).
- Types 134, 136, 137 and 141 come from the 2026 edition (revisions 1.7 to
  1.10). The MACsec status's flags say which members are valid (bit 0
  hardware channel, 1 link-up duration, 2 MACsec status, 3 secure channel
  ID, 4 association number), its link status counts 0 to 10 (unknown, link
  up, link down, then the transmit and receive secure association events),
  and its address is the address part of the secure channel ID (§3.10).
  The 10BASE-T1S status field's bits 0 to 8 are the PLCA and decode events
  §3.11 lists, bits 9 to 15 reserved. The cycle statistic's flags mark
  special events (§3.13), and the document describes its longest cycle
  time as the "maximum observed shortest cycle in interval". blfx keeps
  every flag and status bit as found, the reserved and unlisted ones
  included.

Established by: the C structures' sizes and member offsets were measured on
Windows x64, Linux x86-64 and 32-bit Windows (natural alignment over the
measured member types, the unlisted member of type 102 included); each
variable-length type was written through the documented interface with a
frame of distinct byte patterns and the files inspected: the frame follows
the fixed part directly, the fixed part has the size above, type 71's
pointer slot and tail padding are zero; the structure length was written
with caller values 0 and 99 for types 102 and 120 (and with zero bodies for
120 to 123); real logs held types 103, 114 and 133 at 56, 104 and 40 bytes
in every occurrence (§11). Types 134, 136, 137 and 141 were measured on
the 2026 version of the interface (binlog 5.9.2) on Linux x86-64 and 64-bit
Windows, the same on both, with no member at any of the gaps above; no
32-bit library of that version exists, so their 32-bit layout is taken to
be the same (no pointers), unverified (§20).

### 12.3 FlexRay

**FlexRay objects** (types 40, 41, 47, 48, 49, 50, 66). All seven are
fixed-size: on disk each is its 64-bit C structure (§11), and the structures
hold no pointers, so the 32-bit Windows structures have the same offsets and
sizes. Members, in order, with offset and width in bytes after the 32-byte
version-1 header:

| Type | Object (FlexRay §) | Members | Size | Bytes that are not members |
|---|---|---|---|---|
| 40 | V6 start cycle event (§3.5) | channel 32/2, direction 34/1, low time 35/1, FPGA tick 36/4, FPGA tick overflow 40/4, client index 44/4, cluster time 48/4, data bytes 52/2, reserved 54/2 | 56 | none |
| 41 | V6 message (§3.6) | channel 32/2, direction 34/1, low time 35/1, FPGA tick 36/4, FPGA tick overflow 40/4, client index 44/4, cluster time 48/4, frame ID 52/2, header CRC 54/2, frame state 56/2, length 58/1, cycle 59/1, header bit mask 60/1, reserved 61/1, reserved 62/2, data bytes 64/64 | 128 | none |
| 50 | VFr receive message (§3.7) | channel 32/2, version 34/2, channel mask 36/2, direction 38/**1**, client index 40/4, cluster number 44/4, frame ID 48/2, header CRC A 50/2, header CRC B 52/2, byte count 54/2, data count 56/2, cycle 58/**1**, tag 60/4, data 64/4, frame flags 68/4, application parameter 72/4, data bytes 76/254 | 336 | 39 and 59 alignment gaps, 330..335 tail padding |
| 66 | VFr receive message ex (§3.8) | as 50 to the application parameter, but direction 38/**2** and cycle 58/**2**; then frame CRC 76/4, frame length in ns 80/4, frame ID of the frame 84/2, PDU offset 86/2, log mask 88/2, reserved 90/2, reserved 92/24 (six 4-byte values), data bytes 116/254 | 376 | 370..375 tail padding |
| 49 | VFr start cycle (§3.9) | channel 32/2, version 34/2, channel mask 36/2, direction 38/1, cycle 39/1, client index 40/4, cluster number 44/4, NM size 48/2, data bytes 50/12, tag 64/4, data 68/20 (five 4-byte values), reserved 88/2 | 96 | 62..63 alignment gap, 90..95 tail padding |
| 48 | VFr status (§3.10) | channel 32/2, version 34/2, channel mask 36/2, cycle 38/1, client index 40/4, cluster number 44/4, wake-up state 48/4, sync state 52/4, tag 56/4, data 60/8 (two 4-byte values), reserved **68/32** (sixteen 2-byte values) | 104 | 39 alignment gap, 100..103 tail padding |
| 47 | VFr error (§3.11) | channel 32/2, version 34/2, channel mask 36/2, cycle 38/1, client index 40/4, cluster number 44/4, tag 48/4, data 52/16 (four 4-byte values), reserved 68/2 | 72 | 39 alignment gap, 70..71 tail padding |

Every offset is the natural alignment of the documented member types; the
document lists every member of these structures, none is unnamed.

Further facts blfx relies on:

- Type 48's reserved member: the document's table prints two rows,
  "mReserved[0]" (which says whether the event carries a symbol, and which)
  and "mReserved[15]", which could be read as one array of sixteen 2-byte
  values (32 bytes), as one value followed by fifteen (also 32), or as
  fifteen values after a first one that is not counted (30). The measured
  structure holds one array of sixteen 2-byte values at 68, 32 bytes, ending
  at 100; with the 4 bytes of tail padding the structure is 104 bytes, the
  size the reference library writes. Element 0 is the symbol value; blfx
  holds the whole array as one member, present only when the object holds
  all 32 bytes.
- Direction and cycle are one byte wide in type 50 and two bytes wide in type
  66, as the document's tables print them (its revisions 1.5 and 1.7.3
  corrected only §3.8's widths); the measured structures agree, which gives
  type 50 its alignment gaps at 39 and 59.
- The byte count, data count, type 41's length and type 49's NM size are
  reported as found. The payload arrays (254, 64 and 12 bytes) are always
  held whole: the counts never cut them. Bytes past a count are part of the
  array and written back as found.
- Stated maxima. A count above the maximum below flags the decoded struct
  `exceeds_documented_max`; the array and the count are kept as found and
  such a struct is still written:
  - type 49's NM size above 12: the document gives the 12-byte array's size
    as the NM vector's largest length (§3.9.2);
  - the data count of types 50 and 66 above 254: the document defines it as
    how many payload bytes the 254-byte array holds (§3.7, §3.8);
  - type 41's length above 64. The document names it only as the payload's
    length, with no unit, beside a 64-byte array (§3.6). Whether it counts bytes or
    2-byte words, a length above 64 is beyond the array, so only that is
    flagged; a length of 33 to 64 is not, though in words it would be.
  The byte count of types 50 and 66 is not flagged: the document calls it
  the payload length in bytes, ties only the data count to the array, and
  says the data count is smaller when the controller's buffer could not
  take the whole payload, so the byte count may exceed what the array
  holds.
- The controller-specific words (`data` of types 47 to 50 and 66), the frame
  state and flag words and the header bit mask are held raw. Their meaning
  depends on the controller type in `tag` (§3.3.3, §3.3.4, §3.3.5, §3.9.1,
  §3.10.1, §3.11.1); blfx decodes none of their bit fields. The 2026 copy
  of the document (the same version, 1.8) no longer prints §3.10.1's list
  of POC states in the wake-up phase (0x10 to 0x13) that the 2020 copy
  printed; blfx names none of the POC state values in either copy.
- Alignment gaps between two present members (byte 39 of types 47, 48 and
  50, byte 59 of type 50, bytes 62..63 of type 49) are written as zero
  (§11). Tail padding is part of the trailing bytes and written back as
  found.
- The obsolete types 29, 30 and 45 (§3.4) have no member table in the
  document. blfx reads and writes them as opaque objects; their measured
  positional layouts (§12.7) serve the C interface only.
- Type numbers: all seven are class C (§10). The document prints no type
  numbers or BL_OBJ_TYPE_* identifiers for its objects.

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical for
these types, natural alignment throughout, type 48's reserved array 32 bytes
at 68); the library writes a fixed-size object as the caller's structure
bytes, unchanged, at the structure's size, tail padding included (§11), and
accepted each of these types at that size.

### 12.4 LIN

**Common LIN event structures** (LIN §3.1.4 to §3.1.7). Four structures
that no object carries alone; the objects hold them as one member. Each
nests the one before it at its start, all naturally aligned with no gap
(offset/width in bytes, relative to the structure):

| Structure (LIN §) | Members | Size |
|---|---|---|
| bus event (§3.1.4) | start of frame 0/8, baud rate 8/4, channel 12/2, reserved 14/2 | 16 |
| synch field event (§3.1.5) | bus event 0/16, break length 16/8, delimiter length 24/8 | 32 |
| message descriptor (§3.1.6) | synch field event 0/32, supplier ID 32/2, message ID 34/2, NAD 36/1, ID 37/1, frame length 38/1, checksum model 39/1 | 40 |
| databyte timestamp event (§3.1.7) | message descriptor 0/40, data byte timestamps 40/72 (nine 8-byte values) | 112 |

The document maps the timestamps' index 0 to the last header byte and
indexes 1 to 9 to the response data bytes D1 to D8: nine indexes for eight
data bytes, after index 0, in a nine-element array. blfx
reads index 0 as the last header byte and 1 to 8 as D1 to D8, and holds the
array raw; the array's size (nine elements, 72 bytes) is the measured one.
A member holding one of these structures is present only when the object
holds all of it.

**LIN objects without versioned layouts** (types 11 to 16, 18 to 21, 42,
43, 54, 62 to 64, 75, 87, 89). All are fixed-size: on disk each is its
64-bit C structure (§11), and the structures hold no pointers, so the
32-bit Windows structures have the same offsets and sizes. Members, in
order, with offset and width in bytes after the 32-byte version-1 header:

| Type | Object (LIN §) | Members | Size | Bytes that are not members |
|---|---|---|---|---|
| 11 | message (§3.2.1) | channel 32/2, ID 34/1, frame length 35/1, data 36/8, FSM ID 44/1, FSM state 45/1, header time 46/1, full time 47/1, CRC 48/2, direction 50/1, reserved 51/1 | 56 | 52..55 tail padding |
| 12 | CRC error (§3.2.2) | as 11 | 56 | 52..55 tail padding |
| 14 | receive error (§3.2.3) | channel 32/2, ID 34/1, frame length 35/1, FSM ID 36/1, FSM state 37/1, header time 38/1, full time 39/1, state and reason 40/1, offending byte 41/1, short error 42/1, timeout during frame length detection 43/1 | 48 | 44..47 tail padding |
| 15 | send error (§3.2.4) | channel 32/2, ID 34/1, frame length 35/1, FSM ID 36/1, FSM state 37/1, header time 38/1, full time 39/1 | 40 | none |
| 18 | sync error (§3.2.5) | channel 32/2, dummy 34/2, time differences 36/8 (four 2-byte values) | 48 | 44..47 tail padding |
| 21 | wake-up event (§3.2.6) | channel 32/2, signal 34/1, external 35/1 | 40 | 36..39 tail padding |
| 43 | spike event (§3.2.7) | channel 32/2, width 36/4 | 40 | 34..35 alignment gap |
| 64 | long dominant signal event (§3.2.8) | bus event 32/16, type 48/1, reserved 49/3 | 56 | 52..55 tail padding |
| 54 | statistic event (§3.2.9) | channel 32/2, bus load 40/8 (a double), bursts total 48/4, bursts overrun 52/4, frames sent 56/4, frames received 60/4, frames unanswered 64/4 | 72 | 34..39 alignment gap, 68..71 tail padding |
| 62 | wake-up event 2 (§3.8) | bus event 32/16, length info 48/1, signal 49/1, external 50/1, reserved 51/1 | 56 | 52..55 tail padding |
| 63 | spike event 2 (§3.9) | bus event 32/16, width 48/4, internal 52/1, reserved 53/3 | 56 | none |
| 75 | long dominant signal event 2 (§3.10) | bus event 32/16, type 48/1, reserved 49/7, length 56/8 | 64 | none |
| 13 | DLC info (§3.11) | channel 32/2, ID 34/1, frame length 35/1 | 40 | 36..39 tail padding |
| 42 | checksum info (§3.12) | channel 32/2, ID 34/1, checksum model 35/1 | 40 | 36..39 tail padding |
| 16 | slave timeout (§3.13) | channel 32/2, slave ID 34/1, state ID 35/1, follow state ID 36/4 | 40 | none |
| 19 | baud rate event (§3.15) | channel 32/2, dummy 34/2, baud rate 36/4 (signed) | 40 | none |
| 20 | sleep mode event (§3.16) | channel 32/2, reason 34/1, flags 35/1 | 40 | 36..39 tail padding |
| 87 | unexpected wake-up (§3.17) | bus event 32/16, width 48/8, signal 56/1, reserved 57/7 | 64 | none |
| 89 | disturbance event (§3.19) | channel 32/2, ID 34/1, disturbing frame ID 35/1, disturbance type 36/4, byte index 40/4, bit index 44/4, bit offset in sixteenth bits 48/4, disturbance length in sixteenth bits 52/4 | 56 | none |

Every offset is the natural alignment of the documented member types; the
document lists every member of these structures, none is unnamed. The
document's table for type 89 wraps its last two names over two lines; read
whole they are mBitOffsetInSixteenthBits and
mDisturbanceLengthInSixteenthBits.

Further facts blfx relies on:

- Stated maxima. Each count-like member was read against the document:
  - types 11 and 12: the frame length (mDLC) sits beside the 8-byte data
    array (mData[8], the data bytes). A frame length
    above 8 is beyond the array, so it flags the decoded struct
    `exceeds_documented_max`; the array is held whole and the frame length
    is kept as found, and such a struct is still written. A short object
    that holds the frame length is judged by it.
  - types 13, 14 and 15: the same frame length member has no data array
    beside it and the document states no maximum for it (§3.2.3's example,
    a state value of 12 for a frame length of 8, illustrates the state
    value and bounds nothing), so it is not flagged.
  - type 89: the byte index (whose example value 9 names the checksum of
    an 8-byte frame) and the bit index (whose value 9 names the first bit
    of the space between bytes) are positions with examples, not bounded
    counts; neither is flagged.
  - The message descriptor's frame length (§3.1.6) and the response byte
    count of the objects built on the larger structures are judged with
    those objects, below.
  The CAN message's DLC (types 1 and 86) is flagged above 8 by the same
  rule, from its own stated maximum (§12.1).
- Enumerated and bit-field members are held raw: the direction (§3.1.8: 0
  Rx, 1 Tx, 2 Tx request), type 14's state and reason (lower 4 bits the
  state, upper 4 the reason), type 20's reason and flags (bit 0 awake
  before, bit 1 awake now, bit 2 external), type 42's checksum model (0
  classic, 1 enhanced, 0xFF unknown), type 89's disturbance type, and the
  "type" of 64 and 75 (the event's place in its sequence: 0 detected, 1
  continuation, 2 finished).
- Alignment gaps between two present members (34..35 of type 43, 34..39 of
  type 54) are written as zero (§11). Tail padding is part of the trailing
  bytes and written back as found.
- Type numbers: all nineteen are class C (§10). The document prints the
  checksum-info identifier for the spike event (§3.2.7) as well as for the
  checksum info (§3.12); the library uses 43 for the spike event and 42
  for the checksum info.
- The objects with versioned layouts (17, 57, 58, 60, 61) and those built
  on the synch field, message descriptor or databyte timestamp structures
  (59, 88, 105) follow below.

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical for
these types and structures, natural alignment throughout); the library
writes a fixed-size object as the caller's structure bytes, unchanged, at
the structure's size, tail padding included (§11), and accepted each of
these types at that size.

**LIN objects with versioned layouts or built on the larger event
structures** (types 17, 57 to 61, 88, 105). All are fixed-size, hold no
pointers, and have the same offsets on every measured target. Members of
the newest version, in order, with offset and width in bytes after the
32-byte version-1 header, and each version's size (natural alignment over
the document's version table):

| Type | Object (LIN §) | Members (newest version) | Size | Versions | Bytes that are not members |
|---|---|---|---|---|---|
| 17 | scheduler mode change (§3.14) | channel 32/2, old mode 34/1, new mode 35/1, old slot 36/1, new slot 37/1, first event after wake-up 38/1 | 40 | 1 to the new mode, 40; 2 adds the slots, 40; 3 adds the first-event flag, 40 | 39 tail padding |
| 57 | message 2 (§3.3) | timestamp event 32/112, data 144/8, CRC 152/2, direction 154/1, simulated 155/1, ETF 156/1, ETF associated index 157/1, ETF associated ID 158/1, FSM ID 159/1, FSM state 160/1, reserved 161/3, response baud rate 164/4, exact header baud rate 168/8 (a double), early stop bit offset 176/4, early stop bit offset response 180/4 | 184 | 1 to the reserved bytes, 168; 2 adds the response baud rate, 168; 3 all, 184 | none |
| 58 | send error 2 (§3.6) | message descriptor 32/40, end of header 72/8, ETF 80/1, FSM ID 81/1, FSM state 82/1, reserved 83/1, reserved 84/4, exact header baud rate 88/8, early stop bit offset 96/4 | 104 | 1 to the reserved byte at 83, 88; 2 all, 104 | 100..103 tail padding |
| 59 | sync error 2 (§3.7) | synch field event 32/32, time differences 64/8 (four 2-byte values) | 72 | one | none |
| 60 | CRC error 2 (§3.4) | timestamp event 32/112, data 144/8, CRC 152/2, direction 154/1, FSM ID 155/1, FSM state 156/1, simulated 157/1, reserved 158/2, response baud rate 160/4, reserved 164/4, exact header baud rate 168/8, early stop bit offset 176/4, early stop bit offset response 180/4 | 184 | 1 to the reserved bytes at 158, 160; 2 adds the response baud rate, 168; 3 all, 184 | none |
| 61 | receive error 2 (§3.5) | timestamp event 32/112, data 144/8, FSM ID 152/1, FSM state 153/1, state and reason 154/1, offending byte 155/1, short error 156/1, timeout during frame length detection 157/1, ETF 158/1, has data bytes 159/1, response baud rate 160/4, reserved 164/4, exact header baud rate 168/8, early stop bit offset 176/4, early stop bit offset response 180/4 | 184 | 1 to the has-data-bytes flag, 160; 2 adds the response baud rate, 168; 3 all, 184 | none |
| 88 | short or slow response (§3.18) | timestamp event 32/112, response byte count 144/4, response bytes 148/9, slow response 157/1, interrupted by break 158/1, reserved 159/1 | 160 | one | none |
| 105 | short or slow response 2 (§3.20) | as 88, then exact header baud rate 160/8, early stop bit offset 168/4 | 176 | one | 172..175 tail padding |

The timestamp event is the databyte timestamp event structure (§3.1.7;
the 2020 copy of the document printed its type as
"VLBLINDatabyteTimestampEvent" for 88 and 105, the 2026 copy of the same
version prints VBLLINDatabyteTimestampEvent), the message descriptor that
of §3.1.6, the synch field event that of §3.1.5; each is one member,
present only when the object holds all of it. The 2026 copy also mends
§3.1.5's cross-reference (now "See 3.1.4") and rewords §3.15's channel
description; neither changes a layout.
The document's tables wrap some names over two lines; read whole they are
mEarlyStopbitOffsetResponse, mTimeoutDuringDlcDetection and
mExactHeaderBaudrate. They print mReserved twice in types 58 and 60; blfx's
layout table keeps that name for both and calls the second struct member
reserved2.

Further facts blfx relies on:

- Every older version is a byte prefix of the newest: each member of each
  older version's table, laid out by natural alignment, sits at the same
  offset and width in the measured newest structure (checked member by
  member for the nine older tables of 17, 57, 58, 60 and 61). One struct
  per object reads every version (§11).
- Object versions. The document gives 1 as the current object version
  (in VBLObjectHeader::mObjectVersion) for the newest version of 57,
  58, 60 and 61 (§3.3.3, §3.4.3, §3.5.3, §3.6.2), and 1 for type 17's
  version 2 and 2 for its version 3 (§3.14.2, §3.14.3). It names none for
  the earlier versions, which blfx reads as object version 0, nor for 59,
  88 and 105.
- Older objects by size. A member is present when the object holds it
  whole; an object shorter than the newest structure is flagged
  fixed_part_short (as the 48-byte Ethernet status, §12.2) and re-encodes
  at its own size, byte for byte. Where an older version's tail padding
  holds a newer member, the size cannot tell the versions apart and the
  member is present, holding the older object's padding bytes (zero when
  its writer zeroed them, as the document asks):
  - type 57 at 168 bytes: versions 1 and 2 are both 168 bytes and both
    carry object version 0, so the response baud rate (164) is present for
    either; for a version-1 object it holds that version's padding;
  - types 60 and 61 at 168 bytes (version 2): the reserved member at 164
    (a version-3 member) holds version 2's padding;
  - type 58 at 88 bytes (version 1): the second reserved member at 84 (a
    version-2 member) holds version 1's padding.
- Type 17's three versions are all 40 bytes: the slots and the first-event
  flag lie in version 1's tail padding. So the object version decides: the
  slots are present only for object version 1 and up, the flag only for 2
  and up (and each only when the object holds it); for a lower version
  their bytes are trailing bytes, written back as found. An object version
  above 2 holds all three.
- Writing. A struct built in code carries the newest object version the
  document names (2 for type 17, 1 for 57, 58, 60 and 61; 0 for 59, 88
  and 105, for which it names none; §3.1.6 makes the descriptor's checksum
  model meaningful only from object version 1, a value a caller writing
  58, 88 or 105 may set). It is written by the extent rule of §11: the
  newest form when every member is set; with the newer members empty it
  ends at its last present member, so a type-57 struct with version 1's
  members is 164 bytes (version 1 is 168 with its padding) and a type-17
  struct with version 1's members 36 (version 1 is 40). A type-17 struct of
  a lower object version holding its later members writes them; a reader
  of that version takes them as trailing bytes.
- Stated maxima. A count above its maximum flags the decoded struct
  `exceeds_documented_max`; the array and the count are kept as found and
  such a struct is still written:
  - types 57, 60 and 61: the timestamp event's message descriptor holds the
    frame length in bytes (mDLC, §3.1.6) beside the object's 8-byte data
    array (mData[8], the data bytes in §3.3, §3.4 and §3.5). Above 8 it is
    beyond the array
    and is flagged. It is judged only when the object holds the whole
    112-byte timestamp event.
  - type 58: the descriptor's frame length has no data array beside it
    (the object holds no data bytes); not flagged, as types 13 to 15.
  - types 88 and 105: the response byte count (mNumberOrRespBytes) sits
    beside the 9-byte response array (mRespBytes[9], which may hold the
    checksum too).
    Above 9 it is flagged; a short object holding the count is judged by
    it. The descriptor's frame length is not flagged here: the response
    bytes have their own count.
- Enumerated, flag and bit-field members are held raw: direction (§3.1.8),
  type 61's state and reason (as type 14's), the simulated, ETF, short
  error, timeout, has-data-bytes, slow response and interrupted flags.
  Byte arrays (data, response bytes, reserved members) are held whole.
- Type numbers: all eight are class C (§10).

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows for the newest
version of each object (identical on every target, natural alignment
throughout, no gap); the older versions' sizes and offsets come from
natural alignment over the document's version tables, which were checked
to be prefixes of the measured structures. No object of an older version
was observed and no real-log size is recorded for these types; that
version-1 and version-2 objects carry object version 0 is read from the
document, not observed.

### 12.5 MOST

**Fixed-size MOST objects** (types 22 to 25, 34 to 39, 67, 68, 70, 82, 95).
All are fixed-size: on disk each is its 64-bit C structure (§11), and the
structures hold no pointers, so the 32-bit Windows structures have the same
offsets and sizes. Types 22 to 25 carry the 32-byte version-1 header (MOST
§3.1.2); the others carry the 40-byte version-2 header (§3.1.3; §6, §9), so
their members start at 40. Members, in order, with offset and width in
bytes; a member the document does not list is written reserved_n, n its
offset:

| Type | Object (MOST §) | Header | Members | Size | Bytes that are not members |
|---|---|---|---|---|---|
| 22 | spy (§3.2) | 1 | channel 32/2, direction 34/1, reserved_35 35/1, source address 36/4, destination address 40/4, message 44/17, reserved_61 61/1, RTyp 62/2, RTypAdr 64/1, state 65/1, reserved_66 66/1, acknowledge code **67**/1, CRC 68/4 | 72 | none |
| 23 | control (§3.3) | 1 | as 22 without the CRC | 72 | 68..71 tail padding |
| 24 | light lock (§3.4) | 1 | channel 32/2, state 34/2 (signed) | 40 | 36..39 tail padding |
| 25 | statistic (§3.5) | 1 | channel 32/2, packet count 34/2, frame count 36/4, light count 40/4, buffer level 44/4 (the last three signed) | 48 | none |
| 34 | HW mode (§3.8) | 2 | channel 40/2, reserved_42 42/2, HW mode **44**/2, HW mode mask **46**/2 | 48 | none |
| 35 | register (§3.9) | 2 | channel 40/2, sub type 42/1, reserved_43 43/1, handle 44/4, offset 48/4, chip 52/2, register data length 54/2, register data 56/16 | 72 | none |
| 36 | general register (§3.10) | 2 | channel 40/2, sub type 42/1, reserved_43 43/1, handle 44/4, register ID 48/2, reserved_50 50/2, reserved_52 52/4, register value 56/8 | 64 | none |
| 37 | network state (§3.11) | 2 | channel 40/2, new state 42/2, old state 44/2, reserved_46 46/2 | 48 | none |
| 38 | data lost (§3.12) | 2 | channel 40/2, reserved_42 42/2, information 44/4, lost control messages 48/4, lost asynchronous messages 52/4, last good time stamp 56/8, next good time stamp 64/8 | 72 | none |
| 39 | trigger (§3.13) | 2 | channel 40/2, reserved_42 42/2, mode **44**/2, hardware **46**/2, previous trigger value 48/4, current trigger value 52/4 | 56 | none |
| 67 | statistic ex (§3.14) | 2 | channel 40/2, reserved_42 42/2, coding errors 44/4, frame counter 48/4 | 56 | 52..55 tail padding |
| 68 | Tx light (§3.15) | 2 | channel 40/2, state 42/2 | 48 | 44..47 tail padding |
| 70 | stress (§3.17) | 2 | channel 40/2, state 42/2, mode 44/2, reserved_46 46/2 | 48 | none |
| 82 | system event (§3.24) | 2 | channel 40/2, identifier 42/**2**, value 44/4, old value 48/4 | 56 | 52..55 tail padding |
| 95 | ECL (§3.28) | 2 | channel 40/2, mode 42/2, ECL state 44/2, reserved_46 46/2 | 48 | none |

The measured structures differ from a natural reading of the document's
tables (each member at the next offset its type's alignment allows):

- They hold members the document does not list, in types 22, 23, 34 to 39,
  67, 70 and 95 (the reserved_n members above). Each has its own offset in
  the structure; they are members, not alignment. Most sit where a natural
  reading leaves alignment anyway (35 and 43 before a 4-byte member, 61
  before a 2-byte one, 46 at the end of a 48-byte structure), but four move
  documented members: the byte at 66 puts the acknowledge code of types 22
  and 23 at 67 (natural reading 66), and the 2-byte member at 42 puts type
  34's HW mode and mask at 44 and 46 (42 and 44) and type 39's mode and
  hardware at 44 and 46 (42 and 44). Type 36's members at 50 and 52 fill
  what a natural reading leaves as alignment before the 8-byte register
  value at 56.
- Type 82's identifier is 2 bytes wide; the document prints it as a 1-byte
  value. The value after it is at 44 either way.
- Type 24's state and type 25's frame count, light count and buffer level
  are signed, as the document prints them.

blfx reads every reserved_n member as found and writes it back, so the
structures have no alignment gap between members and a typed decode then
encode keeps every byte of the body. Tail padding is part of the trailing
bytes (§11).

Further facts blfx relies on:

- Header. The decode reads the header the type table names (§9, §10). An
  object of a version-2 type shorter than 40 bytes has no typed form. Its
  header has no field for the reserved byte at +21 (reserved, to be zero,
  MOST §3.1.3), which a typed encode writes as zero; a typed decode flags a
  non-zero one header_mismatch (§9). An object of one of these types whose
  header-version field names the other header is decoded with its type's
  header and flagged header_mismatch: a version-2 type's object with a
  version-1 header has its client index's high byte read as the reserved
  byte and its first 8 body bytes as the original timestamp, and its
  members from 40; a version-1 type's object with a version-2 header has its
  timestamp status and reserved byte read as the client index and its
  members from 32. The re-encode then differs only in the header size and
  header version, and for a version-2 type also in the reserved byte (a
  version-1 type keeps those bytes as its client index).
- Stated maximum. Type 35's register data length counts the valid bytes
  of mRegData, the 16-byte register data array (§3.9). Above 16 it
  flags the struct exceeds_documented_max; the array is held whole, the
  length kept as found and never used to cut it, and such a struct is still
  written. No other member of these types states a maximum beside an array:
  the register ID's notes on the synchronous bandwidth (§3.1.11) bound a
  register value, not a member of the object, and are not checked.
- Enumerated and bit-field members (direction §3.1.4, control message sub
  type §3.1.5, addressing mode §3.1.6, transmission state §3.1.7,
  acknowledge code §3.1.9, register event sub type §3.1.10, register ID
  §3.1.11, and the states, modes and masks of each object) are held raw;
  blfx decodes none of their values or bits.
- Object version. The document states no object version for these types
  (the common header asks for zero where nothing else is stated). Type
  23's acknowledge code is marked as added in CANoe/CANalyzer version 7.2;
  it sits in
  what would otherwise be tail padding, so an older object of 72 bytes has
  it present with whatever byte it holds.
- Type numbers: all fifteen are class C (§10). The document names the
  BL_OBJ_TYPE_* identifier of each object but not its number.

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical for
these types; the members the document does not list each have their own
offset); the library writes a fixed-size object as the caller's structure
bytes, unchanged, at the structure's size, tail padding included (§11),
and accepted each of these types at that size. Which header a type carries
is the header its measured structure starts with (40 bytes for version 2);
the version-2 header's layout on disk is that of §6. No MOST object from a
real log was examined.

**Variable-length MOST objects** (types 33, 69, 76 to 81, 83 to 85). All
carry the 40-byte version-2 header, so their members start at 40. On disk
each is its 32-bit C structure (§11): the members, the 4-byte pointer slot
(zero) and the structure's tail padding, then the one variable part. Every
member lies before the pointer, so the 64-bit and 32-bit structures agree
on the members' offsets. On 64-bit targets the pointer is 8 bytes wide and
4 bytes later, and the structure 8 bytes larger, except in types 78 and 83:
there the pointer sits at the same offset (80, 48) and the 32-bit
structure's 4 bytes of tail padding hold its upper half, so both
structures have the same size (88, 56).
Members, in order, with offset and width in bytes (reserved_n as above):

| Type | Object (MOST §) | Members | Part (length member) | Fixed part | Bytes that are not members |
|---|---|---|---|---|---|
| 33 | packet 2 (§3.7) | channel 40/2, direction 42/1, reserved_43 43/1, source address 44/4, destination address 48/4, arbitration 52/1, time resolution 53/1, quadlets to follow 54/1, CRC 56/2, priority 58/1, transfer type 59/1, state 60/1, packet data length 64/4 | packet data (64, 4 bytes) | 72 | 55, 61..63 alignment; 68..71 pointer slot |
| 69 | allocation table (§3.16) | channel 40/2, length 42/2 | table data (42, **2** bytes) | 48 | 44..47 pointer slot |
| 76 | MOST150 message (§3.18) | channel 40/2, direction 42/1, reserved_43 43/1, source address 44/4, destination address 48/4, transfer type 52/1, state 53/1, acknowledge code 54/1, reserved_55 55/1, CRC 56/4, PAck 60/1, CAck 61/1, priority 62/1, packet index 63/1, message length 64/4 | message (64, 4 bytes) | 72 | 68..71 pointer slot |
| 77 | MOST150 packet (§3.19) | as 76, the packet data length in place of the message length | packet data (64, 4 bytes) | 72 | 68..71 pointer slot |
| 78 | MOST Ethernet packet (§3.20) | channel 40/2, direction 42/1, reserved_43 43/1, source MAC 48/8, destination MAC 56/8, transfer type 64/1, state 65/1, acknowledge code 66/1, reserved_67 67/1, CRC 68/4, PAck 72/1, CAck 73/1, reserved_74 74/2, packet data length 76/4 | packet data (76, 4 bytes) | 88 | 44..47 alignment; 80..83 pointer slot; 84..87 tail padding |
| 79 | MOST150 message fragment (§3.21) | channel 40/2, reserved_42 42/1, acknowledge code **43**/1, valid mask 44/4, source address 48/4, destination address 52/4, PAck 56/1, CAck 57/1, priority 58/1, packet index 59/1, CRC 60/4, data length 64/4, announced data length 68/4, first data length 72/4 | first data (72, 4 bytes) | 80 | 76..79 pointer slot |
| 80 | MOST150 packet fragment (§3.22) | as 79 | first data (72, 4 bytes) | 80 | 76..79 pointer slot |
| 81 | MOST Ethernet packet fragment (§3.23) | channel 40/2, reserved_42 42/1, acknowledge code **43**/1, valid mask 44/4, source MAC 48/8, destination MAC 56/8, PAck 64/1, CAck 65/1, reserved_66 66/2, CRC 68/4, data length 72/4, announced data length 76/4, first data length 80/4 | first data (80, 4 bytes) | 88 | 84..87 pointer slot |
| 83 | MOST50/150 allocation table (§3.25) | channel 40/2, event mode flags 42/2, free bytes 44/2, length 46/2 | table data (46, **2** bytes) | 56 | 48..51 pointer slot; 52..55 tail padding |
| 84 | MOST50 message (§3.26) | channel 40/2, direction 42/1, reserved_43 43/1, source address 44/4, destination address 48/4, transfer type 52/1, state 53/1, acknowledge code 54/1, reserved_55 55/1, CRC 56/4, reserved_60 60/1, reserved_61 61/1, priority 62/1, reserved_63 63/1, message length 64/4 | message (64, 4 bytes) | 72 | 68..71 pointer slot |
| 85 | MOST50 packet (§3.27) | as 84, the packet data length in place of the message length | packet data (64, 4 bytes) | 72 | 68..71 pointer slot |

Against a natural reading of the document's tables:

- The unlisted members are real members of the measured structures, as for
  the fixed-size types. In 79 and 81 the byte at 42 moves the acknowledge
  code to 43 (natural reading 42). In types 84 and 85 the bytes at 60 and
  61 move the priority to 62 (natural reading 60), and one more follows it
  at 63; they sit where type 76 has PAck, CAck and the packet index, which
  the MOST50 tables do not list. The others (43, 55, 66, 67, 74) sit where
  a natural reading leaves alignment.
- The lengths of types 69 and 83 are 2 bytes wide (u16, as the document
  prints them); every other length is 4 bytes.
- Type 33's CRC is 2 bytes wide; type 76 and the later ones have a 4-byte
  CRC (both as printed).
- The 48-bit MAC addresses of types 78 and 81 are u64 members (a 48-bit
  source address in a member the document types uin64_t); the document
  does not say which 6 of the 8 bytes hold the address, so blfx holds the
  raw u64, all 8 bytes, and writes it back as it was.

A typed decode reads the members by the member rule and the part after the
fixed part (§11); the alignment gaps, the pointer slot and the fixed part's
tail padding are written as zero. The reserved_n members are read as found
and written back, so a decode then encode of an object in the canonical form
(zero gaps, slot and padding; zero header byte +21) gives it back byte for
byte. An object of one of these types shorter than 40 bytes has no typed
form; one from 40 bytes up to its fixed part's end is fixed_part_short
(§11).

Stated maxima and forms (each flagged on read, accepted on write; the part
held whole and its length member kept as found):

- exceeds_documented_max above a stated maximum of 1014 packet data bytes
  for types 33 (§3.7) and 85 (§3.27), 1524 for 77 (§3.19) and for the
  bytes held in the first data of 79, 80 and 81 (§3.21 to §3.23), 1506 for
  78 (§3.20), and above the upper bound of the stated message length
  ranges, 6 to 51 for 76 (§3.18) and 5 to 17 for 84 (§3.26). No flag says that a part is below a stated minimum, so a
  shorter message is not flagged.
- malformed for type 83's table data that is not a whole number of 4-byte
  records: the document requires its length to be a multiple of 4 (§3.25). The table's record
  layout (mEventModeFlags bit 0) is not decoded; the data is bytes.
- Not checked: type 69's length (typically 60 bytes, the document says,
  which is not a bound), type 83's free bytes (at most 116 on MOST50 with an
  SBC of 29, at most 372 on MOST150 with an SBC of 93: bounds that depend
  on the bus, which the object does not state), and the fragments' data length against their announced length
  (the document says either may exceed the other).

Type 32 (packet, §3.6, which the document says was never used and is not
to be used) has no typed struct in the C++ interface. It is read and written as
an opaque object, its bytes as they are, and the inner pad of §7 follows it
(osz mod 4 zero bytes), as for every padded type. Its measured structure
(a 64-byte 32-bit structure with a 4-byte length at 56 and the data after
it) is the C interface's concern: its members by position are in §12.7,
its size in §17, and its C declaration in blfx/binlog_compat.h.

Established by: the C structures' sizes, member offsets and alignment were
measured on Windows x64, Linux x86-64 and 32-bit Windows (identical member
offsets; the 64-bit pointer at 72, 48, 72, 72, 80, 80, 80, 88, 48, 72, 72
for 33, 69, 76 to 81, 83 to 85); each type was written through the
documented API with a part of distinct bytes and the file inspected: the
part follows the fixed part directly, the fixed part is the 32-bit
structure, the library computed the object size from the fixed part and the
length, and it rebuilt the pointer on read (§10, §11). The library padded
types 32, 33, 69, 76 to 81 and 83 to 85 after objects of odd sizes (§7). No
variable-length MOST object from a real log was examined.

### 12.6 TPDiag

**Diagnostic request interpretation** (type 119; TPDiag §3.1). The version-1
header, then six 4-byte members and three qualifiers:

| Member | Offset/width |
|---|---|
| description handle | 32/4 |
| variant handle | 36/4 |
| service handle | 40/4 |
| ECU qualifier length | 44/4 |
| variant qualifier length | 48/4 |
| service qualifier length | 52/4 |

On disk the fixed part is the 32-bit C structure up to its first pointer
member, 56 bytes with no gap (the three pointers, at 56, 60 and 64 on
32-bit Windows and 56, 64 and 72 on 64-bit targets, are not on disk). The
three qualifiers follow directly, in the document's order (ECU, variant,
service), with no terminator and no padding between them: each length is
the qualifier's length, which counts no terminator. They are 8-bit
characters of no stated encoding, held as bytes. The object is not padded
(§7). A typed decode then encode gives every byte back (the object has no
gap); an object shorter than 56 bytes is fixed_part_short, and lengths
that run past the object are corrupt_object (§11). The document states no
maximum for the qualifiers. The document's own size note adds the
qualifier lengths to the size of the in-memory structure and names length
members the table does not have; neither matches the measured disk form
above (56 bytes plus the lengths). An object written by that note's
formula would hold the extra bytes after the last qualifier, which a decode
keeps as trailing bytes, so none is lost.

Established by: the structure measured on Windows x64, Linux x86-64 and
32-bit Windows; objects written through the documented API with qualifiers
of 3, 5 and 7 distinct bytes, the files inspected (the qualifiers follow
the 56-byte fixed part back to back in that order, the size recomputed
from the fixed part and the lengths) and read back; the library padded
no type-119 object, and none in real logs was padded (§7). The type number
is class W, R and L (§10).

### 12.7 Types without a documented layout

**Type 100, CAN FD message.** No document gives this object a member
table. blfx reads and writes it as an opaque object, its bytes as they
are. The C interface still declares its structure, VBLCANFDMessage, so
that a program which spells it compiles: the member names come from the
list of identifiers the reference interface lets a caller spell, and the
offsets and widths from the same compiler measurement as every other
structure (§17). By position, after the 32-byte version-1 header: a
2-byte value at 32 (mChannel), single bytes at 34 (mFlags) and 35 (mDLC),
4-byte values at 36 (mID) and 40 (mFrameLength), single bytes at 44
(mArbBitCount), 45 (mCANFDFlags), 46 (mValidDataBytes) and 47
(mReserved1), a 4-byte value at 48 (mReserved2) and a 64-byte array at 52
(mData); 120 bytes with alignment 8, 116..119 tail padding, the same on
64-bit targets and 32-bit Windows (no pointers). Natural alignment gives
every offset. The names suggest what the members hold, but nothing
established it, so blfx gives them no meaning beyond position and width;
the CAN_FD_MSG_* flag macros (§17) presumably serve mCANFDFlags, by their
names only.

Established by: the compiler measurement of §17 (sizeof, alignof and
offsetof of the reference interface's structure on 64-bit Windows, Linux
x86-64 and 32-bit Windows).

**Types 29, 30 and 45, the obsolete FlexRay data, sync and status
event.** The FlexRay document lists the three structures by name only, as
types that current applications no longer write (FlexRay §3.4), with no
member table. blfx reads and writes them as opaque objects, as type 100.
The C interface declares their structures, VBLFLEXRAYData, VBLFLEXRAYSync
and VBLFLEXRAYStatusEvent, with the member names of the identifier list and
the offsets and widths of the compiler measurement (§17); none holds a
pointer, so each is the same on 64-bit targets and 32-bit Windows. By
position, after the 32-byte version-1 header:

- Type 29 (VBLFLEXRAYData), 56 bytes with alignment 8, no padding: a
  2-byte value at 32 (mChannel), single bytes at 34 (mMUX) and 35 (mLen),
  2-byte values at 36 (mMessageID) and 38 (mCRC), single bytes at 40
  (mDir) and 41 (mDummy1), a 2-byte value at 42 (mDummy2) and a 12-byte
  array at 44 (mDataBytes).
- Type 30 (VBLFLEXRAYSync), 56 bytes with alignment 8, no padding: as type
  29 up to 43, then an 11-byte array at 44 (mDataBytes) and a single byte
  at 55 (mCycle).
- Type 45 (VBLFLEXRAYStatusEvent), 80 bytes with alignment 8: 2-byte
  values at 32 (mChannel), 34 (mVersion), 36 (mStatusType), 38, 40 and 42
  (mInfoMask1 to mInfoMask3), and an array of sixteen 2-byte values at 44
  (mReserved, 32 bytes); 76..79 tail padding.

Natural alignment gives every offset. As for type 100, the names are the
only hint at what the members hold; blfx gives them no meaning beyond
position and width.

Established by: the compiler measurement of §17 (sizeof, alignof and
offsetof of the reference interface's structures on 64-bit Windows, Linux
x86-64 and 32-bit Windows).

**Type 32, the MOST packet.** The MOST document names the structure
(MOST §3.6) but gives it no member table, and says the structure should
never be used. The reference library nevertheless handles type 32 as a
variable-length object: its structure holds a length member and a pointer
to that many data bytes, and the library writes and reads the data part
like that of the other variable-length MOST objects (§12.5). blfx's C++
interface reads and writes the object as an opaque object, its bytes as
they are; the C interface's write converts its structure like those of
the other variable-length objects (§18). The C interface declares its
structure, VBLMOSTPkt, with the member names of the
identifier list and the offsets and widths of the compiler measurement
(§17). By position, after the 32-byte version-1 header (it is the only
variable-length MOST object with that header): a 2-byte value at 32
(mChannel), single bytes at 34 (mDir) and 35 (mDummy1), 4-byte values at
36 (mSourceAdr) and 40 (mDestAdr), single bytes at 44 (mArbitration), 45
(mTimeRes) and 46 (mQuadsToFollow), a 2-byte value at 48 (mCRC), single
bytes at 50 (mPriority), 51 (mTransferType) and 52 (mState), the 4-byte
data length at 56 (mPktDataLength) and the data pointer at 64 (mPktData,
an unsigned char*); 72 bytes with alignment 8 on 64-bit targets, 47,
53..55 and 60..63 alignment gaps. On 32-bit Windows the pointer is 4 bytes
at 60 and the structure 64 bytes, which is also the object's fixed part on
disk (the 32-bit structure, its 4-byte pointer slot zero), the data
following it directly. The member list is that of type 33 (§12.5), each
member 8 bytes earlier, the header being 8 bytes shorter; the names are
the only hint at what the other members hold, so blfx gives them no
meaning beyond position and width.

Established by: the compiler measurement of §17 (sizeof, alignof and
offsetof of the reference interface's structure on 64-bit Windows, Linux
x86-64 and 32-bit Windows), and one object written through the documented
API with a distinct value in every member and 5 data bytes, the file
inspected and read back: the library wrote exactly the number of bytes
the 4-byte value at 56 gave after the 64-byte fixed part, every other
member at its offset unchanged and the alignment gaps and pointer slot
zero, and on read the pointer returned those bytes. The library pads type
32 after objects of odd sizes (§7, §12.5).

## 13. CAN FD 64

Types 101 (CAN FD message, CAN_and_General §3.4) and 104 (CAN FD error
frame, §3.7) carry up to 64 data bytes and an 8-byte extension block (the
extended bit timings: arbitration phase, then data phase, two 4-byte values;
§3.4, the text after the member table). Neither is a fixed-size object nor a
variable-length object of §11: the data is as long as one member says, and
the extension block lies where another member points.

**Structures.** The C structures hold no pointers and are the same on
64-bit targets and on 32-bit Windows. Members, with offset and width in
bytes after the 32-byte version-1 header:

| Type | Fixed part (where the data starts) | Members | Data array | Extension block | Structure |
|---|---|---|---|---|---|
| 101 | 72 | channel 32/1, DLC 33/1, valid data bytes 34/1, transmission count 35/1, ID 36/4, frame length 40/4, flags 44/4, arbitration bit timing 48/4, data bit timing 52/4, BRS time offset 56/4, CRC delimiter time offset 60/4, bit count 64/2, direction 66/1, extension data offset 67/1, CRC 68/4 | 72/64 | 136/8 | 144, no padding |
| 104 | 76 | channel 32/1, DLC 33/1, valid data bytes 34/1, ECC 35/1, flags 36/**2**, extended error code 38/2, extended flags 40/2, extension data offset 42/1, reserved 43/1, ID 44/4, frame length 48/4, arbitration bit timing 52/4, data bit timing 56/4, BRS time offset 60/4, CRC delimiter time offset 64/4, CRC 68/4, error position 72/2, reserved 74/2 | 76/64 | 140/8 | 152, 148..151 tail padding |

Every offset is the natural alignment of the documented member types; the
documents list every member. Type 104's flags member is 2 bytes wide: the
low 16 bits of type 73's flags (§3.6), to which §3.7 refers.

**On disk.** The fixed part is as in the structure. The extension data
offset is measured from the object's start, and the reference library does
not interpret it: it neither moves the extension block nor checks the
offset, on write or on read. A type-101 object written with 8 data bytes,
its extension block at 80 and the offset 80 (88 bytes) came back with the
block at 80, the offset 80 and the structure's own block (at 136) empty; a
full 144-byte object came back with its block at 136. Objects written with
the offset 0 came back unchanged, with or without bytes where a block would
be: an 80-byte object (8 data bytes, no block) and a 144-byte one with
non-zero bytes at 136. Whether an offset of 0 means "no block" is the
caller's decision; the API's helper for the block is true exactly when
the offset is not 0 and the object's size field is at least the offset
plus 8.

In real logs every type-101 and type-104 object holds its data, exactly as
many bytes as the valid data bytes member says, then its extension block
right after the data, the offset naming it, and nothing else (the compact
form below); flags bit 12 (FDF) was set and no object had the offset 0.
Sizes seen, as (object size, DLC, valid data bytes, offset): type 101 (84,
4, 4, 76), (88, 8, 8, 80), (92, 9, 12, 84), (96, 10, 16, 88), (104, 12, 24,
96), (144, 15, 64, 136); type 104 (84, 0, 0, 76), (92, 8, 8, 84), (96, 9,
12, 88), (108, 12, 24, 100), (148, 15, 64, 140). The largest type-104
object is 148 bytes, not the structure's 152.

**Reading (blfx).** Bounded by the object's size (osz) alone:

- An object shorter than its fixed part has no data and no extension
  block, whatever its valid data bytes and offset members hold (they are not
  used), and is flagged fixed_part_short; its members and trailing bytes
  follow the member rule of §11.
- The data is the bytes from the fixed part's end for min(valid data bytes,
  64) bytes, cut at osz. A cut flags data_truncated; a valid data bytes
  member above 64 (the documents' maximum) flags exceeds_documented_max and
  the data is the first 64 bytes.
- The extension block is present when the offset is not 0 and the object
  holds the 8 bytes at it (offset + 8 at most osz), the helper's criterion.
  A block starting before the data's end (the fixed part's end plus
  min(valid data bytes, 64)), the fixed part and the header included, is
  read there all the same and flagged ext_overlaps. The data's end here is
  min(valid data bytes, 64), not the raw member: with 200 valid data bytes
  a block right after 64 data bytes (at the fixed part's end plus 64) does
  not overlap.
- The trailing bytes run from the data's end or, when present, the block's
  end, whichever is later, to osz.
- Bytes between the data's end and a block starting after it are the data
  gap, kept as a view (in the full form they are the structure's unused
  data bytes). The full form writes the gap back only when the block sits
  at the fixed part's end plus 64; a gap holding a non-zero byte before a
  block anywhere else is flagged data_gap_dropped, since no form keeps it.

**Writing (blfx).** The valid data bytes member is written from the data's
size, which must be at most 64 bytes (invalid_object above), and the offset
from the form written; the struct's own two members are not used. The DLC
is the struct's. The form is the writer's choice:

- **Full** (the default): the whole C structure, 144 or 152 bytes, as a
  program using the reference library's API writes it: the data, then, with
  an extension block, the data gap when it fills the rest of the 64 bytes
  exactly (else zeros to 64 bytes), the block at 136 or 140 and the offset
  naming it, the trailing bytes after the block; without one, the offset 0
  and the trailing bytes right after the data. The object is widened with
  zeros to the structure's size when shorter.
- **Compact** (the real logs' form): the data, the block right after it
  (zeros when the struct has none: the form always holds one), the offset
  naming it, the trailing bytes, and nothing else (never the data gap);
  these types are not padded (§7).

A decode then encode gives back byte for byte a full-form object (offset
0 included: everything after its data is trailing; with a block, its data
gap included) under full, and a compact object with its block under
compact. The full form is the lossless one for an object with a data gap.
Any other object is written in the form asked for: an object without a
block gains a zero block under compact, a block inside the fixed part or
the data moves to its form's place, a data gap that does not end at the
fixed part's end plus 64 is written as zeros or left out (flagged
data_gap_dropped on read when it held a non-zero byte), an object whose
data was cut is written with the data it holds, and an object whose offset
dangles (not 0, but the block would end past the object, so it is read
with no block, nothing flagged and everything after the data trailing) is
written with the offset 0 under full and with a zero block right after the
data under compact. A struct flagged
fixed_part_short is written as decoded and must hold no data, no data gap
and no block, and must end below the fixed part (as for the variable-length
types, §11). The data may not lie in the output buffer of an encode, in
either form; the data gap may not lie there when the encode writes it back
(the full form, with a block, the gap filling the rest of the 64 bytes),
and may when it is not written (the compact form, a gap of any other size,
or no block). The trailing bytes may lie there (they are moved first).

Established by: the C structures' sizes and member offsets were measured on
Windows x64, Linux x86-64 and 32-bit Windows; type-101 objects were written
through the documented API with 8 data bytes and the block at 80 (88 bytes),
in full (144 bytes) and with the offset 0 (80 bytes, and 144 bytes with
non-zero bytes at 136), and read back; the helper was evaluated on structs
with the offset 0 and not 0 and size fields on either side of the offset
plus 8 (offset 76 with size 80 and 84, 136 with 88 and 144, 144 with 152);
real logs were scanned for the size, DLC, valid data bytes
and offset of every type-101 and type-104 object (counts and sizes only).

## 14. Wide characters

Wide text appears in two places: the three texts of type 118 (§12.1) and
the text of the comment attributes the reference library stores in the
closing tail (§15). Neither carries a width field.

**Width.** The width depends on the library's platform and version (the
version field at 0x08, §2). The Windows libraries of both versions observed
write 2-byte units (UTF-16, little-endian). The Linux library writing
5050600 writes its platform's wchar_t, 4-byte units (UTF-32,
little-endian); the Linux library writing 5090200 writes 2-byte units, as
on Windows, in files and in the memory its reads return. So a type-118
object with 15 characters is 90 bytes (60 + 15 x 2) from either Windows
library and from the newer Linux one, and 120 bytes (60 + 15 x 4) from the
older Linux one. The comment attributes follow the same widths. Reading
the other version's file, each Linux version returned only the objects up
to and including the type-118 object. blfx reads either width from any
file, deciding it from the content as below.

**Type 118 on read.** The width is read from the size: the object must be
exactly 60 bytes plus 2 or 4 times the sum of its three lengths. blfx
computes each product and the sum in 64 bits (the lengths are 32-bit file
fields, so a 32-bit product or sum could wrap to exactly the room the
object has), tries 2 first, then 4; a sum of 0 is width 2. For a sum above
0 at most one width fits. A size that fits neither is a damaged object
(corrupt_object: the typed decode fails, the object itself stays readable
and is written back as it is). The size check comes after the fixed-part
check: an object shorter than 60 bytes has no texts and is flagged
fixed_part_short, its lengths unused (the room, osz - 60, is never
formed). Since the size decides the width, no trailing bytes can follow
the texts.

**Lengths.** Each type-118 length counts code units of the width it
describes. A character above U+FFFF is two UTF-16 units and one UTF-32
unit, so converting a text changes its length: U+1F600 has length 2 at
width 2 and length 1 at width 4.

**Converting.** blfx has one converter, used by the text helpers and by the
writer. It reads units left to right. In UTF-16 a high surrogate
(D800..DBFF) immediately followed, in the same text, by a low surrogate
(DC00..DFFF) is one character, 0x10000 + ((high - 0xD800) << 10) + (low -
0xDC00); any other surrogate is invalid, and the scan goes on at the next
unit (D800 D800 DC00 is one invalid unit, then U+10000). In UTF-32 a
surrogate value or a value above 0x10FFFF is invalid. A pair split across
two texts is two invalid units. The helpers (to UTF-16, UTF-32 and UTF-8)
replace each invalid unit with one U+FFFD, and so does the C interface's
read of type 118 (§18).

**Type 118 on write.** blfx writes 2-byte units by default and 4-byte units
when the writer is set to (for files meant for the Linux library writing
5050600). A text
already at the width written is copied unit for unit, invalid units
included, so a text read from a file is written back byte for byte. A text
of the other width is converted, and one holding an invalid unit is
refused (invalid_object, nothing written): a conversion never invents a
U+FFFD. Each length member is written from the units actually written,
after conversion, so the size check above holds by construction. A struct
that holds trailing bytes after its texts is refused for the same reason
(a reader would count them into the texts' size). A struct flagged
fixed_part_short is written without texts and must end below the 60-byte
fixed part (§11): with every member present it already ends at 60 and is
refused (lengths 7, 0 and 0 with 10 trailing bytes would be a 70-byte
object whose first text runs past its end); members to 56 (the text
length absent) with 3 trailing bytes are written as a 59-byte short
object, with 4 refused.

**Comment attributes.** The attribute text is `name NUL value NUL` in the
library's wide characters, its length a byte count (§15). Its width is
decided from its content: 4 when the byte count is a whole, non-zero number
of 4-byte units, every unit at most 0x10FFFF and not a surrogate value, of
which exactly two are zero and the last unit is one of them; otherwise 2
under the same terminator test with 2-byte units; otherwise the attribute
is malformed and its raw bytes are kept. Text in 2-byte units never passes
the 4-byte test: two non-zero 2-byte characters read as one 4-byte unit
give a value above 0x10FFFF, and two zero 4-byte units would take four zero
2-byte units, more than its two terminators.

Established by: type-118 objects and comment attributes were written
through the documented interface on Windows x64 and Linux x86-64 with the
same texts, and the files compared: with the libraries writing 5050600 the
units were 2 bytes on Windows and 4 on Linux (a type-118 object with 15
characters 90 and 120 bytes), and an attribute's length counted the bytes
of name, NUL, value and NUL (24 bytes for a 2-character name and a
2-character value on Linux). With the Linux library writing 5090200 the
same attribute held 12 bytes, in 2-byte units, and a type-118 object 2-byte
units (below). That a type-118 length counts characters is the document's
(CAN_and_General §3.34). The conversion rule and the writer's refusal are
blfx's own; the reference library's handling of invalid units was not
used.

**The differential test, per library version.** blfx's optional
differential test learns which reference library it runs against from the
version field at 0x08 (§2) of a file of one object that library wrote:
5050600 and 5090200 are the two versions observed, and any other value
fails the test. The library writing 5090200 stores type-118 text in 2-byte
units on Linux as well as on Windows, and its read returns 2-byte units in
memory there. blfx's C interface keeps the platform's wchar_t (4 bytes on
Linux) with either version. So against that library on Linux the test
hands the library 2-byte text and reads blfx's side at 4 bytes, checks each
read's size field against its own width (the 88-byte structure plus the
texts' units at that width, §18), and compares the texts unit by unit,
never byte by byte. The newer library's read size on Linux is the
structure plus 2 bytes per unit: for the test's object of 15 units its read
returned 118, the older Linux library's 148 (88 + 15 x 4). With the same
library, a read that follows a timestamp peek on an object shorter than
its structure leaves the bytes past the object undefined (§16): observed on
16- and 24-byte objects, not on objects of 32 to 55 bytes, though the test
treats every object shorter than its structure alike. blfx writes zeros
there, and the test compares only the object's own bytes. No header time
case whose exact time offset (§3) reaches 2^63 ns is compared with either
version: that is where the versions' Windows libraries can disagree, and
an offset blfx's writer refuses (§8). The object types added in 2026 are compared
only with the library that knows them.

Established by: the same type-118 object, with texts of 3, 5 and 15
characters followed by a CAN message, was written through both versions on
Linux x86-64: 152 bytes (60 + 23 x 4) from the library writing 5050600, 106
bytes (60 + 23 x 2) from the one writing 5090200, the fixed part identical;
read back through the newer one, its pointers held 2-byte units; reading
the other version's file, each Linux version returned only the objects up
to and including the type-118 object. The Windows x64 libraries of both
versions wrote that object as 106 bytes, in 2-byte units. The read sizes
were taken from the differential run against each library, with the
expected size made one larger so that each read's size field was reported:
148 from the older Linux library, 118 from the newer one and from both
Windows x64 libraries. The short-object read was observed on 16- and
24-byte objects read with a 56-byte buffer after a timestamp peek: the
newer library returned non-zero bytes past the object that came neither
from the object nor from the caller, the older one zeros. The header time
cases were observed with the same calls on both versions' Windows x64
libraries.

## 15. Tail container, seek index and comment attributes

**What the reference library writes at close.** After the data containers
it appends two more regions, compressed at the same level as the data:

1. The **tail region**. Its file offset goes to header field 0x48 and its
   length to 0x50. It holds type-115 objects only: one or more with object
   version 0 (a seek index), then one with object version 1. Each copies
   the flags and the time stamp of the last object the caller wrote.
2. The **final region**. Its length goes to 0x54. It holds one type-65
   object per comment attribute the caller set, or nothing when none was
   set.

Each region is one or more containers: the library cuts it, as it cuts
the data, into containers of at most 131072 uncompressed payload bytes,
an object running across a cut, and each container is followed by its pad
of osz mod 4 bytes (not a pad to a 4-byte boundary); 0x50 and 0x54 are
the sums of the region's containers with their pads. A region of up to
131072 payload bytes is one container (the common case: a tail of a few
thousand entries, a few short attributes). At level 6 every container is
compressed on its own and declares its own length (131072, the last one
less). In every closed file 0x48 + 0x50 + 0x54 equalled the file's length
(§2).
Type-115 objects are followed by no inner pad, type-65 objects by osz mod 4
pad bytes (§7). The type-115 objects are kept as they are; those that are
a seek index of the layout below are also decoded (§16 says how blfx uses
them).

**The seek index.** The type-115 objects of object version 0 (+22) are the
seek index; each has a 32-byte header of version 1 and copies the flags
and time stamp of the last object written, like the version-1 object after
them. Their entries form one list, in file order: the first object holds
entries 0 to 82, the second 83 to 165, and so on, and nothing in a later
object says which entry it starts with. The first object's body is a
24-byte prefix followed by n entries of 24 bytes: in the prefix, bytes
14..15 hold 8 + 24n (2 bytes), bytes 16..17 hold 8, bytes 18..19 hold 24 and
bytes 20..23 the interval in force when the file was closed (below), the
other bytes zero. Every later object's body is a 16-byte prefix followed by
n entries (1 to 83 in the library's files): bytes 14..15 hold 24n, the
other bytes zero, with no 8/24/interval fields. A full first object is 2048
bytes, a full later one 2040; the last is shorter. An entry is a timestamp
(8 bytes), the file offset of the container in which an object starts (8
bytes), that object's offset in the container's uncompressed payload (4
bytes), and 4 bytes that are not specified (non-zero in some entries).
In a file of 5000 objects 1 ms apart, the first three entries were
(1001000000, 0x90, 56000), (2002000000, 0x90, 112056) and (3003000000,
0x3816, 37040): the objects 1000, 2001 and 3002, the last one 37040 bytes
into the second container.

The entry's timestamp is not its own object's time: it is the largest seek
key (§16, in nanoseconds whatever the objects' flags) of every object from
the first up to and including the one the entry names. In a file of 1-ms
objects where one object carried 200 s, every entry after it held 200 s
until a later object passed it; an entry whose own object carried 10 ms
held its predecessor's time; in a file whose second half restarted at 1 ms,
every entry of that half held the first half's last time. The 10-microsecond
objects' entries held raw x 10000.

Which objects get an entry: the library counts the objects of the data
stream from 0; the object at 1000 gets one, then every 1001st after
it (1000, 2001, 3002, ...), whatever the objects' kind, size, time or
compression. When an object falls due while the list holds 1000 entries,
the library keeps every second entry (the 2nd, 4th, ..., 1000th: 500
remain), adds nothing for that object, and doubles the interval, so the
next entry comes interval + 1 objects after the dropped one. The list never
holds more than 1000 entries (13 version-0 objects); the first object's
interval field shows the final interval (1000, 2000, 4000, ...; other
values in real logs). Files of up to 1000 objects have a first object of
56 bytes and no entry. In the files the library wrote, and in real logs, every entry
named the start of an object, the container offsets did not decrease and
each was a data container's start, and the timestamps did not decrease.
The version-1 objects that follow list the metadata documents (§12.1), in
the order written: the first has a 28-byte body prefix (bytes 0..13 and
18..19 zero, bytes 14..15 hold 12 + 16n, bytes 16..17 hold 12, bytes
20..23 the number of documents in the file, bytes 24..27 hold 16) and at
most 124 entries, so it is 60 bytes with no document and 2044 full; every
later one has a 16-byte prefix (bytes 14..15 hold 16n, the rest zero) and
at most 125 entries (2048 bytes full). An entry is the file offset of the
data container holding the document's first byte (8 bytes, also beyond 4
GiB), its offset in that container's uncompressed payload (4 bytes) and 4
bytes that are not specified. The library wrote this form for any number
of documents (124 to 5000 tried), but a file with a second version-1
object, or one version-1 object of more than 124 entries, opened in
neither library version (the open threw std::bad_alloc out of the
library after unbounded memory growth, or crashed): each reads at most
124 documents. Zeroing the version-1 body changed no read or
seek (observed with the Linux library only).

blfx decodes, from a tail found valid, the version-0 type-115 objects (the
others are passed over) as one list: the first must have the first form
(header size 32, header version 1, a size of at least 56 with the size less
56 a multiple of 24, compared with 56 before anything is subtracted, and
8 + 24n, 8 and 24 at bytes 14, 16 and 18 of the prefix, compared in 64
bits; the interval is not checked), every later one the later form (header
size 32, header version 1, a size of at least 72 with the size less 48 a
multiple of 24, at least one entry, and 24n at bytes 14..15, compared in
64 bits). A later version-0 object off its form holds no entries, and the
list goes on with the next one, as the reference library's seek went on
using the objects after a second one whose count field was 0 (§16; the
only damage of that kind tried: skipping other off-form objects is blfx's
choice); at most 65536
version-0 objects are looked at. When the first is off its form there is
no index. A list of more than 65536 entries (about
65 times what the library writes) is not used at all, so that the reader's
own state for an index (17 bytes per entry beside the tail's copies) has a
bound no file field sets. Every type-115 object is kept as it is either
way. tail().index_decoded() says whether an index was decoded; the
entries are not exposed.

**Enumerating metadata documents** (`blfx::for_each_metadata`,
`BLEnumMetadata`). Observed: the reference library follows the version-1
entries in their order, reads at most 124 of them, delivers an entry
named twice twice, and delivers the type-65 object of source 2 an entry
names whether or not it was written as a document; it read past objects
where blfx refuses (below). Without entries it delivered the type-65
objects of source 2 at the start of the data, stopping at the first
object of another type (also with a cut tail, an empty list and a
version field of 4010599). blfx reads the same way, with these rules:

- *Modes.* Entry mode when the tail's claim stands now (valid or
  final_container_missing, not refuted by a later read) and the version-1
  objects give at least one entry; otherwise leading-run mode: one
  sequential pass from the data region's first object (the data region
  while a claim stands, else the whole file), where a type-65 object of
  source 2 starts a document, one of another source is passed over, and
  the pass stops, without an error, at the first object of another type,
  at the end, at a framing error or at a damaged container. A type-65
  object of source 2 that fails the chunk checks below is passed over
  too. tail().metadata_index_decoded() says whether entry mode applies at
  open.
- *The list.* Version-1 objects are the type-115 objects with header size
  32, header version 1 and object version 1, in tail order. The first
  holds entries from +60, every later one from +48; the count is
  ⌊(bytes 14..15) / 16⌋ but never more than the object holds ((size − 60)
  / 16 or (size − 48) / 16, compared before anything is subtracted), and
  no entry is read past its object. A first one under 60 bytes means no
  list (leading-run mode); a later one under 48 bytes gives no entries and
  the list goes on. All entries are read (the split form of 125 documents
  and more too).
- *Each entry,* framed on its own (a fresh stream; nothing carried from
  the entry before), is refused, the next one still read, unless: (1) its
  container offset lies in [header length, 0x48); (2) a strict walk of
  container headers from the nearest container boundary already known
  (the header's end, the furthest position a read of the call reached,
  the two cached containers and their successors) lands exactly on it;
  an entry at or past a place where a walk or a load found no usable
  container header is refused without a read; (3) its payload offset is
  at most the payload's length (equal names the first byte of the
  containers after it); (4) an object is framed exactly there, in strict
  mode whatever the reader's recovery mode, under the reader's caps,
  ending before 0x48; (5) that object is type 65, at least 48 bytes, of
  source 2; (6) its +40 text length t has 1 ≤ t and 48 + t ≤ its size,
  compared in 64 bits.
- *Chains.* While a chunk's +36 (low 24 bits) exceeds its +40, the next
  object must be a chunk passing checks 5 and 6, else the document is not
  delivered. The document is the chunks' texts joined, of the last chunk's
  type (the byte at +39). A chain reaching 2^24 bytes, or one running into
  0x48 or the end, is not delivered. The C++ API flags
  `object_flags::malformed` when the first +36 differs from the total, a
  later chunk's from the bytes from it on, or the chunks' types differ;
  the reference library delivered such chains the same way (a chain may
  take a following document as its next chunk, which its own entry then
  delivers again).
- *The work bound.* A call counts the bytes it reads (R), the declared
  lengths of the zlib containers it loads, counted before each inflation
  whether it succeeds or not (I), the bytes of the objects it frames (F)
  and the payload bytes its loads yield (Y). With D the data region's
  size, R may reach 2·D + 16 MiB, I 1032·D + 16 MiB (zlib's largest
  output per input byte), F Y + 16 MiB, all saturating at 2^64 − 1. The
  first count past its allowance ends the call with errc::too_large ("the
  metadata enumeration's work bound was reached"), the documents found
  before delivered, a document whose last step was refused not. The two
  most recently used containers are kept, keyed by file offset, so an
  honest file is read about once. An error the source reports, whatever
  its code, ends the call with that error, after the documents found
  before it: a source error in the look past a document whose bytes were
  all read (the next container's header) comes after that document's
  delivery. A version-1 object is recognised from its first 24 bytes
  (type, header size, header version, object version at +22), so a
  shorter-than-32-byte type-115 object reading 32, 1 and 1 counts as the
  first one, and being under 60 bytes means no list.

**What blfx writes.** blfx's writer writes the tail as the library above
does (§8): the same two forms, at most 83 entries per object, the
version-1 objects in the two forms above (60 bytes with no document; the
split form for 125 documents and more, which blfx reads and the library
does not; each entry's last 4 bytes 0), the region cut into containers of
131072 payload bytes when it is larger, the same placement (every object the
writer accepts is counted, any type and size, objects under 32 bytes and
caller-written type 10 and 115 included), the same thinning and doubling,
and each entry's timestamp the running maximum of the seek keys (§16,
wrapping as the key does; an object under 32 bytes leaves it unchanged)
up to its object. The entry's position is taken before its object is
placed: the container of its first byte and its offset there. An object
that falls due right after a container that ended exactly full gets that
full container and the offset 131072, as the library, which holds a full
container until its next write, gives it; after a flush in between it gets
the next container and offset 0. The 4 unspecified bytes are written 0.
Two differences remain, both deliberate. For an object of 16 to 31 bytes
the observed library fed the running maximum, and the tail objects' flags
and time stamp, from the caller's memory past the object; blfx reads
nothing past an object, gives it no key and keeps the earlier values. And
its 0x20 did not count type-115 objects, nor type-65 objects of source 0,
written through its documented write call; blfx's counts every object it
accepts (§8).
blfx's reader takes such an entry by step 3 of "Using the index" (§16).

**Comment attributes.** A comment attribute is a type-65 object (the
application text of CAN_and_General §3.21) with flags 0, time stamp 0,
source 0 (+32), reserved 0 (+36), the text length (+40), four bytes that
are not specified (+44: not zero, different from one run to the next and
the same in every attribute object of one file, in the library's own
files on both versions and platforms: memory it did not initialise), then
the text from +48. The text is `name NUL value NUL` in the
library's wide characters (2-byte units from the Windows libraries and the
Linux library writing 5090200, 4-byte units from the Linux library writing
5050600; §14), and the text length is its byte count. Both
libraries keep one attribute per name and write them in ascending
ordinal order of the names, unit by unit and case-sensitive (not in the
order they were set), and their read interface lists them by index in
that order whatever order the file holds them in: the reader sorts, and
of two objects with the same name it lists one, the later in the file
(below). The library listed the attributes only when the tail was used
(below): with 0x48 zeroed, it listed none and returned the attribute
objects as ordinary objects.

**Attribute order.** blfx lists the attributes (blfx/reader.hpp,
tail_info::comment_attributes(), and the C getters, §18) as the reference
library does: in ascending order of each name's UTF-16 code units,
compared as unsigned 16-bit values, a proper prefix first; one per name,
the later object of a name kept. A name held in 4-byte units is compared
as its UTF-16 form (each unit up to 0xFFFF as itself, each above it as its
surrogate pair), so one name orders and merges the same at either width,
in a file that mixes them too. Malformed attributes, and 4-byte names
holding a surrogate value or a unit above 0x10FFFF (which have no UTF-16
form; the width rule of §14 never gives such text width 4, so no file
blfx reads gives one, and the rule keeps the order defined for every
input), have no key: they follow every keyed one,
in file order, and are never merged. The sort is stable and costs
O(n log n) comparisons, each bounded by the shorter name; n is bounded by
check 7's copy bound below. Observed: names set as Zeta, Alpha, Mid came
out Alpha, Mid, Zeta; b, B, a, A, _, 1, ab, Ab came out 1, A, Ab, B, _, a,
ab, b, in the file and by index, on both library versions on Windows
x64 and Linux x86-64; the same name set twice or more gave one object
holding the last value. Files whose attribute objects were reordered or
renamed by hand (sizes unchanged) were still listed in name order, and of
two objects with one name the later one's value was listed, once. Names
U+FF01, U+1F600, U+E000, U+D7FF and "Z", set in that order, came out Z,
U+D7FF, U+1F600, U+E000, U+FF01 from every library writing 2-byte text
(UTF-16 code-unit order: U+1F600 is held as D83D DE00), and Z, U+D7FF,
U+E000, U+FF01, U+1F600 from the Linux library writing 5050600, which
holds 4-byte text and orders by code point. blfx keeps the UTF-16 order at
both widths, so for that library's files it can list such names in
another order than that library does (names mixing U+E000..U+FFFF with
characters above U+FFFF only). The earlier reading that the libraries
store attributes "in the reverse of the order in which they were set" came
from pairs that happened to be set in descending name order.

**Attributes blfx writes.** writer::set_comment_attribute and, on a write
handle, BLSetCommentAttributeString (§18) store an attribute; close()
writes the stored ones into the final region as the reference library
does: one type-65 object per name, a later set of a name replacing its
value, in the order above (each name's key; for the text blfx writes that
is the name's UTF-16 code units as given), each object followed by its
osz mod 4 pad, the region cut at 131072 payload bytes like the data, at
the level in force at close, an empty container when none is set. Each
object: header size 32, version 1, flags, client index, object version
and time stamp 0, source 0 (+32), 0 (+36), the text's byte count (+40),
0 (+44: the reference library leaves these bytes unspecified), then
`name NUL value NUL` at the writer's width (2 by default, as the library
writing 5090200 on both platforms; 4 with wide_char_width 4, as the Linux
library writing 5050600). At width 2 the units are written as given,
unpaired surrogates included; at width 4 a surrogate pair becomes one
unit and an unpaired surrogate refuses the set. A name or value holding
U+0000 is refused (it would split the text), and so is a set while the
version field is below 4010600 (no tail would carry it) or once the
writer has failed (it writes no tail); the refusals are checked in the
order version field, U+0000, invalid unit, bound. An empty name or
value is written (`NUL v NUL`, `n NUL NUL`, `NUL NUL`). Attributes are
not objects of the file: 0x20, 0x38, 0x5C and the tail objects' flags
and time stamp ignore them; 0x18 counts the final region's containers as
any. Bound: blfx refuses the set that would make its own reader, with its
default options, refuse the final region (check 7 below): over the
attributes after the set, each attribute's object (osz, without its pad)
plus 128 plus 128 plus its text (osz - 48) bytes must stay within the
default payload cap of 16 MiB, a set of a stored name measured without
the object it replaces; that is about 8 MiB of text. blfx writes no
other limit. Observed (both library versions, Linux x86-64 and 64-bit
Windows, level 0 unless named): "N1" = "V1" and "Name2" = "Value-2" gave
one final container of 168 bytes (objects of 60 and 76); N = A then N = BB
gave one object, N = BB; an empty name, an empty value and both were
written as above (osz 52 for both empty); a null name or value returned
0 and stored nothing; sets before objects, after objects, after a stream
flush and with no object at all were all written; one value of 70,000
characters (a one-character name) gave final containers of 131072 and
8,984 bytes, 10,000 attributes six containers, every set returning 1 and
every value read back whole; 0x20 did not count attributes and the tail
objects carried the last object's flags and time stamp, not an
attribute's. The Linux library writing 5090200, given a 4-byte unit that
has no UTF-16 form (a surrogate value, one above 0x10FFFF), threw an
exception out of the setter and the process ended; blfx refuses the set
(returns 0) instead. A character above 0xFFFF was stored as its surrogate
pair, and that library's value call then gave a size one unit larger than
the text. On Linux x86-64 neither version read the other's attributes:
the library writing 5050600 read the text of the newer one's files as
4-byte units (wrong names and values, and reads past the text), the
library writing 5090200 read the older one's 4-byte text as 2-byte units
(each name cut to its first character, names merged where those agree).
blfx reads either width (§14) and writes 2-byte text by default, which
the newer Linux library and both Windows libraries read; its
wide_char_width 4 writes the older Linux library's form.

**How the reference reader uses the tail.** With a version field (0x08) of
4010600 or more the reader uses 0x48:
- 0x48 at the valid tail container: it returns the data objects and hides
  the tail's objects (two type-115 objects fewer than the stream holds).
- 0x48 zero: it reads every container to the end of the file and returns the
  type-115 and type-65 objects as ordinary objects.
- 0x48 at the first data container, inside a container or past the end of
  the file: no object at all. 0x48 at the second data container: the objects
  before it and the object split across it.
- Tail and final container cut off, header unchanged: no object. The same
  with 0x48..0x57 zeroed: every data object. The final container alone cut
  off: every data object, the tail still hidden.
With a version field of 4010599 or less the reader ignores 0x48 and returns
the type-115 objects as ordinary objects.

**What blfx reads.** The three fields are a claim, used only once every
part of it has been verified, and never a reason to drop data. The reader
checks, in this order, and reports the first check that fails (with the
file offset concerned) in the file information ("When the walk is made"
below says when it knows check 4's answer):
1. 0x48 is not zero (else there is no tail: none).
2. The version field is at least 4010600 (else version_too_old).
3. 0x48 is at least the header length, and 0x48 and 0x48 + 0x50 lie within
   the file, the sum computed without wrapping (else offset_out_of_range).
4. Walking the containers from the header length lands exactly on 0x48: each
   container's first 16 bytes must be a container header with a size of at
   least 32 (else walk_failed), and the walk steps from one container to the
   next by the same rules as the reading scan, its pad or a missing pad (§4),
   over the whole file; a step past 0x48 is not_a_boundary. The walk reads 16
   bytes per container (and up to two 4-byte signatures where the pad rule
   looks for the next container) and keeps nothing per container, so a file of many
   small containers costs time, not memory; it is strict in every recovery
   mode.
5. 0x50 is at least 32 (a tail region holds at least one container), the
   containers from 0x48 take exactly 0x50 bytes with their pads (the region
   walk below), their payloads are read under the reader's caps (§4) and,
   joined, hold whole type-115 objects and nothing else, or nothing at all,
   the last object followed by nothing or by up to 15 zero bytes before the
   region's end; 16 or more refuse it (else bad_tail_container).
   The objects are kept as copies; their bytes plus a fixed 128 bytes per
   copy, over the whole region, must stay within the payload cap, so that a
   payload of many tiny objects cannot cost several times its size (else
   bad_tail_container too). The figure is the same in every build, so the
   status does not depend on the build.
6. Either 0x48 + 0x50 + 0x54 is the file's size (the complete case), or 0x54
   is above 0 and 0x48 + 0x50 is (the final container alone missing); else
   size_mismatch.
7. In the complete case with 0x54 above 0, the containers from 0x48 + 0x50
   take exactly 0x54 bytes with their pads and hold whole type-65 objects
   and nothing else, the last followed by nothing or by up to 15 zero bytes
   before the region's end (16 or more refuse it), within the same
   bound for its copies over the whole region, each attribute costing its
   object's bytes, 128 + 128 bytes, and its text (the object's size minus
   48) (else bad_final_container).

An error the source reports while these checks read the file is not a
check that fails: opening the file fails with that error, or, for a walk
made later, the call that made it.

**When the walk is made.** Check 4 is the only one whose cost grows with
the file: a log of 5 GB has hundreds of thousands of containers, one read
each. Opening a file makes the other checks, and walks only when one of
checks 5 to 7 fails (the walk's failure, if it fails too, is then the one
reported, as the order says). When they all pass, the claim is reported as
valid (or valid with the final region missing) but stays open, and nothing
of the tail is used, until its walk is known:
- The read of the data takes the walk's very steps (the same header check,
  the same pad rule over the whole file), so it decides the claim with no
  read of its own. Landing on 0x48 makes 0x48 the end of the data in that
  same step. A header the walk would stop at, or a step past 0x48, drops
  the claim there, and the read, which ran over the whole file until then,
  goes on so.
- What needs the answer earlier makes the walk, once: a seek, the tail and
  its attributes (`reader::tail()`, `reader::check_tail()`, the C
  interface's attribute calls) and `BLEnumMetadata`. So does a read that
  ends with an error before 0x48, before it returns that error. An error
  the source reports in the walk is returned by that call (the read returns
  its own; `tail()`, which returns no error, is empty for that call), and
  the claim stays open for the next need.
- A read can come to its end with the claim still open: when that walk
  failed, or when recovery mode passed over an error of the source's that
  has the code of damage. The end then makes the walk. With
  return_tail_objects an error of the source's there is returned once, and
  then the end, without the tail's objects; without the option it is not
  returned, since nothing asked for is missing. The end does not walk again
  until the reader is repositioned.

For a source that reads without errors, the objects, their errors, the tail
and the status once known are those of a walk made at the start, and the one
difference is the status reported before then: valid, where it turns out to
be walk_failed or not_a_boundary. An error of the source's among the
containers' headers, which a walk at the start would return from open(),
comes from the later call that meets it.
`blfx::for_each_metadata`, which opens the file itself, walks at the start.

**The region walk (checks 5 and 7).** Each region is read three times,
always in strict mode. First its container headers are walked from its
start: each step reads 16 bytes, which must be a container header with a
size of at least 32, and moves by the size and the pad, osz + osz mod 4
summed in 64 bits; the walk must land exactly on the region's end. Unlike
the scan of the data (§4), a region takes no missing pad and no stray
padding: a container or a pad that would end past the region's end, a pad
that is missing (the next container found at the unpadded end), and bytes
at a step that are not a container header or too few for one (all-zero
bytes included) each refuse the region. An empty container inside a region
is a container like any other. The walk reads no payload and keeps nothing
per container. Then the payload is read, container by container at exactly
the walk's steps: once for its size and its first 16 bytes (what a read of
the whole file finds after 0x48, which the claim rule below uses), then
once for the objects, which are framed across the region's containers and
may cross their cuts but not the region's end: an object cut by the end
refuses the region, even when the next region's bytes would complete it.
In each of the two payload passes the containers together yield at most
the payload cap (16 MiB by default): a container that would yield more
than what is left of it (a stored container its stored bytes, whatever its
+24 declares; a zlib container its declared length, which it must inflate
to exactly) is refused before any of its bytes is read or inflated, so a
region of many containers that each inflate to the cap costs one cap per
pass, never more. No region the reference library writes is refused by
this bound before the copy bound of checks 5 and 7, which is stricter for
any payload of whole objects. A file whose regions are one container each
is checked exactly as before.

When every check passes the tail is valid (or valid with the final region
missing, then without attributes): reading stops at 0x48, and the tail's
objects (in file order) and the comment attributes (in name order, above)
are kept apart from the
objects read. An option returns them as well: the data region is read
exactly as without it, and once that read has ended, cleanly or with the
error that ends it, the tail region's objects and then the final
region's come back in file order, every one (the final region's are
objects, not the sorted attribute list), and the count of objects read
leaves them out. When any check fails
the whole file is read, the claimed tail's objects come back as ordinary
objects, and a damaged or cut file loses nothing a scan can still find. A
type-115 object among the data is data and is always returned. A copy
(blfx::copy) from a reader opened with that option writes the tail's
objects into the new file as data objects, in its own containers, counted
and indexed as any other: the copy gets its own closing tail over what it
writes when it is closed (§8).

The checks cannot see every false claim: the last data container may end
inside an object whose remaining bytes happen to form the tail container's
type-115 objects. A claim that passed every check falls only when an object that
starts before 0x48 and runs past it comes back whole when read on past
0x48: its end lies within the payload bytes of the tail and final
regions, which open() read (their containers' payloads joined in file
order: their size, and their first 16 bytes, read across the containers,
for a header cut by 0x48). The rule is the same with the option either way. Such
an object is the one a read of the whole file frames at the frame position,
at a start the padding tolerance (§7) takes, or at any position the
recovery search tries; the reader judges it from the bytes before 0x48 and
those payload bytes, and reads past 0x48 only once it does. Then the reader
reads on to the file's end exactly as a read of the
whole file does: the cut object comes back whole, everything after it as
data, the tail and final regions' objects included. The fall is recorded
when that object is framed with the payload at 0x48 loaded, or read whole;
from then on the status is not_a_boundary at 0x48 and the kept tail reports
nothing. Anything else before 0x48 leaves the claim standing: bytes that
cannot start such an object (zero bytes are trailing padding; "L", "LO" or
"LOB" can never become a signature, since the payload at 0x48 starts with
"LOBJ" or is empty), or an object whose size runs past those payload bytes
(a corrupt size field). The data region's read then ends at 0x48 as a read
of the region alone ends (errc::truncated, or the error the region gives),
and the tail stays kept: a read of the whole file could only report the
bytes as damage, and the tail would be lost to the caller for nothing.
A read that started at a seek-index entry never makes the claim fall
itself; §16 says how such a read is decided, and where it ends when the
claim stands. An
error the source reports past 0x48 before the fall is recorded is returned
and leaves the claim standing; it ends the read in both recovery modes, and
no position at or past 0x48 starts a data object (the recovery search stops
before 0x48). rewind() then reads the data region again.

While the claim stands, the padding tolerance (§7) never takes a start at
or past 0x48 after a data object: a read of the region alone ends cleanly
before it. Positions before 0x48 are judged over the bytes on both sides of
it, so one case differs from a read of the region alone: when fewer than
seven bytes lie between the last data object and 0x48 and they hold the
signature "LOBJ" (of a header cut by 0x48) at one of the four positions
after the object other than its pad's end, with only zero bytes before it,
the region alone holds too few bytes to apply the tolerance (the read ends
at the pad's end, errc::truncated), while the bytes after 0x48 let it take
the signature's position: the object carries padding_anomaly and
errc::truncated names that position.

An attribute's text is checked against its object: its length must not
reach past the object's end, and its width is found by the rule of §14.
Text that fails either is kept as a malformed attribute holding the raw
bytes the object holds; the tail stays valid. blfx's writer never writes
a malformed attribute (it refuses U+0000, above).

Established by: files were written through the documented API with known
objects (from a few to several thousand small objects, stored and
compressed, with and without comment attributes, on Windows x64 and Linux
x86-64) and their last containers decoded by hand: the tail container's offset and length and
the final container's length matched 0x48, 0x50 and 0x54, the sum matched
the file length, and the type-115 objects carried the last object's flags
and time stamp. Attributes set as two short name-value pairs appeared as two
type-65 objects in the final container, the later one first (its name was
the lower: the name order above), with a text
length of 24 for a 2-character name and value in 4-byte characters on Linux
(the library writing 5050600; the one writing 5090200 gave 12, in 2-byte
characters).
The reader cases come from copies of such a file patched by hand (0x48 set to
0, to the first data container, into a container, past the end of the file
and to the second data container; the tail and final containers cut off with
and without zeroing 0x48..0x57; the final container alone cut off; the
version field bisected between values that made the reader use 0x48 and not)
and read back through the documented API, counting the objects returned and
the attributes listed. A structure-only check of real measurement logs
agreed: a tail container of type-115 objects and a final container holding
a type-65 object, 0x48 + 0x50 + 0x54 equal to the file's length.

Regions of several containers: files written through the documented API
with 20,000 metadata documents of 8 bytes (a tail of 327,796 payload
bytes), with one comment attribute whose value is 70,000 characters, and
with 10,000 attributes, on Windows x64 and Linux x86-64 and at levels 0
and 6, had their last containers decoded by hand: the tail region was
three containers of 131072, 131072 and 65,652 uncompressed bytes, the
long attribute's final region two (131072 and 8,984 bytes, 2-byte text),
the 10,000 attributes' six (five of 131072 bytes and one of 24,640);
objects ran across the cuts; at level 6 the containers had sizes not a
multiple of 4 and each was followed by osz mod 4 pad bytes, counted in
0x50 and 0x54; and each library listed its own files' attributes back,
the long value whole. A tail of 7,000 documents (114,804 bytes) was one
container. An exact 131072-byte fill of the final region ended it with no
further container.

The index: files of 1000 to 3000000 CAN, CAN FD 64 and Ethernet objects
(1 ms apart, flags 2; one set with flags 1), stored and compressed, were
written through the documented API on Linux x86-64 and 64-bit Windows, and
their tail decoded by hand, each entry mapped to the object it names: the
object counts at which the list gained an entry, a second object, and a
thinning (1000, 1001, 2002, 83083, 84084, 166166, 1001000, 1002001 ...)
gave the forms, the placement and the thinning above (some of those counts,
2002, 166166 and 1001000 among them, with the Linux library only); files
with one object's time raised or lowered, a run of earlier times, a restart
half way, an object of the other unit, and five application-text objects
written first gave the running maximum and showed that every object of the
stream is counted (five leading CAN objects instead: Linux only). The two
platforms' tails were byte-identical but for the unspecified field of the
first two entries. A structure-only check of real
measurement logs agreed: the same two forms, entries naming object starts
in non-decreasing containers, and each entry's timestamp the running
maximum of the keys up to its object.

## 16. Seeking and timestamp peeking

**The seek key.** The reference library's seek by time compares each
object by a key made from the flags at +16 and the raw timestamp at +24:
with bit 0 of the flags set, the raw value times 10000; with any other
flags value the raw value as nanoseconds (0, 4 and 0x80000002 act as 2; 3
and 0xFFFFFFFF act as 1), the same unit rule as §9. It does so whatever the
header version: objects with header versions 0, 4 and 0xFFFF were compared
by the timestamp at +24, although the library's timestamp function gives
no value for them. Its timestamp peek reports, for an object of 32 bytes or
more with header version 1, 2 or 3, the same value as that key.

**The product wraps.** When raw x 10000 does not fit 64 bits, the
library's key, and the value its timestamp peek reports, is the product
modulo 2^64: raw 1844674407370956 (2^64 / 10000 + 1) gives 8384, raw 2^64 -
1 gives 2^64 - 10000 = 18446744073709541616. The object is neither skipped
nor given the largest key. In [1 ms][that 8384 object][5 ms] a 2-ms target
landed on the 5-ms object and a 6-ms target found nothing; in [that
object][1 ms][2 ms] a 5-microsecond target landed on it and a 10-microsecond
target on the 1-ms object. blfx's seek key is that same wrapped product,
computed by a function of its own: object_header::timestamp_ns() still
gives no value on that overflow (§9), and the two are kept apart on
purpose. The wrap feeds a comparison and a reported value only; it never
sizes, offsets or indexes anything. blfx's writer refuses an object whose
time offset reaches 2^63 ns (§8), so a wrapped key, or a bit-0 key of
2^63 or more, comes only from a file another writer made; an object with
neither unit bit is written whatever its raw value and keyed by that value
in ns, up to 2^64 − 1.

**Metadata documents have key 0.** A document's chunks (§12.1) carry flags
0 and timestamp 0, so a seek treats each as an object with key 0, as any
other object with those fields: in [CAN 1 ms][document][CAN 3 ms] a
target of 0 lands on the first CAN object and one of 2 ms on the 3-ms
object; in [document][CAN 1 ms] a target of 0 lands on the document.

**Where a seek lands.** On the first object, in file order, whose key is
at or after the target; timestamps are not assumed sorted (in a file of 1
ms, a flags-1 object of raw 2000000, which reads 20 s, and 3 ms, the
targets 2.5 ms and 3 ms landed on the 20-s object). A target after every
key finds nothing: the seek reports failure and the next peek finds no
object. A seek drops a pending peek: after a peek of the first object and a
seek to 15 s, the next peek succeeded and named the object at 15 s. The
seek worked without an index, on the Linux library too, although the
library manual says the seek is not supported under Linux (manual §2.16);
blfx seeks on every platform.

**Objects shorter than 32 bytes.** The library's seek compares a short
object by flags and a timestamp left over on the read handle (§9's model),
so it can stop on one: in [1 ms][24 bytes, flags 1][5 ms] a 2-ms target
landed on the 24-byte object, its left-over 1 ms read as 10 s under its own
flags 1. blfx gives a short object no key: it is never the target, and a
seek passes over it to the next object with a key at or after the target
(the 5-ms object there). This is a deliberate deviation; in files where the
left-over value puts the short object before the target (a 24-byte object
between 1 ms and 3 ms objects with flags 2, say) the two land alike.

**The timestamp peek through the C interface.** It answers for the object
a peek announced, from that object's own header and nothing else; the
caller's header must not be null but is not read. In this order: a header
version other than 1, 2 or 3 fails (returns 0, the output untouched), as
the reference library's peek did for versions 0, 4 and 0xFFFF on objects
of 32 bytes or more, and for version 0 on 16- and 24-byte objects and
0xFFFF on a 24-byte object (no other version was observed on a short
object); an object shorter than 32 bytes fails the
same way, where the reference library returned 1 with a value left over on
its read handle (§9; a deliberate difference); otherwise the call reports
the object's seek key above, the wrapped product included (raw
1844674407370956 with flags 1 gives 8384), and returns 1. blfx keeps no
timestamp per handle, so no value from another object, and no byte past
the object's size, ever reaches the caller. The announced object stays
announced: the call can be repeated with the same result, and a read or a
skip follows it as if it had not been made. Established by the experiments
of §9 and above, the library's timestamp peek called twice on each case
object with a sentinel in its output.

**What blfx's reader does.** reader::seek_time() returns true positioned
before the object found (the next peek() and next() give it) or false at
the end. The objects compared are those next() returns: a valid tail's
objects only when the reader returns them too, after the data. Every seek
starts afresh: it drops a pending peek and a pending skip and invalidates
every view. Objects passed over are not counted as read. The object found
is read whole before the seek returns and kept for the next peek() and
next(), so what a read of it meets is met by the seek: in strict mode its
error is returned, the reader left as next() leaves it after the same
error; in recovery mode it is passed over like other damage. In strict
mode an error met while seeking is returned and the reader is at its end;
in recovery mode a damaged container or object is passed over as next()
would pass it (§5), unreported, and the seek goes on: a seek that returned
it would meet the same damage on every retry and never land. A tail claim
that falls during a scan from the first object (§15) falls as it would
during next(); later seeks then compare the whole file. A seek that throws
(an allocation failure, a caller's source) leaves the reader where it was
before the call, a pending peek or skip included; only the views are
invalidated, and what the seek verified of the index is kept.

**How the reference library seeks with its index.** It goes through the
entries in index order to the first one whose timestamp is at or after the
target (an entry equal to the target counts), starts at the entry just
before that one, and compares objects in file order from the object that
entry names, that object included. With no entry at or after the target it
starts at the last entry; when the first entry already is, it scans from
the first object. Since each entry holds the largest key up to its object,
every object before the start has a key below the target, and the result
is the full scan's: the first object in file order whose key is at or after
the target. Files whose keys rose to a spike, dipped at an entry's object
or between entries, held a run of earlier times over an entry, or restarted
at 1 ms half way all landed that way, for targets on, between, before and
after the changed times; in the restarting file the second half was never
the target, since the first half already held a key at or after every
target up to its end. The library trusts the entry: nothing compares its
timestamp with the object it names. Patched entries showed this: an entry
whose timestamp was set to 0 made the seek start one entry later and pass
over the object; one set to 2^63 made it start one entry earlier; one that
named a later object (a later offset in its container, or the next
container) made the seek land there. An entry whose container offset named
no container header (past the end of the file, or 8 bytes into a
container) made that seek scan without the index; one whose container was
real but whose object offset named no object (inside an object, past the
payload, another container with the same offset) made the seek return 0
with no object (on the Linux library, the same handle then sought other
targets correctly). With the first index object's bytes 14..15 set to 0,
three of four targets returned 0 and the fourth landed (not analysed
further); with its entry-size field set to 16 every seek landed at the cost
of a scan; with its interval field set to 7 or 0 (0 on the Linux library
only) nothing changed; with the second object's bytes 14..15 set to 0, the
timings showed that object's entries unused but the later objects' entries
still in use (a 250-s target in a 300-s file sought fast; inferred from
the timing).

An object offset equal to its container's payload length names the first
byte of the next data container. The library writes such an entry itself
for an object that starts right after an exactly full container of 131072
bytes (the full container and 131072, not the next container and 0), and
it follows such an entry at the end of a container of any length: in a
file of 1000 CAN messages, a stream flush (ending a container A of 56,000
bytes) and 20 more, with the entry edited to name (A, 56000) and its
timestamp lowered below the target, the seek landed on the first object of
the next container, as for the library's own (next container, 0) entry; so
it did at levels 0 and 6, with both library versions, on Linux x86-64 and
64-bit Windows. One byte more, (A, 56001), and the last data container's
length (no data container after it) made the seek return 0 with nothing to
peek, and so did every later target whose search passed that entry (no
scan instead); a target before the entry was still found.

**Using the index.** Without a decoded index, or with seek_options::exact,
the seek scans from the first object. An index blfx's writer wrote (§15)
holds the running maximum, as the reference library's does, and is
followed exactly as the library's is. With one, it takes the entry the
reference library takes (above), and checks it before use:
1. its container offset lies in the data region, after the header and
   before the tail;
2. a walk over the container headers, reading 16 bytes per container and
   keeping nothing per container, from the nearest entry checked before
   at or before it (else from the header's end) lands exactly on it, by
   the scan's own pad rules (§4);
3. that container's payload is at least as long as the entry's object
   offset; an offset equal to its length names the first byte of the data
   containers after it (empty ones contribute nothing), and with no data
   container after it before 0x48 no object is framed (step 4 fails);
4. an object is framed exactly there without error, and its header read;
5. reading that object's frame and header does not run past 0x48 into the
   tail in a way that would make the claim fall (below; an object whose
   header lies before 0x48 but whose body runs past it is met by the scan
   that reads it).
The entry's timestamp is not compared with its object, as the reference
library does not compare it: an entry that passes is followed as written.
Each entry is checked at most once for the reader's life: one that passes
keeps its container offset, so a later seek that picks it starts there
without walking, and later walks start at the nearest checked container at
or before theirs, found by a binary search; one that fails is marked, and
every seek that picks it scans from the first object, while the other
entries stay in use. Where the reference library returns 0 for an entry
whose container is real but whose object offset names no object (also for
a later target whose search passes that entry), blfx scans from the first
object instead and lands where the full scan lands; so too where a first
index object whose bytes 14..15 were 0 made it return 0 (blfx then has no
index). Both are deliberate differences: a damaged index
never hides the answer. The first
entry at or after the target is found by a binary search over the running
maximum of the entries' timestamps, computed once when the tail is
decoded; an entry is located through the index objects' first entry
numbers, also by a binary search. Only an error the source reports while
an entry is checked is returned, whatever its code: a source's
errc::truncated (a file that became shorter while open) is a source error,
not a property of the file, and marks nothing.

The checks cannot prove that an entry is honest. An entry that names
another readable object, or holds a timestamp smaller than the largest key
before its object, is followed: the seek may pass over the object the full
scan finds, or land on a later one, as the reference library's does on the
same entry. An entry that names bytes inside another object's body, where
an object happens to be framed, passes every check too (a walk over
container headers cannot give the object boundaries before the entry,
since objects span containers), and a seek that starts there can land on
an object of that body. Each of these is memory-safe: the entry has passed
every bound before anything is read at it, and the scan from it is the
reader's ordinary scan. seek_options::exact gives the file-order result
from an index that is not trusted. Damage can make an honest entry such an
entry: in recovery mode a corrupt size field can make the read from the
first object take an object whose bytes hold the entry's object and the
ones after it, and a seek from the entry then lands on an object that read
never returns.

When a seek started at an entry, the errors that follow count object
indices from the entry's object and stream offsets from the start of its
container's payload, flagged index_relative; rewind() and an exact seek
count from the first object again. The index is used only while the tail
claim stands, and a read that started at an entry never makes the claim
fall itself, since its entry may not name an object of the stream (above):
the objects it frames may not be the ones a read from the first object
frames. When the seek's scan from an entry meets an object that would make
the claim fall (§15), the index is not used again and the seek is made from
the first object, whose read decides the claim. When a later peek(), next()
or skip() of a read that started at an entry meets one, a read from the
first object decides, passing over every object to 0x48: if it makes the
claim fall too, the read goes on as a read of the whole file (the object
whole, then the tail's objects as data); otherwise the index is not used
again and the read ends there, as a read of the data region alone ends at
an object cut by its end (errc::truncated, flagged index_relative), nothing
past 0x48 handed out and the tail kept. That deciding read costs a scan of
the data region, once unless the source fails during it: after it the
claim has fallen or the index is no longer used; an error the source
reports during it, whatever its code (a source's errc::truncated too), is
returned and the next read that meets the crossing decides again. In
strict mode it ends at the first damage, as next() would, so damage before
0x48 leaves the claim standing even where the read from the entry came
back whole past it.

**The seek through the C interface.** It is the same seek as
reader::seek_time(), with the same key, so the two land on the same
object; it returns 1 when it found one and 0 when no object is at or after
the target, when the reader meets an error (the strict reader is then at
its end), and when the caller cancels it. Whatever the outcome, an object
a peek announced is dropped before the reader moves: the next peek frames
the object at the new position, or finds none after a seek past the end.
The reference library's seek takes a progress callback, an argument for it
and a period in milliseconds. It called the callback with that argument
and a progress value between 0 and 1 (0 first, then values near 0.7 for a
15-s target in a 20-s file of 1-ms objects), one to three times with
periods of 0, 1 and 1000 ms. A return of 0 let the seek go on; any other
value (1 and -1 were tried) cancelled it: the seek returned 0 and the
stream stayed usable, positioned at the last index point the scan had
reached (the 14.014-s object for a 15-s target; the first object for a
0.5-s target). The next peek after a
cancelled seek named that object. On 32-bit Windows the library calls the
callback with the C calling convention, the caller removing the
arguments, although its own functions use the standard-call convention: a
callback declared with the latter lost 8 bytes of stack on each call and
the process crashed after the seek returned.

blfx calls the callback, when one is given, once as the scan starts
(progress 0) and then before it compares each object it frames, but at
most once per period (0: no limit), so a period longer than the seek
gives exactly the first call. The progress is how far into the data
region the container holding the object lies, as a share of the region
from 0 to 1; within one seek it never decreases, even when a seek that
started at an index entry goes back to the first object. A non-zero
return cancels the seek: it returns 0, positioned where its scan started,
at the object of the index entry it started from, or at the first object
when it started there or went back there. When calls come and what
progress values they carry are blfx's own; only the argument, the range
and the cancel's meaning follow the reference library. Progress is
reported only as the scan frames an object to compare: in a file whose
data is one container every report is 0, since every object lies in the
container at the region's start. The reader's hook behind it also reports
nothing while a scan in recovery mode passes over a damaged run (the next
object framed after it reports) or compares a valid tail's objects after
the data; a C handle reads in strict mode and does not return the tail's
objects, so neither case arises through the C interface today.

The callback runs while the seek holds the handle, on the thread that
called the seek. It must not throw. A call it makes on the same handle,
any function of the C interface, returns 0 at once and does nothing: the
handle records the seeking thread while the seek runs, and a call from
that thread on that handle fails without waiting for the handle (which
that thread holds already: waiting would never end). A close from the
callback fails the same way and leaves the handle open; the seek then
goes on and returns as it would have. Other handles can be used from the
callback, and calls on the same handle from other threads wait for the
seek, as calls on one handle always do. The guard covers the seeking
thread only: two threads whose seeks' callbacks each call the other's
handle wait for each other for ever, so a callback should not call a
handle that another thread may be seeking.

The callback must return normally; blfx cannot guard against the other
ways out. A throw out of it is undefined behaviour: it is a C callback,
which a compiler may assume never throws, so the exception may not be
caught at all (below). A longjmp out of it is undefined behaviour too: it
skips the seek's release of the handle and of the seeking-thread mark, so the
handle stays locked and its seeking thread's later calls on it fail. A
callback that never returns keeps the handle locked for good: calls on it
from other threads wait for ever, and so does a close from another thread
(the handle is already gone for later calls, which return 0). The same
holds for BLEnumMetadata's callback (§18), which runs under the same lock.

A seek that fails by an exception inside blfx (an allocation failure)
returns 0, and leaves the reader where it was before the call (above); an
exception escaping the callback is not promised to be caught at all. The
object a peek announced is dropped all the same, since the C seek forgets
it before the reader moves and cannot keep it: the seek's start invalidates the bytes a refused read of
a pointer type held (§18). When only a peek announced it, the reader's
own peek is still pending, so the next peek names that object again;
when a refused read had taken its bytes, the reader is already past it,
so the next peek names the object after it, and the refused object is
lost to the C interface.

Established by: files written through the documented API with known
objects, then sought through it with no progress callback, a fresh handle
per seek: three-object files of flags and header-version cases (§9's
experiment); three-object files around a flags-1 object of raw
1844674407370955, 1844674407370956 or 2^64 - 1 and a flags-2 object of
raw 2^64 - 1, with targets on both sides of each key, the same on Linux
x86-64, 64-bit Windows and 32-bit Windows; short objects between timed
ones; a 20000-object file with an index, peeked, sought to 15 s and 99 s,
and peeked again. The callback: the same 20000-object file sought to 15 s
and 0.5 s on 64-bit Windows with callbacks that recorded their argument
and progress and returned 0, 1 or -1, with periods of 0, 1 and 1000 ms;
on 32-bit Windows, callbacks of both conventions that recorded the stack
pointer at each entry, over three seeks in one process. The index
layout: §15. The index rule: files of 300000 CAN objects (and CAN FD 64,
Ethernet and flags-1 ones) sought through the documented API, a fresh handle
per target, at entries' timestamps, one nanosecond either side, and between,
in increasing files and in the files of §15 whose keys decrease; then the
same files with one entry patched by hand (its timestamp set to 0, 2^63 or
just either side of the target; its container offset past the end of the
file, 8 bytes on, or another container's; its object offset 8 or 24 bytes
on, past the payload, or at the previous or a later object), its prefix
fields patched, and both on stored and compressed tails; seek timings with
and without the tail showed the later index objects in use. Run on Linux
x86-64 and 64-bit Windows, with the same results, except where the text
above says Linux only.

## 17. C interface: identifiers, constants, struct layouts, macros

blfx/binlog_compat.h is meant to let a program written for the reference
library's C interface compile against blfx unchanged. What it shares with
that interface was established as follows; everything else in it
(declarations, comments, macro bodies) is blfx's own.

**Identifiers and constant values.** A local program enumerated the names
the reference library's C interface lets a caller spell (integer
constants, type names, structure tags and typedefs, structure members,
function-like macros with their argument counts, functions) and printed
the value of every integer constant as the compiler evaluated it (Linux
x86-64, g++ 13). Only those names and numbers were taken over, as
identifiers. Every object-type constant equals the type number of §10 for
the types the documents describe; type 124 has two names with the same
value, and both are defined. The documents print a few names with another
case or spelling (an ENV double constant, a system variable type and a few
members; the 2026 edition's §3.15 table prints the system variable type
names corrected, BL_SYSVAR_TYPE_DOUBLE, ...DOUBLEARRAY and ...BYTEARRAY,
and only its example code keeps the 2021 spellings); the header uses the
interface's spelling only.

**Constants added by the library writing 5090200.** The names and values
of every macro of the reference interfaces of the libraries writing
5050600 and 5090200 (§22) were listed and compared, with the same result
on Linux x86-64 and 64-bit Windows. The later one has 29 integer constants
the earlier one does not: eight object types, BL_OBJ_TYPE_VIDEOSYNC
108, BL_OBJ_TYPE_MACSEC_STATUS 134, BL_OBJ_TYPE_10BASET1S_STATUS 136,
BL_OBJ_TYPE_10BASET1S_STATISTIC 137,
BL_OBJ_TYPE_TUNNEL_PROTOCOL_DECODER_EVENT 138,
BL_OBJ_TYPE_CAN_XL_CHANNEL_FRAME 139, BL_OBJ_TYPE_CAN_XL_CHANNEL_ERRORFRAME
140 and BL_OBJ_TYPE_10BASET1S_CYCLESTATISTIC 141 (the types the 2026
editions add, §22), and 21 application IDs, BL_APPID_X2E 211 to
BL_APPID_PREH 231, one per value. blfx's header defines all 29 with those
values. Its library version constants stay those of the library writing
5050600 (5, 5, 6, 0), as the writer's default version field does (§2).

**Reserved type constants, renumbered by the library writing 5090200.**
The same comparison found, besides the version constants, one set of
integer constants both interfaces define with other values: the four
reserved object type names.

| Name | Library writing 5050600 | Library writing 5090200 |
|---|---|---|
| BL_OBJ_TYPE_reserved_4 | 108 | 115 |
| BL_OBJ_TYPE_reserved_5 | 115 | 116 |
| BL_OBJ_TYPE_reserved_6 | 116 | 117 |
| BL_OBJ_TYPE_reserved_7 | 117 | 135 |

blfx's header gives them the later numbers, so none of them shares a
value with a named object type and a switch over them and those names
compiles (BL_OBJ_TYPE_reserved_4 at 108 would repeat
BL_OBJ_TYPE_VIDEOSYNC; 124 is the only object type number with two
names). A program using a reserved_N name gets the later interface's
number, as it does when built against that interface; one written for
the earlier numbers sees different values. Type 115 (the tail's index
objects, §15) is therefore BL_OBJ_TYPE_reserved_4 in blfx's header; the
numbers carried by objects in files are unchanged.

**Types.** A second set of local probes compiled small programs against
the reference interface's header and printed type identities (C++
type traits, C _Generic and sizeof), never its text. They fixed the types
below; blfx's header is written to give the same ones, and its tests pin
them. All integer constants are macros whose expressions are int, except
the four GENERIC_* bits and BLINVALID_HANDLE_VALUE (a void*).

**Access modes and the system time.** On Linux the reference interface
defines the four GENERIC_* access bits (0x80000000, 0x40000000,
0x20000000, 0x10000000), each of type long (8 bytes there), and a system
time structure SYSTEMTIME with the pointer names PSYSTEMTIME and
LPSYSTEMTIME, guarded by SYSTEMTIME_DEFINED_FOR_LINUX (an int, value 1); on
Windows the same names come from the Windows SDK with the same values
(GENERIC_READ an unsigned long there, the other three long), and
SYSTEMTIME_DEFINED_FOR_LINUX does not exist. blfx does the same: off Windows the
header defines them, each guarded; on Windows it includes `<windows.h>` and
defines neither WIN32_LEAN_AND_MEAN nor NOMINMAX, so the includer keeps
control of those (blfx's own sources and tests set both for themselves;
the source-compatibility test sets neither). The structure is 16 bytes with
alignment 2: eight unsigned short fields in the order year, month, day of
week, day, hour, minute, second, millisecond (the order of §2's header
times), named as the Windows SDK names them (wYear, wMonth, wDayOfWeek,
wDay, wHour, wMinute, wSecond, wMilliseconds) on Linux too, at offsets 0
to 14 in steps of 2.

**Handles and type names.** A handle is pointer-sized; the create
functions return the all-ones pointer on failure (BLINVALID_HANDLE_VALUE,
0xFFFFFFFFFFFFFFFF on 64-bit targets). BLHANDLE, BL_LPBYTE, BL_LPSTR,
BL_LPWSTR and BL_PLONGLONG are type names provided as macros, so const
in front of one qualifies the pointee (const BL_LPSTR is const char*).
BLHANDLE names exactly void*, BL_LPBYTE unsigned char* (uint8_t*), BL_LPSTR
char* and BL_LPWSTR wchar_t*. BL_PLONGLONG is the platform's int64_t*:
long* on 64-bit Linux and long long* on Windows, so a long long* does not
convert to it on Linux, in the reference interface as in blfx.

**The test structure's text type.** The interface of the library writing
5090200 adds BL_WCHAR, a macro defined as char16_t unless the includer
defines it first, and makes BL_LPWSTR BL_WCHAR*, so the test structure's
three text members point to 2-byte units on Linux and Windows alike (the
interface of the library writing 5050600 has wchar_t* there, 4 bytes a
unit on Linux); its Linux library takes and returns those texts in
2-byte units (§14). blfx's Linux interface takes 4-byte wchar_t units
there, as the library writing 5050600 does, so on Linux blfx's header
keeps BL_LPWSTR and the texts wchar_t* and refuses to compile unless
BL_WCHAR and wchar_t are both 4 bytes (a 2-byte BL_WCHAR, or a 2-byte
wchar_t from -fshort-wchar, is refused): a program built for 2-byte units
would otherwise hand blfx a buffer half the size blfx reads. When such a
program assigns a pointer to 2-byte text to a text member without defining
BL_WCHAR, a C compiler typically gives a warning (an error by default on
GCC 14 and later).
A program built against the interface of the library writing 5090200
cannot be caught that way; it must be rebuilt against blfx's header
(README, Differences from binlog). On Windows, where wchar_t is 2 bytes,
a 2-byte BL_WCHAR is the texts' and BL_LPWSTR's character type, and any
other width fails to compile. Undefined, BL_WCHAR is wchar_t on both. The
check is a typedef of an array whose size is negative when the width
differs (blfx_bl_wchar_width_check), since C99 has no static assertion;
GCC and Clang name it in their error, MSVC gives only the header's line
(error C2118, negative subscript), and g++ reports a narrowing of the -1
on that line first. The probe tests judge a refusal by a control compile
without the header (the BL_WCHAR given must be a complete type) and by
the first error being the negative size on the check's line. Cygwin, which
does not define _WIN32 and has a 2-byte wchar_t, is outside what the
header supports: it takes the Linux branch and refuses to compile.

A C++ program that defines BL_WCHAR as char16_t on Windows sees text members of type char16_t*, while blfx
itself is compiled with wchar_t*: the same 2-byte units at the same
offsets.

**Header and statistics layouts.** The compiler-measured layouts, the same
on 64-bit Windows and Linux and natural alignment throughout:

| Structure | Size / alignment | Members (offset) |
|---|---|---|
| VBLObjectHeaderBase | 16 / 4 | mSignature 0, mHeaderSize 4, mHeaderVersion 6, mObjectSize 8, mObjectType 12 |
| VBLObjectHeader (version 1) | 32 / 8 | mBase 0, mObjectFlags 16, mClientIndex 20, mObjectVersion 22, mObjectTimeStamp 24 |
| VBLObjectHeader2 (version 2) | 40 / 8 | mBase 0, mObjectFlags 16, mTimeStampStatus 20, mReserved1 21, mObjectVersion 22, mObjectTimeStamp 24, mOriginalTimeStamp 32 |
| VBLVarObjectHeader (version 3) | 32 / 8 | mBase 0, mObjectFlags 16, mObjectStaticSize 20, mObjectVersion 22, mObjectTimeStamp 24 |
| VBLFileStatistics | 32 / 8 | mStatisticsSize 0 (u32), mApplicationID 4, mApplicationMajor 5, mApplicationMinor 6, mApplicationBuild 7 (u8 each), mFileSize 8, mUncompressedFileSize 16 (u64 each), mObjectCount 24, mObjectsRead 28 (u32 each) |
| VBLFileStatisticsEx | 136 / 8 | the same 32 bytes, then mMeasurementStartTime 32, mLastObjectTime 48 (system time each), and from 64 an anonymous union of mReserved (18 x u32) and an anonymous structure: mMeasurementStartTimeNs 64 (u32), mTimezoneInfoValid 68, mIsDST 69 (u8 each), mUTCOffset 70 (i16), mLastObjectTimeNs 72 (u32), blfx_reserved_tail 76 (15 x u32) |

The statistics structures have no table in the documents; their member
names come from the identifier list and their offsets from the same
measurement.

**The extended statistics structure's two spellings.** The interface of the
library writing 5050600 names the 72 bytes from +64 mReserved, 18 u32; the
interface of the library writing 5090200 names five members there
(mMeasurementStartTimeNs, mTimezoneInfoValid, mIsDST, mUTCOffset,
mLastObjectTimeNs, at the offsets above; the library manual's §3.4 lists
them too) followed by 15 reserved u32 it also calls mReserved, with the
structure's size and alignment unchanged (measured, Linux x86-64 and 64-bit
Windows alike). blfx's header holds both spellings in one anonymous union
whose first member is the 18-element mReserved, so source written for
either version compiles, and an initializer of {0} (C) or {} (C++) zeroes
all 72 bytes. Code written for the later version that indexes its
mReserved reads 12 bytes earlier under blfx's header: its elements 0 to 2
overlay the five members, the rest are zero. The trailing array is named
blfx_reserved_tail, since one structure cannot hold two members named
mReserved. C99 has no anonymous union or structure and C++ no anonymous
structure: the header marks both with __extension__ for GCC and Clang
(clang-cl included) and turns MSVC's warning 4201 off around them, so the
header stays warning-free under -Wpedantic and /W4, in C99 and C++.
A positional initializer written for the earlier interface that reaches
the array (braces around 18 values) now initializes the union's first
member and draws -Wmissing-braces. The library writes the structure
through byte copies only; a caller who writes one spelling and reads the
other reads the same bytes, which C allows and ISO C++ does not, though
GCC, Clang and MSVC support it.

**Function-like macros.** The reference macros' bodies were not taken
over. A local program evaluated each one on 0, every single-bit input of
32 bits, all ones, and the mixed values 0x5A, 0xA5, 0x0F, 0xF0, 0x12345678
and 0xFFFFFFFF (composers: each argument alone over 0, 1, 2, 3, 0xF, 0x10,
0xFF, 0x100, 0xFFFF, 0xFFFFFFFF, plus combinations), and the results were
recorded as functions of the input. blfx's macros are written to give
those results:

- CAN message flags byte: direction = bits 0-3, error frame not sent
  (NERR) = bit 5, wake-up = bit 6, remote frame = bit 7 (CAN_and_General
  §3.2.1's bit table). CAN_MSG_DIR gives bits 0-3, CAN_MSG_NERR, CAN_MSG_WU and
  CAN_MSG_RTR bits 5, 6 and 7 as 0 or 1. CAN_MSG_FLAGS(dir, rtr) and
  CAN_MSG_FLAGS_EXT(dir, rtr, wu, nerr) compose the byte from those fields;
  a direction above 15 and the higher bits of a one-bit argument are
  dropped: rtr 2 gives 0 and rtr 3 gives 1; (1, 1, 1, 1) gives 0xE1, all
  arguments 0xFF give 0xEF.
- CAN FD flags: CAN_FD_MSG_EDL, _BRS and _ESI give bits 0, 1 and 2;
  CAN_FD_MSG_FLAGS(edl, brs, esi) composes them, bit 0 of each argument
  counting (the eight combinations of 0 and 1 give 0 to 7). No document
  defines these.
- App text flags of the database channel information (CAN_and_General
  §3.21): version = bits 0-7, channel = bits 8-15, bus type = bits 16-23,
  CAN FD = bit 24, each extracted shifted down. The composer's argument
  order is (version, bus type, channel, CAN FD): the second argument goes
  to bits 16-23 and the third to bits 8-15; (2, 0x0B, 3, 1) gives
  0x010B0302.
- App text flags of a trace line: source = bits 0-3, show in trace = bit
  4, text only = bit 5; APPTEXT_TRACELINE_FLAGS(1, 1, 1) gives 0x31 and
  (3, 1, 0) gives 0x13.
- Result types, whatever the arguments' types: the CAN and CAN FD macros
  and the app text extractors give an unsigned char (1 byte), the two app
  text composers an unsigned int (4 bytes), in C and in C++.
- BLHasExtFrameData(p), on a type-101 or type-104 structure (§13), is 1
  exactly when the extension data offset is not zero and the object size
  field is at least that offset plus 8, else 0, as a bool in C++ and an
  int in C (the type of a logical and in each language): offset
  76 with size 80 gives 0 and with 84 gives 1; offset 136 with 144 gives 1
  and with 88 gives 0; offset 144 with 152 gives 1; offset 0 always gives
  0. blfx computes the sum in 64 bits. BLExtFrameDataPtr(p) is the
  structure's address plus the offset, whatever the offset, with no check,
  as a VBLCANFDExtFrameData* in C and C++. The probes used non-const
  structures only; for a const one blfx gives the same non-const pointer
  in both languages (C cannot carry the const through a macro), computing
  the address through an unsigned integer so that no cast drops a
  qualifier. Both macros evaluate their argument more than once.

blfx's composers and extractors use only casts and bit operations on their
arguments, so they stay constant expressions in C and C++; a cast to
unsigned char gives the 1-byte results, and the composers' bitwise result
on unsigned int operands is already the 4-byte unsigned int.

**Functions.** The header declares the interface's functions with C
linkage and its own parameter names, with the parameter and return types
the probes found, constness included: handles as void*; access modes,
flags, write options and comment attribute indexes and sizes as unsigned
int (uint32_t; not unsigned long, so not DWORD on Windows); application
fields as unsigned char; names and strings as const char* or const
wchar_t*, attribute output buffers as wchar_t*; the object pointer of
BLWriteObject, BLPeekObject, BLSkipObject, BLReadObject,
BLReadObjectSecure and BLFreeObject non-const, and of BLPeekTimestamp
const, with its timestamp output a uint64_t* (unsigned long* on Linux);
BLReadObjectSecure's buffer size a size_t; BLSeekTime's time a uint64_t and
its period an unsigned short, its progress callback an int(void*, float);
the system time of BLSetMeasurementStartTime a non-const SYSTEMTIME*, and
BLSetMeasurementStartTime2's the same, followed by its nanoseconds as an
unsigned int, the valid and daylight-saving flags as unsigned char and the
offset as short (the argument kinds observed on the library writing
5090200, which declares it for C and C++ alike). Each
returns an int, 1 on success and 0 on failure, the create functions
(void*) excepted. On 64-bit Windows and Linux there is one calling
convention; on 32-bit Windows the functions are standard-call and the
seek's progress callback is not (§20).

**Object structures.** Each object structure the documents describe is
declared with the interface's structure tag (`<Name>_t`) and typedef name,
its members in the interface's order and spelling, reserved members
included, at the offsets and with the widths a compiler gave the
interface's own structures (sizeof, alignof and offsetof of every member,
nested members included, measured on 64-bit Windows, Linux x86-64 and
32-bit Windows; the two 64-bit targets agree everywhere). Natural
alignment reproduces every measured layout: each member sits at the first
multiple of its own alignment after the previous one, each structure's
alignment is its largest member's, and its size is rounded up to that; no
packing is involved. The 64-bit numbers below are those the header gives
and its tests check. Each member also has the exact C type a compiler gave
the interface's member, the same on all three targets: an unsigned 8-,
16- or 32-bit member is unsigned char, unsigned short or unsigned int
(uint8_t, uint16_t, uint32_t; never unsigned long, so never a Windows
DWORD), a 64-bit one uint64_t (unsigned long on Linux x86-64, unsigned
long long on Windows), a signed one short or int, a floating one double;
text is plain char (char arrays, and char* pointing to non-const char),
bytes are unsigned char (arrays and pointers), and the test structure's
wide text is wchar_t* by default (BL_LPWSTR, above; on Windows a
predefined BL_WCHAR makes it BL_WCHAR*). Each pointer member carries the
variable part its length member counts (§11). No object structure has an
anonymous member, a union or a bit-field, and each has exactly the direct
members listed here; the tests check every member's type and each
structure's member count. (The extended statistics structure, above, is
the one structure with an anonymous union.)

The structures of the objects the 2026 editions add (types 108, 134, 136,
137, 138, 141) were measured on the 2026 version of the interface (binlog
5.9.2) on 64-bit Windows and Linux x86-64 only (it has no 32-bit
library): tag names, member names, offsets, widths, sizes and alignment,
and that no member lies at any of their gaps, with each member's width and
signedness. Their member types are the unsigned types those measurements
give (uint8_t, uint16_t, uint32_t, uint64_t, and unsigned char[6] for the
MACsec address), as the 2026 documents print them, except type 137's
hardware channel, which the document prints as uint8_t and which measures
2 bytes (uint16_t). The same holds for the CAN XL structures (types 139
and 140), measured the same way, whose data pointer is char* as the
documents' BL_LPSTR; the pointee type was not probed.

Where a document prints a structure or member name differently from the
interface, the interface's spelling is used and the document's is not
added: type 110's structure is VBLA429Error (CAN_and_General §3.31 calls it
VBLA429ErrorEvent); the CRC delimiter time offset of types 101 and 104 is
mTimeOffsetCrcDelNs (§3.4 and §3.7 print another case); type 129's change
type is mChangedType (§3.13: mChangeType); type 98's counts of the errors
the redundancy check and the integrity check found are
mStatRedundantErrorPacketCount and mStatIntegrityErrorPacketCount (§3.25
names both members otherwise); type 112's bus load is mBusLoad (§3.33:
mBusload). Type 113's unlisted byte at 39 is the member mReserved. Type
128's static and dynamic parts are members (mStatic, mDynamic) of two
structure types of their own. The interface does give those types a name,
but blfx does not know it (it is not among the identifiers measured), so
the header declares them without a tag and invents none. Access through
mStatic and mDynamic works as with the interface, but a program that names
either part's type does not compile against this header (a known
limitation). The CAN XL objects (types 139 and 140) hold their parts the
same way, and there the tags are known (measured on the 2026 version of
the interface): VBLCANXLBitTimingDataStatic_t and
VBLCANXLBitTimingDataDynamic_t for 139 (named after the bit timing
block, not the frame), VBLCANXLChannelErrorFrameStatic_t and
VBLCANXLChannelErrorFrameDynamic_t for 140. The header declares them
inside the outer structure, as the interface does: in C they are names
at file scope, in C++ members of the outer structure
(VBLCANXLChannelFrame_t::VBLCANXLBitTimingDataStatic_t).

CAN and general structures (64-bit: offset/width; member widths as the
documents give them unless noted, member types as above):

| Structure (CAN_and_General §) | Size / alignment | Members |
|---|---|---|
| VBLCANFDExtFrameData (§3.4) | 8 / 4 | mBTRExtArb 0/4, mBTRExtData 4/4 |
| VBLCANMessage (§3.2.1) | 48 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/1, mDLC 35/1, mID 36/4, mData 40/8 |
| VBLCANMessage2 (§3.3) | 56 / 8 | as VBLCANMessage to 47, mFrameLength 48/4, mBitCount 52/1, mReserved1 53/1, mReserved2 54/2 |
| VBLCANFDMessage (type 100, §12.7) | 120 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/1, mDLC 35/1, mID 36/4, mFrameLength 40/4, mArbBitCount 44/1, mCANFDFlags 45/1, mValidDataBytes 46/1, mReserved1 47/1, mReserved2 48/4, mData 52/64 |
| VBLCANFDMessage64 (§3.4) | 144 / 8 | as §13, mExtFrameData 136/8 |
| VBLCANErrorFrame (§3.5) | 40 / 8 | mHeader 0/32, mChannel 32/2, mLength 34/2 |
| VBLCANErrorFrameExt (§3.6) | 64 / 8 | as §12.1 (type 73) |
| VBLCANFDErrorFrame64 (§3.7) | 152 / 8 | as §13, reserved1 43/1, mExtFrameData 140/8 |
| VBLCANOverloadFrame (§3.8) | 40 / 8 | mHeader 0/32, mChannel 32/2, mDummy 34/2 |
| VBLCANDriverStatistic (§3.9) | 64 / 8 | as §12.1 (type 4) |
| VBLCANDriverError (§3.10) | 40 / 8 | as §12.1 (type 31) |
| VBLCANDriverErrorExt (§3.11) | 64 / 8 | as §12.1 (type 74); mReserved3 48/16 is four u32 |
| VBLCANDriverHwSync (§3.12) | 40 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/1, mDummy 35/1 |
| VBLCANSettingsChanged (§3.13) | 48 / 8 | mHeader 0/32, mChannel 32/2, mChangedType 34/1, mBitTimings 36/8 (VBLCANFDExtFrameData) |
| VBLEnvironmentVariable (§3.14) | 56 / 8 | mHeader 0/32, mNameLength 32/4, mDataLength 36/4, mName 40/8 (char*), mData 48/8 (uint8_t*) |
| VBLSystemVariable (§3.15) | 72 / 8 | mHeader 0/32, mType 32/4, mRepresentation 36/4, mReserved 40/8 (two u32), mNameLength 48/4, mDataLength 52/4, mName 56/8 (char*), mData 64/8 (uint8_t*) |
| VBLGPSEvent (§3.16) | 80 / 8 | mHeader 0/32, mFlags 32/4, mChannel 36/2, mReserved 38/2, mLatitude, mLongitude, mAltitude, mSpeed, mCourse 40, 48, 56, 64, 72 (doubles) |
| VBLWlanFrame (§3.17) | 56 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/2, mDir 36/1, mRadioChannel 37/1, mSignalStrength 38/2 (signed), mSignalQuality 40/2, mFrameLength 42/2, mFrameData 48/8 (uint8_t*) |
| VBLWlanStatistic (§3.18) | 64 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/2, then six u32 counters at 36 to 56 |
| VBLTriggerCondition (§3.19) | 64 / 8 | mHeader 0/32 (version-3 header), mStatic 32/12 (mState 32/4, mTriggerBlockNameLength 36/4, mTriggerConditionLength 40/4), mDynamic 48/16 (mTriggerBlockName 48/8, mTriggerCondition 56/8, char* each) |
| VBLCANXLBitTimingData (§3.39, 2026) | 16 / 8 | mBitTimingConfiguration 0/8, mHardwareChannelSettings 8/8 |
| VBLCANXLChannelFrame (139, §3.39, 2026) | 144 / 8 | mHeader 0/32 (version-3 header), mStatic 32/104 (mChannel 32/1, mTxCount 33/1, mDir 34/1, mFrameLength 36/4, mBitCount 40/2, mID 44/4, mSDT 48/1, mDLC 50/2, mDataLength 52/2, mSBC 54/2, mPCRC 56/2, mVCID 58/1, mAF 60/4, mStuffCount 64/1, mFCRC 68/4, mTimeOffsetBrsNs 72/4, mTimeOffsetCrcDelNs 76/4, mFlags 80/4, mReserved 84/4, mArbitrationData 88/16, mFDPhaseData 104/16, mXLPhaseData 120/16), mDynamic 136/8 (mData 136/8, char*) |
| VBLCANXLChannelErrorFrame (140, §3.40, 2026) | 152 / 8 | mHeader 0/32 (version-3 header), mStatic 32/112 (mChannel 32/1, mValidityFlags 36/4, mErrorCode 40/2, mErrorPosition 42/2, mMessageFlags 44/4, mFrameLength 48/4, mID 52/4, mADS 56/1, mSDT 57/1, mDLC 58/2, mDataLength 60/2, mSBC 62/2, mPCRC 64/2, mVCID 66/1, mAF 68/4, mFCRC 72/4, mFCP 76/1, mDAS 77/1, mTimeOffsetArb2DataNs 80/4, mTimeOffsetData2ArbNs 84/4, mReserved 88/4, mArbitrationData 96/16, mFDPhaseData 112/16, mXLPhaseData 128/16), mDynamic 144/8 (mData 144/8, char*) |
| VBLAppTrigger (§3.20) | 56 / 8 | as §12.1 (type 5) |
| VBLAppText (§3.21) | 56 / 8 | mHeader 0/32, mSource 32/4, mReserved 36/4, mTextLength 40/4, mText 48/8 (char*) |
| VBLEventComment (§3.22) | 48 / 8 | mHeader 0/32, mCommentedEventType 32/4, mTextLength 36/4, mText 40/8 (char*) |
| VBLGlobalMarker (§3.23) | 88 / 8 | mHeader 0/32, mCommentedEventType 32/4, mForegroundColor 36/4, mBackgroundColor 40/4, mIsRelocatable 44/1, mGroupNameLength 48/4, mMarkerNameLength 52/4, mDescriptionLength 56/4, mGroupName 64/8, mMarkerName 72/8, mDescription 80/8 (char* each) |
| VBLAfdxFrame (§3.24) | 80 / 8 | mHeader 0/32, mSourceAddress 32/6, mChannel 38/2, mDestinationAddress 40/6, mDir 46/2, mType 48/2, mTPID 50/2, mTCI 52/2, mEthChannel 54/1, mAfdxFlags 56/2, mBAGusec 60/4, mPayLoadLength 64/2, mPayLoad 72/8 (uint8_t*) |
| VBLAfdxStatistic (§3.25) | 88 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/2, then thirteen u32 at 36 to 84 |
| VBLAfdxBusStatistic (§3.26) | 96 / 8 | as §12.1 (type 107) |
| VBLAfdxLineStatus (§3.27) | 16 / 4 | mFlags 0/2, then eight single bytes at 2 to 9, mBitrate 12/4 |
| VBLAfdxStatus (§3.28) | 72 / 8 | mHeader 0/32, mChannel 32/2, mStatusA 36/16, mStatusB 52/16 (VBLAfdxLineStatus) |
| VBLAfdxErrorEvent (§3.29) | 1064 / 8 | mHeader 0/32, mChannel 32/2, mErrorLevel 34/2, mSourceIdentifier 36/4, mErrorText 40/512, mErrorAttributes 552/512 (char arrays) |
| VBLA429Message (§3.30) | 88 / 8 | as §12.1 (type 113), the byte at 39 named mReserved; mErrReason signed |
| VBLA429Error (§3.31) | 1072 / 8 | mHeader 0/32, mChannel 32/2, mErrorType 34/2, mSourceIdentifier 36/4, mErrReason 40/4, mErrorText 44/512, mErrorAttributes 556/512 (char arrays) |
| VBLA429Status (§3.32) | 56 / 8 | as §12.1 (type 111) |
| VBLA429BusStatistic (§3.33) | 584 / 8 | as §12.1 (type 112); mLabelCount 72/512 is 256 u16 |
| VBLTestStructure (§3.34) | 88 / 8 | mHeader 0/32, mExecutingObjectIdentity 32/4, mType 36/2, mUniqueNo 40/4, mAction 44/2, mResult 46/2, the three lengths 48, 52, 56 (u32), mExecutingObjectName 64/8, mName 72/8, mText 80/8 (wchar_t* each) |
| VBLDataLostBegin (§3.35) | 40 / 8 | mHeader 0/32, mQueueIdentifier 32/4 |
| VBLDataLostEnd (§3.36) | 56 / 8 | mHeader 0/32, mQueueIdentifier 32/4, mFirstObjectLostTimeStamp 40/8 (uint64_t; the 2021 edition printed a 4-byte member, as §12.1 type 126), mNumberOfLostEvents 48/4 |
| VBLWaterMarkEvent (§3.37) | 40 / 8 | mHeader 0/32, mQueueState 32/4 |
| VBLTunnelProtocolDecoderEvent (138, §3.41, 2026) | 56 / 8 | mHeader 0/32, mDecoderType 32/4, mEventType 36/4, mDeviceId 40/4, mStreamId 44/4, mInterfaceId 48/4 |
| VBLVideoSync (108, §3.42, 2026) | 40 / 8 | mHeader 0/32, mFrameNumber 32/8 |

Ethernet structures (64-bit: offset/width; member types as above):

| Structure (type, Ethernet §) | Size / alignment | Members |
|---|---|---|
| VBLEthernetFrame (71, §3.1) | 64 / 8 | mHeader 0/32, mSourceAddress 32/6, mChannel 38/2, mDestinationAddress 40/6, mDir 46/2, mType 48/2, mTPID 50/2, mTCI 52/2, mPayLoadLength 54/2, mPayLoad 56/8 (uint8_t*) |
| VBLEthernetStatus (103, §3.2) | 56 / 8 | as §12.2 (type 103): mChannel 32/2, mFlags 34/2, eight single bytes at 36 to 43 (mLinkStatus to mHardwareChannel), mBitrate 44/4, mLinkUpDuration 48/8 |
| VBLEthernetPhyState (133, §3.3) | 40 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/2, mPhyState 36/1, mPhyEvent 37/1, mHardwareChannel 38/1 |
| VBLEthernetStatistic (114, §3.4) | 104 / 8 | mHeader 0/32, mChannel 32/2, seven 8-byte counters mRcvOk_HW, mXmitOk_HW, mRcvError_HW, mXmitError_HW, mRcvBytes_HW, mXmitBytes_HW, mRcvNoBuffer_HW at 40 to 88, mSQI 96/2 (signed), mHardwareChannel 98/2 |
| VBLMacsecStatus (134, §3.10, 2026) | 48 / 8 | mHeader 0/32, mChannel 32/2, mFlags 34/2, mLinkStatus 36/1, mAddr 37/6, mPort 44/2, mAN 46/1, mHardwareChannel 47/1 |
| VBL10BaseT1SStatus (136, §3.11, 2026) | 40 / 8 | mHeader 0/32, mChannel 32/2, mStatusField 34/2, mHardwareChannel 36/1 |
| VBL10BaseT1SStatistic (137, §3.12, 2026) | 48 / 8 | mHeader 0/32, mChannel 32/2, mRemoteJabberCount 36/4, mCorruptedTransmitCount 40/4, mHardwareChannel 44/2 (the document: uint8_t, §12.2) |
| VBL10BaseT1SCycleStatistic (141, §3.13, 2026) | 72 / 8 | mHeader 0/32, mChannel 32/2, mCycleCounter 40/8, mObservedEmptyCycles 48/2, mObservedCycles 50/2, mCurrShortestCycleTime 52/4, mCurrLongestCycleTime 56/4, mFlags 60/4, mHardwareChannel 64/2 |
| VBLEthernetRxError (102, §3.5) | 64 / 8 | mHeader 0/32, mStructLength 32/2, mChannel 34/2, mDir 36/2, mHardwareChannel 38/2, mFcs 40/4, mFrameDataLength 44/2, mReserved2 46/2 (not in the document, §12.2), mError 48/4, mFrameData 56/8 (uint8_t*) |
| VBLEthernetFrameEx (120, §3.6) | 72 / 8 | mHeader 0/32, mStructLength 32/2, mFlags 34/2, mChannel 36/2, mHardwareChannel 38/2, mFrameDuration 40/8, mFrameChecksum 48/4, mDir 52/2, mFrameLength 54/2, mFrameHandle 56/4, mReserved 60/4, mFrameData 64/8 (uint8_t*) |
| VBLEthernetErrorEx (122, §3.8) | 72 / 8 | as VBLEthernetFrameEx, mError 60/4 in place of mReserved |

VBLEthernetFrameForwarded (type 121, §3.7) and VBLEthernetErrorForwarded
(type 123, §3.9) are typedef names of the structure types of 120 and 122
themselves, with no tag of their own: the measurement found each the same
type as its counterpart, not merely one of the same layout, so a pointer to
one is a pointer to the other in C and C++. The document spells type 114's
Tx byte counter mtXmitBytes_HW; the header uses the interface's
mXmitBytes_HW. Type 102's unlisted 2-byte member at 46 is mReserved2.

FlexRay structures (64-bit: offset/width; member types as above; no
pointers, so the 32-bit Windows structures are the same):

| Structure (type, FlexRay §) | Size / alignment | Members |
|---|---|---|
| VBLFLEXRAYData (29, §3.4) | 56 / 8 | by position, §12.7 |
| VBLFLEXRAYSync (30, §3.4) | 56 / 8 | by position, §12.7 |
| VBLFLEXRAYStatusEvent (45, §3.4) | 80 / 8 | by position, §12.7 |
| VBLFLEXRAYV6StartCycleEvent (40, §3.5) | 56 / 8 | as §12.3 (type 40): mChannel 32/2, mDir 34/1, mLowTime 35/1, mFPGATick 36/4, mFPGATickOverflow 40/4, mClientIndex 44/4, mClusterTime 48/4, mDataBytes 52/2, mReserved 54/2 |
| VBLFLEXRAYV6Message (41, §3.6) | 128 / 8 | as type 40 to 51, then mFrameId 52/2, mHeaderCRC 54/2, mFrameState 56/2, mLength 58/1, mCycle 59/1, mHeaderBitMask 60/1, mReserved1 61/1, mReserved2 62/2, mDataBytes 64/64 |
| VBLFLEXRAYVFrReceiveMsg (50, §3.7) | 336 / 8 | mHeader 0/32, mChannel 32/2, mVersion 34/2, mChannelMask 36/2, mDir 38/1, mClientIndex 40/4, mClusterNo 44/4, mFrameId 48/2, mHeaderCRC1 50/2, mHeaderCRC2 52/2, mByteCount 54/2, mDataCount 56/2, mCycle 58/1, mTag 60/4, mData 64/4, mFrameFlags 68/4, mAppParameter 72/4, mDataBytes 76/254 |
| VBLFLEXRAYVFrReceiveMsgEx (66, §3.8) | 376 / 8 | as type 50 to mAppParameter, but mDir 38/2 and mCycle 58/2; then mFrameCRC 76/4, mFrameLengthNS 80/4, mFrameId1 84/2, mPDUOffset 86/2, mBlfLogMask 88/2, mReservedW 90/2, mReserved 92/24 (six u32), mDataBytes 116/254 |
| VBLFLEXRAYVFrStartCycle (49, §3.9) | 96 / 8 | mHeader 0/32, mChannel 32/2, mVersion 34/2, mChannelMask 36/2, mDir 38/1, mCycle 39/1, mClientIndex 40/4, mClusterNo 44/4, mNmSize 48/2, mDataBytes 50/12, mTag 64/4, mData 68/20 (five u32), mReserved 88/2 |
| VBLFLEXRAYVFrStatus (48, §3.10) | 104 / 8 | mHeader 0/32, mChannel 32/2, mVersion 34/2, mChannelMask 36/2, mCycle 38/1, mClientIndex 40/4, mClusterNo 44/4, mWus 48/4, mCcSyncState 52/4, mTag 56/4, mData 60/8 (two u32), mReserved 68/32 (sixteen u16, §12.3) |
| VBLFLEXRAYVFrError (47, §3.11) | 72 / 8 | mHeader 0/32, mChannel 32/2, mVersion 34/2, mChannelMask 36/2, mCycle 38/1, mClientIndex 40/4, mClusterNo 44/4, mTag 48/4, mData 52/16 (four u32), mReserved 68/2 |

LIN structures (64-bit: offset/width; member types as above; no pointers,
so the 32-bit Windows structures are the same). The four common event
structures (§12.4) are structures of their own, each held by its users as
one member of that structure type, and each nests the one before it at its
start:

| Structure (type, LIN §) | Size / alignment | Members |
|---|---|---|
| VBLLINBusEvent (§3.1.4) | 16 / 8 | mSOF 0/8, mEventBaudrate 8/4, mChannel 12/2, mReserved 14/2 (two bytes) |
| VBLLINSynchFieldEvent (§3.1.5) | 32 / 8 | mLinBusEvent 0/16 (VBLLINBusEvent), mSynchBreakLength 16/8, mSynchDelLength 24/8 |
| VBLLINMessageDescriptor (§3.1.6) | 40 / 8 | mLinSynchFieldEvent 0/32 (VBLLINSynchFieldEvent), mSupplierID 32/2, mMessageID 34/2, mNAD 36/1, mID 37/1, mDLC 38/1, mChecksumModel 39/1 |
| VBLLINDatabyteTimestampEvent (§3.1.7) | 112 / 8 | mLinMsgDescrEvent 0/40 (VBLLINMessageDescriptor), mDatabyteTimestamps 40/72 (nine u64) |
| VBLLINMessage (11, §3.2.1) | 56 / 8 | mHeader 0/32, mChannel 32/2, mID 34/1, mDLC 35/1, mData 36/8, mFSMId 44/1, mFSMState 45/1, mHeaderTime 46/1, mFullTime 47/1, mCRC 48/2, mDir 50/1, mReserved 51/1 |
| VBLLINCRCError (12, §3.2.2) | 56 / 8 | as VBLLINMessage (a structure type of its own) |
| VBLLINReceiveError (14, §3.2.3) | 48 / 8 | mHeader 0/32, mChannel 32/2, mID 34/1, mDLC 35/1, mFSMId 36/1, mFSMState 37/1, mHeaderTime 38/1, mFullTime 39/1, mStateReason 40/1, mOffendingByte 41/1, mShortError 42/1, mTimeoutDuringDlcDetection 43/1 |
| VBLLINSendError (15, §3.2.4) | 40 / 8 | as VBLLINReceiveError to mFullTime |
| VBLLINSyncError (18, §3.2.5) | 48 / 8 | mHeader 0/32, mChannel 32/2, mDummy 34/2, mTimeDiff 36/8 (four u16) |
| VBLLINWakeupEvent (21, §3.2.6) | 40 / 8 | mHeader 0/32, mChannel 32/2, mSignal 34/1, mExternal 35/1 |
| VBLLINSpikeEvent (43, §3.2.7) | 40 / 8 | mHeader 0/32, mChannel 32/2, mWidth 36/4 |
| VBLLINLongDomSignalEvent (64, §3.2.8) | 56 / 8 | mHeader 0/32, mLinBusEvent 32/16, mType 48/1, mReserved 49/3 |
| VBLLINStatisticEvent (54, §3.2.9) | 72 / 8 | mHeader 0/32, mChannel 32/2, mBusLoad 40/8 (double), mBurstsTotal 48/4, mBurstsOverrun 52/4, mFramesSent 56/4, mFramesReceived 60/4, mFramesUnanswered 64/4 |
| VBLLINMessage2 (57, §3.3) | 184 / 8 | mHeader 0/32, mLinTimestampEvent 32/112 (VBLLINDatabyteTimestampEvent), mData 144/8, mCRC 152/2, mDir 154/1, mSimulated 155/1, mIsETF 156/1, mETFAssocIndex 157/1, mETFAssocETFId 158/1, mFSMId 159/1, mFSMState 160/1, mReserved 161/3, mRespBaudrate 164/4, mExactHeaderBaudrate 168/8 (double), mEarlyStopbitOffset 176/4, mEarlyStopbitOffsetResponse 180/4 |
| VBLLINCRCError2 (60, §3.4) | 184 / 8 | mHeader 0/32, mLinTimestampEvent 32/112, mData 144/8, mCRC 152/2, mDir 154/1, mFSMId 155/1, mFSMState 156/1, mSimulated 157/1, mReserved 158/2, mRespBaudrate 160/4, mReserved2 164/4, mExactHeaderBaudrate 168/8, mEarlyStopbitOffset 176/4, mEarlyStopbitOffsetResponse 180/4 |
| VBLLINReceiveError2 (61, §3.5) | 184 / 8 | mHeader 0/32, mLinTimestampEvent 32/112, mData 144/8, mFSMId 152/1, mFSMState 153/1, mStateReason 154/1, mOffendingByte 155/1, mShortError 156/1, mTimeoutDuringDlcDetection 157/1, mIsETF 158/1, mHasDatabytes 159/1, mRespBaudrate 160/4, mReserved 164/4, mExactHeaderBaudrate 168/8, mEarlyStopbitOffset 176/4, mEarlyStopbitOffsetResponse 180/4 |
| VBLLINSendError2 (58, §3.6) | 104 / 8 | mHeader 0/32, mLinMsgDescrEvent 32/40 (VBLLINMessageDescriptor), mEOH 72/8, mIsETF 80/1, mFSMId 81/1, mFSMState 82/1, mReserved 83/1, mReserved2 84/4, mExactHeaderBaudrate 88/8, mEarlyStopbitOffset 96/4 |
| VBLLINSyncError2 (59, §3.7) | 72 / 8 | mHeader 0/32, mLinSynchFieldEvent 32/32 (VBLLINSynchFieldEvent), mTimeDiff 64/8 (four u16) |
| VBLLINWakeupEvent2 (62, §3.8) | 56 / 8 | mHeader 0/32, mLinBusEvent 32/16, mLengthInfo 48/1, mSignal 49/1, mExternal 50/1, mReserved 51/1 |
| VBLLINSpikeEvent2 (63, §3.9) | 56 / 8 | mHeader 0/32, mLinBusEvent 32/16, mWidth 48/4, mInternal 52/1, mReserved 53/3 |
| VBLLINLongDomSignalEvent2 (75, §3.10) | 64 / 8 | mHeader 0/32, mLinBusEvent 32/16, mType 48/1, mReserved 49/7, mLength 56/8 |
| VBLLINDLCInfo (13, §3.11) | 40 / 8 | mHeader 0/32, mChannel 32/2, mID 34/1, mDLC 35/1 |
| VBLLINChecksumInfo (42, §3.12) | 40 / 8 | mHeader 0/32, mChannel 32/2, mID 34/1, mChecksumModel 35/1 |
| VBLLINSlaveTimeout (16, §3.13) | 40 / 8 | mHeader 0/32, mChannel 32/2, mSlaveID 34/1, mStateID 35/1, mFollowStateID 36/4 |
| VBLLINSchedulerModeChange (17, §3.14) | 40 / 8 | mHeader 0/32, mChannel 32/2, mOldMode 34/1, mNewMode 35/1, mOldSlot 36/1, mNewSlot 37/1, mFirstEventAfterWakeUp 38/1 |
| VBLLINBaudrateEvent (19, §3.15) | 40 / 8 | mHeader 0/32, mChannel 32/2, mDummy 34/2, mBaudrate 36/4 (int, signed) |
| VBLLINSleepModeEvent (20, §3.16) | 40 / 8 | mHeader 0/32, mChannel 32/2, mReason 34/1, mFlags 35/1 |
| VBLLINUnexpectedWakeup (87, §3.17) | 64 / 8 | mHeader 0/32, mLinBusEvent 32/16, mWidth 48/8, mSignal 56/1, mReserved 57/7 |
| VBLLINShortOrSlowResponse (88, §3.18) | 160 / 8 | mHeader 0/32, mLinTimestampEvent 32/112, mNumberOfRespBytes 144/4, mRespBytes 148/9, mSlowResponse 157/1, mInterruptedByBreak 158/1, mReserved 159/1 (a one-byte array) |
| VBLLINDisturbanceEvent (89, §3.19) | 56 / 8 | mHeader 0/32, mChannel 32/2, mID 34/1, mDisturbingFrameID 35/1, mDisturbanceType 36/4, mByteIndex 40/4, mBitIndex 44/4, mBitOffsetInSixteenthBits 48/4, mDisturbanceLengthInSixteenthBits 52/4 |
| VBLLINShortOrSlowResponse2 (105, §3.20) | 176 / 8 | as VBLLINShortOrSlowResponse, then mExactHeaderBaudrate 160/8, mEarlyStopbitOffset 168/4 |

A versioned object's structure is its newest layout; the older versions
are byte prefixes of it (§12.4). The interface's spellings are the only
ones declared: the second reserved member of types 58 and 60, which the
document also prints as mReserved, is mReserved2; the response byte count
of types 88 and 105 is mNumberOfRespBytes (the document prints
mNumberOrRespBytes); the names the document's tables wrap over two lines
are declared whole (mEarlyStopbitOffsetResponse, mTimeoutDuringDlcDetection,
mExactHeaderBaudrate, mBitOffsetInSixteenthBits,
mDisturbanceLengthInSixteenthBits). Types 11 and 12 have the same layout
but two structure types, each with its own tag.

MOST structures (64-bit: offset/width; member types as above; every
pointer is a uint8_t*). Types 22 to 25 and 32 start with the version-1
header, the others with the version-2 header. The mDummy members are the
members the document does not list (§12.5), named as the interface names
them: they are real members, and several move documented members:

| Structure (type, MOST §) | Size / alignment | Members |
|---|---|---|
| VBLMOSTSpy (22, §3.2) | 72 / 8 | mHeader 0/32, mChannel 32/2, mDir 34/1, mDummy1 35/1, mSourceAdr 36/4, mDestAdr 40/4, mMsg 44/17, mDummy2 61/1, mRTyp 62/2, mRTypAdr 64/1, mState 65/1, mDummy3 66/1, mAckNack 67/1, mCRC 68/4 |
| VBLMOSTCtrl (23, §3.3) | 72 / 8 | as VBLMOSTSpy to mAckNack, the byte at 66 named mDummy3H; no mCRC |
| VBLMOSTLightLock (24, §3.4) | 40 / 8 | mHeader 0/32, mChannel 32/2, mState 34/2 (short, signed) |
| VBLMOSTStatistic (25, §3.5) | 48 / 8 | mHeader 0/32, mChannel 32/2, mPktCnt 34/2, mFrmCnt 36/4, mLightCnt 40/4, mBufferLevel 44/4 (the last three int, signed) |
| VBLMOSTPkt (32, §3.6) | 72 / 8 | by position, §12.7 |
| VBLMOSTPkt2 (33, §3.7) | 80 / 8 | mHeader 0/40, mChannel 40/2, mDir 42/1, mDummy1 43/1, mSourceAdr 44/4, mDestAdr 48/4, mArbitration 52/1, mTimeRes 53/1, mQuadsToFollow 54/1, mCRC 56/2, mPriority 58/1, mTransferType 59/1, mState 60/1, mPktDataLength 64/4, mPktData 72/8 |
| VBLMOSTHWMode (34, §3.8) | 48 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/2, mHWMode 44/2, mHWModeMask 46/2 |
| VBLMOSTReg (35, §3.9) | 72 / 8 | mHeader 0/40, mChannel 40/2, mSubType 42/1, mDummy1 43/1, mHandle 44/4, mOffset 48/4, mChip 52/2, mRegDataLen 54/2, mRegData 56/16 |
| VBLMOSTGenReg (36, §3.10) | 64 / 8 | mHeader 0/40, mChannel 40/2, mSubType 42/1, mDummy1 43/1, mHandle 44/4, mRegId 48/2, mDummy2 50/2, mDummy3 52/4, mRegValue 56/8 |
| VBLMOSTNetState (37, §3.11) | 48 / 8 | mHeader 0/40, mChannel 40/2, mStateNew 42/2, mStateOld 44/2, mDummy1 46/2 |
| VBLMOSTDataLost (38, §3.12) | 72 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/2, mInfo 44/4, mLostMsgsCtrl 48/4, mLostMsgsAsync 52/4, mLastGoodTimeStampNS 56/8, mNextGoodTimeStampNS 64/8 |
| VBLMOSTTrigger (39, §3.13) | 56 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/2, mMode 44/2, mHW 46/2, mPreviousTriggerValue 48/4, mCurrentTriggerValue 52/4 |
| VBLMOSTStatisticEx (67, §3.14) | 56 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/2, mCodingErrors 44/4, mFrameCounter 48/4 |
| VBLMOSTTxLight (68, §3.15) | 48 / 8 | mHeader 0/40, mChannel 40/2, mState 42/2 |
| VBLMOSTAllocTab (69, §3.16) | 56 / 8 | mHeader 0/40, mChannel 40/2, mLength 42/2, mTableData 48/8 |
| VBLMOSTStress (70, §3.17) | 48 / 8 | mHeader 0/40, mChannel 40/2, mState 42/2, mMode 44/2, mDummy1 46/2 |
| VBLMOST150Message (76, §3.18) | 80 / 8 | mHeader 0/40, mChannel 40/2, mDir 42/1, mDummy1 43/1, mSourceAdr 44/4, mDestAdr 48/4, mTransferType 52/1, mState 53/1, mAckNack 54/1, mDummy2 55/1, mCRC 56/4, mPAck 60/1, mCAck 61/1, mPriority 62/1, mPIndex 63/1, mMsgLen 64/4, mMsg 72/8 |
| VBLMOST150Pkt (77, §3.19) | 80 / 8 | as VBLMOST150Message, mPktDataLength 64/4 and mPktData 72/8 in place of mMsgLen and mMsg |
| VBLMOSTEthernetPkt (78, §3.20) | 88 / 8 | mHeader 0/40, mChannel 40/2, mDir 42/1, mDummy1 43/1, mSourceMacAdr 48/8, mDestMacAdr 56/8, mTransferType 64/1, mState 65/1, mAckNack 66/1, mDummy2 67/1, mCRC 68/4, mPAck 72/1, mCAck 73/1, mDummy3 74/2, mPktDataLength 76/4, mPktData 80/8 |
| VBLMOST150MessageFragment (79, §3.21) | 88 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/1, mAckNack 43/1, mValidMask 44/4, mSourceAdr 48/4, mDestAdr 52/4, mPAck 56/1, mCAck 57/1, mPriority 58/1, mPIndex 59/1, mCRC 60/4, mDataLen 64/4, mDataLenAnnounced 68/4, mFirstDataLen 72/4, mFirstData 80/8 |
| VBLMOST150PktFragment (80, §3.22) | 88 / 8 | as VBLMOST150MessageFragment (a structure type of its own) |
| VBLMOSTEthernetPktFragment (81, §3.23) | 96 / 8 | mHeader 0/40, mChannel 40/2, mDummy1 42/1, mAckNack 43/1, mValidMask 44/4, mSourceMacAdr 48/8, mDestMacAdr 56/8, mPAck 64/1, mCAck 65/1, mDummy2 66/2, mCRC 68/4, mDataLen 72/4, mDataLenAnnounced 76/4, mFirstDataLen 80/4, mFirstData 88/8 |
| VBLMOSTSystemEvent (82, §3.24) | 56 / 8 | mHeader 0/40, mChannel 40/2, mId 42/2, mValue 44/4, mValueOld 48/4 |
| VBLMOST150AllocTab (83, §3.25) | 56 / 8 | mHeader 0/40, mChannel 40/2, mEventModeFlags 42/2, mFreeBytes 44/2, mLength 46/2, mTableData 48/8 |
| VBLMOST50Message (84, §3.26) | 80 / 8 | mHeader 0/40, mChannel 40/2, mDir 42/1, mDummy1 43/1, mSourceAdr 44/4, mDestAdr 48/4, mTransferType 52/1, mState 53/1, mAckNack 54/1, mDummy2 55/1, mCRC 56/4, mDummy3 60/1, mDummy4 61/1, mPriority 62/1, mDummy5 63/1, mMsgLen 64/4, mMsg 72/8 |
| VBLMOST50Pkt (85, §3.27) | 80 / 8 | as VBLMOST50Message, mPktDataLength 64/4 and mPktData 72/8 in place of mMsgLen and mMsg |
| VBLMOSTEcl (95, §3.28) | 48 / 8 | mHeader 0/40, mChannel 40/2, mMode 42/2, mEclState 44/2, mDummy2 46/2 |

The filler names follow the interface, irregular as they are: type 23's
third filler is mDummy3H, and type 95's only filler is mDummy2. The
document's own spellings agree with the interface for every listed MOST
member.

TPDiag structure (64-bit: offset/width; member types as above):

| Structure (type, TPDiag §) | Size / alignment | Members |
|---|---|---|
| VBLDiagRequestInterpretation (119, §3.1) | 80 / 8 | mHeader 0/32, mDiagDescriptionHandle 32/4, mDiagVariantHandle 36/4, mDiagServiceHandle 40/4, mEcuQualifierLength 44/4, mVariantQualifierLength 48/4, mServiceQualifierLength 52/4, mEcuQualifier 56/8, mVariantQualifier 64/8, mServiceQualifier 72/8 (char* each) |

The 32-bit Windows structures differ only where a structure holds
pointers (§11); the header declares them on that target with the measured
32-bit numbers (§20).

## 18. C interface: pointer members, reads, freeing and statistics

This section covers what the C interface's functions do beyond their
types (§17): handles, writing, flushing, the comment attributes, peeking,
skipping, reading, freeing what a read hands out, and the statistics.
Seeking is in §16.

**Handles.** The reference library's handle is an opaque pointer-sized
value; a create function that fails returns the all-ones value, not a
null pointer (observed on every failing create). What a handle points to
in the reference library was not examined. In blfx a handle is not a
pointer: it is a value naming an entry in a process-wide table of open
readers and writers, and every call looks its handle up there first. A
value the table does not hold (never handed out, or already closed) fails
the call with 0 and nothing is dereferenced, where a stale pointer could
crash a library that trusts it. Values come from a counter that only
counts up, so a closed handle's value is never handed out again while the
process lives; no value is 0 or all ones, on 64-bit targets every value is
positive when read as a signed pointer-sized integer, and once the counter
is used up a create fails instead of wrapping. Calls on one handle are
serialised: from several threads at once they run one after another,
never interleaved. Different handles do not wait for each other. A close
from another thread while a call is in progress either waits for that
call to finish or makes it fail with 0; nothing it would use is freed
under it. A close frees everything the handle held; only its empty table
entry (well under 1 KiB) is kept, for a handle opened later. The order
in which waiting calls are served is not defined and no time is promised; a
call that waits beside a thread which calls without a pause normally has its
turn within some microseconds, or after the call that runs if that one is
longer. When more threads wait than there are CPUs free, a wait can take
some milliseconds more.
Nothing is done at process exit or library unload: a writer never closed
keeps its provisional header (§2), as the reference library's does. A handle
reads with the default reader settings (strict, with the default size caps)
and writes with the default writer settings (2-byte wide characters).

**fork().** blfx does nothing at a fork (POSIX only; Windows has no
fork). The child gets a copy of the handle table, of every handle's
reader or writer state, and of every lock: the table's and each handle's
own, and the spin lock of the process-wide list of the C++ interface's
file sinks (`create_file_sink`). A lock another thread held at the fork
stays held in the child, where nothing will release it: the child's next
call that needs it blocks, or spins, for ever. The open files are shared,
not copied: each handle's file descriptor is the same open file in both
processes (until an exec, which closes it), and the writer writes at
offsets it keeps itself, so a write or a close of an inherited write
handle in the child writes over the same bytes of the same file as the
parent. So a child must not use or close a handle it inherited (a C++
child must not use, close or destroy an inherited reader or writer
either: a writer's destructor closes its file), and a child of a process
that had other threads must not call any blfx function before an exec.

**Access modes.** The access argument takes the Windows generic access
bits: 0x80000000 opens an existing file for reading, 0x40000000 creates or
empties a file for writing. Observed: both worked; read and write together
opened the file (as a reader; what else it allows was not explored); 0
failed. blfx opens for reading with 0x80000000 and with 0xC0000000, for
writing with 0x40000000, and refuses every other value, before any file is
touched. Every create function also refuses, before any file is touched, a
null name, a name that is not valid text in its encoding (a wide name, or
a narrow name on Windows; below) and a non-empty provider string (below),
returning the all-ones value. Opening
for reading checks the header as §2 says; a missing file fails.

**File names.** A narrow name is passed to the file system as the platform
takes narrow names. On Windows that is the code page of the narrow file
functions: the ANSI code page, or the OEM code page after the process
switched its file functions to it. The C runtime's locale plays no part,
so a process that set a UTF-8 locale still gets the file the narrow
Windows functions would name. Bytes that are not valid in that code page
fail the create; they are not replaced. On Linux the bytes are the name.
A wide name is
UTF-16 where wchar_t has 2 bytes (Windows) and UTF-32 where it has 4
(Linux); on Linux it is converted to UTF-8. Text that is not valid in its
encoding (an unpaired surrogate; a surrogate value or a value above
0x10FFFF in UTF-32) fails the create; it is not replaced. The wide create
functions were not exercised on the reference library.

**The extended create functions.** Their two extra strings name an
external logging provider and a host; with both null the reference
library behaved as the plain create function. blfx has no external
providers: a non-null, non-empty provider string fails the create before
any file is touched; an empty or null one, and the host string, are
ignored. The library manual says that under Linux both strings are ignored
(manual §2.4 to §2.8). Observed, both versions of the reference library,
on Linux x86-64 and on 64-bit Windows alike, failed the create for every
non-null, non-empty provider string tried (with and without a host, for
reading and for writing; no file was created), and the host string changed
nothing: blfx does what was observed.

**Closing.** Closing a write handle finishes the file as blfx's writer
does (§8), its closing tail included, and returns 1 when that succeeded,
else 0. When an allocation failure interrupts the writer's close, the call
returns 0 and destroys the writer before it returns, whose destructor
calls close() once more, and again when that call throws too: the file
may then be finished all the same, so a 0 means the close was not
confirmed, not that the file was left unfinished; either way the file is
released when the call returns. Closing a read handle
releases it: the announced object and any object a read holds (below) are
dropped, and every block and read record its reads made is freed, before
the reader goes, even while another call on the handle still waits for it.
Either way the handle is gone: a second close returns 0.

**Writer settings.** The application and compression setters and the
start-time setter work on a write handle at any time before the close,
after objects too, and their values reach the closed file's header (§2);
on a read handle they return 0 (observed on the reference library).
Compression levels above 9 act as 9 (§4), up to the largest 32-bit value.
The setter's flags argument was accepted with a non-zero value by the
reference library, its effect not explored; blfx accepts and ignores it.
BLSetMeasurementStartTime2 (manual §2.20) behaves as §2 records the
library writing 5090200: any non-zero flag byte counts as set, the offset
and daylight saving are written only with a valid time zone, the
nanoseconds are any 32-bit value (the manual calls them the part below
the millisecond; the library stored and added larger ones, and so does
blfx), the later of it and BLSetMeasurementStartTime wins whole, a null
start returns 0 and stores nothing, and a read handle returns 0. No value
is checked: an invalid start is stored and gives zeros at 0x38 and 0x5C
(§3).

**Writing objects.** BLWriteObject takes the caller's object in its
in-memory form, the interface's structure (§17). It reads the 16-byte base
header first and refuses (returns 0, writes nothing) an object whose
signature is not "LOBJ", whose size field is below 16, or whose type is 10
(a log container), whatever its type, as blfx's C++ writer refuses them
(§8 records what the reference library did with such objects). Then:

- **Variable-length types** (6 to 9, 32, 33, 65, 69, 71, 72, 76 to 81, 83
  to 85, 92, 93, 96, 97, 102, 118 to 123, 128, 139 and 140): the structure holds
  pointers to the parts, so blfx builds the disk form of §11 from it. In
  every one of these structures the members that are not pointers come
  first, at the same offsets in the 64-bit structure, the 32-bit one and
  the disk form (§17), so the fixed part keeps them where they are; every
  other byte of the fixed part (pointer slots, alignment gaps, tail
  padding) is zero; each part is read from its pointer for exactly its
  length member and the parts follow back to back, in the order of §11.
  The object size is computed from the fixed part and the lengths. The
  size field of the caller's structure is not used, neither as the size
  written nor as a limit on what is read (a caller of the reference
  library passes the disk size for types 102, 120 to 123 and 128, such as
  69 for a type 120 with 5 frame bytes, smaller than the 72-byte
  structure). The reference library does use the field: it takes each
  of these objects with one value there only, and refuses it (returns
  0) with any other. For 102, 120 to 123 and 128 that value is the disk
  size; when it was not, it returned 0 after writing the caller's header
  and fewer body bytes, which left the stream malformed. The 2026 version
  (binlog 5.9.2) takes 139 and 140 with their disk size too (141 and 149
  with 5 data bytes); with another value it returned 0 but still wrote an
  object, malformed. It also wrote the header and static part of a 139 or
  140 whose data pointer was null while its data length was not 0, and
  returned 0, leaving the stream unreadable after it; blfx refuses that
  object and writes nothing, as for every type here. blfx writes the static
  size at +20 as 104 and 112 whatever the caller's structure holds (the
  type-128 rule). For 71, 78, 83
  and 92 it is the disk size too, which for these types equals the
  64-bit structure's size plus the parts' bytes. For every other type
  (6 to 9, 32, 33, 65, 69, 72, 76, 77, 79 to 81, 84, 85, 93, 96, 97, 118
  and 119) it is the structure's size plus the parts' bytes in memory,
  the value its sized read returns in the field (below; type 118: the
  characters times the size of the library's text unit), and the disk
  size is refused: a type 6 with a 3-byte name and 5 data bytes was taken
  only with 64 (56 + 3 + 5), not with its disk size 56 nor with 64 minus
  or plus 1 or 8, or plus 64; with both parts empty it was taken with 56.
  This split was observed on Windows x64, each object written alone into
  a fresh file. On Linux the libraries of both versions took every type
  with the value above (the differential test's writes); type 118, with
  texts of 23 characters in all, was taken with 180 (88 + 23 x 4, 4-byte
  wchar_t units) by the library writing 5050600 and with 134 (88 + 23 x
  2, 2-byte units) by the one writing 5090200. Whether other values are
  refused there was not probed. blfx
  takes the object whatever the field holds, from 16 up, writes the
  well-formed object and returns 1 (a deliberate difference). A caller
  that also targets the reference library puts the value above in the
  field. The structure length of types 120 to 123 is
  written as 30, as the reference library wrote it whatever the caller
  gave; type 102 keeps the caller's value (§12.2). Type 128's static size
  at +20 is written as 12, as blfx's typed writer writes it (§12.1; the
  reference library's file held 12, and what its caller had put there was
  not recorded, so what it does with another value is not known). The
  signature and the type number are written as checked ("LOBJ", the
  type the conversion was chosen for), not read from the structure a
  second time. Every other header field
  (header size and version, flags, client index or the version-2 status
  bytes, object version, timestamps) is written as given, once the object
  built passes the writer's checks (§8; a time offset of 2^63 ns or more
  is refused, and the call returns 0).
- **What is read of the caller's memory** for these types: each part's
  length member, first; then the pointer slot of each part whose length
  is not 0 (the slot of an empty part is never read); the other members
  that are not pointers, the header included; and each part, for exactly
  its length, never before the checks below (type 118's text, where it is
  converted, is read twice: once to count and check its units, once to
  convert them). Nothing else is read: no pointer slot of an empty part, no
  alignment gap or tail padding after the last member that is not a
  pointer, no byte past a part's length. So the caller must own the
  structure up to its last member that is not a pointer, and up to the end
  of the pointer slot of each part that is not empty, as the documents'
  examples do with a structure variable. A buffer of exactly the disk size
  holding an object whose parts are all empty is enough (the fixed part
  of type 8 is 48 bytes, its 64-bit structure 56, the second pointer slot
  at 48 to 55); a buffer shorter than the members is the caller's error,
  as a length larger than its part is.
- **Refused before any part is read:** a part whose pointer is null while
  its length is not 0 (a null pointer with length 0 is an empty part); and
  an object whose size, summed in 64 bits, would pass 2^32 - 1 bytes (the
  largest its size field holds) or the largest object blfx's reader takes
  (64 MiB, §8). Nothing is read from the parts or allocated before these
  checks, with one exception: type 118's text, where it is converted, is
  checked on a lower bound (2 bytes a unit) before any of it is read, and
  on its exact converted size after its units are counted (the count reads
  each text only within its length member); nothing is allocated before
  either check. A length larger than the memory behind its pointer cannot be
  detected: that is the caller's error, as with the reference library.
- **Type 118's text** is in the caller's wchar_t units, 4 bytes on Linux
  and 2 on Windows, its length members counting those units. It is written
  at the C interface's disk width, 2 bytes. Where the widths differ (Linux)
  the text is converted as blfx's C++ writer converts it (§14): a unit that
  is not a valid character (a surrogate value, or a value above 0x10FFFF)
  fails the write, which returns 0 and writes nothing; for a text that
  does not change during the call it is never replaced with U+FFFD, a
  replacement made only when text is read. Each
  length member then counts the units written, so a character above
  U+FFFF, one wchar_t on Linux, counts 2 on disk. The text is read twice,
  once to count and check its units and once to convert them. If the
  caller changes it in between (which a well-behaved caller never does),
  the write fails, returns 0 and writes nothing when the second read gives
  fewer units than the first; otherwise the object is written with the
  text as the second read finds it, cut to the counted units: a text made
  longer loses what passes them, and a unit made invalid in between is
  written as U+FFFD. Where the widths are
  equal (Windows) the units are copied as they are, invalid ones included,
  as the C++ writer does at equal widths. So the C interface writes type
  118's text in 2-byte units on every platform. The reference library's
  Linux build writing 5090200 does the same; the one writing 5050600
  writes 4-byte units (§14), where blfx's choice is a deliberate
  difference (the C interface has no width setting). blfx's reader takes
  either width, read from the size (§14); a file meant to hold the older
  Linux library's 4-byte units needs blfx's C++ writer set to them.
- **Every other type** (fixed-size, the types without a documented layout
  such as 29, 30, 45 and 100, type 115, unknown numbers, and the CAN FD 64
  objects 101 and 104 in whatever form the caller's bytes hold, the full
  structure or a shorter form, §13) is written as exactly its size field's
  bytes, as given, and no byte past them is read. So a last object shorter
  than 32 bytes adds nothing to the header's last object time, not even
  the start's nanoseconds, and gives 0 at 0x5C (§3), where
  the reference library read flags and a timestamp from the caller's
  memory past the object. Such an object above 64 MiB is refused. The
  object is read twice: its 16-byte base header, for the checks above,
  then exactly the size that read found, copied once into blfx's own
  buffer (the current container when it fits, else a buffer the writer
  keeps and grows to the largest object built, up to 64 MiB); the checks
  of blfx's C++ writer, the inner pad and the last object time then read
  only that copy. If the caller changes the object in between (which a
  well-behaved caller never does), a copy whose signature, size field or
  type differs from what the first read found is refused: the write
  returns 0 and writes nothing (a type changed to a converted one would
  otherwise put the caller's pointer values on disk). A change to any
  other byte is written as the copy found it, and a change after the copy
  reaches nothing. A buffer growth that fails (out of memory) returns 0,
  writes nothing and leaves the handle usable.

Established by: the reference library's size handling, by writing each
variable-length type through the documented API once with the disk size in
its size field and once with the structure size, and
inspecting the files, then by writing each object of the differential
test alone into a fresh file with the disk size, the structure size plus
the parts, and values near them, and reading the write's result (the
first probe had read the disk size as taken for most of these types; the
second, recorded above, found it refused for the types whose value is
the structure plus the parts; why the two differ was not determined); for the structure length at +32, see §12.2. The
conversion uses
the measured layouts (§17) and the disk forms the reference library wrote
(§11); tests write every converted
type's structure with a distinct value in every member, its other bytes
non-zero, through BLWriteObject, and compare the file's object with an
image written by hand.

**Flushing.** Bit 0 of the flush flags closes the current container: the
next object starts a new one (the reference library writes the closed
container later; blfx writes it at once, which the file's bytes do not
show). Bit 1 flushes the file's buffers and leaves the container open. Both
bits do both. Observed by writing 3000 objects, flushing, writing two more
and closing: flags 1 and 3 gave a second data container, flag 2 did not.
Other bits are ignored. With neither bit 0 nor bit 1 set the call does
nothing to the file and returns 1, but the writer's state still decides as
it does for the other flags: on a writer that has failed (an earlier write
or flush could not be done) the call returns 0. It returns 0 on a read
handle.

**Metadata documents.** BLWriteMetadata (manual §2.29) writes a document
through the writer's write_metadata (§8, §12.1): any type byte, before and
after objects (the reference library wrote documents written after
objects there, in the stream, §8), and returns 1. It returns 0, writing
nothing, for a null data pointer, a length of 0, a read handle, a length
of 2^24 or more (the reference library returned 1 and kept the low 24
bits of the length, §8), a writer whose
version field is below 4010600, a document past the tail's cap (§8), and
a failed or closing writer.

BLEnumMetadata (manual §2.30) lists a read handle's documents as §15
describes, through the handle's reader: its source and the tail copies
its open kept (entry mode only while the claim stands). Each document
goes to the callback in a buffer of length + 1 bytes, a NUL after the
document (not counted in the length), valid during that call only, with
its type and the caller's context; a callback returning 0 stops the
call. It returns 0 for a write handle or a null callback, and 1
otherwise, also when entries name no document, a container is damaged,
the source fails or the work bound is reached: the reference library's
call has no error to report, and blfx's C++ API returns those errors.
The handle's read position, an object a peek announced (the next read
returns it) and objects read before are untouched. While it runs, a call
on the same handle from its callback, BLCloseHandle and BLEnumMetadata
included, returns 0 at once and does nothing, as from a seek's callback
(§16). The callback has the C convention on 32-bit Windows (§20).

**Comment attributes.** BLSetCommentAttributeString with a null name or
value returns 0. On a write handle it is the writer's set (§15): the text
is converted from the platform's wchar_t to 2-byte units (Windows: copied
as it is; Linux: each character above 0xFFFF as its surrogate pair, and a
unit with no UTF-16 form refuses the set), stored, and written at close;
it returns 0 for a refused set and while the writer is busy, closed or
failed (nothing stored). On a read handle it returns 1, as the
reference library does (both versions, Linux x86-64 and 64-bit Windows):
the attribute is kept by the handle only, with the same conversion, and
listed by its getters in name order with the file's, replacing the file's
attribute of that name; the file is not changed (observed: its bytes the
same before and after the handle was closed). It is listed also when the
file has no tail or its tail check fails (observed: the reference library
listed such sets for all three), and after a claim falls (§15) the
handle's own sets stay listed while the file's go. The attribute count is
the number of attributes listed, as in the reference library: in the
later experiments every count tried (2, 3, 1000, 3000 and 10000
attributes) was listed correctly. An earlier note that it returned 1
with a count of 0 for a file holding two attributes did not reproduce:
the same two attributes gave a count of 2. The getters
below answer on a write handle too, from the attributes set so far, with
the same rules, as the reference library does.

The reference library gives an attribute's name by index and its value by
name, each into a wide-character buffer whose size in bytes the caller
passes and gets back. Observed: the index order is the ascending name
order of §15, which is the order the library writes them in, and which
it keeps for a file whose objects were reordered by hand; a buffer too
small returned 0 with the size set to the bytes
needed, the terminator included (6 for a two-character name on 64-bit
Windows); an index past the last attribute returned 0 with the size set
to 0; a value came back with its byte size, the terminator included. A
later experiment (both versions, Linux x86-64 and 64-bit Windows, a file
with two attributes, every buffer pre-filled and compared whole after the
call) settled the unknown cases: an index past the last attribute (2 and
1000) and an unknown name returned 0, set the size to 0 and changed no
byte of the buffer, at stated sizes of 0, 1, 2, 16 and 64 units; a known
value into a buffer too small returned 0 with the size needed and changed
no byte; a null buffer with a non-zero size returned 0 and left the size
as it was, for known and unknown names and indexes alike. An earlier
reading that an unknown name set the size to a small value (16 on 64-bit
Windows, 32 on Linux) was that experiment's own stated size, printed in a
way that could show the value from before the call. The manual says that
for an unknown index or name the call returns false and the name or value
buffer is "set to 0" (manual §2.26, §2.27); the library writes nothing to
it. The calls take and return wchar_t units: 4 bytes on Linux for both
versions (the library writing 5090200 stores 2-byte text in its files,
§14, but exchanges 4-byte units through these calls), 2 on Windows.

blfx gives the names in the name order of §15 (one per name; malformed
attributes last, in file order) and the values by exact name, both in
the platform's wchar_t (2 bytes on Windows, 4 on Linux), converted from
the width the file holds by the one converter of §14 (each invalid unit
one U+FFFD). Sizes are bytes and count the terminator. When the size
passed is at least the size needed and a buffer is given, the text and
its terminator are written and the size is set to the bytes written; when
it is smaller, or no buffer is given, nothing is written, the call
returns 0 and the size is set to the bytes needed. An index past the last
attribute, and an unknown name, return 0 and set the size to 0, writing
nothing to the buffer; with no buffer they return 0 and leave the size as
it was. Both as the reference library does. With no buffer and a known
name or index, blfx sets the size to the bytes needed (a size probe
callers can rely on) where the reference library left it as it was: a
deliberate difference. Two objects with the same name are listed once,
the later in the file (§15), whose value is given. Names are compared
after the conversion, so each invalid unit compares as the U+FFFD it
becomes: a name given with U+FFFD in it finds an attribute whose name
held an invalid unit there, and of attributes whose names differ only in
their invalid units (each listed: their keys differ), the first in the
listed order answers for all of them. A malformed attribute (§15) counts,
is listed after the named ones, and gives an empty name: the name call
for its index answers as for any name of no characters (with a
size of at least one wchar_t and a buffer, the terminator alone, return 1
and the size set to one wchar_t; otherwise 0 with that size), so that a
caller enumerating the names with a size probe and a retry at the size
given back reaches every index. No name finds it, the empty name
included: its value is never given. The units are written into the
caller's buffer as the platform's wchar_t values in its own byte order;
blfx builds only for little-endian hosts, where that order is the
little-endian one the converter writes. A null
size pointer or name returns 0 with nothing changed. On a write handle
the getters answer from the attributes set so far, as above.

**Peeking.** A peek announces the next object: it writes the object's
16-byte base header (signature, header size, header version, object size,
type) into the caller's buffer, and nothing past those 16 bytes. While an
object is announced, a second peek fails and writes nothing (the reference
library's second peek without a read or skip in between failed too). At
the end of the objects, and when the next object cannot be framed, a peek
fails. The objects of a valid closing tail are never announced (§15); the
reference library never returned its own tail objects either.

**Skipping.** With an object announced, a skip needs a header that names
it, by its signature and type number (the fields the peek wrote that
identify the object; the size and the other fields are not compared), and
passes over the object and its padding (§7). Any other header fails and the
object stays announced. The reference library also failed on a zeroed
header, but its stream was unusable afterwards; blfx's stays usable (a
deliberate difference). Without an announced object a skip frames the next
object as a peek would and passes over it: 1 when there was one, 0 at the
end or when it cannot be framed. The caller's header must not be null, but
it is neither compared nor written. In an early experiment the reference
library returned 1 there; a later one showed that it does use the header: a
header whose size field was 0 gave 0 and left the stream where it was, one
whose size matched the next object's gave 1, after which the next peek
failed. blfx skips exactly one object in both cases and its stream stays
usable (a deliberate difference).

A skip forgets the announced object before it moves the stream, so after
a skip that fails inside the reader nothing is announced and the skipped
object is never announced again. After an error (the object's bytes
cannot be read, below) the stream is at its end and the next peek fails.
After an allocation failure the skip returns 0 although the object is
passed over all the same, the reader's next call finishing the skip: the
next peek names the object after it, so a caller should not expect to see
the skipped object announced again, and the old header is never paired
with the next object (a skip with it then, without a peek, skips that
next object, as any skip without an announced object does).

**Reading with a buffer size.** The sized read first records its buffer,
whatever the type and the size given: the buffer's address and the size
given become its read record (below, under "Freeing"), replacing any
earlier record at that address, whatever the read's outcome, so that a
refused or failed read leaves a later free reading only within the size
given (nothing at all below 16 bytes), whatever the buffer holds then. Making the record
is the only allocation a refused read makes; when it fails, the call
fails (returns 0) as any allocation failure does, and a later free of the
buffer reads no more than the size given all the same. Then it makes three
checks, in this order; a failed check returns 0, writes no byte of the
caller's buffer, allocates nothing else, and leaves an announced object
announced:

1. the buffer size is at least 16 bytes, checked before any byte of the
   caller's buffer is read (the reference library crashed with a size of
   1);
2. an object is announced and the caller's header names it, as for a skip
   (the reference library crashed without a peek and with a zeroed
   header);
3. for the types whose structure holds pointers (the variable-length types
   listed under "Writing objects" above), a check of the object against
   its own size, described with the reading of those types.

On success the read writes exactly the buffer size's bytes, never one past
them, consumes the object and moves past it and its padding. An object of
any other type (fixed-size, without a documented layout such as 29, 30, 45
and 100, an unknown number, or a CAN FD 64 object, 101 or 104) is copied as
it is stored: its bytes cut at the buffer size, or followed by zeros up to
it; the size field read back is the object's size on disk. Nothing in it is
checked or changed: a CAN FD 64 object of 16, 32, 71 or 72 bytes is copied
and zeros follow, and one whose valid-data count or extension offset points
past its end is copied as it is (§13); no byte past the object's size is
read. Observed on the reference library, with a CAN FD 64 object between
two CAN messages: buffers of 16, 32, 71 and 143 bytes for its 144-byte full
form returned 1 with exactly that many bytes written and the following
object announced next; a buffer larger than the object got zeros after it;
the short forms, and the full form with a valid-data count of 64 under DLC
15 but 8 data bytes, a count of 0xFF, and extension offsets of 200, 140 and
0xFF, were copied as stored with zeros after them, and the next peek named
the following object; no byte past the given size was ever written, in any
case.

**Reading the types whose structure holds pointers** (the variable-length
types listed under "Writing objects"; type 32 by its positional layout,
its length at 56 and its part at 64, §12.7). These are read into their
structure, each part behind its pointer member in memory blfx owns.

*The object check.* The reference library reads such an object's fixed
part and then its parts from the stream without bounding either by the
object's size. Observed with a type-86 object, the object under test and a
type-86 sentinel, for types 65, 118 and 120: an object shorter than its
fixed part, or one whose length members run past its end, returned 1 with
the following object's bytes as members or as part bytes, or returned 0;
either way every later peek failed; with a type-118 length of 0xFFFFFFFF
the library's heap was corrupted (the Linux build aborted, the 32-bit
Windows build faulted). A type-118 object whose bytes after the fixed part
fit neither character width exactly (76 bytes with lengths 2, 2 and 3; 62
bytes with lengths 0, 0 and 0) returned 1, but the library moved on by the
fixed part plus the lengths at its own width rather than by the object's
size, so every later peek failed, and on Linux the third text was read from
the next object's header. blfx refuses such an object instead (a
deliberate difference). The check, made before any byte of the caller's
buffer is written and before anything is allocated, fails when:

1. the object is shorter than its type's fixed part, the variable parts'
   start of §11 (decided from the size in the announced header, before the
   object's bytes are read);
2. the start plus the sum of its length members, summed in 64 bits, passes
   the object's size (each length member is read at its offset inside the
   fixed part; for type 118 the lengths count characters of the width
   below);
3. type 118 only: the bytes after the fixed part are not exactly 2 or 4
   times the sum of its lengths (§14; 2 when the sum is 0, so a 62-byte
   object whose lengths are 0 is refused too). An exact fit is also the
   bound of 2.

A length above the maximum a document states, but within the object, is
not refused. The check does not depend on the buffer size: a refused
object is refused with a 16-byte buffer too. After a refusal the read
returns 0 with nothing written and nothing allocated but its read record,
and the object stays
announced: a peek fails, the timestamp peek answers for it, a repeated read
returns 0 again, and a skip with its header passes over it and its padding,
so the next peek names the following object.

An object shorter than its fixed part is refused from its announced header
alone, before its bytes are read. To check any other object blfx takes its
bytes from the reader. The reader is then past it, so a refused object is
held until the skip (or another read) consumes it; the skip then moves
nothing. A consequence the statistics show: the count of objects read
(below) includes such a refused object from the read that refused it, not
from the skip that passes over it, and a seek that drops the announced
object leaves it counted; an object refused from its header is counted when
the skip passes over it, as any skipped object is.

*The in-memory form.* On success the read writes exactly the buffer size's
bytes. The structure is laid out as measured for the target (§17): each
member that is not a pointer at its offset (the same as on disk), every
alignment gap zero (so the bytes of the disk form's zero pointer slots and
gaps are not carried over: type 65's 44..47, for one, are an alignment gap
on 64-bit targets and its pointer slot on 32-bit Windows, and type 118's
38..39 are a gap), and each pointer slot that lies wholly within the buffer
size naming its part. The structure is cut at the buffer size, or followed
by zeros up to it. A pointer slot the buffer size cuts holds zeros up to the
size: the reference library wrote the pointer's leading bytes there,
observed with buffers of 16 and 32 bytes, the fixed part minus one and the
structure size minus one, all of which returned 1, wrote exactly that many
bytes and consumed the object (a deliberate difference: a partial pointer is
of no use and points at memory no read record covers).

An alignment gap of the structure may hold any value in the reference
library when the buffer size cuts the structure. Observed for type 102
(gap 52..55) read with 56 and 60 bytes, late in a process that had made
many earlier reads: the reference library left a nonzero value there that
changed from run to run, the same at both sizes within one run, and was
neither the caller's bytes nor any byte of the object; read with the
full 64 bytes, or as the first reads of a fresh process, it wrote zeros.
Where the value comes from was not determined. blfx writes zero in every
gap at every buffer size. A caller reads no meaning into a gap, and the
differential test compares every member byte but no gap byte.

The parts are copies, never views into the reader's buffers, which later
calls reuse. The parts whose slot lies within the buffer size and that are
not empty are copied into one block blfx allocates for the read: the first
at the block's start, each later one at the next multiple of 8 after the end
of the one before (the reference library placed 3-, 5- and 7-byte parts at
+0, +8 and +16 of one block). No block is made when no such part exists, and
a part whose slot is cut is never copied. A block stays valid and unchanged
through every later call on the handle, seeks included, until it is freed
or the handle is closed (freeing, below).
Like every sized read, each read of one of these types records the buffer
address it wrote and its size. An empty part's slot names one shared address, the same for every
empty part of every read: a static object aligned to 8 bytes, so it is a
valid pointer to 8-bit text, bytes and wchar_t text on every target (the
reference library left non-null pointers for empty parts too, observed with
every length 0, for the types its earlier version knew). Types 139 and 140
are the exception: their empty data part reads as a null pointer, as the
2026 reference library leaves it (§12.1), and a free of such a buffer, read
by the handle, counts that part as released. An allocation that fails
leaves nothing allocated but the read record, writes nothing, and leaves
the object announced, so the same
read, retried, returns it.

*Type 118's text* is returned in the platform's wchar_t: 4 bytes on Linux,
2 on Windows. A file's text at the other width is converted by the one
converter of §14, each part on its own: a character above U+FFFF is one
4-byte unit or a pair of 2-byte ones; each unit that is not a character (an
unpaired surrogate, so a pair split across two texts gives two; a surrogate
value or a value above 0x10FFFF in 4-byte text) becomes one U+FFFD. The
three length members returned count the converted units, and they are
counted over all three texts before anything is allocated, including texts
whose slot the buffer size cuts (a buffer that holds the length members and
no slot still gets the converted counts). Text already at the platform's
width is copied unit for unit, invalid units included.

*The size field* of the structure returned is, as observed on the reference
library: for types 6 to 9, 32, 33, 65, 69, 72, 76, 77, 79 to 81, 84, 85,
93, 96, 97, 118 and 119, the target's structure size plus the parts' bytes
in memory (type 118: the returned characters times the size of their
unit, which is wchar_t in blfx and in the libraries writing 5050600; the
Linux library writing 5090200 returns 2-byte units, §14);
for 71, 78, 83, 92, 102, 120 to 123, 128, 139 and 140 the object's size on
disk (139 and 140 as the 2026 version of the reference library returns
them: 141 and 149 for 5 data bytes, not the structure plus the data, 149
and 157).
Observed (the Linux figures from the library writing 5050600): a type-8
object of 55 bytes (3- and 4-byte parts) read back as 63, a type-96 of 87
as 103, a type-118 of 90 (15 characters at width 2) as 118 on Windows x64
and as 148 from a 120-byte file on Linux, a type-119 of
71 as 95, a type-120 of 69 as 69; with the reference objects of the check
above, a type-118 with 2, 2 and 3 characters gave 116 on Linux, 102 on
Windows x64 and 86 on 32-bit Windows, a type-65 with 8 bytes of text 64 (56
on 32-bit Windows), and a type-120 kept its size; the 32-bit Windows build
used its own structure size the same way (type 118 with 15 characters:
72 + 30). The field is computed in 64 bits; it fits 32 bits for every
object a read handle takes (64 MiB at most): the largest is a type-118
object whose 2-byte text becomes 4-byte wchar_t, 88 + 2 x (64 MiB - 60).

When an object's header could be read but its bytes cannot (they run into
a damaged container, or past the end of the file), the read fails with 0
and writes nothing into the caller's buffer, and a skip fails too; a read
handle reads strictly, so the stream is then at its end (§5) and nothing is
announced any more (a timestamp peek then fails). When an allocation fails
inside the reader during a read that passed its checks, the read returns
0, writes nothing, and the object stays announced: the same read, retried,
returns it.

**The read without a buffer size.** The reference library's obsolete read
function, which takes no buffer size, returned 0 for an object announced by
a peek and left the stream unusable (the next peek failed). blfx's returns
0 and leaves the stream as it was: an announced object stays announced (a
deliberate difference).

**Freeing.** The reference library's free call takes a structure a read
filled and releases the memory its pointer members name; it returned 1
after successful reads of every type, and it left the pointer members, and
every other byte of the structure, as they were (the members pointing at
released memory), not nulled. How it finds that memory was not examined.

blfx keeps, per read handle, the blocks its reads handed out, known by
their addresses, and the read records (the buffer address of each sized
read, of any type, refused and failed ones included, and the size it was
given). The free reads the type number
in the structure's header and, for a type whose structure holds pointers,
the pointer members of that type at the target's offsets (§17): when a
read was recorded at the structure's address, only the members that lay
wholly within that read's size, so a read with a small buffer never leads
the free to read past it; otherwise every pointer member of the type (the
structure is then the caller's, of the type's full size). Each value read
is only looked up, never followed: a block of the handle is released, the
empty-part address counts as released, and any other value (memory blfx
did not hand out, an address inside a block, a block already released) is
ignored. The free returns 1 for a type without pointers, and when at least
one member named a block or the empty-part address, or (types 139 and 140)
was a null empty data part in a buffer the handle read into; otherwise 0.
A 1 means nothing is outstanding for this buffer. So the
free of a read whose parts were all empty returns 1, and returns 1 again
when repeated. The free never writes the structure: its members keep
naming what was released, as with the reference library. It keeps the
read record of the structure's address and does not touch the stream: a
second free of the same buffer is limited by the same size, so it never
reads past a small buffer either (with no record it would read every
member, past that buffer's end), and returns 0 as any free that finds
nothing does (1 again when every part was empty).

Blocks are known by address, not by the buffer read into: a byte copy of a
read structure frees the same block, and a later free of the original
then finds nothing and returns 0. A free of a structure whose block was
already released finds nothing, unless a later read on the handle was
given a block at the same address, which a handle that keeps a freed
block (below) gives its next read as a rule: the free then releases that
newer block, leaving the structure that received it pointing at released
memory. That is a caller's double free; blfx's own memory stays sound,
since it never follows a member's value, but a caller should free each
read once, through one structure.

A read record is made by every sized read, of any type and any size,
successful, refused or failed (above), and replaced only by a later sized
read into the same address, and dropped only when the handle closes: one
small entry per distinct buffer address read into, whether that buffer is
freed or not. A free never changes it. A record whose size is below 16 (a
read refused by its size check) covers not even the type number: a free of
that address reads nothing and returns 0. A buffer that only a peek wrote,
with no sized read into it, has no record: a free of it reads the type's
full structure, which is then the caller's to provide (a 16-byte header
buffer is not one). The read without a size (BLReadObject) takes no size
and records nothing. When memory runs out while a sized read makes its
record, the read fails, and its size limits a later free all the same. Only
when that happens to two buffers, both never read into before, and the first
has not been read into again by then, is its size not known any more: a free
of any address without a record then reads nothing and returns 0 until the
handle closes (the blocks such a structure names stay until then). So a full structure copied into a buffer
whose record came from a small read (a read whose size left some members
out) is freed through the members within that small size only: the
blocks its other members name are not released by that free, and stay
until the handle closes, which releases every block and record still held.

What the caller must keep to, since blfx cannot check it:
- **Reading again without a free.** A sized read of a type with pointer
  members into a structure whose earlier read was not freed overwrites
  the members that named the earlier blocks. Those blocks stay the
  handle's, released by a free of a copy of the earlier structure or by
  the close, not before: memory grows with each such read until then.
  Nothing is lost to blfx (the close releases it all), but a long-running
  reader should free each read before reading into its buffer again.
- **Pointer members after a free or a close.** After the free that
  released a block, or the close of the handle, the members that named it
  point at released memory: reading through them is a use after free on
  the caller's side, which blfx cannot prevent, and what it reads may be a
  later object's bytes. A handle keeps one freed block, of at most 4096
  bytes, for a later read instead of returning it to the allocator, until
  it closes; every other block goes back at its free, or at the close.
  While a handle has 16 blocks or more outstanding, a kept block is given
  only to a read that needs at least half of it. No block is kept in a
  BLFX_DEBUG_VIEWS build (the default with a sanitizer), nor in a program
  that runs under AddressSanitizer with a blfx built without it (on Linux,
  and on Windows, where this holds for Application Verifier too): each
  block is then an allocation of its own, never given out again by blfx,
  so the checker reports such a use. Other checkers, Valgrind among them,
  report it only with a BLFX_DEBUG_VIEWS build.
- **Buffers smaller than their stated size.** Every size the caller
  states is taken as the size of the memory behind its pointer:
  BLReadObjectSecure's buffer size (the read writes exactly that many
  bytes), the size field of an object given to BLWriteObject (a type
  without pointer members is read for that many bytes; one with pointer
  members, its whole structure and the lengths its members state), the
  statistics
  structures' size member, and the attribute getters' buffer sizes. A
  buffer smaller than the size stated is overrun; blfx has no way to tell.

**Statistics.** The two statistics structures (§17) start with a 32-bit
size the caller sets. Observed: the basic call fills, after that size, the
application id, major, minor and build (+4 to +7), the file size (+8), the
uncompressed size (+16), the object count (+24) and the objects read so
far (+28); the extended call fills the same 32 bytes, then the measurement
start time (+32) and the last object time (+48). From +64 the library
writing 5050600 wrote 72 zero bytes. The library writing 5090200 filled
+64 with the header's 0x58 (u32), +68 with bit 0 of 0x25, +69 with bit 1
of 0x25, +70 with 0x26 (i16) and +72 with 0x5C (u32) (what it wrote from
+76 was not recorded); for a file whose start-time-2 call had (123456789 ns, valid, 120 minutes,
daylight saving) and an object at 1 ms, +64..+75 were
`15 cd 5b 07 01 01 78 00 55 f8 06 00` (§2). Both work on a write handle too, although the library manual asks
for a handle opened for reading (manual §2.21, §2.22); blfx follows the
observation. Objects read counts objects returned to the caller, the
library's own tail objects not included. With
a size field other than the expected one the reference library still
returned 1, but the counts read back as 0.

blfx's rule: a stated size below 4 fails the call and writes nothing;
otherwise the call fills every member that lies wholly within the smaller
of the stated size and its own structure size (32 for the basic call, 136
for the extended one) and returns 1. A member the limit cuts is not written
at all; from +64 the members are the later interface's five and its 60
reserved bytes, one member (so a stated size of 70 gets +64 to +69 and
nothing from +70). +64 and +72 are the header's 0x58 and 0x5C as the file
holds them; +68 is 1 when the derived time zone (§2) is present, else 0;
+69 is its daylight-saving flag and +70 its offset when it is present, else
0 (as the library writing 5090200 writes them: daylight saving and offset
only with a valid time zone); +76 to +135 are zero. For a file blfx wrote
they are the values §2 and §3 say it writes. What
the library writing 5090200 reports for a file whose 0x25 has bits 2 to 7
set, or bit 1 without bit 0, was not observed. The size field is never
written (its value after the call was not observed). So a basic call whose
size field claims 136 writes no byte past 32, and a caller who states a
smaller size gets the members that fit in it (a deliberate difference from
the reference library's zero counts). The structure is written only
through byte copies at fixed offsets. On a read handle the values are the
file header's (§2: application values, file length, uncompressed size and
object count as the file holds them, and its two times) and the number of
objects read so far (an object refused after a read took its bytes is
counted from that read, as the object check above says, not from the skip
that passes over it); on a write handle they are those the header would get
if the file were closed now (§8): the provisional header's 144 bytes as the
file size before any container is written, and with no object written the
last object time equal to the start time (§3). Objects read is a 64-bit
count reported in 32 bits; above 0xFFFFFFFF it reads as 0xFFFFFFFF, as
blfx's writer does for the header's object count.

## 19. Ex2 callback interface

The two Ex2 create functions take, after the Ex functions' four
arguments, a pointer to an object the caller implements (it may be null).

**Shape.** Observed: a hand-made object whose virtual-table pointer led to
eight logging stubs was passed to the Ex2 create, and an implementation of
the interface had its virtual table called slot by slot, on 64-bit
Windows, Linux and 32-bit Windows. The object is one pointer in size, the
virtual-table pointer at offset 0, with no destructor slot. Slot 0 is the
message method: after the object pointer it takes a message type (a
4-byte enumeration: 0 default, 1 simple, 2 ask-stop, 3 ask-stop-or-further),
a message level (0 info, 1 warning, 2 error) and a NUL-terminated 8-bit
text valid during the call, and returns nothing. Slot 1, in the extended
interface only, is the event method: the file handle and an event (0
unknown, 1 stream connected, 2 stream broken, 3 stream initialised);
it returns nothing. The enumerations are nested in the interfaces, the
event one in the extended interface only.

**Names and overrides.** The interface, method and enumerator names were
taken over as identifiers only (IBLCallback with OutputMessage,
IBLCallback2 with SignalEvent). The shape an override must have was
established by yes/no compile probes: small programs, each compiled
against the reference interface with g++ 13, MSVC x64 and MSVC x86, that
either compiled or did not. They showed: the extended interface derives
publicly from the basic one (a pointer to it converts to the basic one
without a cast); both are abstract and polymorphic and have no virtual
destructor; the message method takes the two enumerations in that order
and a const char*, returns void and is not const, and an override compiles
with or without noexcept (so the base does not declare it); the event
method takes the handle and the event enumeration, returns void and is not
const; a class overriding only the event method stays abstract; the
message enumerations are reachable through the extended interface, the
event enumeration is not reachable through the basic one; both create
functions' last parameter is exactly a pointer to the basic interface. On
32-bit Windows an override declared with no calling-convention keyword or
with the default member-function convention compiled, one declared
__stdcall or __cdecl did not; blfx's declarations carry no keyword.

blfx declares both interfaces in a C++-only part of its header, with these
method and enumeration types, and both create functions there with C
linkage: a further probe showed that a C-linkage redeclaration of each of
the reference interface's functions compiles, these two included, and that
these two are not declared at all when the header is compiled as C. All
the interface's functions, these two included, were found by their plain
names in the three libraries (each name looked up at run time).

**Calls.** Observed: no slot was ever called, on any of the three
libraries, during a 3000-object write with a flush and the close, a full
read, an open of a missing file, reads of files with an early zlib error,
a container cut short, an object of 200000 bytes and a tail offset past
the end of the file, a create in a missing directory, a refused write and
a create naming a provider that does not exist. Every failure was reported
through return values only. The callbacks evidently serve the external
logging-provider path, which blfx does not have (a create naming a
provider fails, §18).

blfx's rule: the Ex2 create functions behave exactly as the Ex ones, with
any callback; the handle keeps the callback's pointer while it is open
and blfx never calls it and never releases it. Reporting blfx's own errors
through it would be behaviour no program written for the reference library
has seen.

**BLCreateFileEx3W.** The library writing 5090200 (§22) adds a third
create function with this callback, BLCreateFileEx3W (manual §2.8): a wide
file name, the access mode, the provider string, a provider-info pointer
(void*, not const), the host and the callback, returning a handle.
Observed through that library's API on Linux x86-64 and 64-bit Windows:
with every optional argument null it opened a normal file for writing and
for reading; a non-null provider-info pointer, the provider string null,
changed nothing visible; a provider string naming a provider that does not
exist failed the create, for reading and for writing, as the Ex functions'
does (§18). Yes/no compile probes against that library's interface showed
that it is declared for C++ only, like the two Ex2 functions: compiled as
C (C99 with GCC, Clang and clang-cl; C11 and C17 with MSVC) the name is
not declared, compiled as C++ it is. blfx declares it beside the
Ex2 functions with that parameter list and behaves as BLCreateFileEx2W: a
non-empty provider string fails the create, the host is ignored, the
callback is kept and never called, and the provider-info pointer is never
read, whatever it holds. No 32-bit build of that library exists; blfx
exports the function on 32-bit Windows by its plain name like the others
(§20), its 24 argument bytes from its parameter list, unverified against
a reference.

## 20. 32-bit Windows (experimental)

blfx builds for 32-bit Windows (x86, MSVC) as an experimental target: the
CMake option BLFX_EXPERIMENTAL_WIN32 must be ON to configure it, and it
stays experimental until it is declared supported. The C++ API and the file
format are the same as on the 64-bit targets; what differs is the C
interface's in-memory form and calling conventions. Everything below was
established on a licensed 32-bit library and with a 32-bit compiler (MSVC,
x86), through the documented API only.

**Files.** A 32-bit library wrote level-0 files with three objects that
were byte for byte those of the 64-bit Windows library (apart from the
container bytes no reader looks at, §4), a level-6 file of 5000 objects
with the same data containers, and the 28 variable-length objects of the
pointer experiment (§18) with the same disk bytes. blfx writes the same
bytes on every target.

**Structures.** The sizes, alignments and member offsets of the
interface's structures were measured with the 32-bit compiler (sizeof,
alignof and offsetof of every member, as for §17). Pointers and size_t are
4 bytes; wchar_t is 2 bytes, as on 64-bit Windows; 8-byte integers and
doubles keep an alignment of 8, and every structure is laid out by natural
alignment. A structure without a pointer member is the same as on the
64-bit targets. (The structures of the 2026 editions' fixed-size objects,
types 108, 134, 136, 137, 138 and 141, hold no pointer and are taken to be
the same by this rule; the 2026 version of the library has no 32-bit build
to measure them on, so this is unverified.) One with pointer members
differs: each pointer is 4 bytes,
which moves what follows it and the tail padding. The 26 such structures,
64-bit / 32-bit size: environment variable 56/48, system variable 72/64,
WLAN frame 56/48, trigger condition 64/56, application text 56/48, event
comment 48/48, global marker 88/72, AFDX frame 80/72, test structure
88/72, Ethernet frame 64/64, Ethernet RX error 64/56, Ethernet frame and
error (extended and forwarded) 72/72, MOST packet 72/64, MOST packet 2
80/72, MOST allocation table 56/48, MOST150 message and packet 80/72, MOST
Ethernet packet 88/88, MOST150 message and packet fragment 88/80, MOST
Ethernet packet fragment 96/88, MOST150 allocation table 56/56, MOST50
message and packet 80/72, diagnostic request interpretation 80/72; every
alignment 8. The CAN XL frame and error frame of the 2026 edition (types
139 and 140) are taken to be 144/144 and 152/152 by the same rule: their
pointer is the last member, so on 32-bit Windows it sits at the same
offset (136, 144) and 4 bytes of tail padding follow it; the 2026 version
of the library has no 32-bit build, so this is unverified. The pointer offsets on 32-bit Windows are those of §11's
memory-form table (its 32-bit column), which the C interface's conversion
uses on that target. The statistics structures read the same bytes as on
64-bit targets (sizes 32 and 136).

**Reads.** The 32-bit library read back all 28 variable-length types with
every part intact, its pointers outside the caller's buffer and the bytes
after the buffer untouched, as on the 64-bit targets (§18). The size field
a read returns follows the same rule with the 32-bit structure: the
structure's size plus the parts' bytes in memory. For the older types the
32-bit structure is the fixed part on disk, so the size equals the size on
disk (a type-8 object of 55 bytes read back as 55, a type-96 of 87 as 87);
a type-118 with 15 characters gave 72 + 15 x 2 = 102 (90 on disk) and a
type-119 with 15 qualifier bytes 72 + 15 = 87 (71 on disk). With the
reference objects of §18's checks a type-65 with 8 bytes of text gave
48 + 8 = 56 and a type-118 with 2, 2 and 3 characters 72 + 14 = 86. Wide
text is 2-byte, as on 64-bit Windows. The Ex2 callbacks were never called
there either (§19). blfx computes every size in 64 bits and never in
size_t, which is 32 bits here: a sum of 32-bit length members, summed in
32 bits, could wrap to exactly the bytes an object holds.

**Calling conventions.** A compile probe on the 32-bit compiler took the
type of each of the interface's 25 functions: each is a standard-call
(__stdcall) function type, not a plain one, while the seek's progress
callback parameter has the default (C) convention. A run confirmed the
callback's: over three seeks in one process, a callback declared with the
C convention saw the same stack pointer at every entry and the seeks
completed, while one declared standard-call saw the stack pointer rise by
8 bytes per call (its two argument words removed twice) and the process
crashed after the seek returned. blfx declares the functions __stdcall
there and the callback's pointer type with an explicit __cdecl, so that a
program compiled with another default convention still passes a
C-convention callback. The Ex2 callback interfaces' methods keep the
default member-function convention: an override declared with no keyword
or with that convention compiled, one declared __stdcall or __cdecl did
not (§19).

**Export names.** Each of the 25 functions was looked up at run time in
the 32-bit library by four spellings: Name, _Name, _Name@N and Name@N (N
the arguments' bytes of the standard-call decoration). Only Name
resolved, for all 25, the two Ex2 create functions included; the 64-bit
Windows library gave the same result. MSVC exports a __stdcall function
marked for export as _Name@N on this target, so a 32-bit blfx DLL exports
the functions through a module-definition file, made at build time from
the function lists, that names each by its plain name, and does not mark
them for export: then Name alone resolves, as for the reference library.
A static blfx and the other targets are unaffected. blfx's own C functions
(blfx/blfx_ext.h: blfx_set_sync_on_close, which the reference library does
not have) use the same calling convention and are exported the same way,
from a second list in the same module-definition file, so they too
resolve by their plain names only. BLCreateFileEx3W and
BLSetMeasurementStartTime2, which the library writing 5050600 does not have
(§19, §18), are exported the same way from the first list (no 32-bit
library writing 5090200 was available to compare with), and so is
BLWriteMetadata, which the 32-bit library writing 5050600 has as a
standard-call function (observed: with the stack pointer compared before
and after each call, the function removed its 16 argument bytes).

**Doubles.** On this target a function that returns a double by value
returns it on the x87 register stack, and loading a signalling NaN there
sets its quiet bit: a speed stored as 0x7FF0000000000001 read back as
0x7FF8000000000001 when a decode took it through such a return
(std::bit_cast, an out-of-line call in a Debug build, and optional's
value_or). blfx therefore never moves a double read from a file through
a function's double return value: its bytes are copied with memcpy into
their place, a structure's member or the optional a function returns
(load_le, system_variable::double_element), which travel through memory,
and the C interface copies a structure's bytes as found. Every double
keeps its bits on this target, a signalling NaN's included. A program
that takes such a double out and passes it through its own function
returning a double may still see the quiet bit set; the bits are kept by
reading them from the optional or structure in memory.

**Not established.** blfx's optional differential test against a
licensed library has not been run against the 32-bit library (it is
configured for 64-bit targets only), and clang-cl was not tried for this
target.

## 21. Cautions

Two places where the C interface, matching the reference library, lets a
caller go wrong. Neither is a difference from that library; both are
recorded so that a caller knows where blfx's own checks stop.

**The CAN FD extension pointer is not checked.** BLExtFrameDataPtr(p)
gives the structure's address plus the extension offset (§17), and the
offset is a 1-byte member, so it can reach up to 255 bytes from the
structure's start: past the end of a 144-byte type-101 or 152-byte type-104
structure (§13), and past a buffer that a read with a smaller size filled.
The macro runs in the caller's code. The measurements of §17 showed that
the reference library's macro does no check either, and blfx's gives the
same results. BLHasExtFrameData(p) checks the offset plus 8 against the
object's size field, so a caller who tests it first stays within the
object's stated size, but not necessarily within the buffer it read the
object into. blfx's C++ API bounds the extension block by the object's
size itself (§13).

**The callback interface has no virtual destructor.** Neither Ex2 callback
interface has a virtual destructor (§19), and blfx's declares no
destructor at all, so deleting a derived object through a pointer to the basic
interface compiles and is undefined behaviour, as it is with the reference
library's declaration. blfx declares the interfaces the same way, for
source compatibility. It only stores the pointer it is given while the
handle is open, and never calls, deletes or releases it; the caller owns
the object and keeps it alive while the handle is open.

## 22. The 2026 editions and the library manual against observation

Where the 2026 editions or the library manual (§1) contradict themselves,
or differ from what the reference library was observed to do, the record
sits with the object or function it concerns (§1, §4, §6, §9, §12, §14,
§15, §16, §17, §18). This section holds the rest: the object types the
2026 editions add, and the parts of the
manual that describe functions blfx's C interface does not have, and the
errata that change no layout and no behaviour. The library versions are
named by the version field they write at 0x08 (§2): 5050600 and 5090200.

**Object types added in the 2026 editions.** CAN and General adds the sync
status event (§3.38), the CAN XL channel frame (§3.39), the CAN XL channel
error frame (§3.40), the tunnel protocol decoder event (§3.41) and the
video sync event (§3.42); Ethernet adds the MACsec status (§3.10) and the
10BASE-T1S status, statistic and cycle statistic (§3.11 to §3.13). blfx
reads and writes the six fixed-size ones (video sync 108, MACsec status
134, the three 10BASE-T1S objects 136, 137 and 141, the tunnel protocol
decoder event 138) and the two CAN XL objects (139, 140) as typed
objects, with typed structs and C structures (§12.1, §12.2, §17). It has
no typed form for the sync status event. The C header names the type
numbers of all but the sync status event, as the interface of the library
writing 5090200 does (§17); neither the documents nor that interface give
the sync status event a number.
Where the documents' tables differ from the structures measured in the
reference interface of the library writing 5090200 (the one writing
5050600 has none of them):

- CAN XL channel frame (§3.39): the table leaves the width of the frame
  length blank; it is 4 bytes, at +4 of the static part. Its CRC delimiter
  time offset is printed mTimeOffsetCRCDelNs, as in §3.4 and §3.7; the
  interface spells it mTimeOffsetCrcDelNs here too, as for types 101 and
  104 (§17).
- CAN XL channel error frame (§3.40): the table prints the ADS member as 2
  bytes and leaves the widths of the error position and the FCP blank;
  measured, the ADS is 1 byte at +24 of the static part, the error
  position 2 bytes at +10 and the FCP 1 byte at +44. The table names the
  frame CRC "mFRC"; the interface names it mFCRC. The four values printed
  for bits 12 and 13 of its error code ("Extended Direction") all read
  "ACK-DEL Error": a garbled list, whose parallel is the extended error
  frame's table (§3.6).
- 10BASE-T1S statistic (Ethernet §3.12): the table prints the hardware
  channel as 1 byte; it is 2 bytes, at 44.
- MACsec status (Ethernet §3.10): its flags name a bit 1 for a "Link Up
  Duration", but the structure has no such member, in the document or in
  the interface.

**Further errata of the 2026 editions.** None of these changes a layout.

- Sync status event (CAN and General §3.38.4): both forms of the service
  identifier are said to apply when its format byte is 2, while the format
  list gives 2 to the first form and 3 to the second; the second
  presumably means 3.
- The common header member is printed "mBase" (CAN and General §3.2.1,
  §3.41, §3.42) or "Header" (§3.4, §3.39); both versions of the reference
  interface name it mHeader in every object structure, and so does blfx's.
- CAN and General's title gives version 1.58 while its revision list ends
  with a 1.59 entry of 2025-12-02 (the test structure extended for
  concurrent test events, §12.1); these notes cite it as 1.58.
- Ethernet §2 says the document specifies transport protocol and
  diagnostics events; its revision list dates 1.7 "2023-13-12", and dates
  1.12 2025-04-12, earlier than 1.11's 2025-10-21. Editorial only.

**Manual functions the interface of the library writing 5050600 lacks.**
The manual describes four: BLCreateFileEx3W (manual §2.8) and
BLSetMeasurementStartTime2 (§2.20) and BLWriteMetadata (§2.29), which
blfx provides (§19, §18, §12.1), and BLEnumMetadata (§2.30), which blfx
also provides (§15, §18). Observed
against the manual:

- BLCreateFileEx3W, which only the library writing 5090200 has: the manual
  says that under Linux its provider string, host and callback are
  ignored; that library refused a provider string naming a provider that
  does not exist on Linux x86-64 and on 64-bit Windows alike, for reading
  and for writing, as its extended create functions do (§18).
- BLWriteMetadata, which the libraries of both versions resolve by name:
  the manual says it can be called only before the first object is written;
  the library accepted a document after an object and stored it at that
  point of the stream. Its parameter text asks for a handle opened for
  reading, while its description, and the library, refuse a read handle.

**Errata of the manual.** §2.27's and §2.28's syntax lines carry the name
of another function (BLSetCommentAttributeString), and §2.27's shows the
size as a value where its parameter list has a pointer; §2.6 and §2.7 name
the invalid handle INVALID_HANDLE_VALUE where the other create functions
say BLINVALID_HANDLE_VALUE; §2.29's syntax block has a stray closing
parenthesis; §3.4's listing of the extended statistics structure lacks the
semicolons after four of its new members, and two of its comments are
garbled ("1 is measurement start time", "each of Greenwich", meaning
east).

Established by: the structures' sizes and member offsets were measured in
the reference interface of the library writing 5090200 on Linux x86-64 and
64-bit Windows, with the same results; that of the library writing 5050600
defines none of the new types, and the two define the same header member
names. BLCreateFileEx was called through each library's API with
provider strings of the forms a GUID and a file name, an empty provider
part, an empty GUID part and text without a separator, each with no host
and with a host; every one failed the create, and a null or empty string
opened the file. BLCreateFileEx3W was called through the library writing
5090200 with null optional arguments, which opened a normal file, and with
a provider string naming a provider that does not exist, which failed.
BLWriteMetadata was called through the reference library's API on Linux
x86-64 and 64-bit Windows, on a write handle before and after an object
and on a read handle; the file was read byte by byte and back through the
API.
