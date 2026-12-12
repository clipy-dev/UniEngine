# Android 精簡 sysroot 來源與授權

`toolchain/android/sysroot/` 取代 Android NDK，由 `make_sysroot.py` 產生：

| 內容 | 來源 | 授權 |
|---|---|---|
| libc / Linux UAPI 標頭、libc/libm/libdl 的 symbol 清單 | AOSP bionic（github.com/aosp-mirror/platform_bionic） | BSD / Apache-2.0 / Linux UAPI (GPL-2.0 WITH Linux-syscall-note) |
| EGL、KHR、GLES3 標頭 | Khronos EGL-Registry、OpenGL-Registry | Apache-2.0 / MIT |
| `android/*.h`、`aaudio/AAudio.h` | UniEngine 自寫的 ABI 相容子集（`headers/`） | 本專案授權 |
| `*.so` stub、crt 物件 | 由上述 symbol 清單自動產生，只用於連結；執行時使用手機上的真正系統庫 | 本專案授權 |
