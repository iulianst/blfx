"""The objects: fields, bytes, flags, copies, lifetime. Expected values are worked by hand from docs/format-notes.md."""

import copy
import functools
import gc
import os
import pathlib
import pickle
import struct
import sys
import tempfile
import unittest

import blffile as bf

import blfx

CLASSES = [c for c in vars(blfx).values() if isinstance(c, type) and issubclass(c, blfx.Object) and c is not blfx.Object]


def read(*objects, **options):
    with tempfile.TemporaryDirectory() as directory:
        path = pathlib.Path(directory) / "t.log"
        path.write_bytes(bf.file(bf.container(bf.stream(objects))))
        with blfx.Reader(path, **options) as log:
            return list(log)


def fields(obj):
    d = obj.to_dict()
    return {k: v for k, v in d.items() if k not in ("type", "timestamp_ns", "anomalies")}


class Fields(unittest.TestCase):
    def test_can_message(self):
        raw = bf.obj(1, struct.pack("<HBBI8s", 2, 0x81, 3, 0x80000100, bytes(range(8))), 1234, client=7, object_version=9)
        (msg,) = read(raw)
        self.assertIs(type(msg), blfx.CanMessage)
        self.assertEqual(
            (msg.channel, msg.flags, msg.dlc, msg.id, msg.data, msg.trailing, msg.valid_data),
            (2, 0x81, 3, 0x80000100, bytes(range(8)), b"", b"\x00\x01\x02"))
        self.assertIs(msg.type, blfx.ObjectType.CAN_MESSAGE)
        self.assertIs(msg.anomalies, blfx.ObjectFlags(0))
        self.assertEqual((msg.timestamp_ns, msg.body, bytes(msg)), (1234, raw[32:], raw))
        self.assertEqual(
            tuple(msg.header), (0x4A424F4C, 32, 1, 48, 1, 2, 7, 0, 9, 1234, None, 1234))
        self.assertEqual(msg.header.client_index_or_static_size, 7)
        self.assertEqual(list(msg.to_dict().items()), [
            ("type", 1), ("timestamp_ns", 1234), ("anomalies", 0), ("channel", 2), ("flags", 0x81), ("dlc", 3),
            ("id", 0x80000100), ("data", bytes(range(8))), ("trailing", b"")])

    def test_timestamps(self):
        ten_us, over, short, v2 = read(
            bf.obj(1, bytes(16), 5, flags=1), bf.obj(1, bytes(16), 2**62, flags=1),
            struct.pack("<4sHHII", b"LOBJ", 16, 1, 16, 1), bf.obj(33, bytes(32), 8, version=2))
        self.assertEqual([o.timestamp_ns for o in (ten_us, over, short, v2)], [50000, None, None, 8])
        self.assertEqual((over.header.timestamp, v2.header.original_timestamp), (2**62, 0))

    def test_absent_members(self):
        (msg,) = read(bf.obj(1, struct.pack("<HBB", 4, 0, 8)))
        self.assertEqual((msg.channel, msg.dlc, msg.id, msg.data, msg.valid_data), (4, 8, None, None, b""))

    def test_double_and_nested(self):
        gps, lin = read(
            bf.obj(46, struct.pack("<IHHddddd", 1, 2, 3, 48.5, -9.25, 520.0, 13.75, 359.0)),
            bf.obj(57, struct.pack("<QIHHQQHHBBBB9Q8sH", 11, 19200, 5, 0, 12, 13, 14, 15, 16, 17, 8, 1, *range(9),
                                   b"abcdefgh", 0xBEEF)))
        self.assertEqual((gps.latitude, gps.longitude, gps.channel), (48.5, -9.25, 2))
        event = lin.lin_timestamp_event
        self.assertEqual(event.databyte_timestamps, tuple(range(9)))
        self.assertEqual(event.lin_msg_descr_event.lin_synch_field_event.lin_bus_event.event_baudrate, 19200)
        self.assertEqual((lin.channel, lin.data, lin.crc, lin.simulated), (5, b"abcdefgh", 0xBEEF, None))
        self.assertEqual(lin.to_dict()["channel"], 5)

    def test_every_lin_class_has_a_channel(self):
        for cls in CLASSES:
            if cls.__name__.startswith("Lin"):
                with self.subTest(cls.__name__):
                    self.assertIn("channel", vars(cls))

    def test_variable_parts(self):
        variable, text = read(
            bf.obj(72, struct.pack("<IIIIII8x", 1, 0, 1, 2, 4, 8) + b"name" + struct.pack("<d", 2.5)),
            bf.obj(65, struct.pack("<IIII", 1, 0x01020304, 2, 0) + b"hi" + b"tail!"))
        self.assertEqual((variable.name, variable.data, variable.reserved, variable.element_count),
                         (b"name", struct.pack("<d", 2.5), (1, 2), 1))
        self.assertEqual((text.text, text.trailing, text.db_channel_version, text.db_channel_number, text.db_bus_type,
                          text.db_channel_is_can_fd), (b"hi", b"tail!", 4, 3, 2, True))
        self.assertNotIn("db_bus_type", text.to_dict())

    def test_wide_text(self):
        for encoding in ("utf-16-le", "utf-32-le"):
            texts = "caf\u00e9", "\u6e2c", "a\0b"
            (step,) = read(bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, *map(len, texts)) +
                                  "".join(texts).encode(encoding)))
            self.assertEqual((step.executing_object_name, step.name, step.text), texts)
        (lone,) = read(bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 0, 0) + b"\x00\xd8"))
        self.assertEqual(lone.executing_object_name, "\ufffd")

    def test_unknown_types(self):
        for number in (0, 100, 115, 200, 300, 2**32 - 1):
            raw = bf.obj(number, b"\x01\x02\x03", 9)
            (obj,) = read(raw)
            with self.subTest(number):
                self.assertIs(type(obj), blfx.Object)
                self.assertEqual((obj.type, obj.timestamp_ns, obj.body, bytes(obj)), (number, 9, b"\x01\x02\x03", raw))
                self.assertEqual(obj.to_dict(), {"type": number, "timestamp_ns": 9, "anomalies": 0,
                                                 "body": b"\x01\x02\x03"})
                self.assertIsNone(obj.channel)
                self.assertIs(type(obj.type), blfx.ObjectType if number in (100, 115) else int)

    def test_every_class(self):
        """Any size of any type: no crash, and its fields read the same one by one, in to_dict() and twice."""
        noise = bytes((i * 89 + 7) % 256 for i in range(1200))
        seen = set()
        for number in range(256):
            for size in (0, 1, 7, 16, 40, 41, 160, 1200):
                for filler in (bytes(1200), noise):
                    (obj,) = read(bf.obj(number, filler[:size], 1), recover=True)[:1] or (None,)
                    if obj is None:
                        continue
                    seen.add(type(obj))
                    names = [n for n, v in vars(type(obj)).items() if hasattr(v, "__get__") and not n.startswith("_")]
                    repr(obj)
                    try:
                        all_fields = fields(obj)
                    except blfx.BlfError as error:
                        self.assertIs(error.code, blfx.ErrorCode.CORRUPT_OBJECT)
                        self.assertIsNone(error.file_offset)
                        self.assertTrue(obj.anomalies & blfx.ObjectFlags.TYPED_DECODE_FAILED)
                        self.assertEqual(obj.body, filler[:size])
                        with self.assertRaises(blfx.BlfError):
                            getattr(obj, names[0])
                        continue
                    if type(obj) is not blfx.Object:
                        self.assertLessEqual(set(all_fields), set(names))
                        self.assertFalse(obj.anomalies & blfx.ObjectFlags.TYPED_DECODE_FAILED)
                    for name, value in all_fields.items():
                        self.assertEqual(repr(getattr(obj, name)), repr(value))
        self.assertEqual(seen, set(CLASSES) | {blfx.Object})

    def test_flags_do_not_depend_on_the_order(self):
        raw = bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 9, 9, 9) + b"x")
        first, second = read(raw, raw)
        before = first.anomalies
        with self.assertRaises(blfx.BlfError):
            second.name
        self.assertEqual(before, second.anomalies)
        self.assertTrue(before & blfx.ObjectFlags.TYPED_DECODE_FAILED)

    def test_framing_and_decode_flags_together(self):
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "t.log"
            can = bf.obj(1, struct.pack("<HBBI8s", 1, 0, 9, 1, b""))
            path.write_bytes(bf.file(bf.container(can + bytes(2) + can)))
            with blfx.Reader(path) as log:
                msg = next(log)
        self.assertEqual(msg.anomalies,
                         blfx.ObjectFlags.PADDING_ANOMALY | blfx.ObjectFlags.EXCEEDS_DOCUMENTED_MAX)


class Bytes(unittest.TestCase):
    def test_views_pin_the_object(self):
        raw = bf.can(ns=3)
        (msg,) = read(raw)
        view = memoryview(msg)
        self.assertTrue(view.readonly)
        with self.assertRaises(TypeError):
            view[0] = 1
        with self.assertRaises(TypeError):
            struct.pack_into("<I", msg, 0, 1)
        del msg
        gc.collect()
        read(*[bf.can()] * 50)
        self.assertEqual((view.nbytes, bytes(view)), (48, raw))

    def test_values_outlive_the_object(self):
        (msg,) = read(bf.can(data=b"01234567"))
        data, header = msg.data, msg.header
        del msg
        gc.collect()
        self.assertEqual((data, header.object_type_raw), (b"01234567", 1))


class Classes(unittest.TestCase):
    def test_not_made_or_copied(self):
        (msg,) = read(bf.can())
        for make in (blfx.Object, lambda: blfx.Object.__new__(blfx.Object), lambda: object.__new__(blfx.Object),
                     lambda: object.__new__(blfx.CanMessage)):
            with self.assertRaises(TypeError):
                make()
        with self.assertRaises(TypeError):
            type("Sub", (blfx.Object,), {})()
        with self.assertRaises(TypeError):
            type("Sub", (blfx.CanMessage,), {})
        for how in (copy.copy, copy.deepcopy, *(functools.partial(pickle.dumps, protocol=n) for n in range(6))):
            with self.assertRaises(TypeError):
                how(msg)
        with self.assertRaises(AttributeError):
            msg.id = 3
        with self.assertRaises(AttributeError):
            msg.other = 3

    def test_identity(self):
        a, b = read(bf.can(), bf.can())
        self.assertNotEqual(a, b)
        self.assertEqual(len({a, b, a}), 2)

    def test_assigned_class(self):
        """A field's getter trusts the object's class to say which struct it holds. Python 3.9 lets __class__ of
        such classes be assigned, but never between two whose structs differ."""
        objects = {type(o): o for o in read(*(bf.obj(n, bytes(400)) for n in range(256)))}
        self.assertEqual(set(objects), set(CLASSES) | {blfx.Object})
        for own, obj in objects.items():
            for other in objects:
                if other is not own:
                    with self.assertRaises(TypeError):
                        obj.__class__ = other
        obj = objects[blfx.Object]
        try:
            obj.__class__ = type("Sub", (blfx.Object,), {"__slots__": ()})
        except TypeError:
            return
        with self.assertRaises(TypeError):
            obj.type
        self.assertEqual(len(bytes(obj)), 432)

    def test_field_of_another_class(self):
        (msg,) = read(bf.can())
        with self.assertRaises(TypeError):
            blfx.CanErrorFrame.length.__get__(msg)

    def test_repr(self):
        msg, opaque, damaged, long_text = read(
            bf.can(ns=7), bf.obj(200, b"ab"),
            bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 9, 9, 9)),
            bf.obj(65, struct.pack("<IIII", 0, 0, 100, 0) + bytes(100)))
        self.assertEqual(repr(msg), "<blfx.CanMessage timestamp_ns=7 channel=1 flags=0 dlc=3 id=291 "
                                    "data=b'\\x01\\x02\\x03\\x00\\x00\\x00\\x00\\x00'>")
        self.assertEqual(repr(opaque), "<blfx.Object timestamp_ns=0 type=200 body=b'ab'>")
        self.assertIn("do not decode", repr(damaged))
        self.assertIn("text=<100 bytes>", repr(long_text))

    def test_enums(self):
        self.assertEqual(blfx.ObjectType.CAN_MESSAGE, 1)
        self.assertEqual(blfx.ObjectType.CAN_MESSAGE.__class__.__module__, "blfx")
        for number in range(256):
            (obj,) = read(bf.obj(number, bytes(4)), recover=True) or (None,)
            if obj is not None and number in list(blfx.ObjectType):
                self.assertIs(obj.type, blfx.ObjectType(number))


class References(unittest.TestCase):
    def test_nothing_is_leaked(self):
        """Every type and every kind of call, many times: memory does not grow."""
        import tracemalloc

        objects = [bf.obj(n, bytes(300), 1) for n in range(256)] + [bf.obj(n, b"\xff" * 61, 1) for n in range(256)]
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        path = pathlib.Path(directory.name) / "t.log"
        attributes = bf.container(bf.stream([bf.comment_attribute("a", "b")]))
        path.write_bytes(bf.file(bf.container(bf.stream(objects)), [bf.container(bf.index()), attributes]))
        bad = pathlib.Path(directory.name) / "bad.log"
        bad.write_bytes(path.read_bytes()[:3000])

        def work():
            with blfx.Reader(path, recover=True, channels=[0, 0xFFFF], types=list(range(256))) as log:
                log.info, log.tail, repr(log)
                log.seek_time(1)
                while True:
                    try:
                        obj = next(log, None)
                    except blfx.BlfError:
                        continue
                    if obj is None:
                        break
                    obj.header, repr(obj), memoryview(obj)
                    for name in dir(obj):
                        try:
                            getattr(obj, name)
                        except blfx.BlfError:
                            pass
                    try:
                        obj.to_dict()
                    except blfx.BlfError:
                        pass
            for call in (lambda: list(blfx.Reader(bad)), lambda: blfx.Reader(path / "x"), lambda: next(log),
                         lambda: blfx.Reader(path, types=[1, "x"]), blfx.Object):
                try:
                    call()
                except (blfx.BlfError, TypeError, ValueError):
                    pass

        def files():
            return len(os.listdir("/proc/self/fd")) if os.path.isdir("/proc/self/fd") else 0

        def many():
            for _ in range(100):
                with blfx.Reader(path, recover=True) as log:
                    while True:
                        try:
                            if next(log, None) is None:
                                break
                        except blfx.BlfError:
                            pass
                try:
                    blfx.Reader(bad / "x")
                except blfx.BlfError:
                    pass

        references = [blfx.Object, *CLASSES, blfx.Reader, blfx.BlfError, blfx.ObjectType.CAN_MESSAGE,
                      blfx.ObjectHeader, None, True]
        for _ in range(3):
            work()
        gc.collect()
        open_files = files()
        counts = [sys.getrefcount(r) for r in references]
        tracemalloc.start()
        self.addCleanup(tracemalloc.stop)
        work()
        gc.collect()
        before = tracemalloc.get_traced_memory()[0]
        for _ in range(10):
            work()
        gc.collect()
        grown = tracemalloc.get_traced_memory()[0] - before
        many()
        self.assertEqual(files(), open_files)
        self.assertLess(grown, 5000)
        for name, old, new in zip(references, counts, [sys.getrefcount(r) for r in references]):
            self.assertLess(abs(new - old), 60, name)  # each is used at least 100 times above

    def test_a_second_module_instance(self):
        """The state is the module's: a second copy works on its own and goes away whole."""
        import importlib.util
        import weakref

        spec = importlib.util.find_spec("blfx._blfx")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        self.assertIsNot(module.Object, blfx.Object)
        with self.assertRaises(TypeError):
            module.Reader("x", types=blfx.CanMessage)
        gone = weakref.ref(module.CanMessage)
        del module
        gc.collect()
        self.assertIsNone(gone())
        self.assertEqual(read(bf.can())[0].channel, 1)


if __name__ == "__main__":
    unittest.main()
