#!/usr/bin/env python3
"""
產生 UniEngine 內建的 Android arm64 精簡 sysroot（取代 NDK）。
只有維護者需要執行；產物已經提交在 toolchain/android/sysroot/。

來源（皆為開源，見 toolchain/android/NOTICE.md）：
  * bionic（AOSP）: libc 標頭、Linux UAPI 標頭、libc/libm/libdl 的 symbol 清單
  * Khronos EGL-Registry / OpenGL-Registry: EGL、KHR、GLES3 標頭
  * toolchain/android/headers: UniEngine 自寫的 NDK 標頭子集（NativeActivity、input、AAudio…）

用法:
  python3 make_sysroot.py --bionic <platform_bionic> --egl <EGL-Registry> --gl <OpenGL-Registry> --zig "<zig 指令>"
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

API = 26            # AAudio 需要 26
ARCH = "arm64"
TRIPLE = "aarch64-linux-android"
ALL_ARCHES = {"arm", "arm64", "x86", "x86_64", "riscv64"}
CODENAMES = {"G": 9, "I": 14, "J": 16, "J-MR1": 17, "J-MR2": 18, "K": 19, "L": 21, "L-MR1": 22, "M": 23,
             "N": 24, "N-MR1": 25, "O": 26, "O-MR1": 27, "P": 28, "Q": 29, "R": 30, "S": 31, "Sv2": 32,
             "Tiramisu": 33, "UpsideDownCake": 34, "VanillaIceCream": 35, "Baklava": 36}
EXCLUDE_TAGS = {"platform-only", "llndk", "apex", "systemapi", "future", "legacy"}

HERE = os.path.dirname(os.path.abspath(__file__))


def api_of(value):
    if value in CODENAMES:
        return CODENAMES[value]
    try:
        return int(value)
    except ValueError:
        return 10_000  # 未知代號：視為未來版本


def tags_allow(tags):
    """回傳 (允許, 是否為變數)"""
    arches = {t for t in tags if t in ALL_ARCHES}
    if arches and ARCH not in arches:
        return False, False
    if any(t in EXCLUDE_TAGS for t in tags):
        return False, False
    for t in tags:
        if t.startswith("introduced=") and api_of(t.split("=", 1)[1]) > API:
            return False, False
        if t.startswith(f"introduced-{ARCH}=") and api_of(t.split("=", 1)[1]) > API:
            return False, False
    return True, "var" in tags


def parse_map(path):
    """解析 bionic 的 *.map.txt，回傳 [(symbol, is_var)]"""
    out = []
    block_ok = True
    in_local = False
    for raw in open(path, encoding="utf-8"):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        code, _, comment = line.partition("#")
        tags = comment.split()
        code = code.strip()
        if code.endswith("{"):
            block_ok, _ = tags_allow(tags)
            in_local = False
            continue
        if code.startswith("}"):
            block_ok = True
            continue
        if code in ("global:",):
            in_local = False
            continue
        if code in ("local:",):
            in_local = True
            continue
        if not code.endswith(";") or in_local or not block_ok:
            continue
        name = code[:-1].strip()
        if not name or "*" in name:
            continue
        ok, is_var = tags_allow(tags)
        if ok:
            out.append((name, is_var))
    return out


def parse_header_funcs(paths, pattern):
    rx = re.compile(pattern)
    names = []
    for p in paths:
        for m in rx.finditer(open(p, encoding="utf-8").read()):
            names.append(m.group(1))
    return sorted(set(names))


def copytree(src, dst):
    shutil.copytree(src, dst, dirs_exist_ok=True)


def build_stub(zig, name, symbols, libdir, tmp):
    src = os.path.join(tmp, f"{name}.c")
    with open(src, "w") as f:
        f.write("/* generated stub: only used at link time; the real library is on the device */\n")
        for sym, is_var in symbols:
            if is_var:
                f.write(f"__attribute__((used)) char {sym}[8];\n")
            else:
                f.write(f"__attribute__((used)) void {sym}(void) {{}}\n")
    out = os.path.join(libdir, f"{name}.so")
    cmd = zig + ["cc", "-target", "aarch64-linux-musl", "-shared", "-nostdlib", "-fPIC", "-fno-builtin",
                 "-w", f"-Wl,-soname,{name}.so", "-o", out, src]
    subprocess.check_call(cmd)
    print(f"  {name}.so  ({len(symbols)} symbols)")


def build_crt(zig, libdir, tmp):
    crtbegin = os.path.join(tmp, "crtbegin_so.c")
    with open(crtbegin, "w") as f:
        f.write(
            "extern void __cxa_finalize(void*);\n"
            "__attribute__((visibility(\"hidden\"))) void* __dso_handle = &__dso_handle;\n"
            "__attribute__((visibility(\"hidden\"), destructor)) static void uni_on_dlclose(void) {\n"
            "    __cxa_finalize(&__dso_handle);\n"
            "}\n")
    empty = os.path.join(tmp, "empty.c")
    open(empty, "w").write("/* intentionally empty */\n")
    for out_name, src in [("crtbegin_so.o", crtbegin), ("crtend_so.o", empty),
                          ("crtbegin_dynamic.o", crtbegin), ("crtend_android.o", empty),
                          ("crtbegin_static.o", crtbegin)]:
        subprocess.check_call(zig + ["cc", "-target", "aarch64-linux-musl", "-c", "-fPIC", "-O2", "-w",
                                     "-o", os.path.join(libdir, out_name), src])
    print("  crt objects")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bionic", required=True)
    ap.add_argument("--egl", required=True)
    ap.add_argument("--gl", required=True)
    ap.add_argument("--zig", default="zig")
    ap.add_argument("--out", default=os.path.join(HERE, "sysroot"))
    a = ap.parse_args()
    zig = a.zig.split()

    out = a.out
    if os.path.exists(out):
        shutil.rmtree(out)
    inc = os.path.join(out, "usr", "include")
    arch_inc = os.path.join(inc, TRIPLE)
    libdir = os.path.join(out, "usr", "lib", TRIPLE, str(API))
    os.makedirs(arch_inc)
    os.makedirs(libdir)

    print("headers")
    copytree(os.path.join(a.bionic, "libc", "include"), inc)
    uapi = os.path.join(a.bionic, "libc", "kernel", "uapi")
    for d in os.listdir(uapi):
        if d.startswith("asm-") and d != "asm-generic":
            continue
        copytree(os.path.join(uapi, d), os.path.join(inc, d))
    copytree(os.path.join(uapi, "asm-arm64", "asm"), os.path.join(arch_inc, "asm"))
    copytree(os.path.join(a.bionic, "libc", "kernel", "android", "uapi", "linux"), os.path.join(inc, "linux"))
    for d in ("EGL", "KHR"):
        copytree(os.path.join(a.egl, "api", d), os.path.join(inc, d))
    copytree(os.path.join(a.gl, "api", "GLES3"), os.path.join(inc, "GLES3"))
    copytree(os.path.join(HERE, "headers"), inc)

    print("stub libraries")
    with tempfile.TemporaryDirectory() as tmp:
        build_stub(zig, "libc", parse_map(os.path.join(a.bionic, "libc", "libc.map.txt")), libdir, tmp)
        build_stub(zig, "libm", parse_map(os.path.join(a.bionic, "libm", "libm.map.txt")), libdir, tmp)
        build_stub(zig, "libdl", parse_map(os.path.join(a.bionic, "libdl", "libdl.map.txt")), libdir, tmp)

        hdr = os.path.join(HERE, "headers")
        ndk_func = r"(?m)^[A-Za-z_][\w \*]*?\b((?:A[A-Z][A-Za-z0-9]*_[A-Za-z0-9_]+))\s*\("
        android_hdrs = [os.path.join(hdr, "android", f) for f in os.listdir(os.path.join(hdr, "android"))]
        android_syms = [s for s in parse_header_funcs(android_hdrs, ndk_func)]
        build_stub(zig, "libandroid", [(s, False) for s in android_syms], libdir, tmp)
        build_stub(zig, "liblog", [("__android_log_write", False), ("__android_log_print", False)], libdir, tmp)
        aaudio = parse_header_funcs([os.path.join(hdr, "aaudio", "AAudio.h")], r"\b(AAudio\w+)\s*\(")
        build_stub(zig, "libaaudio", [(s, False) for s in aaudio], libdir, tmp)
        egl = parse_header_funcs([os.path.join(a.egl, "api", "EGL", "egl.h")], r"EGLAPI [^;]*?EGLAPIENTRY (egl\w+)\s*\(")
        build_stub(zig, "libEGL", [(s, False) for s in egl], libdir, tmp)
        gles = parse_header_funcs([os.path.join(a.gl, "api", "GLES3", "gl3.h")], r"GL_APICALL [^;]*?GL_APIENTRY (gl\w+)\s*\(")
        build_stub(zig, "libGLESv3", [(s, False) for s in gles], libdir, tmp)
        build_crt(zig, libdir, tmp)

    print(f"done -> {out}")


if __name__ == "__main__":
    sys.exit(main())
