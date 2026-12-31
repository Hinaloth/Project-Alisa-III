#!/usr/bin/env python3
"""Unpacks from a Zig wheel only what compiling C for one system needs.

    zig_kit.py WHEEL FOLDER windows|linux
"""
import os
import sys
import zipfile

wheel, dest, system = sys.argv[1:]

LIBC = {
    "windows": ("mingw/", "include/any-windows-any/"),
    "linux": ("glibc/", "include/generic-glibc/", "include/x86-linux-gnu/", "include/x86_64-linux-gnu/",
              "include/x86-linux-any/", "include/any-linux-any/"),
}[system]
DROP = ("docs/", "build-web/", "libcxx/", "libcxxabi/", "libtsan/", "init/", "lldb/", "fuzzer",
        "libc/mingw/libarm32/", "libc/mingw/libarm64/", "libc/mingw/lib32/", "libc/mingw/lib-arm")


def wanted(name):
    if name in ("zig", "zig.exe", "LICENSE"):
        return True
    if not name.startswith("lib/"):
        return False
    name = name[4:]
    if name.startswith(DROP):
        return False
    if name.startswith("libc/"):
        return name[5:].startswith(LIBC)
    return True


with zipfile.ZipFile(wheel) as z:
    for info in z.infolist():
        name = info.filename.removeprefix("ziglang/")
        if info.is_dir() or name == info.filename or not wanted(name):
            continue
        path = os.path.join(dest, name)
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        with open(path, "wb") as f:
            f.write(z.read(info))
        if name == "zig":
            os.chmod(path, 0o755)
