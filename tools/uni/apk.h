#pragma once
#include "util.h"

#include <string>
#include <vector>

namespace uni::cli {

struct ApkManifest {
    std::string package;
    std::string label;
    std::string versionName = "0.1.0";
    int versionCode = 1;
    int minSdk = 26;
    int targetSdk = 35;
    std::string orientation = "landscape";  // landscape | portrait | any
    bool debuggable = true;
    std::string libName = "main";
};

struct ApkFile {
    std::string name;            // zip 內路徑，例如 "assets/a.png"
    std::vector<uint8_t> data;
    bool compress = true;
    uint32_t align = 4;          // 未壓縮時的對齊
};

// 產生二進位 AndroidManifest.xml（AXML）
std::vector<uint8_t> buildBinaryManifest(const ApkManifest& m);

// ECDSA P-256 簽章金鑰（自動產生並保存）
struct SigningKey {
    uint8_t priv[32];
    uint8_t pub[64];
    std::vector<uint8_t> certDer;
    std::vector<uint8_t> spkiDer;   // SubjectPublicKeyInfo
};
bool loadOrCreateDebugKey(const fs::path& keyFile, SigningKey& key);

// 打包 zip + APK Signature Scheme v2
bool writeSignedApk(const fs::path& out, std::vector<ApkFile> files, const SigningKey& key);

} // namespace uni::cli
