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
0x20, the start time at 0x28. 0x10 equalled the actual file length in
every closed file. 0x18 matched the sum above in every file; a file in which
only its one data container (object size 230) was followed by pad bytes, two
of them, had 0x10 two bytes larger than 0x18. 0x48 + 0x50 + 0x54 equalled
the file length in every closed file. The bytes 0x25..0x27 and 0x58..0x8F
were zero in every file written. The library version number 5050600 is the
value the observed library wrote. A structure-only check of real
measurement logs agreed: 0x10 equal to the file length, 0x18 not below it,
0x48 + 0x50 + 0x54 equal to the file length, and the zero bytes zero.

**What blfx reads.** The signature must be "LOGG" and the file must hold
144 bytes, else the file is not a BLF file. The header length must be at
least 144 and must not reach past the file's end, else the header is bad
(the observed library, given a file whose header length was changed to 160,
read one garbage object, and changed to 128, read no object). The file length, uncompressed size and
object count are reported but never trusted: files whose writer did not
close them hold zeros there (below). The start and last object times are
reported as the file holds them, invalid values included. 0x25..0x27 and
0x58..0x8F are not read. blfx always writes header length 144; a longer
length read from a file is reported but never written back.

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
The observed library's result here varied between runs: sometimes the
start, sometimes the start plus the last offset of a file written earlier
by the same process, sometimes unrelated dates. The reading that fits is
an offset left over in memory the library never initialised for this file,
so its result is not determined by the file; blfx writes the case where
that offset is zero.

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
above 9 acts as 9.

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

**What blfx reads.** The scan starts at the header length and accepts a
container only when "LOBJ", header size 16 and type 10 are there; a header
length above 144 is accepted only when such a container starts at its end.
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
  container starts at its end.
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
timestamps are **8 bytes** on disk, where the published documents list 4:
a timestamp of 0x1122334455 was written as 55 44 33 22 11 00 00 00, and the
version-2 original timestamp follows at +32. Only type 128 was seen with
version 3, and it held 12 in the static-size field.

**What blfx decodes.** blfx decodes the common header by the header
version, when the object is long enough to hold it: versions 1 and 3 when
the object size is at least 32, version 2 when it is at least 40. Any other
version, or a shorter object, is decoded as the base header only, and the
object's body then starts at +16.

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
the fixed-size types, and unknown types such as 0, 200 and 300.

What was observed and what is extended: the reader's expectation for the
fixed-size types (written verbatim, without padding) was checked only for
types 1 and 86, and is extended from them to every fixed-size type (written
through the documented API a fixed-size type never has an odd size). Type 82
(fixed-size in the published layout) was not exercised for padding; it is
counted as unpadded with the other fixed-size types.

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
header bytes follow the level as in §4); a higher level acts as 9. A
container is written at the level in force when its first byte was placed:
a new level takes effect from the next container, and a container already
holding bytes keeps its level. The header's level byte holds the last level
set, at most 9 (§2). Which container the observed library compressed at a
level set after objects were written was not observed; its header byte
held the last level set. blfx needs zlib 1.2.12 or later: blfx resets one
zlib stream and sets the next container's level on it, and zlib 1.2.11,
on such a level change right after a reset, wrote a flush into the
previous container's output, so the streams it made after that did not
inflate (levels 6, 1, 6, 9, 2 in turn: the second, third and fifth were
refused). Inside the stream each object is followed by the inner pad of
its type (§7).

**Rewrite at close.** close() writes the last container (when it holds any
byte) and rewrites all 144 header bytes in place: 0x10 the file length,
0x18 144 plus 32 plus the uncompressed payload length of each container
(pads not counted), 0x20 the number of objects the writer accepted (every
object it wrote, unknown types and caller-written type 115 included; an
object it refused is not counted), the application values and level byte
as last set, 0x28 the
start time exactly as set (zeros when none), 0x38 by §3, and 0x48..0x57
zero: blfx writes no tail container and no final container. The observed
library, at close, appends a tail container and a final container and points
0x48..0x57 at them; its reader, given a closed file from which both were
removed and whose 0x48..0x57 were zeroed, read every object. 0x20 is kept
in 64 bits and written saturated at 2^32 - 1 (reasoning; a file of more
objects was not observed).
A file with no object is the header alone (0x10 = 0x18 = 144, 0x20 = 0).
After the rewrite close() flushes the sink and closes a file the writer
opened itself. Its error is the writer's first I/O error, else the first
of these steps that failed; every later failed step (the header rewrite,
the flush, closing the file) is named in its message.

**Flushing.** A flush with bit 0 (flag 1) writes the current container
now, with its pad, so the next object starts a new container; with bit 1
(flag 2) it flushes the sink. The observed library, given flag 1, closed the
container but wrote it only with its next write; with flag 2 alone the file
grew only by the pending pad of the previous container; with 1 and 2 it
closed and wrote the container. Writing the container at once differs only
in when the bytes reach the file, not in what the closed file holds.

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

Established by: the observed library's side by the snapshots of §2 and §4
(the file's length and first bytes after creation, setters, objects,
flushes with each flag, and close, and a run that never closed its file),
by the writes of damaged and unusual objects of §6 and §7, and by its reader
on a closed file with its two closing containers cut off and 0x48..0x57
zeroed, and on a file with a container whose size runs past the end of the
file (§5). blfx's side by its own tests: every file
blfx writes is walked container by container and read back.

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
