"""The Reader: opening, iterating, selecting, seeking, damage, closing."""

import functools
import gc
import os
import pathlib
import struct
import sys
import tempfile
import unittest

import blffile as bf

import blfx


class FileCase(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.dir = pathlib.Path(directory.name)

    def write(self, data, name="t.log"):
        path = self.dir / name
        path.write_bytes(data)
        return path

    def log(self, objects, level=0):
        return self.write(bf.file(bf.container(bf.stream(objects), level)))


def drain(log):
    """Every object and error, in order: the recovery loop of the README."""
    out = []
    while True:
        try:
            obj = next(log, None)
        except blfx.BlfError as error:
            out.append(error)
            continue
        if obj is None:
            return out
        out.append(obj)


class Opening(FileCase):
    def test_path_forms(self):
        path = self.log([bf.can(ns=5)])
        for form in (path, str(path), os.fsencode(str(path))):
            with self.subTest(type(form).__name__), blfx.Reader(form) as log:
                self.assertEqual([o.timestamp_ns for o in log], [5])

    def test_non_ascii_name(self):
        path = self.write(bf.file(bf.container(bf.can())), "Fahrt_\u017elu\u0165_\u6e2c\u8a66_\U0001f600.blf")
        with blfx.Reader(path) as log:
            self.assertEqual(len(list(log)), 1)
        with self.assertRaises(blfx.BlfError) as caught:
            blfx.Reader(self.dir / "fehlt_\u6e2c.blf")
        self.assertIn("\u6e2c", str(caught.exception))
        self.assertIs(caught.exception.code, blfx.ErrorCode.IO_ERROR)
        self.assertEqual((caught.exception.file_offset, caught.exception.object_index), (None, None))

    def test_refused_arguments(self):
        path = self.log([bf.can()])
        for error, args, kwargs in [
            (TypeError, (), {}),
            (TypeError, (3,), {}),
            (TypeError, (path, blfx.CanMessage), {}),
            (TypeError, (path,), {"filter": 1}),
            (ValueError, ("a\0b",), {}),
            (ValueError, (b"a\0b",), {}),
            (ValueError, (path,), {"types": []}),
            (ValueError, (path,), {"channels": ()}),
            (TypeError, (path,), {"types": "CanMessage"}),
            (TypeError, (path,), {"types": True}),
            (TypeError, (path,), {"types": blfx.Object}),
            (TypeError, (path,), {"types": [int]}),
            (TypeError, (path,), {"channels": 1.0}),
            (TypeError, (path,), {"channels": [False]}),
            (OverflowError, (path,), {"channels": -1}),
            (OverflowError, (path,), {"types": 2**32}),
            (OverflowError, (path,), {"channels": 2**70}),
            (OverflowError, (path,), {"max_object_size": -1}),
            (OverflowError, (path,), {"max_object_size": 2**64}),
            (TypeError, (path,), {"max_container_payload": 1.5}),
        ]:
            with self.subTest(args=args[1:], kwargs=kwargs), self.assertRaises(error):
                blfx.Reader(*args, **kwargs)

    def test_an_array_is_its_items(self):
        class Array(list):
            """As a numpy array: it has __index__, which works for one item only."""

            def __index__(self):
                raise TypeError("only one item can be an index")

        with blfx.Reader(self.log([bf.can(1), bf.can(2), bf.can(3)]), channels=Array([1, 3])) as log:
            self.assertEqual([o.channel for o in log], [1, 3])

    def test_iterable_of_types_that_raises(self):
        def types():
            yield 1
            raise LookupError("mine")

        with self.assertRaises(LookupError):
            blfx.Reader(self.log([bf.can()]), types=types())

    def test_not_a_blf_file(self):
        for data in (b"", b"LOGG", bytes(200)):
            with self.subTest(size=len(data)), self.assertRaises(blfx.BlfError) as caught:
                blfx.Reader(self.write(data))
            self.assertIs(caught.exception.code, blfx.ErrorCode.NOT_BLF)

    def test_size_options(self):
        path = self.log([bf.can(ns=1), bf.obj(200, bytes(100), 2), bf.can(ns=3)])
        with blfx.Reader(path, max_object_size=64) as log, self.assertRaises(blfx.BlfError) as caught:
            list(log)
        self.assertIs(caught.exception.code, blfx.ErrorCode.CORRUPT_OBJECT)
        with blfx.Reader(path, max_container_payload=64) as log, self.assertRaises(blfx.BlfError) as caught:
            list(log)
        self.assertIs(caught.exception.code, blfx.ErrorCode.CORRUPT_CONTAINER)

    def test_final_and_not_copyable(self):
        with self.assertRaises(TypeError):
            type("Sub", (blfx.Reader,), {})
        import copy
        import pickle

        with blfx.Reader(self.log([bf.can()])) as log:
            for how in (copy.copy, copy.deepcopy, pickle.dumps):
                with self.assertRaises(TypeError):
                    how(log)


class Iterating(FileCase):
    def test_order_and_end(self):
        path = self.log([bf.can(ns=1), bf.obj(200, b"xyz", 2), bf.can(ns=3)], level=6)
        log = blfx.Reader(path)
        self.assertIs(iter(log), log)
        self.assertEqual([o.timestamp_ns for o in log], [1, 2, 3])
        self.assertEqual(list(log), [])
        log.rewind()
        self.assertEqual([o.timestamp_ns for o in log], [1, 2, 3])
        log.close()

    def test_objects_split_over_containers(self):
        data = bf.stream([bf.can(ns=n) for n in range(50)])
        path = self.write(bf.file([bf.container(data[i : i + 77]) for i in range(0, len(data), 77)]))
        with blfx.Reader(path) as log:
            objects = list(log)
        self.assertEqual([o.timestamp_ns for o in objects], list(range(50)))
        self.assertEqual(b"".join(map(bytes, objects)), data)

    def test_select_types(self):
        path = self.log([bf.can(ns=1), bf.obj(200, b"xyz", 2), bf.obj(300, b"", 3), bf.obj(86, bytes(24), 4)])
        for types, expected in [
            (blfx.CanMessage, [1]),
            (blfx.ObjectType.CAN_MESSAGE, [1]),
            (1, [1]),
            ([blfx.CanMessage, 300], [1, 3]),
            ({200}, [2]),
            ((n for n in (86, 86)), [4]),
            (blfx.LinMessage, []),
        ]:
            with self.subTest(types=types), blfx.Reader(path, types=types) as log:
                self.assertEqual([o.timestamp_ns for o in log], expected)

    def test_class_selects_each_of_its_numbers(self):
        path = self.log([bf.obj(n, bytes(32), n) for n in range(5, 11)] + [bf.obj(120, b"", 120), bf.obj(121, b"", 121)])
        with blfx.Reader(path, types=[blfx.EnvironmentVariable, blfx.EthernetFrameEx]) as log:
            self.assertEqual([o.timestamp_ns for o in log], [6, 7, 8, 9, 120, 121])

    def test_select_channels(self):
        lin2 = bf.obj(57, struct.pack("<QIHH", 0, 0, 2, 0) + bytes(100), 6)
        path = self.log([
            bf.can(channel=1, ns=1),
            bf.can(channel=2, ns=2),
            bf.obj(65, bytes(16), 3),  # application text: a type without a channel
            bf.obj(100, struct.pack("<H", 1) + bytes(80), 4),  # no class: its channel is not known
            bf.obj(1, b"", 5),  # too short to hold its channel
            lin2,
        ])
        with blfx.Reader(path, channels=2) as log:
            self.assertEqual([o.timestamp_ns for o in log], [2, 4, 5, 6])
        with blfx.Reader(path, channels=[1, 7]) as log:
            self.assertEqual([o.timestamp_ns for o in log], [1, 4, 5])
        with blfx.Reader(path, channels=2, types=[blfx.CanMessage, blfx.LinMessage2]) as log:
            self.assertEqual([o.channel for o in log], [2, None, 2])

    def test_info(self):
        path = self.log([bf.can(ns=1), bf.can(ns=2)])
        with blfx.Reader(path, types=200) as log:
            before = log.info
            self.assertEqual(before.objects_read, 0)
            self.assertEqual(before.measurement_start[:4], (2026, 12, 4, 24))
            self.assertIsInstance(before.tail, blfx.TailStatus)
            list(log)
            self.assertEqual((before.objects_read, log.info.objects_read), (0, 2))

    def interrupted_next(self, log):
        """next(log) with SIGINT pending: nothing in between lets the interpreter handle it."""
        import _thread
        import functools

        calls = [functools.partial(_thread.interrupt_main), functools.partial(next, log)]
        any(map(functools.partial.__call__, calls))

    def test_interrupt_in_a_long_filtered_run(self):
        path = self.write(bf.file([bf.container(bf.can() * 2000)] * 30))
        with blfx.Reader(path, types=2) as log:
            with self.assertRaises(KeyboardInterrupt):
                self.interrupted_next(log)
            self.assertGreater(log.info.objects_read, 0)
            self.assertLess(log.info.objects_read, 60000)

    def test_signal_handler_may_close(self):
        import signal

        path = self.write(bf.file([bf.container(bf.can() * 2000)] * 30))
        log = blfx.Reader(path, types=2)
        old = signal.signal(signal.SIGINT, lambda *_: log.close())
        try:
            with self.assertRaises(ValueError):
                self.interrupted_next(log)
        finally:
            signal.signal(signal.SIGINT, old)


class Damage(FileCase):
    def damaged(self):
        """Three containers, the middle one not inflating."""
        bad = bytearray(bf.container(bf.can(ns=2), 6))
        bad[32:40] = b"\xff" * 8
        parts = [bf.container(bf.can(ns=1)), bytes(bad), bf.container(bf.can(ns=3))]
        return self.write(bf.file(parts)), 144 + len(parts[0])

    def test_strict(self):
        path, offset = self.damaged()
        with blfx.Reader(path) as log:
            self.assertEqual(next(log).timestamp_ns, 1)
            with self.assertRaises(blfx.BlfError) as caught:
                next(log)
            error = caught.exception
            self.assertIs(error.code, blfx.ErrorCode.CORRUPT_CONTAINER)
            self.assertEqual((error.file_offset, error.object_index, error.index_relative), (offset, 1, False))
            self.assertTrue(error.message)
            self.assertIn(error.message, str(error))
            self.assertEqual(list(log), [])

    def test_place_after_an_indexed_seek(self):
        bad = bytearray(bf.container(bf.can(ns=4), 6))
        bad[32:40] = b"\xff" * 8
        first = bf.container(bf.can(ns=1))
        second = bf.container(bf.stream([bf.can(ns=2), bf.can(ns=3)]))
        path = self.write(bf.file([first, second, bytes(bad)],
                                  [bf.container(bf.index([(2, 144 + len(first), 0)])), b""]))
        for seek in (False, True):
            with blfx.Reader(path) as log:
                if seek:
                    self.assertTrue(log.seek_time(3))
                with self.assertRaises(blfx.BlfError) as caught:
                    list(log)
            error = caught.exception
            self.assertEqual((error.index_relative, error.object_index), (seek, 2 if seek else 3))
            self.assertEqual("after a seek index entry" in str(error), seek)

    def test_recover(self):
        path, _ = self.damaged()
        with blfx.Reader(path, recover=True) as log:
            first, error, last = drain(log)
        self.assertEqual((first.timestamp_ns, last.timestamp_ns), (1, 3))
        self.assertIs(error.code, blfx.ErrorCode.CORRUPT_CONTAINER)

    def test_selection_does_not_hide_damage(self):
        path, _ = self.damaged()
        with blfx.Reader(path, recover=True, types=200, channels=9) as log:
            self.assertEqual([type(e) for e in drain(log)], [blfx.BlfError])

    def test_truncated(self):
        whole = bf.file(bf.container(bf.stream([bf.can(ns=1), bf.can(ns=2)])))
        for recover in (False, True):
            with self.subTest(recover=recover), blfx.Reader(self.write(whole[:-10]), recover=recover) as log:
                errors = [x for x in drain(log) if isinstance(x, blfx.BlfError)]
                self.assertEqual([e.code for e in errors], [blfx.ErrorCode.TRUNCATED])

    def test_every_cut_ends(self):
        whole = bf.file([bf.container(bf.can(ns=1), 6), bf.container(bf.obj(65, bytes(19), 2))])
        for cut in range(144, len(whole)):
            for recover in (False, True):
                with blfx.Reader(self.write(whole[:cut]), recover=recover) as log:
                    self.assertLess(len(drain(log)), 8)

    def test_a_call_from_within_does_not_repeat_an_error(self):
        """No Python code runs while an error is raised, so nothing can call the Reader then (sys.setprofile
        calls its function for every Python function that starts)."""
        path, _ = self.damaged()
        seen = []

        def read(log):
            try:
                seen.append(next(log, None))
            except blfx.BlfError as error:
                seen.append(error)

        with blfx.Reader(path, recover=True) as log:
            next(log)
            old = sys.getprofile()
            sys.setprofile(lambda frame, event, arg: event == "call" and read(log))
            try:
                next(log)
            except blfx.BlfError as error:
                seen.append(error)
            finally:
                sys.setprofile(old)
            read(log)
        self.assertEqual([type(s) for s in seen], [blfx.BlfError, blfx.CanMessage])

    def test_a_finaliser_does_not_repeat_an_error(self):
        """From Python 3.12 on no collection runs while the error is made, so only older versions test anything."""
        bad = bytearray(bf.container(bf.can(ns=2), 6))
        bad[32:40] = b"\xff" * 8
        path = self.write(bf.file([bytes(bad)] * 60))
        old = gc.get_threshold()
        for threshold in range(1, 9):
            offsets = []
            log = blfx.Reader(path, recover=True)

            def read():
                try:
                    return next(log, None)
                except blfx.BlfError as error:
                    offsets.append(error.file_offset)
                    return error

            class Caller:
                def __del__(self):
                    read()

            gc.collect()
            gc.set_threshold(threshold, 1000, 1000)
            try:
                while True:
                    caller = Caller()
                    caller.me = caller
                    del caller
                    if read() is None:
                        break
            finally:
                gc.set_threshold(*old)
            gc.collect()
            self.assertEqual((len(offsets), len(set(offsets))), (60, 60), threshold)
            log.close()

    def test_hand_made_error(self):
        error = blfx.BlfError("mine")
        self.assertEqual((str(error), error.message, error.code, error.file_offset), ("mine", "", None, None))


class Seeking(FileCase):
    def test_seek_while_iterating(self):
        path = self.log([bf.can(ns=n * 10) for n in range(10)])
        with blfx.Reader(path) as log:
            seen = []
            for obj in log:
                seen.append(obj.timestamp_ns)
                if seen == [0, 10]:
                    self.assertIs(log.seek_time(75), True)
                elif len(seen) == 3:
                    log.rewind()
                elif len(seen) == 4:
                    break
            self.assertEqual(seen, [0, 10, 80, 0])
            self.assertIs(log.seek_time(91), False)
            self.assertEqual(list(log), [])
            self.assertIs(log.seek_time(90, exact=True), True)
            self.assertEqual([o.timestamp_ns for o in log], [90])

    def test_seek_ignores_the_selection(self):
        path = self.log([bf.can(ns=1), bf.can(ns=5), bf.obj(200, b"", 7)])
        with blfx.Reader(path, types=200) as log:
            self.assertIs(log.seek_time(4), True)
            self.assertEqual([o.timestamp_ns for o in log], [7])

    def test_refused_times(self):
        with blfx.Reader(self.log([bf.can()])) as log:
            for error, value in ((OverflowError, -1), (OverflowError, 2**64), (TypeError, 1.0), (TypeError, None)):
                with self.subTest(value=value), self.assertRaises(error):
                    log.seek_time(value)
            self.assertIs(log.seek_time(2**64 - 1), False)

    def test_objects_outlive_moves(self):
        with blfx.Reader(self.log([bf.can(ns=n, data=bytes([n] * 8)) for n in range(100)], 6)) as log:
            first = next(log)
            view = memoryview(first)
            list(log)
            log.rewind()
            log.seek_time(50)
        self.assertEqual((first.data, bytes(view)), (bytes(8), bf.can(ns=0, data=bytes(8))))


class Tail(FileCase):
    def closed_file(self):
        return self.write(bf.file(
            bf.container(bf.can(ns=7)),
            [bf.container(bf.index()), bf.container(bf.stream([
                bf.comment_attribute("Zeta", "\u6e2c\U0001f600"), bf.comment_attribute("Alpha", "1"),
                bf.obj(65, struct.pack("<IIII", 0, 0, 3, 0) + b"abc", flags=0)]))]))

    def test_tail(self):
        path = self.closed_file()
        with blfx.Reader(path, types=blfx.LinMessage) as log:
            self.assertIs(log.info.tail, blfx.TailStatus.VALID)
            tail = log.tail
        self.assertEqual([o.type for o in tail.objects], [115])
        self.assertEqual((tail.index_decoded, tail.metadata_index_decoded), (True, False))
        alpha, zeta, bad = tail.comment_attributes
        self.assertEqual((alpha.name, alpha.value), ("Alpha", "1"))
        self.assertEqual((zeta.name, zeta.value, zeta.width, zeta.malformed), ("Zeta", "\u6e2c\U0001f600", 2, False))
        self.assertEqual(zeta.name_bytes, "Zeta".encode("utf-16-le"))
        self.assertEqual((bad.malformed, bad.name, bad.value, bad.name_bytes), (True, "", "", b"abc"))

    def test_damage_before_the_tail(self):
        """Opening does not look at every container: the damage shows once the tail is asked for."""
        with open(self.closed_file(), "rb") as file:
            data = bytearray(file.read())
        data[144 + 12] = 11  # the data container's type
        with blfx.Reader(self.write(bytes(data))) as log:
            self.assertIs(log.info.tail, blfx.TailStatus.VALID)
            self.assertEqual(log.tail.objects, ())
            self.assertIs(log.info.tail, blfx.TailStatus.WALK_FAILED)
            self.assertEqual(log.info.tail_check_offset, 144)

    def test_file_cut_while_open(self):
        """Another program cuts the file short: whether it has a tail cannot be told, which is an error."""
        path = self.closed_file()
        with blfx.Reader(path) as log:
            with open(path, "r+b") as file:
                file.truncate(144)
            for _ in range(2):
                with self.assertRaises(blfx.BlfError) as caught:
                    log.tail
                self.assertIs(caught.exception.code, blfx.ErrorCode.TRUNCATED)
            self.assertIs(log.info.tail, blfx.TailStatus.VALID)

    def test_return_tail_objects(self):
        path = self.closed_file()
        with blfx.Reader(path) as log:
            self.assertEqual([o.type for o in log], [1])
        with blfx.Reader(path, return_tail_objects=True) as log:
            self.assertEqual([o.type for o in log], [1, 115, 65, 65, 65])

    def test_close_from_a_finaliser_while_the_tail_is_built(self):
        """From Python 3.12 on no collection runs inside the call, so only older versions test anything here."""
        entries = [bf.comment_attribute("n%05d" % n, "v" * 20) for n in range(3000)]
        path = self.write(bf.file(bf.container(bf.can()), [bf.container(bf.index()), bf.container(bf.stream(entries))]))
        log = blfx.Reader(path)

        class Closer:
            def __del__(self):
                log.close()

        old = gc.get_threshold()
        gc.collect()
        for _ in range(3):
            closer = Closer()
            closer.me = closer
            del closer
        gc.set_threshold(5, 2, 2)
        try:
            tail = log.tail
        except ValueError:
            tail = None  # collected before the call looked at the file
        finally:
            gc.set_threshold(*old)
        gc.collect()
        self.assertTrue(log.closed)
        if tail is not None:
            self.assertEqual({a.value for a in tail.comment_attributes}, {"v" * 20})


class Closing(FileCase):
    def test_every_call_after_close(self):
        log = blfx.Reader(self.log([bf.can()]))
        self.assertFalse(log.closed)
        self.assertNotIn("closed", repr(log))
        self.assertIsNone(log.close())
        self.assertIsNone(log.close())
        self.assertTrue(log.closed)
        self.assertIn("closed", repr(log))
        for call in (lambda: next(log), lambda: list(log), lambda: log.info, lambda: log.tail, log.rewind,
                     lambda: log.seek_time(0), log.__enter__):
            with self.assertRaises(ValueError):
                call()

    def test_the_file_is_free_at_once(self):
        path = self.log([bf.can(ns=3)])
        log = blfx.Reader(path)
        kept = next(log)
        log.close()
        os.remove(path)  # Windows refuses this while a file is open
        self.assertEqual(kept.timestamp_ns, 3)
        path = self.log([bf.can()])
        del kept, log
        with self.assertRaises(RuntimeError):
            with blfx.Reader(path):
                raise RuntimeError
        os.remove(path)
        path = self.log([bf.can()])
        blfx.Reader(path)
        os.remove(path)


class MemoryCase(FileCase):
    def fail_at(self, n, call):
        """Runs call() with the n-th allocation from here on failing."""
        _testcapi = self.hooks()
        # Makes this frame's object now: without memory for it Python drops the exception that is on its way.
        frame = sys._getframe()
        _testcapi.set_nomemory(n, 0)
        try:
            return call()
        finally:
            _testcapi.remove_mem_hooks()
            del frame

    def hooks(self):
        try:
            import _testcapi
        except ImportError:
            self.skipTest("this Python has no _testcapi")
        return _testcapi


class NoMemory(MemoryCase):
    def test_no_object_is_lost(self):
        path = self.log([bf.can(ns=1), bf.can(ns=2)])
        with blfx.Reader(path) as log:
            step = log.__next__
            with self.assertRaises(MemoryError):
                self.fail_at(0, step)
            self.assertEqual([o.timestamp_ns for o in log], [1, 2])
            log.rewind()
            with self.assertRaises(MemoryError):
                self.fail_at(0, step)
            log.rewind()
            self.assertEqual([o.timestamp_ns for o in log], [1, 2])

    def test_failed_seek_keeps_the_object(self):
        bad = bytearray(bf.container(bf.can(ns=2), 6))
        bad[32:40] = b"\xff" * 8
        path = self.write(bf.file([bf.container(bf.can(ns=1)), bytes(bad)]))
        with blfx.Reader(path) as log:
            step = log.__next__
            with self.assertRaises(MemoryError):
                self.fail_at(0, step)
            with self.assertRaises(blfx.BlfError):
                log.seek_time(100)
            self.assertEqual([o.timestamp_ns for o in log], [1])

    def test_no_error_is_lost(self):
        bad = bytearray(bf.container(bf.can(ns=2), 6))
        bad[32:40] = b"\xff" * 8
        path = self.write(bf.file([bf.container(bf.can(ns=1)), bytes(bad), bf.container(bf.can(ns=3))]))
        calls = {"next": lambda log: log.__next__, "seek": lambda log: functools.partial(log.seek_time, 2),
                 "rewind": lambda log: log.rewind}
        failures = 0
        for name, recover in (("next", False), ("next", True), ("seek", False)):
            for then in calls:
                for n in range(200):
                    with blfx.Reader(path, recover=recover) as log:
                        next(log)
                        try:
                            self.fail_at(n, calls[name](log))
                        except MemoryError as error:
                            failures += 1
                            if isinstance(error.__context__, blfx.BlfError):
                                continue  # raised, and then the interpreter had no memory for the traceback
                        except blfx.BlfError:
                            break
                        with self.assertRaises(blfx.BlfError, msg=(name, then, n)):
                            calls[then](log)()
                else:
                    self.fail("no end")
        self.assertGreater(failures, 20)

    def test_every_allocation_may_fail(self):
        self.hooks()
        path = self.log([bf.obj(118, struct.pack("<IHxxIHHIII", 1, 2, 3, 4, 5, 1, 1, 1) + "abc".encode("utf-16-le"), 1)])

        def work():
            with blfx.Reader(path, types=[blfx.ObjectType.TEST_STRUCTURE]) as log:
                obj = next(log)
                return obj.to_dict(), obj.header, repr(obj), log.info, log.tail

        expected = work()
        failures = 0
        for n in range(2000):
            try:
                got = self.fail_at(n, work)
            except MemoryError:
                failures += 1
                continue
            self.assertEqual(got, expected)
            break
        self.assertGreater(failures, 20)


if __name__ == "__main__":
    unittest.main()
