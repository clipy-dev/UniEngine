// uni — UniEngine 命令列工具
//   uni build [windows|android|all] [遊戲] [--release]
//   uni run [遊戲]            建置並執行 Windows 版
//   uni install [遊戲]        建置 APK 並用 adb 安裝到手機（需要 adb）
//   uni new <名稱>            建立新遊戲
//   uni pack [遊戲]           只打包 data.pak
//   uni clean [遊戲]          清除建置暫存
//   uni info                  顯示工具鏈資訊
#include "build.h"
#include "util.h"

#include <cctype>
#include <cstring>
#include <thread>

using namespace uni::cli;

namespace {

void usage() {
    info("UniEngine 命令列工具\n");
    info("用法:");
    info("  uni build [windows|android|all] [遊戲] [--release]   產生 .exe / .apk（預設 all）");
    info("  uni run [遊戲]                                       建置並執行 Windows 版");
    info("  uni install [遊戲]                                   建置並安裝 APK 到手機（需要 adb）");
    info("  uni new <名稱>                                       建立新遊戲 games/<名稱>");
    info("  uni pack [遊戲]                                      打包 data.pak");
    info("  uni clean [遊戲]                                     清除建置暫存");
    info("  uni info                                             顯示工具鏈資訊");
    info("\n選項: --release  -j <數量>  -v (顯示完整指令)");
    info("輸出位置: out/<遊戲>/windows/  out/<遊戲>/android/");
}

std::string defaultGame(const Context& ctx) {
    // 在 games/<x>/ 底下執行時用該遊戲；否則只有一個遊戲時用它；否則 sample
    std::error_code ec;
    fs::path cwd = fs::current_path(ec);
    fs::path games = ctx.root / "games";
    auto rel = fs::relative(cwd, games, ec);
    if (!ec && !rel.empty() && u8(rel).rfind("..", 0) != 0 && u8(rel) != ".") return u8(*rel.begin());
    std::vector<std::string> all;
    for (auto& e : fs::directory_iterator(games, ec))
        if (fs::exists(e.path() / "game.ini")) all.push_back(u8(e.path().filename()));
    if (all.size() == 1) return all[0];
    return "sample";
}

fs::path findRoot() {
    std::string env = getEnv("UNI_ROOT");
    if (!env.empty()) return path(env);
    // <root>/.uni/bin/uni(.exe)
    return executablePath().parent_path().parent_path().parent_path();
}

fs::path findZig(const fs::path& root) {
    std::string env = getEnv("UNI_ZIG");
    if (!env.empty()) return path(env);
#ifdef _WIN32
    return root / ".uni" / "zig" / "zig.exe";
#else
    return root / ".uni" / "zig" / "zig";
#endif
}

bool validName(const std::string& n) {
    if (n.empty()) return false;
    for (char c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) return false;
    return true;
}

int cmdNew(const Context& ctx, const std::string& name) {
    if (!validName(name)) { fail("名稱只能用英文字母、數字、- 和 _"); return 1; }
    const fs::path dir = ctx.root / "games" / path(name);
    if (fs::exists(dir)) { fail("已經存在: %s", u8(dir).c_str()); return 1; }
    std::string pkgId = name;
    for (auto& c : pkgId) if (c == '-') c = '_';
    writeText(dir / "game.ini",
              "[game]\n"
              "name = " + name + "\n"
              "title = " + name + "\n"
              "package = dev.uniengine." + pkgId + "\n"
              "version = 0.1.0\n"
              "version_code = 1\n"
              "orientation = landscape   ; landscape | portrait | any\n\n"
              "[build]\n"
              "sources = src\n"
              "assets = assets\n");
    writeText(dir / "src" / "main.cpp",
              "#include \"uni/engine.h\"\n\n"
              "class Game final : public uni::Game {\n"
              "public:\n"
              "    uni::GameConfig config() override {\n"
              "        uni::GameConfig c;\n"
              "        c.title = \"" + name + "\";\n"
              "        return c;\n"
              "    }\n\n"
              "    void onUpdate(uni::Engine& e, float dt) override {\n"
              "        if (e.input().keyPressed(uni::Key::Back)) e.quit();\n"
              "        x_ += 60.0f * dt;\n"
              "        if (x_ > e.width()) x_ = -16.0f;\n"
              "    }\n\n"
              "    void onRender(uni::Engine& e, uni::Renderer2D& r, float) override {\n"
              "        r.rect({x_, e.height() * 0.5f - 8.0f, 16.0f, 16.0f}, uni::Color::hex(0xF2C14E));\n"
              "        r.text(e.defaultFont(), \"Hello UniEngine!\", {8, 8}, 12, uni::colors::White);\n"
              "    }\n\n"
              "private:\n"
              "    float x_ = 0.0f;\n"
              "};\n\n"
              "uni::Game* uni::createGame() { return new Game(); }\n");
    writeText(dir / "assets" / "README.txt", "把圖片、音效、字型放在這個資料夾。\n");
    step("已建立 games/%s", name.c_str());
    info("  建置: uni build all %s", name.c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    initConsole();
    std::vector<std::string> args;
    bool release = false;
    Context ctx;
    ctx.jobs = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--release") release = true;
        else if (a == "-v" || a == "--verbose") ctx.verbose = true;
        else if (a == "-j" && i + 1 < argc) ctx.jobs = std::atoi(argv[++i]);
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else args.push_back(a);
    }
    if (args.empty()) { usage(); return 0; }

    ctx.root = findRoot();
    ctx.cache = ctx.root / ".uni";
    ctx.zig = findZig(ctx.root);
    if (!fs::exists(ctx.root / "engine" / "uni" / "engine.h")) {
        fail("找不到 UniEngine 根目錄（%s）", u8(ctx.root).c_str());
        return 1;
    }

    const std::string cmd = args[0];
    auto arg = [&](size_t i) { return i < args.size() ? args[i] : std::string(); };

    if (cmd == "info") {
        info("UniEngine 根目錄: %s", u8(ctx.root).c_str());
        info("Zig:            %s", u8(ctx.zig).c_str());
        std::string ver;
        run({u8(ctx.zig), "version"}, &ver);
        info("Zig 版本:       %s", trim(ver).c_str());
        info("Android sysroot: %s", u8(ctx.root / "toolchain" / "android" / "sysroot").c_str());
        info("平行工作數:     %d", ctx.jobs);
        return 0;
    }
    if (cmd == "new") return cmdNew(ctx, arg(1));

    if (!fs::exists(ctx.zig)) {
        fail("找不到 zig: %s（請透過 uni.bat / ./uni 執行，會自動下載）", u8(ctx.zig).c_str());
        return 1;
    }

    if (cmd == "build") {
        std::string which = arg(1), game = arg(2);
        if (which != "windows" && which != "android" && which != "all") { game = which; which = "all"; }
        if (game.empty()) game = defaultGame(ctx);
        Project p;
        if (!loadProject(ctx, game, p)) return 1;
        std::vector<Target> targets;
        if (which == "windows" || which == "all") targets.push_back(Target::Windows);
        if (which == "android" || which == "all") targets.push_back(Target::Android);
        std::vector<fs::path> results;
        for (auto t : targets) {
            fs::path artifact;
            if (!build(ctx, p, t, release, artifact)) return 1;
            results.push_back(artifact);
        }
        step("完成");
        for (auto& r : results) info("  %s", u8(fs::relative(r, ctx.root)).c_str());
        return 0;
    }
    if (cmd == "pack") {
        Project p;
        if (!loadProject(ctx, arg(1).empty() ? defaultGame(ctx) : arg(1), p)) return 1;
        fs::path out = ctx.root / "out" / path(p.id) / "windows" / "data.pak";
        if (!writePak(p.assetsDir, out)) return 1;
        step("已打包 %s", u8(fs::relative(out, ctx.root)).c_str());
        return 0;
    }
    if (cmd == "run") {
        Project p;
        if (!loadProject(ctx, arg(1).empty() ? defaultGame(ctx) : arg(1), p)) return 1;
        fs::path exe;
        if (!build(ctx, p, Target::Windows, release, exe)) return 1;
#ifdef _WIN32
        step("執行 %s", u8(exe.filename()).c_str());
        std::error_code ec;
        fs::current_path(exe.parent_path(), ec);
        return run({u8(exe)});
#else
        warn("目前的系統不是 Windows，無法直接執行 .exe：%s", u8(exe).c_str());
        return 0;
#endif
    }
    if (cmd == "install") {
        Project p;
        if (!loadProject(ctx, arg(1).empty() ? defaultGame(ctx) : arg(1), p)) return 1;
        fs::path apk;
        if (!build(ctx, p, Target::Android, release, apk)) return 1;
        step("安裝到手機（adb）");
        std::string out;
        if (run({"adb", "version"}, &out) != 0) {
            fail("找不到 adb。也可以直接把 %s 傳到手機上安裝。", u8(fs::relative(apk, ctx.root)).c_str());
            return 1;
        }
        if (run({"adb", "install", "-r", u8(apk)}) != 0) return 1;
        return run({"adb", "shell", "am", "start", "-n", p.package + "/android.app.NativeActivity"});
    }
    if (cmd == "clean") {
        std::error_code ec;
        fs::path target = arg(1).empty() ? ctx.cache / "build" : ctx.cache / "build" / path(arg(1));
        fs::remove_all(target, ec);
        step("已清除 %s", u8(fs::relative(target, ctx.root)).c_str());
        return 0;
    }

    fail("未知指令: %s", cmd.c_str());
    usage();
    return 1;
}
