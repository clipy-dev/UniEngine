#pragma once
#include "util.h"

namespace uni::cli {

struct Context {
    fs::path root;   // UniEngine repo 根目錄
    fs::path zig;    // zig 執行檔
    fs::path cache;  // <root>/.uni
    int jobs = 4;
    bool verbose = false;
};

struct Project {
    std::string id;           // 資料夾名稱 games/<id>
    fs::path dir;
    std::string name;         // 輸出檔名
    std::string title;        // App 名稱
    std::string package;      // Android 套件名稱
    std::string version = "0.1.0";
    int versionCode = 1;
    std::string orientation = "landscape";
    fs::path srcDir;
    fs::path assetsDir;
};

enum class Target { Windows, Android };

const char* targetName(Target t);
bool loadProject(const Context& ctx, const std::string& id, Project& out);
bool build(const Context& ctx, const Project& p, Target t, bool release, fs::path& artifact);
bool writePak(const fs::path& assetsDir, const fs::path& out);

} // namespace uni::cli
