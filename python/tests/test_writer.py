"""Writing: new objects, changed copies, the Writer and its file. Expected bytes are worked by hand from
docs/format-notes.md."""

import array
import datetime
import decimal
import errno
import fractions
import gc
import math
import os
import struct
import subprocess
import sys
import unittest
import warnings

import blffile as bf
import blfx
from test_objects import CLASSES, fields, read
from test_reader import FileCase, MemoryCase, drain

KINDS = {blfx.EnvironmentVariable: (6, 7, 8, 9), blfx.EthernetFrameEx: (120, 121), blfx.EthernetErrorEx: (122, 123)}


def make(cls, **members):
    """An object of the class; its first type where it has several."""
    if cls in KINDS:
        members.setdefault("type", KINDS[cls][0])
    return cls(**members)


def value_for(old, n):
    """A value of old's kind that is not what a new object has; None where a new object takes no other."""
    if isinstance(old, float):
        return n + 0.5
    if isinstance(old, bool):
        return True
    if isinstance(old, int):
        return n % 100 + 1
    if isinstance(old, str):
        return "t\u00e9xt \U0001f600 %d" % n
    if isinstance(old, bytes):
        return bytes((n + i) % 255 + 1 for i in range(len(old) or n % 5 + 1))
    if hasattr(old, "n_fields"):
        return type(old)(value_for(v, n + i) for i, v in enumerate(old))
    return tuple(value_for(v, n + i) for i, v in enumerate(old))


def lengths(obj):
    """The members the encoder computes from the object's variable parts."""
    names = {k for k, v in fields(obj).items() if isinstance(v, int) and k.endswith(("_length", "_len"))}
    names -= {"frame_length", "error_text_length"}
    if isinstance(obj, (blfx.CanFdMessage64, blfx.CanFdErrorFrame64)):
        names |= {"valid_data_bytes", "ext_data_offset"}
    if isinstance(obj, (blfx.WlanFrame, blfx.EthernetFrameEx, blfx.EthernetErrorEx)):
        names |= {"frame_length", "struct_length"}
    if isinstance(obj, (blfx.MostAllocTab, blfx.Most150AllocTab)):
        names |= {"length"}
    if isinstance(obj, (blfx.MostReg, blfx.LinLongDomSignalEvent2)):
        names -= {"reg_data_len"}
    return names


class Making(unittest.TestCase):
    def test_can_message(self):
        msg = blfx.CanMessage(timestamp_ns=5, channel=1, id=0x123, data=b"\1\2\3")
        self.assertIs(type(msg), blfx.CanMessage)
        self.assertEqual(bytes(msg), bf.can(ns=5))
        self.assertEqual((msg.dlc, msg.valid_data, msg.anomalies), (3, b"\1\2\3", 0))

    def test_can_fd(self):
        msg = blfx.CanFdMessage64(channel=1, id=0x55, flags=0x3000, data=bytes(range(12)))
        self.assertEqual((msg.dlc, msg.valid_data_bytes, msg.data), (9, 12, bytes(range(12))))
        msg = blfx.CanFdMessage64(data=bytes(64), ext_frame_data={"btr_ext_data": 7})
        self.assertEqual((msg.dlc, msg.ext_frame_data), (15, (0, 7)))
        self.assertIsNone(blfx.CanFdMessage64(data=bytes(64)).ext_frame_data)

    def test_every_class_empty_and_full(self):
        """Every class makes an object of nothing, and one with every member given; both come back from a file."""
        self.assertGreater(len(CLASSES), 80)
        for cls in CLASSES:
            for type_ in KINDS.get(cls, (None,)):
                with self.subTest(cls.__name__, type=type_):
                    kind = {} if type_ is None else {"type": type_}
                    empty = cls(**kind)
                    self.assertIs(type(empty), cls)
                    if type_ is not None:
                        self.assertEqual(empty.type, type_)
                    self.assertEqual((empty.timestamp_ns, empty.header.flags), (0, 2))
                    self.assertFalse(empty.anomalies & ~blfx.ObjectFlags.EXCEEDS_DOCUMENTED_MAX, empty.anomalies)
                    left_out = {"trailing", "data_gap", *lengths(empty)}
                    given = {k: value_for(v, n) for n, (k, v) in enumerate(fields(empty).items(), 1)
                             if k not in left_out and v is not None}
                    if "dlc" in given and "data" in given:
                        given["dlc"] = 8
                    if any(k.startswith("lin_") for k in given):
                        given.pop("channel", None)  # the event holds it
                    full = cls(timestamp_ns=77, **kind, **given)
                    for name, value in given.items():
                        self.assertEqual(getattr(full, name), value, name)
                    absent = [k for k, v in fields(full).items() if v is None]
                    self.assertEqual(absent, ["data_gap", "ext_frame_data"]
                                     if cls in (blfx.CanFdMessage64, blfx.CanFdErrorFrame64) else [])
                    back = read(bytes(empty), bytes(full))
                    self.assertEqual([bytes(o) for o in back], [bytes(empty), bytes(full)])
                    self.assertEqual([fields(o) for o in back], [fields(empty), fields(full)])
                    # What a class gave, it takes: the same members make the same bytes.
                    members = {k: v for k, v in fields(full).items() if v is not None}
                    self.assertEqual(bytes(cls(timestamp_ns=77, **kind, **members)), bytes(full))

    def test_struct_defaults_stay(self):
        self.assertEqual(blfx.EthernetRxError().struct_length, 18)
        self.assertEqual(blfx.LinMessage2(header={"flags": 1}).header.object_version,
                         blfx.LinMessage2().header.object_version)
        self.assertEqual(blfx.LinSchedulerModeChange(header={"client_index_or_static_size": 1}, old_slot=1).old_slot, 1)

    def test_members_a_version_lacks(self):
        old = blfx.LinSchedulerModeChange(header={"object_version": 0})
        self.assertIsNone(old.old_slot)
        with self.assertRaisesRegex(ValueError, "old_slot"):
            blfx.LinSchedulerModeChange(header={"object_version": 0}, old_slot=1)

    def test_types_of_a_shared_class(self):
        for cls, types in KINDS.items():
            with self.assertRaisesRegex(TypeError, "needs type"):
                cls()
            with self.assertRaises(ValueError):
                cls(type=1)
        self.assertEqual(blfx.CanMessage(type=blfx.ObjectType.CAN_MESSAGE).type, 1)
        with self.assertRaises(ValueError):
            blfx.CanMessage(type=86)

    def test_counts_follow_the_data(self):
        m = blfx.CanMessage
        self.assertEqual(m(data=bytes(8)).dlc, 8)
        self.assertEqual((m(data=bytes(8), dlc=3).dlc, m(dlc=8, flags=0x80).dlc, m(data=b"").dlc), (3, 8, 0))
        self.assertEqual(m(dlc=2, data=b"ab").data, b"ab" + bytes(6))
        for bad in ({"dlc": 1, "data": b"ab"}, {"dlc": 3, "data": b"ab"}, {"dlc": 9, "data": b"ab"},
                    {"data": bytes(9)}, {"dlc": 9, "data": bytes(9)}):
            with self.assertRaises(ValueError, msg=bad):
                m(**bad)
        fd = blfx.CanFdMessage64
        self.assertEqual([fd(data=bytes(n)).dlc for n in (0, 8, 12, 16, 20, 24, 32, 48, 64)], [0, *range(8, 16)])
        self.assertEqual((fd(data=bytes(9), dlc=9).valid_data_bytes, fd(dlc=13).dlc), (9, 13))
        self.assertEqual(fd(data=bytes(9), dlc=9).replace(data=b"a" * 9).dlc, 9)
        self.assertEqual(fd(dlc=8, data=bytes(8)).replace(data=b"").dlc, 0)
        for bad in ({"data": bytes(9)}, {"data": bytes(65)}, {"data": bytes(9), "dlc": 8}, {"data": b"a", "dlc": 16},
                    {"data": bytes(64), "valid_data_bytes": 8}, {"valid_data_bytes": 8}, {"data": bytes(65), "dlc": 15}):
            with self.assertRaises(ValueError, msg=bad):
                fd(**bad)
        for cls in (blfx.CanXlChannelFrame, blfx.CanXlChannelErrorFrame):
            with self.assertRaisesRegex(TypeError, "dlc"):
                cls(data=b"abc")
            xl = cls(data=b"abc", dlc=2)
            self.assertEqual((xl.data_length, cls(data=b"").data, xl.replace(data=b"xyz").dlc), (3, b"", 2))
            for data in (b"xy", b""):
                with self.assertRaises(TypeError):
                    xl.replace(data=data)
        flexray = blfx.FlexrayVfrReceiveMsg
        msg = flexray(data_bytes=b"abc")
        self.assertEqual((msg.data_count, msg.byte_count, msg.data_bytes[:4]), (3, 3, b"abc\0"))
        self.assertEqual(flexray(data_bytes=b"abc", byte_count=254).data_count, 3)
        with self.assertRaises(ValueError):
            flexray(data_bytes=b"abc", data_count=4)
        self.assertEqual(blfx.FlexrayVfrStartCycle(data_bytes=b"abc").nm_size, 3)
        with self.assertRaises(ValueError):  # its length has no documented unit
            blfx.FlexrayV6Message(data_bytes=b"abc")
        self.assertEqual(blfx.LinMessage(data=b"abc").dlc, 3)
        self.assertEqual(blfx.LinCrcError(data=b"abc").dlc, 3)
        self.assertEqual(blfx.CanMessage2(data=b"abc").dlc, 3)
        self.assertEqual(blfx.CanErrorFrameExt(data=b"abc").dlc, 3)
        self.assertEqual(blfx.MostReg(reg_data=b"abc").reg_data_len, 3)
        for cls in (blfx.LinShortOrSlowResponse, blfx.LinShortOrSlowResponse2):
            self.assertEqual(cls(resp_bytes=b"abc").number_or_resp_bytes, 3)
        for cls in (blfx.LinMessage2, blfx.LinCrcError2, blfx.LinReceiveError2):
            def dlc(msg):
                return msg.lin_timestamp_event.lin_msg_descr_event.dlc

            self.assertEqual(dlc(cls(data=b"abc")), 3)
            event = {"lin_msg_descr_event": {"dlc": 2}}
            self.assertEqual(dlc(cls(data=bytes(8), lin_timestamp_event=event)), 2)
            with self.assertRaises(ValueError):
                cls(data=b"abc", lin_timestamp_event=event)

    def test_lengths_of_variable_parts(self):
        text = blfx.AppText(text=b"abc")
        self.assertEqual((text.text_length, text.text), (3, b"abc"))
        self.assertEqual(blfx.AppText(text=b"abc", text_length=3).text, b"abc")
        for bad in (2, 4):
            with self.assertRaisesRegex(ValueError, "text_length would be 3 in the object, not %d" % bad):
                blfx.AppText(text=b"abc", text_length=bad)
        with self.assertRaises(ValueError):  # a 2-byte length
            blfx.EthernetFrame(payload=bytes(65536))
        self.assertEqual(blfx.EthernetFrame(payload=bytes(65535)).payload_length, 65535)

    def test_wide_text(self):
        obj = blfx.TestStructure(text="a\U0001f600\0b", name="")
        self.assertEqual((obj.text, obj.text_length, obj.name, obj.executing_object_name), ("a\U0001f600\0b", 5, "", ""))
        with self.assertRaises(UnicodeEncodeError):
            blfx.TestStructure(text="\ud800")
        with self.assertRaises(TypeError):
            blfx.TestStructure(text=b"a")

    def test_nested(self):
        make = blfx.CanSettingsChanged
        for value in (blfx.CanFdExtFrameData((1, 2)), (1, 2), [1, 2], {"btr_ext_arb": 1, "btr_ext_data": 2}):
            self.assertEqual(make(bit_timings=value).bit_timings, (1, 2))
        self.assertEqual(make(bit_timings={"btr_ext_data": 2}).bit_timings, (0, 2))
        for error, value in ((ValueError, (1,)), (ValueError, (1, 2, 3)), (TypeError, 1), (TypeError, {"x": 1 << 20000}),
                             (TypeError, {"btr_ext_arb": 1, 2: 2}), (TypeError, "ab"), (OverflowError, (1, 2**32)),
                             (TypeError, (1, None))):
            with self.assertRaises(error, msg=value):
                make(bit_timings=value)
        with self.assertRaisesRegex(OverflowError, r"bit_timings\.btr_ext_data must be 0 to 4294967295, not -1"):
            make(bit_timings={"btr_ext_data": -1})

    def test_channel_of_a_lin_event(self):
        lifted = [c for c in CLASSES if "channel" in vars(c) and "channel" not in str(vars(c)["channel"].__doc__)
                  and any(n.startswith("lin_") for n in vars(c))]
        self.assertGreater(len(lifted), 8)
        for cls in lifted:
            self.assertEqual(cls(channel=9).channel, 9)
            self.assertEqual(cls(channel=9).replace(channel=2).channel, 2)
        with self.assertRaisesRegex(ValueError, "event"):
            blfx.LinMessage2(lin_timestamp_event=None, channel=4)
        for size in (1, 2):
            reserved = {"reserved": bytes(size)}
            if size == 2:
                blfx.LinSpikeEvent2(lin_bus_event=reserved)
            else:
                with self.assertRaisesRegex(ValueError, "reserved"):
                    blfx.LinSpikeEvent2(lin_bus_event=reserved)
        event = {"lin_msg_descr_event": {"lin_synch_field_event": {"lin_bus_event": {"channel": 4}}}}
        self.assertEqual(blfx.LinMessage2(lin_timestamp_event=event).channel, 4)
        with self.assertRaises(ValueError):
            blfx.LinMessage2(channel=5, lin_timestamp_event=event)
        self.assertEqual(blfx.LinMessage2(channel=4, lin_timestamp_event=event).channel, 4)
        self.assertEqual(blfx.LinMessage2(channel=4, lin_timestamp_event={"databyte_timestamps": (1,) * 9}).channel, 4)
        with self.assertRaises(OverflowError):
            blfx.LinMessage2(channel=65536)

    def test_header(self):
        header = {"flags": 1, "timestamp": 5, "client_index_or_static_size": 7, "object_version": 9}
        obj = blfx.CanMessage(header=header)
        self.assertEqual((obj.timestamp_ns, *obj.header[5:10]), (50000, 1, 7, 0, 9, 5))
        self.assertEqual(bytes(blfx.CanMessage(header=obj.header)), bytes(obj))
        self.assertEqual(blfx.CanMessage(header={"flags": 1}, timestamp_ns=20000).header.timestamp, 2)
        self.assertEqual(blfx.MostPkt2(header={"timestamp_status": 1, "original_timestamp": 5}).header.original_timestamp, 5)
        for bad in ({"object_size": 47}, {"object_type_raw": 2}, {"signature": 0}, {"header_version": 2},
                    {"timestamp_status": 1}, {"original_timestamp": 1}, {"timestamp_ns": 5}):
            with self.assertRaises(ValueError, msg=bad):
                blfx.CanMessage(header=bad)
        for ns in (1, 20000):  # another time than the header's, or one its unit cannot hold
            with self.assertRaisesRegex(ValueError, "header"):
                blfx.CanMessage(header=header, timestamp_ns=ns)
        with self.assertRaisesRegex(ValueError, "header.flags"):
            blfx.CanMessage(header={"flags": 1}, timestamp_ns=1)
        self.assertEqual(blfx.CanMessage(header=header, timestamp_ns=50000).header.timestamp, 5)

    def test_absent_members(self):
        short = blfx.CanMessage(channel=3, id=None, data=None)
        self.assertEqual((short.dlc, short.id, short.data, len(short.body)), (0, None, None, 4))
        with self.assertRaisesRegex(ValueError, "flags would be 0"):
            blfx.CanMessage(flags=None)
        with self.assertRaises(TypeError):
            blfx.AppText(trailing=None)

    def test_refused_values(self):
        class Index:
            def __init__(self, value):
                self.value = value

            def __index__(self):
                return self.value

        self.assertEqual(blfx.CanMessage(id=Index(5)).id, 5)
        self.assertEqual(blfx.CanMessage(id=2**32 - 1).id, 2**32 - 1)
        for error, members in (
                (TypeError, {"id": True}), (TypeError, {"id": 1.0}), (TypeError, {"id": "1"}), (TypeError, {"id": b"1"}),
                (OverflowError, {"id": -1}), (OverflowError, {"id": 2**32}), (OverflowError, {"id": 2**64}),
                (OverflowError, {"id": 1 << 20000}), (OverflowError, {"timestamp_ns": -1 << 20000}),
                (OverflowError, {"dlc": 256}), (TypeError, {"idd": 1}), (TypeError, {"valid_data": b""}),
                (TypeError, {"anomalies": 0}), (TypeError, {"body": b""}), (TypeError, {"data": "abc"}),
                (TypeError, {"data": [1, 2]}), (TypeError, {"data": 5}), (OverflowError, {"timestamp_ns": -1}),
                (OverflowError, {"timestamp_ns": 2**63}), (TypeError, {"timestamp_ns": None}),
                (TypeError, {"timestamp_ns": 1.5}), (TypeError, {"type": "CanMessage"}), (TypeError, {"id": Index("x")})):
            with self.assertRaises(error, msg=members):
                blfx.CanMessage(**members)
        with self.assertRaises(TypeError):
            blfx.CanMessage(1)
        with self.assertRaises(TypeError):
            blfx.CanMessage.__new__(blfx.CanMessage, **{"idd": 1})
        self.assertEqual(blfx.CanMessage(timestamp_ns=2**63 - 1).timestamp_ns, 2**63 - 1)
        gps = blfx.GpsEvent
        self.assertEqual((gps(speed=3).speed, gps(speed=-0.5).speed), (3.0, -0.5))
        self.assertEqual((gps(speed=fractions.Fraction(1, 2)).speed, gps(speed=decimal.Decimal("-0.25")).speed),
                         (0.5, -0.25))
        for bad in (2**53 + 1, fractions.Fraction(1, 3), decimal.Decimal("0.1")):
            with self.assertRaisesRegex(ValueError, "exactly"):
                gps(speed=bad)
        self.assertTrue(math.isnan(gps(speed=float("nan")).speed))
        for bad in (True, "1", b"1"):
            with self.assertRaises(TypeError):
                gps(speed=bad)
        with self.assertRaises(OverflowError):
            gps(speed=10**400)
        with self.assertRaises(ValueError):
            blfx.EthernetFrame(source_address=bytes(5))
        with self.assertRaises(ValueError):
            blfx.EthernetFrame(source_address=bytes(7))
        with self.assertRaises(ValueError):
            blfx.FlexrayVfrStatus(data=(1, 2, 3))
        with self.assertRaises(OverflowError):
            blfx.WlanFrame(signal_strength=32768)
        self.assertEqual(blfx.WlanFrame(signal_strength=-32768).signal_strength, -32768)

    def test_buffers(self):
        for value in (bytearray(b"abcd"), memoryview(b"abcd"), array.array("B", b"abcd"), memoryview(b"a b c d ")[::2]):
            self.assertEqual(blfx.AppText(text=value).text, b"abcd")
        source = bytearray(b"abcd")
        obj = blfx.AppText(text=source)
        source[:] = b"xxxx"
        self.assertEqual(obj.text, b"abcd")

    def test_text_of_fixed_size(self):
        obj = blfx.A429ErrorEvent(error_text=b"abc")
        self.assertEqual((obj.error_text, obj.error_text_view), (b"abc" + bytes(509), b"abc"))
        with self.assertRaises(ValueError):
            blfx.A429ErrorEvent(error_text=bytes(513))

    @unittest.skipIf(sys.version_info < (3, 10), "3.9 drops the signature of such a class")
    def test_signature_and_doc(self):
        import inspect

        names = [p.name for p in inspect.signature(blfx.CanMessage).parameters.values()]
        self.assertEqual(names, ["timestamp_ns", "header", "channel", "flags", "dlc", "id", "data", "trailing"])
        self.assertIn("type", inspect.signature(blfx.EthernetFrameEx).parameters)
        for cls in CLASSES:
            inspect.signature(cls)

    def test_python_code_in_an_argument(self):
        """A conversion may run any code: it cannot take away what the call uses."""
        members = {}

        class Clears:
            def __index__(self):
                members.clear()
                gc.collect()
                return 3

        members.update(id=Clears(), data=bytes(bytearray(b"abc")), channel=int("70000") - 1 - 4464)
        self.assertEqual(blfx.CanMessage.__new__(blfx.CanMessage, **members).data[:3], b"abc")
        values = [Clears(), 2]

        class Shrinks:
            def __index__(self):
                del values[:]
                gc.collect()
                return 1

        values[0] = Shrinks()
        self.assertEqual(blfx.CanSettingsChanged(bit_timings=values).bit_timings, (1, 2))


class FromBytes(unittest.TestCase):
    def test_any_object(self):
        for raw in (bf.can(ns=3), bf.obj(200, b"abc", 4), bf.obj(1, b"a"), struct.pack("<4sHHII", b"LOBJ", 16, 1, 16, 5)):
            (from_file,) = read(raw)
            obj = blfx.Object.from_bytes(raw)
            self.assertIs(type(obj), type(from_file))
            self.assertEqual((bytes(obj), obj.anomalies, obj.header), (raw, from_file.anomalies, from_file.header))
        self.assertEqual(blfx.CanMessage.from_bytes(bytearray(bf.can())).id, 0x123)

    def test_refused(self):
        raw = bf.can()
        for bad in (b"", raw[:-1], raw + b"\0", b"X" + raw[1:], bytes(16)):
            with self.assertRaises(ValueError):
                blfx.Object.from_bytes(bad)
        with self.assertRaises(ValueError):
            blfx.CanMessage2.from_bytes(raw)
        with self.assertRaises(TypeError):
            blfx.Object.from_bytes("abc")


class Replace(unittest.TestCase):
    def test_members(self):
        (msg,) = read(bf.obj(1, struct.pack("<HBBI8s", 2, 0x81, 3, 0x100, bytes(range(8))), 9, client=7) )
        new = msg.replace(id=5, timestamp_ns=11)
        self.assertEqual((new.id, new.channel, new.flags, new.dlc, new.data, new.timestamp_ns),
                         (5, 2, 0x81, 3, bytes(range(8)), 11))
        self.assertEqual(new.header.client_index_or_static_size, 7)
        self.assertEqual((msg.id, msg.timestamp_ns), (0x100, 9))
        self.assertIs(msg.replace(), msg)
        self.assertEqual((msg.replace(data=b"ab").dlc, msg.replace(data=b"ab").data), (2, b"ab" + bytes(6)))
        self.assertEqual(msg.replace(header={"object_version": 4}).header.object_version, 4)
        for error, members in ((TypeError, {"x": 1}), (OverflowError, {"dlc": 256}), (ValueError, {"type": 2}),
                               (ValueError, {"dlc": 1, "data": b"ab"})):
            with self.assertRaises(error):
                msg.replace(**members)
        with self.assertRaises(TypeError):
            msg.replace(1)

    def test_every_member_of_every_class(self):
        """One member changed: it is, the lengths follow, and nothing else changes."""
        for cls in CLASSES:
            whole = make(cls)
            start = {k: value_for(v, n) for n, (k, v) in enumerate(fields(whole).items(), 3)
                     if k not in {"trailing", "data_gap", *lengths(whole)} and v is not None}
            if "dlc" in start and "data" in start:
                start["dlc"] = 8
            if any(k.startswith("lin_") for k in start):
                start.pop("channel", None)
            old = make(cls, **start)
            computed = lengths(old) | {"dlc"} if hasattr(cls, "data") else lengths(old)
            for name, value in start.items():
                other = value_for(value, 60) if not isinstance(value, bytes) else bytes(b ^ 1 for b in value)
                if name == "dlc":
                    other = 9
                with self.subTest(cls.__name__, member=name):
                    new = old.replace(**{name: other})
                    self.assertEqual(getattr(new, name), other)
                    changed = {k for k, v in fields(new).items() if v != fields(old)[k]}
                    nested = {n for n in changed if n.startswith("lin_")} | {"channel"}
                    self.assertLessEqual(changed, {name} | computed | (nested if name == "channel" or
                                                                       name.startswith("lin_") or name == "data" else set())
                                         | {"number_or_resp_bytes", "data_count", "byte_count", "nm_size", "reg_data_len"})

    def test_time_of_any_object(self):
        cases = [(bf.obj(200, b"abc", 4), 9), (bf.obj(1, b"a", 4), 9), (bf.obj(118, bytes(3), 4), 9),
                 (bf.obj(33, bytes(40), 4, version=2), 9), (bf.obj(129, b"\7" * 200, 4), 9)]
        for raw, ns in cases:
            new = blfx.Object.from_bytes(raw).replace(timestamp_ns=ns)
            self.assertEqual(bytes(new), raw[:24] + struct.pack("<Q", ns) + raw[32:])
            self.assertEqual(new.timestamp_ns, ns)
        with self.assertRaises(ValueError):
            blfx.Object.from_bytes(struct.pack("<4sHHII", b"LOBJ", 16, 1, 16, 1)).replace(timestamp_ns=1)
        with self.assertRaises(ValueError):
            blfx.Object.from_bytes(bf.obj(200, b"abc", version=4)).replace(timestamp_ns=1)
        with self.assertRaisesRegex(TypeError, "only timestamp_ns"):
            blfx.Object.from_bytes(cases[0][0]).replace(channel=1)

    def test_time_unit(self):
        obj = blfx.Object.from_bytes(bf.obj(1, bytes(16), 5, flags=1))
        self.assertEqual([getattr(obj.replace(timestamp_ns=70000).header, n) for n in ("flags", "timestamp")], [1, 7])
        new = obj.replace(timestamp_ns=70001)
        self.assertEqual((new.header.flags, new.header.timestamp, new.timestamp_ns), (2, 70001, 70001))
        raw = bytearray(bf.obj(33, bytes(32), 5, flags=1, version=2))
        struct.pack_into("<Q", raw, 32, 6)
        v2 = blfx.Object.from_bytes(raw)
        self.assertEqual(v2.replace(timestamp_ns=20000).header.original_timestamp, 6)
        self.assertEqual(v2.replace(timestamp_ns=20001).header.original_timestamp, 60000)
        # The version says that a CanMessage's body starts with an original timestamp: the unit stays.
        odd = bytearray(bf.obj(1, struct.pack("<HBBI8s", 1, 0, 3, 0x123, b"abc"), 5, flags=1))
        odd[6] = 2
        odd = blfx.Object.from_bytes(odd)
        self.assertEqual(odd.channel, 1)
        with self.assertRaises(ValueError):
            odd.replace(timestamp_ns=1)
        with self.assertRaises(ValueError):
            odd.replace(timestamp_ns=1, id=4)
        self.assertEqual(odd.replace(timestamp_ns=20000, id=4).timestamp_ns, 20000)
        new = odd.replace(timestamp_ns=20000, header={"flags": 5})  # the unit is bit 0 alone
        self.assertEqual((new.timestamp_ns, new.header.flags, new.channel), (20000, 5, 1))
        none = bytearray(bf.can())
        none[6] = 4
        none = blfx.Object.from_bytes(none)
        self.assertEqual((none.timestamp_ns, none.replace(id=4).id), (None, 4))
        for members in ({}, {"id": 4}):
            with self.assertRaisesRegex(ValueError, "no timestamp"):
                none.replace(timestamp_ns=1, **members)
        self.assertEqual((odd.replace(timestamp_ns=20000).body, odd.replace(timestamp_ns=20000).timestamp_ns),
                         (odd.body, 20000))
        struct.pack_into("<Q", raw, 32, 2**63)
        with self.assertRaises(ValueError):
            blfx.Object.from_bytes(raw).replace(timestamp_ns=20001)

    def test_bytes_no_member_shows(self):
        """A gap holds something: a change that leaves the layout alone keeps it, any other is refused."""
        body = bytearray(blfx.SystemVariable(name=b"n", data=b"dd").body)
        self.assertEqual(body[24:32], bytes(8))
        body[24:32] = b"POINTERS"
        obj = blfx.Object.from_bytes(bf.obj(72, bytes(body), 3))
        self.assertIsInstance(obj, blfx.SystemVariable)
        new = obj.replace(name=b"m")
        self.assertEqual((new.name, new.data, new.body[24:32]), (b"m", b"dd", b"POINTERS"))
        with self.assertRaisesRegex(ValueError, "no member shows"):
            obj.replace(name=b"longer")

    def test_can_fd_layouts(self):
        """Every layout of the data and the block that is not the one blfx writes (format notes, section 13)."""
        old = blfx.CanFdMessage64(channel=1, data=bytes(range(8)))
        for size in (0, 4, 12, 64):
            new = old.replace(data=bytes(range(size)))
            self.assertEqual((new.data, new.channel, len(bytes(new))), (bytes(range(size)), 1, len(bytes(old))))
        block = blfx.CanFdMessage64(data=bytes(8), ext_frame_data=(1, 2))
        self.assertEqual((block.replace(data=bytes(64)).ext_frame_data, block.replace(data=b"").ext_frame_data),
                         ((1, 2), (1, 2)))
        # The block comes and goes, and the zeros behind the data with it.
        for size in (0, 8, 64):
            plain = blfx.CanFdMessage64(channel=1, data=bytes(range(size)))
            new = plain.replace(ext_frame_data=(1, 2))
            self.assertEqual(bytes(new), bytes(blfx.CanFdMessage64(channel=1, data=bytes(range(size)),
                                                                   ext_frame_data=(1, 2))))
            self.assertEqual(new.replace(ext_frame_data=(3, 4)).ext_frame_data, (3, 4))
            gone = new.replace(ext_frame_data=None)
            self.assertEqual((gone.ext_frame_data, gone.data, gone.channel), (None, plain.data, 1))
        fixed = bytes(old)[32:72]
        bare = blfx.Object.from_bytes(bf.obj(101, fixed + bytes(range(8))))
        self.assertEqual(bare.data, bytes(range(8)))
        new = bare.replace(channel=2)
        self.assertEqual((new.channel, len(bytes(new)), new.data), (2, len(bytes(bare)), bare.data))
        self.assertEqual(bare.replace(data=bytes(8)).data, bytes(8))
        # The compact layout: the block right behind the data, its place in ext_data_offset.
        offset = [i for i in range(1, 40) if fixed[i] != bytes(block)[32 + i]]
        self.assertEqual(len(offset), 1)
        compact = bytearray(fixed)
        compact[offset[0]] = 72 + 8
        raw = bf.obj(101, bytes(compact) + bytes(range(8)) + struct.pack("<II", 3, 4))
        obj = blfx.Object.from_bytes(raw)
        self.assertEqual((obj.data, obj.ext_frame_data), (bytes(range(8)), (3, 4)))
        self.assertEqual(bytes(obj.replace(channel=2)), raw[:32] + b"\2" + raw[33:])
        new = obj.replace(data=bytes(4))
        self.assertEqual((new.data, new.ext_frame_data, len(bytes(new))), (bytes(4), (3, 4), len(raw) - 4))

    def test_short_and_long_objects(self):
        short = blfx.Object.from_bytes(bf.obj(1, struct.pack("<HBB", 4, 0, 8)))
        new = short.replace(channel=5)
        self.assertEqual((new.channel, new.id, len(new.body)), (5, None, 4))
        with self.assertRaises(ValueError):
            short.replace(data=bytes(8))
        long = blfx.Object.from_bytes(bf.obj(1, bytes(16) + b"extra"))
        self.assertEqual(long.replace(id=1).trailing, b"extra")
        self.assertEqual(long.replace(trailing=b"x").trailing, b"x")

    def test_wide_text_of_width_4(self):
        body = struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 1, 1) + "abc".encode("utf-32-le")
        obj = blfx.Object.from_bytes(bf.obj(118, body))
        self.assertEqual(obj.text, "c")
        new = obj.replace(text="d\u00e9")
        self.assertEqual((new.text, new.name, new.body[-8:]), ("d\u00e9", "b", "d\u00e9".encode("utf-32-le")))
        invalid = bytearray(body)
        invalid[32:36] = struct.pack("<I", 0xD800)
        obj = blfx.Object.from_bytes(bf.obj(118, bytes(invalid)))
        self.assertEqual(obj.replace(text="z").body, bytes(invalid[:-4]) + "z".encode("utf-32-le"))

    def test_nan_elsewhere(self):
        gps = blfx.GpsEvent(speed=float("nan"))
        self.assertEqual(gps.replace(channel=3).channel, 3)

    def test_undecodable(self):
        obj = blfx.Object.from_bytes(bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 9, 9, 9)))
        with self.assertRaises(blfx.BlfError):
            obj.replace(text="a")
        self.assertEqual(obj.replace(timestamp_ns=3).timestamp_ns, 3)

    def test_random_objects(self):
        """Any object of any type: a change either works, and then only it is seen, or is refused."""
        import random

        rng = random.Random(7)
        worked = 0
        for number in range(256):
            for size in (0, 4, 30, 61, 200, 700):
                raw = bf.obj(number, rng.choice((bytes, rng.randbytes if hasattr(rng, "randbytes") else os.urandom))(size))
                obj = blfx.Object.from_bytes(raw)
                try:
                    before = obj.to_dict()
                except blfx.BlfError:
                    continue
                for name, value in list(before.items())[3:]:
                    if type(value) is not int:
                        continue
                    try:
                        after = obj.replace(**{name: value ^ 1}).to_dict()
                    except (ValueError, TypeError):
                        continue
                    worked += 1
                    self.assertEqual(after[name], value ^ 1)
                    for other in before:
                        if other not in (name, "anomalies", "channel") and not other.startswith("lin_"):
                            self.assertEqual(repr(after[other]), repr(before[other]), (number, name, other))
        self.assertGreater(worked, 2000)


class Writing(FileCase):
    def path(self, name="o.blf"):
        return self.dir / name

    def back(self, path, **options):
        with blfx.Reader(path, **options) as log:
            return list(log)

    def test_objects_byte_for_byte(self):
        raw = [bf.can(ns=5), bf.obj(200, b"abc", 4, flags=1), bf.obj(1, b"a", 3, version=3), bf.obj(118, bytes(3)),
               bf.obj(33, bytes(40), 2, version=2, flags=0x80000002), struct.pack("<4sHHII", b"LOBJ", 16, 1, 16, 5),
               bf.obj(90, b"xyz", 1), bf.obj(65, bytes(21), 1), bf.obj(300, b"far", 2**40)]
        objects = self.back(self.log(raw))
        path = self.path()
        with blfx.Writer(path) as out:
            for o in objects:
                self.assertIsNone(out.write(o))
        back = self.back(path)
        self.assertEqual([bytes(o) for o in back], raw)
        self.assertEqual([o.anomalies for o in back], [o.anomalies for o in objects])

    def test_every_type_and_many_containers(self):
        objects = [make(c, timestamp_ns=n) for n, c in enumerate(CLASSES)] * 60
        for level in (0, 9):
            path = self.path("l%d.blf" % level)
            with blfx.Writer(path, compression_level=level) as out:
                for o in objects:
                    out.write(o)
                self.assertEqual((out.info.object_count, out.info.closed), (len(objects), False))
            self.assertEqual([bytes(o) for o in self.back(path)], [bytes(o) for o in objects])
            self.assertEqual((out.info.closed, out.info.object_count, out.info.file_length),
                             (True, len(objects), path.stat().st_size))
            with blfx.Reader(path) as log:
                self.assertEqual((log.info.closed, log.info.compression_level, log.info.object_count),
                                 (True, level, len(objects)))

    def test_refused_objects(self):
        path = self.path()
        with blfx.Writer(path) as out:
            for bad in (b"abc", bf.can(), None, blfx.CanMessage, "x"):
                with self.assertRaises(TypeError):
                    out.write(bad)
            for bad in (bf.obj(10, bytes(16)), bf.obj(1, bytes(16), 2**63), bf.obj(1, bytes(16), 2**60, flags=1),
                        bf.obj(200, bytes(64 << 20))):
                with self.assertRaises(ValueError):
                    out.write(blfx.Object.from_bytes(bad))
            out.write(blfx.CanMessage(timestamp_ns=9))
            out.write(blfx.CanMessage(timestamp_ns=2))
        self.assertTrue(out.info.closed)
        self.assertEqual([o.timestamp_ns for o in self.back(path)], [9, 2])

    def test_an_existing_file(self):
        path = self.write(b"precious", "old.blf")
        with self.assertRaises(FileExistsError) as caught:
            blfx.Writer(path)
        self.assertEqual((caught.exception.errno, caught.exception.filename), (errno.EEXIST, str(path)))
        self.assertEqual(path.read_bytes(), b"precious")
        with self.assertRaises((TypeError, OverflowError)):
            blfx.Writer(path, overwrite=True, compression_level=-1)
        self.assertEqual(path.read_bytes(), b"precious")
        with blfx.Writer(path, overwrite=True) as out:
            out.write(blfx.CanMessage())
        self.assertEqual(len(self.back(path)), 1)

    def test_paths(self):
        for name in ("\u00fcn\u00ef-\u6f22\u5b57-\U0001f600.blf", "a b.blf"):
            path = self.path(name)
            for form in (path, str(path), os.fsencode(path)):
                with blfx.Writer(form, overwrite=True) as out:
                    out.write(blfx.CanMessage())
                self.assertEqual(len(self.back(path)), 1)
        for bad in (self.path("no") / "x.blf", path.parent):
            with self.assertRaises((blfx.BlfError, FileExistsError)):
                blfx.Writer(bad)
        with self.assertRaises(blfx.BlfError) as caught:
            blfx.Writer(self.path("no") / "x.blf")
        self.assertEqual(caught.exception.code, blfx.ErrorCode.IO_ERROR)
        self.assertIn("x.blf", str(caught.exception))
        with self.assertRaises(blfx.BlfError):
            blfx.Writer(path.parent, overwrite=True)
        with self.assertRaises(ValueError):
            blfx.Writer("a\0b")
        for bad in (5, None, 1.5):
            with self.assertRaises(TypeError):
                blfx.Writer(bad)

    def test_nothing_left_of_a_refused_call(self):
        path = self.path("never.blf")
        for bad in ({"compression_level": 10}, {"compression_level": True}, {"application_id": 256}, {"like": 5},
                    {"measurement_start": 5}, {"measurement_start_ns": 1}, {"time_zone": (0, False)}, {"level": 1},
                    {"measurement_start": (1,) * 8, "time_zone": (0, 1)}, {"measurement_start": {"yeer": 1}}):
            with self.assertRaises((TypeError, ValueError, OverflowError), msg=bad):
                blfx.Writer(path, **bad)
            self.assertFalse(path.exists())

    @unittest.skipUnless(sys.platform.startswith("linux"), "descriptor limits")
    def test_a_file_that_may_exist_is_not_emptied(self):
        """The exclusive open fails for another reason than the file: nothing opens it again to empty it."""
        import resource

        path = self.write(b"precious", "old.blf")
        limits = resource.getrlimit(resource.RLIMIT_NOFILE)
        try:
            resource.setrlimit(resource.RLIMIT_NOFILE, (0, limits[1]))
            with self.assertRaisesRegex(blfx.BlfError, "Too many open files"):
                blfx.Writer(path)
        finally:
            resource.setrlimit(resource.RLIMIT_NOFILE, limits)
        self.assertEqual(path.read_bytes(), b"precious")

    def test_start_time(self):
        tz = datetime.timezone(datetime.timedelta(minutes=-90))

        class Summer(datetime.tzinfo):
            def utcoffset(self, when):
                return datetime.timedelta(hours=2)

            def dst(self, when):
                return datetime.timedelta(hours=1)

        class Odd(Summer):
            def utcoffset(self, when):
                return datetime.timedelta(seconds=61)

        class Wrong(Summer):
            def dst(self, when):
                return "no"

        class Days(Summer):
            def __init__(self, days):
                self.days = days

            def utcoffset(self, when):
                return datetime.timedelta(days=self.days)

        class When(datetime.datetime):  # datetime itself checks the offset
            def utcoffset(self):
                return self.tzinfo.utcoffset(self)

        for days in (1, 30, -2, 999999999, -999999999):
            with self.assertRaisesRegex(ValueError, "less than a day"):
                blfx.Writer(self.path("days.blf"), measurement_start=When(2026, 1, 1, tzinfo=Days(days)))
        when = datetime.datetime(2026, 12, 24, 10, 11, 12, 345678)  # a Thursday
        self.assertEqual(when.isoweekday(), 4)
        fields_ = (2026, 12, 4, 24, 10, 11, 12, 345)
        n = 0

        def info(**options):
            nonlocal n
            n += 1
            path = self.path("s%d.blf" % n)
            with blfx.Writer(path, **options):
                pass
            with blfx.Reader(path) as log:
                return log.info

        for options, want in (
                ({}, ((0,) * 8, 0, None)),
                ({"measurement_start": when}, (fields_, 678000, None)),
                ({"measurement_start": when.replace(tzinfo=tz)}, (fields_, 678000, (-90, False))),
                ({"measurement_start": when.replace(tzinfo=Summer())}, (fields_, 678000, (120, True))),
                ({"measurement_start": fields_, "measurement_start_ns": 7, "time_zone": (60, True)},
                 (fields_, 7, (60, True))),
                ({"measurement_start": blfx.SystemTime(fields_)}, (fields_, 0, None)),
                ({"measurement_start": when.replace(tzinfo=tz), "time_zone": None}, (fields_, 678000, None)),
                ({"measurement_start": datetime.datetime(2026, 12, 27)}, ((2026, 12, 0, 27, 0, 0, 0, 0), 0, None))):
            got = info(**options)
            self.assertEqual((got.measurement_start, got.measurement_start_ns, got.time_zone), want, options)
        for error, bad in ((ValueError, Odd()), (TypeError, Wrong())):
            with self.assertRaises(error):
                info(measurement_start=when.replace(tzinfo=bad))
        source = info(measurement_start=when.replace(tzinfo=tz), application_id=1, application_major=2,
                      application_minor=3, application_build=4)
        copy = info(like=source)
        names = [f for f in dir(source) if f.startswith(("application_", "measurement_start", "time_zone"))]
        self.assertEqual([getattr(copy, f) for f in names], [getattr(source, f) for f in names])
        mixed = info(like=source, measurement_start=fields_, application_id=9)
        self.assertEqual((mixed.application_id, mixed.application_major, mixed.measurement_start_ns, mixed.time_zone),
                         (9, 2, 0, None))
        self.assertEqual(info(like=info()).measurement_start, (0,) * 8)
        zoned = list(info())  # a zone and no start
        zoned[-1], zoned[-4] = (5, False), 6
        self.assertIsNone(info(like=blfx.FileInfo(zoned)).time_zone)

    def test_comment_attributes(self):
        path = self.path()
        with blfx.Writer(path) as out:
            out.write(blfx.CanMessage())
            out.set_comment_attribute("n\u00e4me", "v\U0001f600")
            for bad in (("a\0b", "c"), ("a", "b\0")):
                with self.assertRaises(ValueError):
                    out.set_comment_attribute(*bad)
            for bad in (("a", b"b"), ("a",), (1, "b")):
                with self.assertRaises(TypeError):
                    out.set_comment_attribute(*bad)
        with blfx.Reader(path) as log:
            self.assertEqual([(a.name, a.value) for a in log.tail.comment_attributes], [("n\u00e4me", "v\U0001f600")])

    def unclosed(self, path, count):
        """The file says that it was not closed; its objects are all there and nothing else is."""
        with blfx.Reader(path) as log:
            objects = list(log)
            self.assertEqual((log.info.closed, log.info.file_length, log.info.tail_offset, log.info.tail_length,
                              log.info.final_length, log.info.uncompressed_size), (False, 0, 0, 0, 0, 0))
            self.assertEqual(log.info.actual_file_size, path.stat().st_size)
        self.assertEqual([o.id for o in objects], list(range(count)))
        return log

    def test_an_exception_leaves_the_file_unclosed(self):
        start = (2026, 12, 4, 24, 10, 11, 12, 345)
        for error in (RuntimeError, KeyboardInterrupt, GeneratorExit):
            for count in (0, 3, 9000):
                path = self.path("%s%d.blf" % (error.__name__, count))
                with self.assertRaises(error) as caught:
                    with blfx.Writer(path, measurement_start=start) as out:
                        out.set_comment_attribute("a", "b")
                        for n in range(count):
                            out.write(blfx.CanMessage(id=n))
                        raise error("mine")
                self.assertEqual(str(caught.exception), "mine")
                self.unclosed(path, count)
                self.assertTrue(out.closed)
                self.assertEqual((out.info.closed, out.info.object_count, out.info.actual_file_size),
                                 (False, count, path.stat().st_size))
                self.assertEqual((out.info.file_length, out.info.uncompressed_size, out.info.tail_offset), (0, 0, 0))
                with blfx.Reader(path) as log:
                    self.assertEqual((log.info.measurement_start, log.info.object_count), (start, count))

    def test_a_writer_never_closed(self):
        path = self.path()
        out = blfx.Writer(path)
        out.set_comment_attribute("a", "b")
        for n in range(3):
            out.write(blfx.CanMessage(id=n))
        with self.assertWarnsRegex(ResourceWarning, "unclosed <blfx.Writer .*o.blf"):
            del out
            gc.collect()
        self.unclosed(path, 3)
        path.unlink()  # and the file is let go

    def test_a_warning_handler_that_keeps_or_closes_it(self):
        kept = []
        for close in (False, True):
            path = self.path("k%d.blf" % close)
            out = blfx.Writer(path)
            out.write(blfx.CanMessage(id=0))

            class Source:
                def warn(self, msg):
                    source = msg.source
                    kept.append(source)
                    if close:
                        source.close()

            with warnings.catch_warnings():
                warnings.simplefilter("always")
                warnings._showwarnmsg_impl, old = Source().warn, warnings._showwarnmsg_impl
                try:
                    del out
                    gc.collect()
                finally:
                    warnings._showwarnmsg_impl = old
            self.assertIsInstance(kept[-1], blfx.Writer)
            self.assertTrue(kept[-1].closed)
            with self.assertRaises(ValueError):
                kept[-1].write(blfx.CanMessage())
            with blfx.Reader(path) as log:
                self.assertEqual((len(list(log)), log.info.closed), (1, close))

    def test_after_close(self):
        out = blfx.Writer(self.path())
        self.assertFalse(out.closed)
        self.assertEqual(repr(out), "<blfx.Writer %r>" % str(self.path()))
        self.assertIsNone(out.close())
        self.assertIsNone(out.close())
        self.assertTrue(out.closed)
        self.assertTrue(repr(out).endswith(" closed>"))
        for call in (lambda: out.write(blfx.CanMessage()), out.flush, lambda: out.set_comment_attribute("a", "b"),
                     out.__enter__):
            with self.assertRaisesRegex(ValueError, "closed"):
                call()
        self.assertTrue(out.info.closed)
        self.assertIsNone(out.__exit__(None, None, None))
        self.assertIsNone(out.__exit__(RuntimeError, RuntimeError(), None))
        self.assertTrue(out.info.closed)

    def test_flush(self):
        path = self.path()
        with blfx.Writer(path) as out:
            for n in range(3):
                out.write(blfx.CanMessage(id=n))
            self.assertEqual(self.back(path), [])
            self.assertIsNone(out.flush())
            self.assertEqual([o.id for o in self.back(path)], [0, 1, 2])

    def test_code_in_an_argument_cannot_take_the_writer_away(self):
        """What an argument's conversion does to the Writer has happened before the C++ writer is called."""
        out = blfx.Writer(self.path())

        class Index:
            def __index__(self):
                out.close()
                return 1

        with self.assertRaisesRegex(ValueError, "closed"):
            out.write(blfx.CanMessage(id=Index()))

    def test_threads(self):
        import threading

        path = self.path()
        errors = []
        with blfx.Writer(path, compression_level=1) as out:
            def work(channel):
                try:
                    for n in range(4000):
                        out.write(blfx.CanMessage(channel=channel, id=n))
                        if n % 1000 == 0:
                            out.flush()
                except BaseException as e:
                    errors.append(e)

            threads = [threading.Thread(target=work, args=(c,)) for c in range(4)]
            for t in threads:
                t.start()
            for t in threads:
                t.join()
        self.assertEqual(errors, [])
        got = self.back(path)
        for c in range(4):
            self.assertEqual([o.id for o in got if o.channel == c], list(range(4000)))

    def test_not_a_base_and_not_copied(self):
        import copy
        import pickle

        with self.assertRaises(TypeError):
            type("Sub", (blfx.Writer,), {})
        with blfx.Writer(self.path()) as out:
            for how in (copy.copy, copy.deepcopy, pickle.dumps):
                with self.assertRaises(TypeError):
                    how(out)
        self.assertTrue(out.info.closed)

    def test_nothing_is_leaked(self):
        import tracemalloc

        path = self.path()
        refs = [blfx.Writer, blfx.CanMessage, blfx.Object, blfx.FileInfo, blfx.TestStructure, None, True]

        def attempt(call):
            try:
                call()
            except (TypeError, ValueError, OverflowError, blfx.BlfError, FileExistsError):
                pass

        def work():
            for cls in CLASSES:
                obj = make(cls, timestamp_ns=5)
                obj.replace(timestamp_ns=6)
                attempt(lambda: obj.replace(channel=3, trailing=b"abc"))
                attempt(lambda: cls(nothing=1))
                attempt(lambda: cls(channel="x"))
                attempt(lambda: cls(trailing=b"abc", header={"object_size": 1}))
            blfx.TestStructure(text="abc")
            blfx.CanSettingsChanged(bit_timings={"btr_ext_arb": 5})
            attempt(lambda: blfx.CanSettingsChanged(bit_timings={"btr_ext_arb": "x"}))
            attempt(lambda: blfx.Object.from_bytes(b""))
            attempt(lambda: blfx.CanMessage2.from_bytes(bf.can()))
            with blfx.Writer(path, overwrite=True, measurement_start=datetime.datetime.now()) as out:
                out.write(blfx.CanMessage())
                attempt(lambda: out.write(5))
                attempt(lambda: blfx.Writer(path))
                attempt(lambda: blfx.Writer(path / "x"))
                attempt(lambda: blfx.Writer(path, like=5))
                out.set_comment_attribute("a", "b")
                info = out.info
            with blfx.Writer(path, overwrite=True, like=info):
                pass

        def settle():
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                getattr(sys, "_clear_type_cache", int)()  # it keeps names that C code looked up, None where empty
            gc.collect()

        for _ in range(3):
            work()
        settle()
        counts = [sys.getrefcount(r) for r in refs]
        tracemalloc.start()
        self.addCleanup(tracemalloc.stop)
        work()
        grown = []  # Python's own caches fill up after some rounds, a leak grows in every one
        while not grown or (grown[-1] >= 1000 and len(grown) < 12):
            settle()
            before = tracemalloc.get_traced_memory()[0]
            for _ in range(10):
                work()
            settle()
            grown.append(tracemalloc.get_traced_memory()[0] - before)
        self.assertLess(grown[-1], 1000, grown)
        for r, a, b in zip(refs, counts, [sys.getrefcount(r) for r in refs]):
            self.assertLess(abs(a - b), 10, r)

    @unittest.skipUnless(hasattr(os, "fork"), "fork")
    def test_a_forked_child_leaves_the_file_alone(self):
        path = self.path()
        with blfx.Writer(path) as out:
            out.write(blfx.CanMessage(id=0))
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                child = os.fork()
            if child == 0:
                status = 1
                try:
                    refused = 0
                    for call in (lambda: out.write(blfx.CanMessage(id=9)), out.flush, out.close,
                                 lambda: out.set_comment_attribute("a", "b")):
                        try:
                            call()
                        except RuntimeError:
                            refused += 1
                        except ValueError:  # closed by then
                            refused += call is not out.close
                    status = 0 if refused == 4 and out.closed and not out.info.closed else 2
                finally:
                    os._exit(status)
            self.assertEqual(os.waitpid(child, 0)[1], 0)
            self.assertEqual(path.stat().st_size, 144)
            out.write(blfx.CanMessage(id=1))
        self.assertEqual([o.id for o in self.back(path)], [0, 1])


class FullDisk(FileCase):
    """A file that cannot grow: a file size limit stands for the full disk."""

    SCRIPT = r"""
import os, resource, signal, sys, blfx
path, limit, how = sys.argv[1], int(sys.argv[2]), sys.argv[3]
signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
resource.setrlimit(resource.RLIMIT_FSIZE, (limit, resource.RLIM_INFINITY))
def raises(call):
    try:
        call()
    except blfx.BlfError as e:
        assert e.code == blfx.ErrorCode.IO_ERROR and path in str(e), e
        return str(e)
    raise SystemExit("no error")
if how == "new":
    raises(lambda: blfx.Writer(path))
    assert not os.path.exists(path)
    sys.exit(0)
out = blfx.Writer(path, compression_level=0)
out.set_comment_attribute("a", "b")
def fill():
    for n in range(100000):
        out.write(blfx.CanMessage(id=n))
if how == "close":
    for n in range(100):
        out.write(blfx.CanMessage(id=n))
else:
    first = raises(fill)
    resource.setrlimit(resource.RLIMIT_FSIZE, (resource.RLIM_INFINITY, resource.RLIM_INFINITY))
    for again in (lambda: out.write(blfx.CanMessage()), out.flush, lambda: out.set_comment_attribute("a", "b")):
        assert raises(again) == first
if how == "with":
    try:
        with out:
            raise RuntimeError
    except RuntimeError:
        pass
else:
    raises(out.close)
out.close()
assert out.closed and not out.info.closed
"""

    @unittest.skipUnless(sys.platform.startswith("linux"), "resource limits")
    def test_full(self):
        for how, limit in (("new", 100), ("write", 300000), ("with", 300000), ("close", 2000), ("close", 5000),
                           ("close", 5100)):
            path = self.dir / ("%s%d.blf" % (how, limit))
            with self.subTest(how, limit=limit):
                done = subprocess.run([sys.executable, "-c", self.SCRIPT, str(path), str(limit), how],
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
                self.assertEqual((done.returncode, done.stdout), (0, ""))
                if how != "new":
                    with blfx.Reader(path) as log:
                        ids = drain(log)
                        self.assertFalse(log.info.closed)
                    if ids and isinstance(ids[-1], blfx.BlfError):  # the object that ended the last container
                        self.assertEqual(ids.pop().code, blfx.ErrorCode.TRUNCATED)
                    ids = [o.id for o in ids]
                    self.assertEqual(ids, list(range(len(ids))))
                    self.assertGreater(len(ids), {2000: -1, 300000: 5000}.get(limit, 99))


class NoMemory(MemoryCase):
    def test_every_allocation_may_fail(self):
        """Whatever has no memory: a MemoryError, and a file that is whole when it says so."""
        self.hooks()
        path = self.dir / "m.blf"
        msg = blfx.CanMessage(id=5, data=b"abc")

        def work():
            obj = msg.replace(data=b"abcd", timestamp_ns=4)
            nested = blfx.LinMessage2(channel=3, data=b"ab", header={"flags": 2})
            with blfx.Writer(path, overwrite=True, measurement_start=(1,) * 8) as out:
                out.write(obj)
                out.write(nested)
                out.set_comment_attribute("a", "b")
                out.flush()
            return bytes(obj), nested.channel

        expected = work()
        failures = 0
        for n in range(3000):
            path.write_bytes(b"")
            try:
                got = self.fail_at(n, work)
            except MemoryError:
                failures += 1
                if path.exists() and path.stat().st_size:
                    with blfx.Reader(path) as log:
                        self.assertTrue(len(list(log)) == 2 or not log.info.closed)
                continue
            self.assertEqual(got, expected)
            break
        self.assertGreater(failures, 20)
        self.assertEqual(len(list(blfx.Reader(path))), 2)


if __name__ == "__main__":
    unittest.main()
