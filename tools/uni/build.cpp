#include "build.h"
#include "apk.h"

#include "uni/core/pak_format.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

namespace uni::cli {

const char* targetName(Target t) { return t == Target::Windows ? "windows" : "android"; }

// ============================================================ game.ini

bool loadProject(const Context& ctx, const std::string& id, Project& p) {
    p.id = id;
    p.dir = ctx.root / "games" / path(id);
    const fs::path ini = p.dir / "game.ini";
    std::string text;
    if (!readText(ini, text)) {
        fail("找不到遊戲專案: %s", u8(ini).c_str());
        return false;
    }
    std::map<std::string, std::string> kv;
    std::string section;
    for (auto& raw : split(text, '\n')) {
        std::string line = trim(raw.substr(0, raw.find_first_of(";#")));
        if (line.empty()) continue;
        if (line.front() == '[') { section = trim(line.substr(1, line.find(']') - 1)); continue; }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[section + "." + trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    auto get = [&](const char* key, const std::string& def) {
        auto it = kv.find(key);
        return it == kv.end() || it->second.empty() ? def : it->second;
    };
    p.name = get("game.name", id);
    p.title = get("game.title", p.name);
    p.package = get("game.package", "dev.uniengine." + id);
    p.version = get("game.version", "0.1.0");
    p.versionCode = std::atoi(get("game.version_code", "1").c_str());
    p.orientation = get("game.orientation", "landscape");
    p.srcDir = p.dir / path(get("build.sources", "src"));
    p.assetsDir = p.dir / path(get("build.assets", "assets"));
    return true;
}

// ============================================================ .pak

bool writePak(const fs::path& assetsDir, const fs::path& out) {
    std::vector<std::pair<std::string, fs::path>> files;
    std::error_code ec;
    if (fs::exists(assetsDir)) {
        for (auto& e : fs::recursive_directory_iterator(assetsDir, ec))
            if (e.is_regular_file()) files.push_back({u8(fs::relative(e.path(), assetsDir)), e.path()});
    }
    std::sort(files.begin(), files.end());

    std::vector<std::vector<uint8_t>> contents(files.size());
    uint64_t indexSize = sizeof(pak::Header);
    for (size_t i = 0; i < files.size(); ++i) {
        if (!readFile(files[i].second, contents[i])) { fail("無法讀取 %s", u8(files[i].second).c_str()); return false; }
        indexSize += 2 + files[i].first.size() + 16;
    }

    std::vector<uint8_t> data;
    pak::Header h{};
    std::memcpy(h.magic, pak::kMagic, 4);
    h.version = pak::kVersion;
    h.count = static_cast<uint32_t>(files.size());
    data.insert(data.end(), reinterpret_cast<uint8_t*>(&h), reinterpret_cast<uint8_t*>(&h) + sizeof(h));
    uint64_t offset = indexSize;
    for (size_t i = 0; i < files.size(); ++i) {
        uint16_t len = static_cast<uint16_t>(files[i].first.size());
        uint64_t size = contents[i].size();
        auto put = [&](const void* p, size_t n) { data.insert(data.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); };
        put(&len, 2);
        put(files[i].first.data(), len);
        put(&offset, 8);
        put(&size, 8);
        offset += size;
    }
    for (auto& c : contents) data.insert(data.end(), c.begin(), c.end());
    return writeFile(out, data.data(), data.size());
}

// ============================================================ 編譯

namespace {

struct Unit {
    fs::path src;
    fs::path obj;
    std::vector<std::string> args;  // 完整指令
};

std::vector<fs::path> listSources(const fs::path& dir, std::initializer_list<const char*> exts,
                                  const std::vector<std::string>& skipDirs = {}) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (!fs::exists(dir)) return out;
    for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_directory()) {
            std::string rel = u8(fs::relative(it->path(), dir));
            if (std::find(skipDirs.begin(), skipDirs.end(), rel) != skipDirs.end()) it.disable_recursion_pending();
            continue;
        }
        std::string ext = u8(it->path().extension());
        for (auto e : exts)
            if (ext == e) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// 解析 clang 產生的 .d 檔
std::vector<fs::path> parseDepfile(const fs::path& d) {
    std::string text;
    std::vector<fs::path> deps;
    if (!readText(d, text)) return deps;
    auto colon = text.find(": ");
    if (colon == std::string::npos) return deps;
    std::string cur;
    for (size_t i = colon + 2; i < text.size(); ++i) {
        char c = text[i];
        if (c == '\\' && i + 1 < text.size() && (text[i + 1] == '\n' || text[i + 1] == '\r')) continue;
        if (c == '\\' && i + 1 < text.size() && text[i + 1] == ' ') { cur += ' '; ++i; continue; }
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
            if (!cur.empty()) deps.push_back(path(cur));
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!cur.empty()) deps.push_back(path(cur));
    return deps;
}

std::string joinArgs(const std::vector<std::string>& a) {
    std::string s;
    for (auto& x : a) { s += x; s += '\x1f'; }
    return s;
}

bool upToDate(const Unit& u) {
    const auto objTime = mtime(u.obj);
    if (objTime == fs::file_time_type::min()) return false;
    std::string cmd;
    if (!readText(fs::path(u.obj).concat(".cmd"), cmd) || cmd != joinArgs(u.args)) return false;
    if (mtime(u.src) > objTime) return false;
    for (auto& dep : parseDepfile(fs::path(u.obj).concat(".d")))
        if (mtime(dep) > objTime) return false;
    return true;
}

bool compileAll(const Context& ctx, std::vector<Unit>& units, bool& anyRebuilt) {
    std::vector<Unit*> todo;
    for (auto& u : units)
        if (!upToDate(u)) todo.push_back(&u);
    anyRebuilt = !todo.empty();
    if (todo.empty()) { info("  所有 %zu 個原始檔都是最新的", units.size()); return true; }

    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> ok{true};
    std::mutex outMutex;
    auto worker = [&] {
        for (size_t i; ok && (i = next++) < todo.size();) {
            Unit& u = *todo[i];
            std::error_code ec;
            fs::create_directories(u.obj.parent_path(), ec);
            std::string output;
            int code = run(u.args, &output);
            size_t n = ++done;
            std::lock_guard lock(outMutex);
            info("  [%zu/%zu] %s", n, todo.size(), u8(fs::relative(u.src, ctx.root)).c_str());
            if (ctx.verbose) {
                std::string line;
                for (auto& a : u.args) line += a + " ";
                info("    %s", line.c_str());
            }
            if (!output.empty()) std::fputs(output.c_str(), stderr);
            if (code != 0) {
                ok = false;
                fail("編譯失敗: %s", u8(u.src).c_str());
            } else {
                writeText(fs::path(u.obj).concat(".cmd"), joinArgs(u.args));
            }
        }
    };
    std::vector<std::thread> threads;
    for (int i = 0; i < std::max(1, ctx.jobs); ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    return ok;
}

bool isCompressedMedia(const std::string& name) {
    for (auto ext : {".png", ".jpg", ".jpeg", ".ogg", ".mp3", ".webp", ".zip", ".pak"})
        if (name.size() >= std::strlen(ext) && name.compare(name.size() - std::strlen(ext), std::string::npos, ext) == 0) return true;
    return false;
}

} // namespace

bool build(const Context& ctx, const Project& p, Target target, bool release, fs::path& artifact) {
    const bool android = target == Target::Android;
    const std::string cfg = std::string(targetName(target)) + (release ? "-release" : "-debug");
    const fs::path buildDir = ctx.cache / "build" / path(p.id) / path(cfg);
    const fs::path outDir = ctx.root / "out" / path(p.id) / targetName(target);
    const std::string zig = u8(ctx.zig);
    std::error_code ec;
    fs::create_directories(outDir, ec);

    step("建置 %s → %s (%s)", p.id.c_str(), targetName(target), release ? "release" : "debug");

    const fs::path sysroot = ctx.root / "toolchain" / "android" / "sysroot";
    const fs::path androidLib = sysroot / "usr" / "lib" / "aarch64-linux-android" / "26";
    if (android) {
        // 讓 zig 使用 UniEngine 內建的 Android sysroot（取代 NDK）
        const fs::path libcTxt = ctx.cache / "android-libc.txt";
        std::string txt = "include_dir=" + u8(sysroot / "usr" / "include") + "\n" +
                          "sys_include_dir=" + u8(sysroot / "usr" / "include" / "aarch64-linux-android") + "\n" +
                          "cc_dir=" + u8(androidLib) + "\n" + "crt_dir=" + u8(androidLib) + "\n" +
                          "msvc_lib_dir=\nkernel32_lib_dir=\ndarwin_sdk_dir=\n";
        writeText(libcTxt, txt);
        setEnv("ZIG_LIBC", u8(libcTxt));
    }

    std::vector<std::string> base = {"-target", android ? "aarch64-linux-android.26" : "x86_64-windows-gnu",
                                     "-fno-sanitize=all", "-I", u8(ctx.root / "engine"),
                                     "-I", u8(ctx.root / "third_party" / "stb"),
                                     "-I", u8(ctx.root / "third_party" / "box2d" / "include")};
    if (android) {
        for (auto f : {"-fPIC", "-ffunction-sections", "-fdata-sections", "-DUNI_PLATFORM_ANDROID"}) base.push_back(f);
    } else {
        for (auto f : {"-DUNICODE", "-D_UNICODE", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-DUNI_PLATFORM_WINDOWS"}) base.push_back(f);
    }
    std::vector<std::string> opt = release ? std::vector<std::string>{"-O2", "-DNDEBUG"} : std::vector<std::string>{"-O0", "-g"};

    std::vector<Unit> units;
    auto add = [&](const fs::path& src, bool cpp, const std::vector<std::string>& extra) {
        Unit u;
        u.src = src;
        u.obj = buildDir / "obj" / fs::relative(src, ctx.root);
        u.obj += ".o";
        u.args = {zig, cpp ? "c++" : "cc"};
        u.args.insert(u.args.end(), base.begin(), base.end());
        u.args.insert(u.args.end(), extra.begin(), extra.end());
        for (auto& s : {std::string("-c"), u8(src), std::string("-o"), u8(u.obj), std::string("-MD"),
                        std::string("-MF"), u8(fs::path(u.obj).concat(".d"))})
            u.args.push_back(s);
        units.push_back(std::move(u));
    };

    // 引擎 + 遊戲（C++20）
    std::vector<std::string> cxx = {"-std=c++20", "-Wall", "-Wextra", "-Wno-missing-field-initializers"};
    cxx.insert(cxx.end(), opt.begin(), opt.end());
    for (auto& s : listSources(ctx.root / "engine" / "uni", {".cpp"}, {"platform/win", "platform/android", "platform/headless"})) add(s, true, cxx);
    for (auto& s : listSources(ctx.root / "engine" / "uni" / "platform" / (android ? "android" : "win"), {".cpp"})) add(s, true, cxx);
    for (auto& s : listSources(p.srcDir, {".cpp", ".cc"})) add(s, true, cxx);
    std::vector<std::string> gameC = {"-std=c17"};
    gameC.insert(gameC.end(), opt.begin(), opt.end());
    for (auto& s : listSources(p.srcDir, {".c"})) add(s, false, gameC);

    // 第三方（永遠最佳化）
    std::vector<std::string> third = {"-std=gnu17", "-O2", "-w", "-ffp-contract=off", "-I", u8(ctx.root / "third_party" / "box2d" / "src")};
    add(ctx.root / "third_party" / "stb_impl.c", false, third);
    for (auto& s : listSources(ctx.root / "third_party" / "box2d" / "src", {".c"})) add(s, false, third);

    step("編譯 %zu 個原始檔（%d 個平行工作）", units.size(), ctx.jobs);
    bool rebuilt = false;
    if (!compileAll(ctx, units, rebuilt)) return false;

    // ---- 連結 ----
    const fs::path linked = android ? buildDir / "libmain.so" : outDir / path(p.name + ".exe");
    bool needLink = rebuilt || mtime(linked) == fs::file_time_type::min();
    for (auto& u : units)
        if (mtime(u.obj) > mtime(linked)) needLink = true;
    if (needLink) {
        step("連結 %s", u8(linked.filename()).c_str());
        std::vector<std::string> args = {zig, "c++", "-target", base[1], "-fno-sanitize=all"};
        for (auto& u : units) args.push_back(u8(u.obj));
        args.push_back("-o");
        args.push_back(u8(linked));
        if (android) {
            for (auto& f : {"-shared", "-Wl,-soname,libmain.so", "-Wl,-z,max-page-size=16384", "-Wl,--gc-sections"}) args.push_back(f);
            args.push_back("-L" + u8(androidLib));
            for (auto& l : {"-landroid", "-llog", "-lEGL", "-lGLESv3", "-laaudio", "-lm", "-ldl"}) args.push_back(l);
        } else {
            for (auto& l : {"-lopengl32", "-lgdi32", "-luser32", "-lole32", "-lshell32"}) args.push_back(l);
            // debug 版顯示主控台視窗方便看 log；release 版純視窗程式
            args.push_back(release ? "-Wl,--subsystem,windows" : "-Wl,--subsystem,console");
        }
        if (release) args.push_back("-s");
        std::string output;
        int code = run(args, &output);
        if (!output.empty()) std::fputs(output.c_str(), stderr);
        if (code != 0) { fail("連結失敗"); return false; }
    } else {
        info("  連結結果是最新的");
    }

    // ---- 打包 ----
    if (!android) {
        step("打包資源 → data.pak");
        if (!writePak(p.assetsDir, outDir / "data.pak")) return false;
        artifact = linked;
        return true;
    }

    step("產生 APK");
    std::vector<ApkFile> files;
    ApkManifest m;
    m.package = p.package;
    m.label = p.title;
    m.versionName = p.version;
    m.versionCode = p.versionCode;
    m.orientation = p.orientation;
    m.debuggable = !release;
    files.push_back({"AndroidManifest.xml", buildBinaryManifest(m), true, 4});
    ApkFile lib;
    lib.name = "lib/arm64-v8a/libmain.so";
    if (!readFile(linked, lib.data)) { fail("讀取 libmain.so 失敗"); return false; }
    files.push_back(std::move(lib));
    if (fs::exists(p.assetsDir)) {
        std::vector<fs::path> assets;
        for (auto& e : fs::recursive_directory_iterator(p.assetsDir, ec))
            if (e.is_regular_file()) assets.push_back(e.path());
        std::sort(assets.begin(), assets.end());
        for (auto& a : assets) {
            ApkFile f;
            f.name = "assets/" + u8(fs::relative(a, p.assetsDir));
            if (!readFile(a, f.data)) { fail("無法讀取 %s", u8(a).c_str()); return false; }
            f.compress = !isCompressedMedia(f.name);
            files.push_back(std::move(f));
        }
    }
    SigningKey key;
    if (!loadOrCreateDebugKey(ctx.cache / "keys" / "debug.key", key)) { fail("無法建立簽章金鑰"); return false; }
    artifact = outDir / path(p.name + ".apk");
    if (!writeSignedApk(artifact, std::move(files), key)) { fail("寫入 APK 失敗"); return false; }
    if (release) warn("release 版目前也使用 debug 金鑰簽章；上架 Google Play 前需要正式金鑰（之後會支援）");
    return true;
}

} // namespace uni::cli
