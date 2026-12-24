"""blfx/_blfx.pyi says what the module holds."""

import ast
import inspect
import pathlib
import sys
import unittest

import blfx

BASES = {"Object", "structseq", "IntEnum", "IntFlag", "Exception", "Buffer"}


class Stub(unittest.TestCase):
    def setUp(self):
        text = pathlib.Path(blfx.__file__).with_name("_blfx.pyi").read_text(encoding="utf-8")
        self.classes = {n.name: n for n in ast.parse(text).body if isinstance(n, ast.ClassDef)}

    def test_classes(self):
        self.assertTrue(pathlib.Path(blfx.__file__).with_name("py.typed").is_file())
        named = {n for n in self.classes if not n.startswith("_")}  # the others only type arguments
        self.assertEqual(named, {n for n, v in vars(blfx).items() if isinstance(v, type)})

    def test_members(self):
        for name, node in self.classes.items():
            if name.startswith("_"):
                continue
            cls = getattr(blfx, name)
            first = node.bases[0] if node.bases else None
            base = first.value.id if isinstance(first, ast.Subscript) else first.id if first else ""
            with self.subTest(name):
                self.assertIn(base, BASES | {""})
                final = any(isinstance(d, ast.Name) and d.id == "final" for d in node.decorator_list)
                self.assertEqual(final, base in ("structseq", "") or cls is blfx.Column or
                                 issubclass(cls, blfx.Object) and cls is not blfx.Object)
                if base in ("IntEnum", "IntFlag"):
                    self.assertEqual([t.id for a in node.body for t in a.targets], list(cls.__members__))
                elif base == "structseq":
                    names = [f.name for f in node.body]
                    self.assertEqual((cls.n_fields, cls.n_sequence_fields, cls.n_unnamed_fields), (len(names),) * 2 + (0,))
                    self.assertEqual(names, [n for n in names if hasattr(cls, n)])
                    # The order: each name reads the place it is written at.
                    values = cls(range(len(names)))
                    self.assertEqual([getattr(values, n) for n in names], list(range(len(names))))
                elif base == "Exception":
                    self.assertEqual([a.target.id for a in node.body if isinstance(a, ast.AnnAssign)],
                                     [n for n in vars(cls) if not n.startswith("_")])
                else:
                    written = {f.name for f in node.body if isinstance(f, ast.FunctionDef)}
                    public = {n for n in vars(cls) if not n.startswith("_")}
                    if issubclass(cls, blfx.Object):
                        self.assertIn("replace", written)
                        public.add("replace")  # inherited, with each class's own arguments
                    self.assertEqual({n for n in written if not n.startswith("_")}, public)
                    # Python 3.9 drops the signature.
                    if issubclass(cls, blfx.Object) and cls is not blfx.Object and sys.version_info >= (3, 10):
                        (taken,) = [n for n in self.classes.values() if n.name == "_%sMembers" % name]
                        self.assertEqual([a.target.id for a in taken.body],
                                         [n for n in inspect.signature(cls).parameters
                                          if n not in ("type", "timestamp_ns", "header")])


if __name__ == "__main__":
    unittest.main()
