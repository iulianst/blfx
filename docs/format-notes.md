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

To be filled by T2: field map, provisional header, fields the reader ignores.

## 3. Last-object time

To be filled by T2: the field's bit rule, its arithmetic, the start check, the
out-of-range rule, truncation, the short last object and the case with no
object written.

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
