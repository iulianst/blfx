"""read() and columns(): the same objects and values as iteration gives, bounds, errors, lifetime, memory."""

import copy
import functools
import gc
import pickle
import random
import signal
import struct
import sys
import threading
import tracemalloc
import types
import unittest
from unittest import mock

import blffile as bf
from test_reader import FileCase, MemoryCase, drain

import blfx

try:
    import numpy
except ImportError:
    numpy = None

CLASSES = [c for c in vars(blfx).values() if isinstance(c, type) and issubclass(c, blfx.Object) and c is not blfx.Object]
TYPES = sorted(int(t) for t in blfx.ObjectType if t != 10)


def fd64(data=bytes(range(12)), ns=0, channel=1):
    """A type 101 object (section 13)."""
    return bf.obj(101, struct.pack("<BBBBIIIIIIIHBBI", channel, 9, len(data), 0, 0x55, 1, 0x3000, 2, 3, 4, 5, 6, 0, 0, 7) + data, ns)


def ethernet(payload, ns=0):
    """A type 71 object (section 12.2)."""
    return bf.obj(71, struct.pack("<6sH6sHHHHH8x", b"srcmac", 3, b"dstmac", 0, 0x0800, 0, 0, len(payload)) + payload, ns)


def damaged(level=6):
    bad = bytearray(bf.container(bf.can(ns=2), level))
    bad[32:40] = b"\xff" * 8
    return bytes(bad)


def every_type():
    """Objects of every type, whole, random, short and cut anywhere."""
    rnd = random.Random(20261224)
    out = []
    for number in TYPES + [200, 300, 2**31]:
        for version in (1, 2):
            sparse = bytes(rnd.randrange(1, 5) if rnd.random() < 0.05 else 0 for _ in range(1200))
            for body in (bytes(1200), sparse, rnd.randbytes(1200) if hasattr(rnd, "randbytes") else bytes(1200),
                         sparse[: rnd.randrange(1200)], bytes(rnd.randrange(60)), bytes(4), b""):
                out.append(bf.obj(number, body, rnd.randrange(2**60), flags=rnd.choice((0, 1, 2)), version=version,
                                  client=rnd.randrange(2**16 if version == 1 else 1),
                                  object_version=3 * (version - 1)))
    wide = "a\u00e4\u6e2c\U0001f600".encode("utf-16-le")
    out += [
        fd64(), fd64(b""), ethernet(b"abc"), ethernet(b""),
        bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 1, len(wide) // 2) + "xy".encode("utf-16-le") + wide),
        bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 0, 0, 1) + b"\x00\xd8"),
        bf.obj(5, bytes(8), 2**63, flags=1),  # its time does not fit 64 bits of nanoseconds
        struct.pack("<4sHHII", b"LOBJ", 16, 1, 20, 1) + bytes(4),  # too short to hold a time
    ]
    rnd.shuffle(out)
    return out


def value_of(obj, name):
    for part in name.split("."):
        if obj is None:
            return None
        obj = getattr(obj, part)
    return obj


def payload_of(obj):
    def first(data, count):
        return None if data is None or count is None else data[:count]

    descriptor = value_of(obj, "lin_timestamp_event.lin_msg_descr_event") if hasattr(obj, "lin_timestamp_event") else None
    how = {
        ("CanMessage", "CanMessage2"): lambda: b"" if obj.flags and obj.flags & 0x80 else first(obj.data, obj.dlc),
        ("LinMessage", "LinCrcError"): lambda: first(obj.data, obj.dlc),
        ("LinMessage2", "LinCrcError2"): lambda: first(obj.data, descriptor and descriptor.dlc),
        ("FlexrayVfrReceiveMsg", "FlexrayVfrReceiveMsgEx"): lambda: first(obj.data_bytes, obj.data_count),
        ("CanFdMessage64", "CanFdErrorFrame64", "CanXlChannelFrame", "CanXlChannelErrorFrame"): lambda: obj.data,
        ("EthernetFrame", "AfdxFrame"): lambda: obj.payload,
        ("EthernetRxError", "EthernetFrameEx", "EthernetErrorEx", "WlanFrame"): lambda: obj.frame_data,
        ("MostPkt2", "Most150Pkt", "MostEthernetPkt", "Most50Pkt"): lambda: obj.pkt_data,
        ("Most150Message", "Most50Message"): lambda: obj.msg,
    }
    return {name: f for names, f in how.items() for name in names}.get(type(obj).__name__)


ID_AT = {"FlexrayV6Message": "frame_id", "FlexrayVfrReceiveMsg": "frame_id", "FlexrayVfrReceiveMsgEx": "frame_id",
         "LinMessage2": "lin_timestamp_event.lin_msg_descr_event.id",
         "LinCrcError2": "lin_timestamp_event.lin_msg_descr_event.id",
         "LinReceiveError2": "lin_timestamp_event.lin_msg_descr_event.id",
         "LinSendError2": "lin_msg_descr_event.id",
         "LinShortOrSlowResponse": "lin_timestamp_event.lin_msg_descr_event.id",
         "LinShortOrSlowResponse2": "lin_timestamp_event.lin_msg_descr_event.id",
         **{n: "id" for n in ("CanMessage", "CanMessage2", "CanErrorFrameExt", "CanFdMessage64", "CanFdErrorFrame64",
                              "CanXlChannelFrame", "CanXlChannelErrorFrame", "LinMessage", "LinCrcError",
                              "LinReceiveError", "LinSendError", "LinDlcInfo", "LinChecksumInfo", "LinDisturbanceEvent")}}
FLAGS_AT = {"CanXlChannelErrorFrame": "message_flags", "FlexrayVfrReceiveMsg": "frame_flags",
            "FlexrayVfrReceiveMsgEx": "frame_flags", "AfdxFrame": "afdx_flags",
            **{n: "flags" for n in ("CanMessage", "CanMessage2", "CanErrorFrameExt", "CanFdMessage64",
                                    "CanFdErrorFrame64", "CanXlChannelFrame", "EthernetFrameEx", "EthernetErrorEx",
                                    "WlanFrame")}}


class Values(FileCase):
    def assertEqual(self, first, second, msg=None):
        """Without unittest's comparison of long lists, which takes minutes for numbers that all differ."""
        if first != second and isinstance(first, list) and isinstance(second, list) and len(first) > 20:
            at = [i for i, pair in enumerate(zip(first, second)) if pair[0] != pair[1]][:3]
            self.fail("%s: %d and %d entries, %r" % (msg, len(first), len(second),
                                                     [(i, first[i], second[i]) for i in at]))
        super().assertEqual(first, second, msg)

    def same(self, batch, objects):
        """The batch holds just what the objects say, taken from iteration."""
        self.assertEqual(batch.rows, len(objects))
        by_class = {}
        for i, obj in enumerate(objects):
            by_class.setdefault(type(obj), []).append((i, obj))
        others = by_class.pop(blfx.Object, [])
        self.assertEqual([bytes(o) for o in batch.others], [bytes(o) for _, o in others])
        self.assertEqual([(type(o), o.type, o.anomalies) for o in batch.others],
                         [(blfx.Object, o.type, o.anomalies) for _, o in others])
        self.assertEqual(batch.others_index.to_list(), [i for i, _ in others])
        self.assertEqual([t.name for t in batch], [c.__name__ for c in CLASSES if c in by_class])
        self.assertEqual(len(batch), len(by_class))
        for cls in CLASSES:
            self.assertEqual(cls in batch, cls in by_class)
            with self.subTest(cls.__name__):
                self.same_table(batch[cls], cls, by_class.get(cls, []))

    def same_table(self, table, cls, rows):
        self.assertEqual((len(table), table.name), (len(rows), cls.__name__))
        objects = [o for _, o in rows]
        failed = [bool(o.anomalies & blfx.ObjectFlags.TYPED_DECODE_FAILED) for o in objects]
        self.assertEqual(table.failed, sum(failed))
        self.assertEqual(table.index.to_list(), [i for i, _ in rows])
        self.assertEqual(table.type.to_list(), [int(o.type) for o in objects])
        self.assertEqual(table.anomalies.to_list(), [int(o.anomalies) for o in objects])
        self.assertEqual(table.timestamp_ns.to_list(), [o.timestamp_ns for o in objects])
        members = [k for k in (objects[0].to_dict() if objects and not failed[0] else ())
                   if k not in ("type", "timestamp_ns", "anomalies")]
        self.assertEqual({m for m in members if m not in table.names
                          and not any(n.startswith(m + ".") for n in table.names)}, set())
        for name in table.names:
            self.assertIn(name, table)
            column = table[name]
            wanted = [None if bad and not name.startswith("header.") else value_of(o, name)
                      for o, bad in zip(objects, failed)]
            self.assertEqual(column.to_list(), wanted, name)
            self.same_buffer(column, wanted, name)

        def fact(get):
            return None if get is None else [None if bad else get(o) for o, bad in zip(objects, failed)]

        def given(column):
            return None if column is None else column.to_list()

        self.assertEqual(given(table.channel), fact((lambda o: o.channel) if "channel" in vars(cls) else None))
        for places, column in ((ID_AT, table.id), (FLAGS_AT, table.flags)):
            place = places.get(cls.__name__)
            self.assertEqual(given(column), fact(place and (lambda o: value_of(o, place))))
        self.assertEqual(table.payload is None, table.length is None)
        if objects:
            self.assertEqual(table.payload is None, payload_of(objects[0]) is None)
        if table.payload is not None:
            self.assertEqual(given(table.payload), fact(lambda o: payload_of(o)()))
            self.assertEqual(given(table.length), [None if p is None else len(p) for p in table.payload.to_list()])

    def same_buffer(self, column, wanted, name):
        """valid, filled() and the buffers against the list."""
        self.assertEqual(len(column), len(wanted))
        self.assertEqual(column.valid.to_list(), [w is not None for w in wanted])
        if isinstance(column, blfx.BlobColumn):
            offsets = memoryview(column.offsets.filled())
            blob = bytes(column.blob)
            self.assertEqual((offsets.format, offsets.shape), ("Q", (len(wanted) + 1,)))
            cut = [blob[offsets[i]:offsets[i + 1]] for i in range(len(wanted))]
            self.assertEqual(cut, [w.encode() if isinstance(w, str) else w or b"" for w in wanted])
            self.assertEqual((offsets[0], offsets[-1]), (0, len(blob)))
            columns = [column.offsets]
        else:
            columns = [column]
            full = memoryview(column.filled(1))
            self.assertEqual(full.format, column.format)
            rows = [list(r) if isinstance(r, list) else r for r in full.tolist()]
            one = [1] * full.shape[1] if full.ndim == 2 else 1
            self.assertEqual(rows, [one if w is None else list(w) if isinstance(w, (bytes, tuple)) else w
                                    for w in wanted], name)
        for c in columns:
            if None in wanted:
                with self.assertRaises(BufferError) as caught:
                    memoryview(c)
                self.assertIn("%d of the %d rows" % (wanted.count(None), len(wanted)), str(caught.exception))
            else:
                self.assertEqual(bytes(c), bytes(c.filled() if c is not column else c.filled(9)))

    def test_every_member_of_every_type(self):
        objects = every_type()
        data = bf.stream(objects)
        path = self.write(bf.file([bf.container(data[i:i + 100000]) for i in range(0, len(data), 100000)]))
        with blfx.Reader(path) as log:
            one_by_one = list(log)
            log.rewind()
            (batch,) = log.columns(max_bytes=1 << 30)
            log.rewind()
            read = log.read(max_objects=10**6, max_bytes=1 << 40)
        self.assertEqual(len(one_by_one), len(objects))
        self.assertEqual([(type(o), bytes(o), o.anomalies) for o in read],
                         [(type(o), bytes(o), o.anomalies) for o in one_by_one])
        self.same(batch, one_by_one)
        # What makes the comparison worth something: every class decodes a row, fails or misses values in another,
        # and has every column filled in some row.
        for cls in CLASSES:
            table = batch[cls]
            self.assertGreater(len(table), table.failed, cls)
            for name in table.names:
                self.assertIn(True, table[name].valid.to_list(), (cls, name))
        self.assertGreater(sum(t.failed for t in batch), 100)

    def test_framing_flags(self):
        # Objects with padding missing, or there and not expected: PADDING_ANOMALY comes from the reader only.
        objects = bf.obj(65, bytes(18), 1) + bf.obj(65, bytes(16), 2)
        for obj in (bf.obj(200, b"abc", 1), bf.obj(65, bytes(17), 1)):
            objects += obj + bf.can(ns=3)
        objects += bf.obj(200, b"abc", 2) + bytes(3) + bf.can(ns=4)
        path = self.write(bf.file(bf.container(objects)))
        with blfx.Reader(path, recover=True) as log:
            one_by_one = [o for o in drain(log) if isinstance(o, blfx.Object)]
            log.rewind()
            batch = next(log.columns())
        for kind in (blfx.AppText, blfx.Object):
            self.assertTrue(any(o.anomalies & blfx.ObjectFlags.PADDING_ANOMALY for o in one_by_one if type(o) is kind))
        self.same(batch, one_by_one[: batch.rows])

    def test_common_facts(self):
        path = self.log([bf.can(2, 0x123, b"\x01\x02\x03", 5), fd64(b"abcd", 6), ethernet(b"xyz", 7),
                         bf.obj(65, bytes(16), 8)])
        with blfx.Reader(path) as log:
            batch = next(log.columns())
        self.assertEqual([t.name for t in batch], ["CanMessage", "CanFdMessage64", "AppText", "EthernetFrame"])
        facts = {t.name: [c and c.to_list() for c in (t.index, t.timestamp_ns, t.channel, t.id, t.flags, t.length,
                                                      t.payload)] for t in batch}
        self.assertEqual(facts, {
            "CanMessage": [[0], [5], [2], [0x123], [0], [3], [b"\x01\x02\x03"]],
            "CanFdMessage64": [[1], [6], [1], [0x55], [0x3000], [4], [b"abcd"]],
            "EthernetFrame": [[2], [7], [3], None, None, [3], [b"xyz"]],
            "AppText": [[3], [8], None, None, None, None, None]})

    def test_every_identifier_is_the_id(self):
        with blfx.Reader(self.log([bf.can()])) as log:
            batch = next(log.columns())
        for cls in CLASSES:
            names = [n for n in batch[cls].names if n.split(".")[-1] in ("id", "frame_id")]
            with self.subTest(cls.__name__, names=names):
                # The id of a MOST system event numbers the event, not a frame.
                self.assertEqual(batch[cls].id is not None, bool(names) and cls is not blfx.MostSystemEvent)

    def test_a_remote_frame_has_no_payload(self):
        path = self.log([bf.obj(n, struct.pack("<HBBI8s", 1, flags, 8, 5, b"filler..") + bytes(8 * (n == 86)))
                         for n in (1, 86) for flags in (0x80, 0x7F)])
        with blfx.Reader(path) as log:
            batch = next(log.columns())
        for cls in (blfx.CanMessage, blfx.CanMessage2):
            table = batch[cls]
            self.assertEqual((table.payload.to_list(), table.length.to_list(), table["dlc"].to_list()),
                             ([b"", b"filler.."], [0, 8], [8, 8]))

    def test_payload_never_leaves_its_member(self):
        flexray = bytearray(400)
        struct.pack_into("<H", flexray, 56 - 32, 60000)  # its data count
        flexray[76 - 32:330 - 32] = b"\x11" * 254
        path = self.log([bf.obj(1, struct.pack("<HBBI8s", 1, 0, 255, 1, b"12345678")), bf.obj(50, bytes(flexray))])
        with blfx.Reader(path) as log:
            batch = next(log.columns())
        self.assertEqual(batch[blfx.CanMessage].payload.to_list(), [b"12345678"])
        self.assertEqual(batch[blfx.FlexrayVfrReceiveMsg].payload.to_list(), [b"\x11" * 254])

    def test_formats(self):
        with blfx.Reader(self.log([bf.can()])) as log:
            batch = next(log.columns())
        table = batch[blfx.CanMessage]
        self.assertEqual({n: table[n].format for n in ("channel", "flags", "dlc", "id", "data")},
                         {"channel": "H", "flags": "B", "dlc": "B", "id": "I", "data": "B"})
        self.assertEqual([c.format for c in (table.index, table.type, table.timestamp_ns, table.anomalies,
                                             table.channel, table.id.valid, table.payload.offsets)],
                         ["Q", "I", "Q", "I", "I", "?", "Q"])
        self.assertEqual(batch[blfx.GpsEvent]["latitude"].format, "d")
        self.assertEqual(batch[blfx.EthernetStatistic]["sqi"].format, "h")
        self.assertEqual(batch[blfx.LinBaudrateEvent]["baudrate"].format, "i")


class Buffers(FileCase):
    def table(self, *objects):
        with blfx.Reader(self.log(objects)) as log:
            return next(log.columns())[blfx.CanMessage]

    def test_views(self):
        table = self.table(*[bf.can(can_id=n, data=bytes([n] * 8)) for n in range(5)])
        view = memoryview(table["id"])
        self.assertEqual((view.format, view.itemsize, view.shape, view.strides, view.readonly, view.c_contiguous),
                         ("I", 4, (5,), (4,), True, True))
        self.assertIs(view.obj, table["id"])
        data = memoryview(table["data"])
        self.assertEqual((data.format, data.shape, data.strides, data.ndim), ("B", (5, 8), (8, 1), 2))
        self.assertEqual(bytes(data), b"".join(bytes([n] * 8) for n in range(5)))
        self.assertEqual(bytes(table["id"]), struct.pack("<5I", *range(5)))
        with self.assertRaises(TypeError):
            view[0] = 1
        with self.assertRaises((TypeError, BufferError)):
            struct.pack_into("I", table["id"], 0, 1)

    def test_requests(self):
        """What a consumer in C gets for each kind of request."""
        try:
            import _testbuffer
        except ImportError:
            self.skipTest("this Python has no _testbuffer")
        table = self.table(bf.can(can_id=1), bf.can(can_id=2))
        for flags in (_testbuffer.PyBUF_SIMPLE, _testbuffer.PyBUF_ND, _testbuffer.PyBUF_STRIDES,
                      _testbuffer.PyBUF_C_CONTIGUOUS, _testbuffer.PyBUF_ANY_CONTIGUOUS, _testbuffer.PyBUF_FULL_RO):
            for name in ("id", "data"):
                with self.subTest(flags=flags, name=name):
                    got = _testbuffer.ndarray(table[name], getbuf=flags)
                    self.assertEqual(got.tobytes(), bytes(table[name]))
                    self.assertEqual((got.readonly, got.nbytes), (True, 8 if name == "id" else 16))
        self.assertEqual(_testbuffer.ndarray(table["id"], getbuf=_testbuffer.PyBUF_F_CONTIGUOUS).tobytes(),
                         bytes(table["id"]))
        for name, flags in (("data", _testbuffer.PyBUF_F_CONTIGUOUS), ("id", _testbuffer.PyBUF_WRITABLE),
                            ("id", _testbuffer.PyBUF_FULL)):
            with self.assertRaises(BufferError):
                _testbuffer.ndarray(table[name], getbuf=flags)

    def test_absent_is_never_a_number(self):
        table = self.table(bf.can(3, 7), bf.obj(1, struct.pack("<H", 4)), bf.obj(1), bf.can(5, 9, b"ab"))
        self.assertEqual(table["channel"].to_list(), [3, 4, None, 5])
        self.assertEqual(table["id"].to_list(), [7, None, None, 9])
        self.assertEqual(table["id"].valid.to_list(), [True, False, False, True])
        self.assertEqual(memoryview(table["id"].filled(2**32 - 1)).tolist(), [7, 2**32 - 1, 2**32 - 1, 9])
        self.assertEqual(memoryview(table["data"].filled(255)).tolist()[1:3], [[255] * 8] * 2)
        self.assertIn("2 rows without a value", repr(table["id"]))
        for column in (table["id"], table["data"], table["channel"], table.id, table.length, table.payload.offsets):
            with self.assertRaises(BufferError):
                memoryview(column)
        self.assertEqual(bytes(table.payload.blob), b"\x01\x02\x03ab")
        self.assertEqual(memoryview(table.payload.offsets.filled()).tolist(), [0, 3, 3, 3, 5])
        self.assertEqual(table.payload.to_list(), [b"\x01\x02\x03", None, None, b"ab"])

    def test_filled_refuses(self):
        table = self.table(bf.can(), bf.obj(1))
        for value, error in ((-1, OverflowError), (2**32, OverflowError), (2**70, OverflowError), (1.5, TypeError),
                             ("1", TypeError), (None, TypeError)):
            for column in (table["id"], table["header.flags"]):  # with and without an absent row
                with self.subTest(value=value), self.assertRaises(error):
                    column.filled(value)
        with self.assertRaises(TypeError):
            table["id"].filled()
        with self.assertRaises(TypeError):
            table.payload.offsets.filled(0)
        self.assertIs(table["header.flags"].filled(1), table["header.flags"])
        with blfx.Reader(self.log([bf.obj(46), bf.obj(46, struct.pack("<IHHd", 0, 1, 0, 1.5) + bytes(60)),
                                   bf.obj(114)])) as log:
            batch = next(log.columns())
        self.assertEqual(batch[blfx.GpsEvent]["latitude"].filled(-2.5).to_list(), [-2.5, 1.5])
        sqi = batch[blfx.EthernetStatistic]["sqi"]
        self.assertEqual(sqi.filled(-32768).to_list(), [-32768])
        for value in (-32769, 32768):
            with self.assertRaises(OverflowError):
                sqi.filled(value)

    def test_array_without_numpy(self):
        """What NumPy is told of a column, with a module in its place."""
        table = self.table(bf.can(1, 5), bf.obj(1))
        calls = []
        fake = types.ModuleType("numpy")
        fake.asarray = lambda *a, **k: calls.append(("asarray", bytes(a[0]), k))
        fake.array = lambda *a, **k: calls.append(("array", bytes(a[0]), k))
        with mock.patch.dict(sys.modules, numpy=fake):
            flags = table["header.flags"]
            flags.__array__()
            flags.__array__("u4", copy=True)
            self.assertEqual(calls, [("asarray", bytes(flags), {"dtype": None}),
                                     ("array", bytes(flags), {"dtype": "u4", "copy": True})])
            for bad in (table["id"], table["data"], table.payload.offsets, table.payload):
                with self.assertRaises(BufferError):
                    bad.__array__()

    @unittest.skipUnless(numpy, "needs NumPy")
    def test_numpy(self):
        table = self.table(bf.can(1, 5), bf.obj(1), bf.can(2, 6))
        times = numpy.asarray(table.timestamp_ns)
        self.assertEqual((times.dtype, times.shape, times.flags.owndata, times.flags.writeable),
                         (numpy.uint64, (3,), False, False))
        # NumPy would otherwise take a refused buffer for a scalar object.
        for bad in (table["id"], table["data"], table.payload.offsets, table.payload):
            for take in (numpy.asarray, numpy.array):
                with self.assertRaises(BufferError):
                    take(bad)
        ids = numpy.asarray(table["id"].filled(0))
        valid = numpy.asarray(table["id"].valid)
        self.assertEqual((valid.dtype, ids[valid].tolist()), (numpy.bool_, [5, 6]))
        self.assertEqual(numpy.asarray(table["data"].filled(0)).shape, (3, 8))
        self.assertEqual(table["header.flags"].__array__(numpy.uint8).dtype, numpy.uint8)
        self.assertEqual(table["header.flags"].__array__(copy=True).tolist(), [2, 2, 2])
        self.assertEqual(numpy.asarray(table["header.flags"], dtype=float).tolist(), [2.0] * 3)


class Batches(FileCase):
    def times(self, batch):
        out = [None] * batch.rows
        for table in batch:
            for i, ns in zip(table.index.to_list(), table.timestamp_ns.to_list()):
                out[i] = ns
        for i, obj in zip(batch.others_index.to_list(), batch.others):
            out[i] = obj.timestamp_ns
        return out

    def mixed(self, count=100):
        make = (lambda n: bf.can(ns=n), lambda n: bf.obj(200, bytes(n % 7), n), lambda n: fd64(ns=n))
        return self.log([make[n % 3](n) for n in range(count)])

    def test_bounds(self):
        path = self.mixed()
        with blfx.Reader(path) as log:
            for rows, sizes in ((1, [1] * 100), (30, [30, 30, 30, 10]), (100, [100]), (2**100, [100])):
                log.rewind()
                batches = list(log.columns(max_rows=rows))
                self.assertEqual([b.rows for b in batches], sizes)
                self.assertEqual(sum(map(self.times, batches), []), list(range(100)))
                log.rewind()
                lists = list(iter(functools.partial(log.read, max_objects=rows), []))
                self.assertEqual([len(x) for x in lists], sizes)
                self.assertEqual([o.timestamp_ns for x in lists for o in x], list(range(100)))
            for call in (lambda n: next(log.columns(max_bytes=n)).rows, lambda n: len(log.read(max_bytes=n))):
                log.rewind()
                self.assertEqual(call(1), 1)
                log.rewind()
                self.assertTrue(1 < call(3000) < 60)
                log.rewind()
                self.assertEqual(call(2**100), 100)

    def test_small_objects_with_large_structs(self):
        """What a short object decodes to counts, so a small file cannot ask for much memory."""
        path = self.write(bf.file(bf.container(bf.obj(112) * 20000, 1)))
        with blfx.Reader(path, types=blfx.A429BusStatistic) as log:
            batches = list(log.columns(max_bytes=1 << 20))
        self.assertEqual(sum(b.rows for b in batches), 20000)
        self.assertLess(max(b.rows for b in batches), (1 << 20) // 512)

    def test_refused_bounds(self):
        with blfx.Reader(self.mixed()) as log:
            for call, names in ((log.columns, ("max_rows", "max_bytes")), (log.read, ("max_objects", "max_bytes"))):
                for name in names:
                    for value, error in ((0, ValueError), (-1, ValueError), (-(2**100), ValueError), (1.0, TypeError),
                                         (None, TypeError), ("1", TypeError)):
                        with self.subTest(name=name, value=value), self.assertRaises(error):
                            call(**{name: value})
                with self.assertRaises(TypeError):
                    call(5)
                with self.assertRaises(TypeError):
                    call(rows=5)
            self.assertEqual(next(log).timestamp_ns, 0)

    def test_one_position_for_all(self):
        with blfx.Reader(self.mixed()) as log:
            columns = log.columns(max_rows=10)
            self.assertIs(iter(columns), columns)
            seen = [next(log).timestamp_ns]
            seen += self.times(next(columns))
            seen += [o.timestamp_ns for o in log.read(max_objects=5)]
            seen += [next(log).timestamp_ns]
            seen += self.times(next(log.columns(max_rows=3)))
            seen += self.times(next(columns))
            seen += [o.timestamp_ns for o in log]
            self.assertEqual(seen, list(range(100)))
            self.assertIsNone(next(columns, None))
            self.assertEqual(log.read(), [])
            self.assertTrue(log.seek_time(95))
            self.assertEqual(self.times(next(columns)), [95, 96, 97, 98, 99])

    def test_selection(self):
        path = self.log([bf.can(1, ns=0), bf.can(2, ns=1), fd64(ns=2, channel=2), bf.obj(200, b"", 3), bf.obj(1, b"", 4)])
        with blfx.Reader(path, types=[blfx.CanMessage, 200], channels=2) as log:
            batch = next(log.columns())
            self.assertEqual(self.times(batch), [1, 3, 4])
            self.assertEqual(batch[blfx.CanMessage].channel.to_list(), [2, None])
            with self.assertRaisesRegex(KeyError, "types leave out CanFdMessage64"):
                batch[blfx.CanFdMessage64]
            self.assertNotIn(blfx.CanFdMessage64, batch)
        with blfx.Reader(path, types=7) as log:  # one of the numbers of a class
            self.assertEqual(list(log.columns()), [])
        with blfx.Reader(self.log([bf.obj(7, bytes(40))]), types=7) as log:
            self.assertEqual(len(next(log.columns())[blfx.EnvironmentVariable]), 1)

    def test_a_batch_of_others_alone(self):
        with blfx.Reader(self.log([bf.obj(200, b"abc", 1)])) as log:
            batch = next(log.columns())
        self.assertTrue(batch)
        self.assertEqual((len(batch), batch.rows, list(batch), batch.others[0].body), (0, 1, [], b"abc"))
        self.assertIs(batch.others, batch.others)

    def test_a_rare_type_arrives(self):
        """A batch with an object ends after 262144 others."""
        many = bf.container(bf.can() * 100000, 1)
        rare = [bf.container(bf.obj(200, b"", n)) for n in range(3)]
        path = self.write(bf.file([rare[0], rare[1], many, many, many, rare[2]]))
        with blfx.Reader(path, types=200) as log:
            self.assertEqual([b.rows for b in log.columns()], [2, 1])
            log.rewind()
            self.assertEqual([len(x) for x in iter(log.read, [])], [2, 1])
        path = self.write(bf.file([rare[0], bf.container(bf.can() * 20000, 1), rare[1]]))
        with blfx.Reader(path, types=200) as log:
            self.assertEqual([b.rows for b in log.columns()], [2])

    def test_keys(self):
        with blfx.Reader(self.log([bf.can()])) as log:
            batch = next(log.columns())
        for key in (blfx.Object, 1, blfx.ObjectType.CAN_MESSAGE, "CanMessage", int, None):
            self.assertNotIn(key, batch)
            with self.subTest(key=key), self.assertRaises(TypeError):
                batch[key]
        table = batch[blfx.CanMessage]
        self.assertIs(table, batch[blfx.CanMessage])
        self.assertIs(table["id"], table["id"])
        self.assertEqual(table.names[:3], ("header.signature", "header.header_size", "header.header_version"))
        self.assertEqual(table.names[-6:], ("channel", "flags", "dlc", "id", "data", "trailing"))
        for key in ("valid_data", "", "i", "idx", "header", b"id", 0, None, "\u00efd"):
            self.assertNotIn(key, table)
            with self.subTest(key=key), self.assertRaises(KeyError):
                table[key]
        self.assertEqual((repr(batch), repr(table)), ("<blfx.Batch, 1 objects, 1 tables, 0 others>",
                                                     "<blfx.Table CanMessage, 1 rows>"))
        self.assertEqual(repr(table["id"]), "<blfx.Column 'id' format 'I' len 1>")
        self.assertEqual(repr(table.payload), "<blfx.BlobColumn 'payload' len 1, 3 bytes, 0 rows without a value>")
        empty = batch[blfx.Most150Message]
        self.assertEqual((len(empty), bool(empty), empty.payload.to_list(), empty["header.flags"].to_list()),
                         (0, False, [], []))
        self.assertEqual(memoryview(empty["channel"]).shape, (0,))

    def test_final_and_not_made_by_hand(self):
        with blfx.Reader(self.log([bf.can()])) as log:
            columns = log.columns()
            batch = next(columns)
            table = batch[blfx.CanMessage]
            for thing in (columns, batch, table, table["id"], table.payload):
                cls = type(thing)
                with self.subTest(cls.__name__):
                    with self.assertRaises(TypeError):
                        cls()
                    with self.assertRaises(TypeError):
                        type("Sub", (cls,), {})
                    for how in (copy.copy, copy.deepcopy, pickle.dumps):
                        with self.assertRaises(TypeError):
                            how(thing)


class Damage(FileCase):
    def calls(self):
        """Reads the next objects as a list of times, in each of the three ways."""
        return {"next": lambda log: [next(log).timestamp_ns],
                "read": lambda log: [o.timestamp_ns for o in log.read()],
                "columns": lambda log: next(log.columns())[blfx.CanMessage].timestamp_ns.to_list()}

    def path(self):
        return self.write(bf.file([bf.container(bf.can(ns=0) + bf.can(ns=1)), damaged(), damaged(),
                                   bf.container(bf.can(ns=3) + bf.can(ns=4))]))

    def test_error_after_objects(self):
        path = self.path()
        for first in ("read", "columns"):
            for then, call in self.calls().items():
                for recover in (False, True):
                    with self.subTest(first=first, then=then, recover=recover), \
                            blfx.Reader(path, recover=recover) as log:
                        self.assertEqual(self.calls()[first](log), [0, 1])
                        offsets = []
                        for _ in range(2 if recover else 1):
                            with self.assertRaises(blfx.BlfError) as caught:
                                call(log)
                            self.assertIs(caught.exception.code, blfx.ErrorCode.CORRUPT_CONTAINER)
                            offsets.append(caught.exception.file_offset)
                        self.assertEqual(len(set(offsets)), len(offsets))
                        self.assertEqual(self.calls()["read"](log), [3, 4] if recover else [])
                        self.assertEqual(log.read(), [])

    def test_seek_raises_it_too(self):
        with blfx.Reader(self.path()) as log:
            self.assertEqual(len(log.read()), 2)
            with self.assertRaises(blfx.BlfError):
                log.rewind()
            log.rewind()
            self.assertEqual(len(log.read()), 2)

    def test_close_forgets_it(self):
        log = blfx.Reader(self.path())
        batch = next(log.columns())
        self.assertIsNone(log.close())
        self.assertEqual(batch.rows, 2)

    def test_truncated(self):
        whole = bf.file(bf.container(bf.stream([bf.can(ns=1), bf.can(ns=2)])))
        for cut in range(1, 90, 7):
            for recover in (False, True):
                with blfx.Reader(self.write(whole[:-cut]), recover=recover) as log:
                    wanted = [o.timestamp_ns if isinstance(o, blfx.Object) else str(o) for o in drain(log)]
                with blfx.Reader(self.write(whole[:-cut]), recover=recover) as log:
                    got, columns = [], log.columns()
                    while True:
                        try:
                            batch = next(columns, None)
                        except blfx.BlfError as error:
                            got.append(str(error))
                            continue
                        if batch is None:
                            break
                        got += batch[blfx.CanMessage].timestamp_ns.to_list()
                self.assertEqual(got, wanted, (cut, recover))


class Lifetime(FileCase):
    def test_a_column_needs_nothing_else(self):
        log = blfx.Reader(self.log([bf.can(can_id=n, data=bytes([n] * 5)) for n in range(200)]))
        columns = log.columns()
        batch = next(columns)
        table = batch[blfx.CanMessage]
        ids, payload = table["id"], table.payload
        view, blob = memoryview(ids), memoryview(payload.blob)
        log.rewind()
        list(columns)
        log.close()
        del log, columns, batch, table, ids
        gc.collect()
        noise = [bytes([255]) * 800 for _ in range(100)]
        self.assertEqual(view.tolist(), list(range(200)))
        self.assertEqual(payload.to_list()[199], bytes([199] * 5))
        self.assertEqual(bytes(blob[-5:]), bytes([199] * 5))
        del noise

    def test_a_table_after_its_batch(self):
        with blfx.Reader(self.log([bf.can(can_id=n) for n in range(50)] + [ethernet(b"abc")])) as log:
            batch = next(log.columns())
        table, frames = batch[blfx.CanMessage], batch[blfx.EthernetFrame]
        del batch
        gc.collect()
        self.assertEqual(table["id"].to_list(), list(range(50)))  # decoded only now
        self.assertEqual(frames["payload"].to_list(), [b"abc"])

    def test_after_close(self):
        log = blfx.Reader(self.log([bf.can()]))
        columns = log.columns()
        batch = next(columns)
        log.close()
        self.assertIn("closed", repr(columns))
        for call in (lambda: next(columns), log.columns, log.read):
            with self.assertRaises(ValueError):
                call()
        self.assertEqual(batch[blfx.CanMessage]["id"].to_list(), [0x123])

    def test_a_column_does_not_hold_the_batch(self):
        path = self.log([bf.can() + b""] + [bf.obj(200, bytes(1 << 20))])
        tracemalloc.start()
        try:
            with blfx.Reader(path) as log:
                ids = next(log.columns())[blfx.CanMessage]["id"]
            gc.collect()
            self.assertLess(tracemalloc.get_traced_memory()[0], 200000)
        finally:
            tracemalloc.stop()
        self.assertEqual(ids.to_list(), [0x123])

    def test_no_leak(self):
        path = self.write(bf.file([bf.container(bf.stream([bf.can(), bf.obj(1), bf.obj(200, b"x"), fd64(), bf.obj(
            118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 1, 1) + "abc".encode("utf-16-le"))] * 20)), damaged()]))

        def work():
            with blfx.Reader(path) as log:
                columns = log.columns()
                batch = next(columns)
                for table in batch:
                    facts = [table.index, table.type, table.timestamp_ns, table.anomalies, table.channel, table.id,
                             table.flags, table.length, table.payload]
                    for column in facts + [table[n] for n in table.names]:
                        repr(column), column and (column.to_list(), column.valid)
                        if isinstance(column, blfx.Column):
                            column.filled(1)
                        try:
                            memoryview(column)
                        except (BufferError, TypeError):
                            pass
                    "no" in table, repr(table), table.failed
                    try:
                        table["no"]
                    except KeyError:
                        pass
                batch.others, batch.others_index, repr(batch)
                try:
                    batch[int]
                except TypeError:
                    pass
                for call in (functools.partial(next, columns), lambda: log.columns(max_rows=0)):
                    try:
                        call()
                    except (blfx.BlfError, ValueError):
                        pass
                log.rewind()
                log.read(max_objects=30)

        classes = [blfx.Reader, blfx.ColumnReader, blfx.Batch, blfx.Table, blfx.Column, blfx.BlobColumn, blfx.Object,
                   blfx.CanMessage]
        work()
        gc.collect()
        before = [sys.getrefcount(c) for c in classes]
        tracemalloc.start()
        try:
            work()
            gc.collect()
            start = tracemalloc.get_traced_memory()[0]
            for _ in range(20):
                work()
            gc.collect()
            self.assertLess(tracemalloc.get_traced_memory()[0] - start, 3000)
        finally:
            tracemalloc.stop()
        self.assertEqual([sys.getrefcount(c) for c in classes], before)


class Reentry(FileCase):
    """Python code runs inside a call only while no object is in hand, so whatever it does loses none."""

    def long(self):
        """60000 objects not selected, then 3 that are, then as many again."""
        filler = bf.container(bf.can() * 30000, 1)
        return self.write(bf.file([filler, filler, bf.container(b"".join(bf.obj(200, b"", n) for n in range(3))),
                                   filler, bf.container(b"".join(bf.obj(200, b"", n) for n in range(3, 6)))]))

    def interrupted(self, call, handler=signal.default_int_handler):
        """call() with SIGINT pending: nothing in between lets the interpreter handle it."""
        import _thread

        old = signal.signal(signal.SIGINT, handler)
        calls = [functools.partial(_thread.interrupt_main), functools.partial(call)]
        try:
            return next(filter(None, map(functools.partial.__call__, calls)), None)
        finally:
            signal.signal(signal.SIGINT, old)

    def calls(self, log):
        return {"read": functools.partial(log.read, max_objects=2), "columns": log.columns(max_rows=2).__next__}

    def times(self, got):
        return [o.timestamp_ns for o in (got.others if isinstance(got, blfx.Batch) else got)]

    def test_interrupt_loses_nothing(self):
        path = self.long()
        for name in ("read", "columns"):
            with self.subTest(name), blfx.Reader(path, types=200) as log:
                call = self.calls(log)[name]
                with self.assertRaises(KeyboardInterrupt):
                    self.interrupted(call)
                self.assertLess(log.info.objects_read, 60000)
                self.assertEqual([self.times(call()) for _ in range(3)], [[0, 1], [2, 3], [4, 5]])

    def test_a_handler_may_read(self):
        path = self.long()
        for name in ("read", "columns"):
            for inner in ("read", "columns"):
                with self.subTest(name=name, inner=inner), blfx.Reader(path, types=200) as log:
                    seen = []
                    got = self.interrupted(self.calls(log)[name],
                                           lambda *_: seen.append(self.times(self.calls(log)[inner]())))
                    self.assertEqual((seen, self.times(got)), ([[0, 1]], [2, 3]))

    def test_a_handler_may_seek_and_close(self):
        path = self.long()
        for name in ("read", "columns"):
            with self.subTest(name), blfx.Reader(path, types=200) as log:
                got = self.interrupted(self.calls(log)[name], lambda *_: log.seek_time(4, exact=True))
                self.assertEqual(self.times(got), [4, 5])
                log.rewind()
                with self.assertRaises(ValueError):
                    self.interrupted(self.calls(log)[name], lambda *_: log.close())

    def test_a_handler_waits_while_objects_are_in_hand(self):
        many = bf.container(bf.can() * 100000, 1)
        path = self.write(bf.file([bf.container(bf.obj(200, b"", 0)), many, many, many, bf.container(bf.obj(200, b"", 1))]))
        for name in ("read", "columns"):
            with self.subTest(name), blfx.Reader(path, types=200) as log:
                got = self.interrupted(self.calls(log)[name], lambda *_: log.close())
                self.assertEqual(self.times(got), [0])
                self.assertTrue(log.closed)

    def test_threads(self):
        """Every object goes to one of the threads, once."""
        path = self.write(bf.file([bf.container(b"".join(bf.can(ns=n) for n in range(m, m + 500)))
                                   for m in range(0, 20000, 500)]))
        seen = []
        old = sys.getswitchinterval()
        sys.setswitchinterval(1e-6)
        try:
            with blfx.Reader(path) as log:
                def work(k):
                    ways = (lambda: [o.timestamp_ns for o in log.read(max_objects=7)],
                            lambda: [ns for b in [next(log.columns(max_rows=11), None)] if b
                                     for ns in b[blfx.CanMessage].timestamp_ns.to_list()],
                            lambda: [o.timestamp_ns for o in [next(log, None)] if o])
                    while True:
                        got = ways[k % 3]()
                        if not got:
                            return
                        seen.extend(got)

                threads = [threading.Thread(target=work, args=(k,)) for k in range(6)]
                for t in threads:
                    t.start()
                for t in threads:
                    t.join()
        finally:
            sys.setswitchinterval(old)
        self.assertEqual(sorted(seen), list(range(20000)))

    def test_threads_share_a_batch(self):
        with blfx.Reader(self.log([bf.can(can_id=n) for n in range(2000)])) as log:
            batch = next(log.columns())
        got = []
        threads = [threading.Thread(target=lambda: got.append(
            (batch[blfx.CanMessage]["id"].to_list(), batch[blfx.CanMessage].payload.to_list()))) for _ in range(8)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        self.assertEqual(got, [(list(range(2000)), [b"\x01\x02\x03"] * 2000)] * 8)

    def test_finalisers(self):
        """Collections at every allocation, whose finalisers use the Reader and the Batch. From Python 3.12 on none
        runs inside a call, so only older versions test much here."""
        path = self.log([bf.can(ns=n) if n % 2 else bf.obj(200, b"", n) for n in range(300)])
        old = gc.get_threshold()
        for threshold in range(1, 7):
            seen = []
            log = blfx.Reader(path)
            last = [None]

            def take(way):
                if way:
                    seen.extend(o.timestamp_ns for o in log.read(max_objects=2))
                    return
                batch = next(log.columns(max_rows=5), None)
                if batch is not None:
                    last[0] = batch
                    for table in batch:
                        seen.extend(table.timestamp_ns.to_list())
                    seen.extend(o.timestamp_ns for o in batch.others)

            class Caller:
                def __del__(self):
                    take(len(seen) % 2)
                    if last[0] is not None:
                        last[0].others, [t.names for t in last[0]]

            gc.collect()
            gc.set_threshold(threshold, 1000, 1000)
            try:
                for turn in range(400):
                    caller = Caller()
                    caller.me = caller
                    del caller
                    take(turn % 2)
            finally:
                gc.set_threshold(*old)
            gc.collect()
            log.close()
            self.assertEqual(sorted(seen), list(range(300)), threshold)

    def test_close_while_a_batch_is_iterated(self):
        with blfx.Reader(self.log([bf.can(), fd64(), ethernet(b"a")])) as log:
            names = []
            for table in next(log.columns()):
                log.close()
                names.append(table.name)
        self.assertEqual(names, ["CanMessage", "CanFdMessage64", "EthernetFrame"])


class NoMemory(MemoryCase):
    def test_no_object_is_lost(self):
        """Each allocation in turn fails, inside read() and columns() and while the batch is used."""
        make = (lambda n: bf.can(ns=n), lambda n: bf.obj(200, b"abc", n), lambda n: fd64(ns=n))
        parts = [bf.container(bf.stream([make[n % 3](n) for n in range(m, m + 10)])) for m in (0, 10)]
        path = self.write(bf.file([parts[0], damaged(), parts[1]]))
        for name in ("read", "columns"):
            short = failures = 0
            for n in range(400):
                with blfx.Reader(path, recover=True) as log:
                    call = log.read if name == "read" else functools.partial(next, log.columns(), None)
                    seen, errors = [], 0
                    try:
                        got = self.fail_at(n, call)
                    except MemoryError:
                        failures += 1
                        got = None
                    if got is not None:
                        short += self.count(got) < 10
                        seen += self.times(got)
                    done = got is not None and self.count(got) == 10
                    while True:
                        try:
                            rest = log.read(max_objects=3)
                        except blfx.BlfError:
                            errors += 1
                            continue
                        if not rest:
                            break
                        seen += [o.timestamp_ns for o in rest]
                    self.assertEqual((seen, errors), (list(range(20)), 1), (name, n))
                if done:
                    break
            else:
                self.fail("no end")
            self.assertGreater(failures, 0, name)
            self.assertGreater(short, 3, name)

    def count(self, got):
        return got.rows if isinstance(got, blfx.Batch) else len(got)

    def times(self, got):
        if isinstance(got, list):
            return [o.timestamp_ns for o in got]
        out = [None] * got.rows
        for table in got:
            for i, ns in zip(table.index.to_list(), table.timestamp_ns.to_list()):
                out[i] = ns
        for i, obj in zip(got.others_index.to_list(), got.others):
            out[i] = obj.timestamp_ns
        return out

    def test_a_kept_object_goes_first(self):
        """An object next() had no memory for, before and after a failed seek made it an Object of its own."""
        path = self.write(bf.file([bf.container(bf.can(ns=1, data=b"ab") + bf.obj(200, b"x", 2)), damaged()]))
        for first in (1, 2):
            for seek in (False, True):
                for name in ("read", "columns"):
                    with self.subTest(first=first, seek=seek, name=name), blfx.Reader(path) as log:
                        if first == 2:
                            next(log)
                        step = log.__next__
                        with self.assertRaises(MemoryError):
                            self.fail_at(0, step)
                        if seek:
                            with self.assertRaises(blfx.BlfError):
                                log.seek_time(100)
                        got = log.read() if name == "read" else next(log.columns())
                        times = self.times(got)
                        self.assertEqual((times[0], len(set(times))), (first, len(times)))
                        if name == "read" or first == 2:
                            obj = got[0] if name == "read" else got.others[0]
                            self.assertEqual(bytes(obj)[32:34], b"x" if first == 2 else b"\x01\x00")
                        else:
                            self.assertEqual(got[blfx.CanMessage].payload.to_list(), [b"ab"])

    def test_no_error_is_lost(self):
        path = self.write(bf.file([damaged(), bf.container(bf.can(ns=3))]))
        for name in ("read", "columns"):
            failures = 0
            for n in range(200):
                with blfx.Reader(path, recover=True) as log:
                    call = log.read if name == "read" else log.columns().__next__
                    try:
                        self.fail_at(n, call)
                    except blfx.BlfError:
                        break
                    except MemoryError as error:
                        failures += 1
                        if not isinstance(error.__context__, blfx.BlfError):
                            with self.assertRaises(blfx.BlfError):
                                call()
                    self.assertEqual([o.timestamp_ns for o in log.read()], [3])
            else:
                self.fail("no end")
            self.assertGreater(failures, 3)

    def test_every_allocation_of_the_columns(self):
        """A failed column can be asked for again, and gives the same."""
        self.hooks()
        text = bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 1, 1) + "abc".encode("utf-16-le"), 1)
        path = self.log([text, bf.obj(118, b"", 2), bf.obj(200, b"x", 3), bf.can(ns=4), bf.obj(57, bytes(160), 5)])

        def work(batch):
            out = [batch.others_index.to_list(), [bytes(o) for o in batch.others]]
            for table in batch:
                out.append((table.names, table.failed, table.index.to_list(), table.anomalies.to_list()))
                for name in ("trailing", "text", "header.timestamp_ns", "data", "channel",
                             "lin_timestamp_event.databyte_timestamps"):
                    if name in table:
                        column = table[name]
                        out.append((column.to_list(), column.valid.to_list(), repr(column)))
                        if isinstance(column, blfx.Column):
                            out.append(bytes(column.filled(7)))
            return out

        with blfx.Reader(path) as log:
            expected = work(next(log.columns()))
            failures = 0
            for n in range(3000):
                log.rewind()
                batch = next(log.columns())
                try:
                    got = self.fail_at(n, functools.partial(work, batch))
                except MemoryError:
                    failures += 1
                    self.assertEqual(work(batch), expected)
                    continue
                self.assertEqual(got, expected)
                break
            else:
                self.fail("no end")
        self.assertGreater(failures, 50)

    def test_a_bound_no_memory_can_meet(self):
        with blfx.Reader(self.log([bf.can(ns=n) for n in range(5)])) as log:
            self.assertEqual(next(log.columns(max_rows=2**62, max_bytes=2**62)).rows, 5)


if __name__ == "__main__":
    unittest.main()
