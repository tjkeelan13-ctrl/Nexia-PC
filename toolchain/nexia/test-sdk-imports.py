"""Source-built import archive fixtures, independent of LLVM and installed SDKs."""
import unittest

import sdk_imports


def archive(*members):
    chunks = [b"!<arch>\n"]
    for body in members:
        header = b"fixture/".ljust(16) + b"0".ljust(12) + b"0".ljust(6) * 2 + b"0".ljust(8)
        chunks.append(header + str(len(body)).encode().ljust(10) + b"`\n" + body)
        if len(body) % 2:
            chunks.append(b"\n")
    return b"".join(chunks)


def record(symbol, dll=b"USER32.DLL", flags=4, machine=0x8664, version=0):
    payload = symbol + b"\0" + dll + b"\0"
    return sdk_imports.SHORT_IMPORT_HEADER.pack(0, 65535, version, machine, 0, len(payload), 1, flags) + payload


class ImportTable(unittest.TestCase):
    def test_exact_named_records(self):
        data = archive(b"ignored opaque archive member", record(b"Z"), record(b"Abc"), record(b"Z"),
                       record(b"OtherDll", b"other.dll"), record(b"Path", b"path\\user32.dll"),
                       record(b"Decorated@8"), record(b"_foo"), record(b"#21"), record(b"Bad\xff"),
                       record(b"Ordinal", flags=0), record(b"Alias", flags=8), record(b"Win32", machine=0x14c),
                       record(b"Versioned", version=1), record(b"Data", flags=5), record(b"Constant", flags=6))
        records = list(sdk_imports.named_imports(data, b"user32.dll"))
        expected = b"NexiaSdkImports/1\nuser32.dll!Abc\nuser32.dll!Constant\nuser32.dll!Data\nuser32.dll!Z\n"
        self.assertEqual(sdk_imports.encode(records), expected)
        self.assertEqual(sdk_imports.encode(reversed(records)), expected)

    def test_invalid_archives_fail_closed(self):
        invalid = [b"not-an-archive", archive(b"x")[:-1], archive(record(b"x"))[:-2],
                   archive(record(b"x")[:-1]), archive(record(b"x\0y"))]
        for data in invalid:
            with self.subTest(length=len(data)), self.assertRaises(ValueError):
                list(sdk_imports.named_imports(data, b"user32.dll"))

    def test_package_pin_and_bounds(self):
        with self.assertRaises(ValueError):
            sdk_imports.verify(b"NexiaSdkImports/1\nuser32.dll!UserSuppliedText\n")
        for entries in ([], [str(i).encode() for i in range(65536)], [b"x" * sdk_imports.MAX_BYTES]):
            with self.assertRaises(ValueError):
                sdk_imports.encode(entries)


if __name__ == "__main__":
    unittest.main()
