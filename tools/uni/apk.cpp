// APK 產生器：不需要 Android SDK / aapt2 / apksigner / Java
//   1. AXML：自己產生二進位 AndroidManifest.xml
//   2. ZIP：自己寫（deflate 用 stb 的壓縮器）
//   3. 簽章：APK Signature Scheme v2，ECDSA P-256 + SHA-256（micro-ecc）
#include "apk.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

extern "C" {
#include "uECC.h"
unsigned char* stbi_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality);
}

namespace uni::cli {

// ============================================================ 位元組工具

namespace {

struct Bytes {
    std::vector<uint8_t> v;
    void u8(uint8_t x) { v.push_back(x); }
    void u16(uint16_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }
    void u32(uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (i * 8))); }
    void u64(uint64_t x) { for (int i = 0; i < 8; ++i) v.push_back(uint8_t(x >> (i * 8))); }
    void raw(const void* p, size_t n) { auto b = static_cast<const uint8_t*>(p); v.insert(v.end(), b, b + n); }
    void raw(const std::vector<uint8_t>& o) { v.insert(v.end(), o.begin(), o.end()); }
    void put32(size_t at, uint32_t x) { for (int i = 0; i < 4; ++i) v[at + i] = uint8_t(x >> (i * 8)); }
    size_t size() const { return v.size(); }
};

// 長度前綴（u32）的區塊
std::vector<uint8_t> lp(const std::vector<uint8_t>& body) {
    Bytes b;
    b.u32(static_cast<uint32_t>(body.size()));
    b.raw(body);
    return b.v;
}

} // namespace

// ============================================================ AXML

namespace {

constexpr uint32_t kNoEntry = 0xFFFFFFFF;
constexpr const char* kAndroidNs = "http://schemas.android.com/apk/res/android";

enum : uint8_t { TYPE_REFERENCE = 0x01, TYPE_STRING = 0x03, TYPE_INT_DEC = 0x10, TYPE_INT_HEX = 0x11, TYPE_INT_BOOLEAN = 0x12 };

// android.R.attr
const std::map<std::string, uint32_t> kAttrIds = {
    {"theme", 0x01010000}, {"label", 0x01010001}, {"icon", 0x01010002}, {"name", 0x01010003},
    {"hasCode", 0x0101000c}, {"debuggable", 0x0101000f}, {"exported", 0x01010010},
    {"screenOrientation", 0x0101001e}, {"configChanges", 0x0101001f}, {"value", 0x01010024},
    {"minSdkVersion", 0x0101020c}, {"versionCode", 0x0101021b}, {"versionName", 0x0101021c},
    {"targetSdkVersion", 0x01010270}, {"glEsVersion", 0x01010281}, {"required", 0x0101028e},
    {"extractNativeLibs", 0x010104ea},
};

struct Attr {
    bool androidNs = true;
    std::string name;
    uint8_t type = TYPE_STRING;
    std::string str;
    uint32_t data = 0;
};

struct Node {
    std::string tag;
    std::vector<Attr> attrs;
    std::vector<Node> children;
};

Attr sAttr(const std::string& n, const std::string& v) { Attr a; a.name = n; a.str = v; return a; }
Attr iAttr(const std::string& n, uint32_t v, uint8_t t = TYPE_INT_DEC) { Attr a; a.name = n; a.type = t; a.data = v; return a; }
Attr bAttr(const std::string& n, bool v) { return iAttr(n, v ? 0xFFFFFFFFu : 0u, TYPE_INT_BOOLEAN); }

class AxmlWriter {
public:
    std::vector<uint8_t> write(const Node& root) {
        // 字串池：先放有資源 ID 的屬性名稱（順序必須與 resource map 一致）
        collectAttrNames(root);
        for (auto& n : resNames_) index(n);
        index("android");
        index(kAndroidNs);
        collectStrings(root);

        Bytes body;
        writePool(body);
        writeResMap(body);
        // start namespace
        body.u16(0x0100); body.u16(16); body.u32(24); body.u32(1); body.u32(kNoEntry);
        body.u32(index("android")); body.u32(index(kAndroidNs));
        writeNode(body, root);
        body.u16(0x0101); body.u16(16); body.u32(24); body.u32(1); body.u32(kNoEntry);
        body.u32(index("android")); body.u32(index(kAndroidNs));

        Bytes out;
        out.u16(0x0003); out.u16(8); out.u32(static_cast<uint32_t>(8 + body.size()));
        out.raw(body.v);
        return out.v;
    }

private:
    std::vector<std::string> strings_;
    std::map<std::string, uint32_t> lookup_;
    std::vector<std::string> resNames_;

    uint32_t index(const std::string& s) {
        auto it = lookup_.find(s);
        if (it != lookup_.end()) return it->second;
        uint32_t i = static_cast<uint32_t>(strings_.size());
        strings_.push_back(s);
        lookup_[s] = i;
        return i;
    }

    void collectAttrNames(const Node& n) {
        for (auto& a : n.attrs)
            if (a.androidNs && kAttrIds.count(a.name) &&
                std::find(resNames_.begin(), resNames_.end(), a.name) == resNames_.end())
                resNames_.push_back(a.name);
        for (auto& c : n.children) collectAttrNames(c);
    }

    void collectStrings(const Node& n) {
        index(n.tag);
        for (auto& a : n.attrs) {
            index(a.name);
            if (a.type == TYPE_STRING) index(a.str);
        }
        for (auto& c : n.children) collectStrings(c);
    }

    void writePool(Bytes& b) {
        Bytes data;
        std::vector<uint32_t> offsets;
        for (auto& s : strings_) {
            offsets.push_back(static_cast<uint32_t>(data.size()));
            std::u16string w = utf8to16(s);
            if (w.size() > 0x7FFF) {
                data.u16(static_cast<uint16_t>(0x8000 | (w.size() >> 16)));
                data.u16(static_cast<uint16_t>(w.size() & 0xFFFF));
            } else {
                data.u16(static_cast<uint16_t>(w.size()));
            }
            for (char16_t c : w) data.u16(c);
            data.u16(0);
        }
        while (data.size() % 4) data.u8(0);
        const uint32_t headerSize = 28;
        const uint32_t stringsStart = headerSize + 4 * static_cast<uint32_t>(strings_.size());
        b.u16(0x0001); b.u16(headerSize);
        b.u32(stringsStart + static_cast<uint32_t>(data.size()));
        b.u32(static_cast<uint32_t>(strings_.size())); b.u32(0);  // string / style count
        b.u32(0);  // flags: UTF-16
        b.u32(stringsStart); b.u32(0);
        for (auto o : offsets) b.u32(o);
        b.raw(data.v);
    }

    void writeResMap(Bytes& b) {
        b.u16(0x0180); b.u16(8); b.u32(static_cast<uint32_t>(8 + 4 * resNames_.size()));
        for (auto& n : resNames_) b.u32(kAttrIds.at(n));
    }

    void writeNode(Bytes& b, const Node& n) {
        std::vector<Attr> attrs = n.attrs;
        // 有資源 ID 的屬性依 ID 排序在前
        std::stable_sort(attrs.begin(), attrs.end(), [](const Attr& x, const Attr& y) {
            uint32_t ix = x.androidNs && kAttrIds.count(x.name) ? kAttrIds.at(x.name) : 0xFFFFFFFF;
            uint32_t iy = y.androidNs && kAttrIds.count(y.name) ? kAttrIds.at(y.name) : 0xFFFFFFFF;
            return ix < iy;
        });
        const uint32_t size = 16 + 20 + 20 * static_cast<uint32_t>(attrs.size());
        b.u16(0x0102); b.u16(16); b.u32(size); b.u32(1); b.u32(kNoEntry);
        b.u32(kNoEntry); b.u32(index(n.tag));
        b.u16(20); b.u16(20); b.u16(static_cast<uint16_t>(attrs.size()));
        b.u16(0); b.u16(0); b.u16(0);
        for (auto& a : attrs) {
            b.u32(a.androidNs ? index(kAndroidNs) : kNoEntry);
            b.u32(index(a.name));
            b.u32(a.type == TYPE_STRING ? index(a.str) : kNoEntry);
            b.u16(8); b.u8(0); b.u8(a.type);
            b.u32(a.type == TYPE_STRING ? index(a.str) : a.data);
        }
        for (auto& c : n.children) writeNode(b, c);
        b.u16(0x0103); b.u16(16); b.u32(24); b.u32(1); b.u32(kNoEntry);
        b.u32(kNoEntry); b.u32(index(n.tag));
    }
};

} // namespace

std::vector<uint8_t> buildBinaryManifest(const ApkManifest& m) {
    uint32_t orientation = 6;  // sensorLandscape
    if (m.orientation == "portrait") orientation = 7;       // sensorPortrait
    else if (m.orientation == "any") orientation = 10;      // fullSensor

    Node manifest{"manifest", {}, {}};
    Attr pkg = sAttr("package", m.package);
    pkg.androidNs = false;
    manifest.attrs = {pkg, iAttr("versionCode", static_cast<uint32_t>(m.versionCode)), sAttr("versionName", m.versionName)};

    manifest.children.push_back({"uses-sdk", {iAttr("minSdkVersion", static_cast<uint32_t>(m.minSdk)),
                                              iAttr("targetSdkVersion", static_cast<uint32_t>(m.targetSdk))}, {}});
    manifest.children.push_back({"uses-feature", {iAttr("glEsVersion", 0x00030000, TYPE_INT_HEX), bAttr("required", true)}, {}});

    Node activity{"activity",
                  {sAttr("name", "android.app.NativeActivity"), bAttr("exported", true),
                   iAttr("screenOrientation", orientation),
                   // orientation|keyboardHidden|keyboard|screenSize|smallestScreenSize|screenLayout|uiMode|density
                   iAttr("configChanges", 0x1FB0, TYPE_INT_HEX),
                   iAttr("theme", 0x0103000a, TYPE_REFERENCE)},  // @android:style/Theme.Black.NoTitleBar.Fullscreen
                  {}};
    activity.children.push_back({"meta-data", {sAttr("name", "android.app.lib_name"), sAttr("value", m.libName)}, {}});
    activity.children.push_back({"intent-filter", {},
                                 {{"action", {sAttr("name", "android.intent.action.MAIN")}, {}},
                                  {"category", {sAttr("name", "android.intent.category.LAUNCHER")}, {}}}});

    Node app{"application", {sAttr("label", m.label), bAttr("hasCode", false), bAttr("extractNativeLibs", true)}, {}};
    if (m.debuggable) app.attrs.push_back(bAttr("debuggable", true));
    app.children.push_back(activity);
    manifest.children.push_back(app);

    return AxmlWriter().write(manifest);
}

// ============================================================ DER / X.509

namespace {

std::vector<uint8_t> der(uint8_t tag, const std::vector<uint8_t>& content) {
    std::vector<uint8_t> out{tag};
    size_t n = content.size();
    if (n < 0x80) {
        out.push_back(uint8_t(n));
    } else {
        std::vector<uint8_t> len;
        while (n) { len.insert(len.begin(), uint8_t(n & 0xFF)); n >>= 8; }
        out.push_back(uint8_t(0x80 | len.size()));
        out.insert(out.end(), len.begin(), len.end());
    }
    out.insert(out.end(), content.begin(), content.end());
    return out;
}

std::vector<uint8_t> cat(std::initializer_list<std::vector<uint8_t>> parts) {
    std::vector<uint8_t> out;
    for (auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

std::vector<uint8_t> seq(std::initializer_list<std::vector<uint8_t>> parts) { return der(0x30, cat(parts)); }

std::vector<uint8_t> derUInt(const uint8_t* bigEndian, size_t n) {
    size_t i = 0;
    while (i + 1 < n && bigEndian[i] == 0) ++i;
    std::vector<uint8_t> v(bigEndian + i, bigEndian + n);
    if (v[0] & 0x80) v.insert(v.begin(), 0);
    return der(0x02, v);
}

std::vector<uint8_t> oid(std::initializer_list<uint8_t> encoded) { return der(0x06, std::vector<uint8_t>(encoded)); }

const auto kOidEcdsaSha256 = [] { return oid({0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02}); };
const auto kOidEcPublicKey = [] { return oid({0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01}); };
const auto kOidPrime256v1 = [] { return oid({0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07}); };

std::vector<uint8_t> ecdsaSign(const uint8_t priv[32], const void* data, size_t size) {
    uint8_t hash[32];
    sha256(data, size, hash);
    uint8_t sig[64];
    uECC_sign(priv, hash, 32, sig, uECC_secp256r1());
    return seq({derUInt(sig, 32), derUInt(sig + 32, 32)});
}

int rng(uint8_t* dest, unsigned size) { return randomBytes(dest, size) ? 1 : 0; }

void buildCert(SigningKey& key) {
    std::vector<uint8_t> point{0x04};
    point.insert(point.end(), key.pub, key.pub + 64);
    std::vector<uint8_t> bitstr{0x00};
    bitstr.insert(bitstr.end(), point.begin(), point.end());
    key.spkiDer = seq({seq({kOidEcPublicKey(), kOidPrime256v1()}), der(0x03, bitstr)});

    auto cn = std::string("UniEngine Debug");
    auto name = seq({der(0x31, seq({oid({0x55, 0x04, 0x03}), der(0x0C, std::vector<uint8_t>(cn.begin(), cn.end()))}))});
    auto t0 = std::string("250101000000Z");
    auto t1 = std::string("20991231235959Z");
    auto validity = seq({der(0x17, std::vector<uint8_t>(t0.begin(), t0.end())),
                         der(0x18, std::vector<uint8_t>(t1.begin(), t1.end()))});
    uint8_t serial[8];
    std::memcpy(serial, key.pub, 8);
    serial[0] &= 0x7F;
    serial[0] |= 0x01;

    auto tbs = seq({der(0xA0, der(0x02, {0x02})), derUInt(serial, 8), seq({kOidEcdsaSha256()}),
                    name, validity, name, key.spkiDer});
    auto sig = ecdsaSign(key.priv, tbs.data(), tbs.size());
    std::vector<uint8_t> sigBits{0x00};
    sigBits.insert(sigBits.end(), sig.begin(), sig.end());
    key.certDer = seq({tbs, seq({kOidEcdsaSha256()}), der(0x03, sigBits)});
}

} // namespace

bool loadOrCreateDebugKey(const fs::path& keyFile, SigningKey& key) {
    uECC_set_rng(rng);
    std::vector<uint8_t> stored;
    if (readFile(keyFile, stored) && stored.size() == 96) {
        std::memcpy(key.priv, stored.data(), 32);
        std::memcpy(key.pub, stored.data() + 32, 64);
    } else {
        if (!uECC_make_key(key.pub, key.priv, uECC_secp256r1())) return false;
        std::vector<uint8_t> out(key.priv, key.priv + 32);
        out.insert(out.end(), key.pub, key.pub + 64);
        if (!writeFile(keyFile, out.data(), out.size())) return false;
        info("已建立 debug 簽章金鑰: %s", u8(keyFile).c_str());
    }
    buildCert(key);
    return true;
}

// ============================================================ ZIP + v2 簽章

namespace {

std::vector<uint8_t> rawDeflate(const std::vector<uint8_t>& in) {
    int len = 0;
    unsigned char* z = stbi_zlib_compress(const_cast<unsigned char*>(in.data()), static_cast<int>(in.size()), &len, 8);
    if (!z || len < 6) {
        if (z) free(z);
        return {};
    }
    std::vector<uint8_t> out(z + 2, z + len - 4);  // 去掉 zlib 標頭與 adler32
    free(z);
    return out;
}

// 1MB 分塊摘要（APK Signature Scheme v2）
void chunkDigests(const uint8_t* data, size_t size, std::vector<uint8_t>& digests, uint32_t& count) {
    const size_t kChunk = 1024 * 1024;
    for (size_t off = 0; off < size; off += kChunk) {
        size_t n = std::min(kChunk, size - off);
        uint8_t prefix[5] = {0xa5, uint8_t(n), uint8_t(n >> 8), uint8_t(n >> 16), uint8_t(n >> 24)};
        Sha256 h;
        h.update(prefix, 5);
        h.update(data + off, n);
        uint8_t d[32];
        h.final(d);
        digests.insert(digests.end(), d, d + 32);
        ++count;
    }
}

} // namespace

bool writeSignedApk(const fs::path& out, std::vector<ApkFile> files, const SigningKey& key) {
    Bytes zip;
    Bytes cd;
    const uint16_t dosTime = 0, dosDate = (45 << 9) | (1 << 5) | 1;  // 2025-01-01

    for (auto& f : files) {
        std::vector<uint8_t> payload;
        uint16_t method = 0;
        if (f.compress && f.data.size() > 64) {
            payload = rawDeflate(f.data);
            if (!payload.empty() && payload.size() < f.data.size()) method = 8;
        }
        if (method == 0) payload = f.data;

        const uint32_t crc = crc32(f.data.data(), f.data.size());
        const uint32_t localOffset = static_cast<uint32_t>(zip.size());
        // 未壓縮的檔案要對齊（zipalign）：用 extra 欄位補齊
        size_t headerEnd = localOffset + 30 + f.name.size();
        uint16_t extraLen = 0;
        if (method == 0 && f.align > 1) extraLen = static_cast<uint16_t>((f.align - headerEnd % f.align) % f.align);

        zip.u32(0x04034b50); zip.u16(20); zip.u16(0x0800 /*UTF-8*/); zip.u16(method);
        zip.u16(dosTime); zip.u16(dosDate); zip.u32(crc);
        zip.u32(static_cast<uint32_t>(payload.size())); zip.u32(static_cast<uint32_t>(f.data.size()));
        zip.u16(static_cast<uint16_t>(f.name.size())); zip.u16(extraLen);
        zip.raw(f.name.data(), f.name.size());
        for (uint16_t i = 0; i < extraLen; ++i) zip.u8(0);
        zip.raw(payload);

        cd.u32(0x02014b50); cd.u16(20); cd.u16(20); cd.u16(0x0800); cd.u16(method);
        cd.u16(dosTime); cd.u16(dosDate); cd.u32(crc);
        cd.u32(static_cast<uint32_t>(payload.size())); cd.u32(static_cast<uint32_t>(f.data.size()));
        cd.u16(static_cast<uint16_t>(f.name.size())); cd.u16(0); cd.u16(0); cd.u16(0); cd.u16(0);
        cd.u32(0); cd.u32(localOffset);
        cd.raw(f.name.data(), f.name.size());
    }

    const uint32_t cdOffset = static_cast<uint32_t>(zip.size());
    Bytes eocd;
    eocd.u32(0x06054b50); eocd.u16(0); eocd.u16(0);
    eocd.u16(static_cast<uint16_t>(files.size())); eocd.u16(static_cast<uint16_t>(files.size()));
    eocd.u32(static_cast<uint32_t>(cd.size())); eocd.u32(cdOffset); eocd.u16(0);

    // ---- 計算 v2 摘要：zip 內容 + central directory + EOCD ----
    std::vector<uint8_t> digests;
    uint32_t chunks = 0;
    chunkDigests(zip.v.data(), zip.size(), digests, chunks);
    chunkDigests(cd.v.data(), cd.size(), digests, chunks);
    chunkDigests(eocd.v.data(), eocd.size(), digests, chunks);
    uint8_t top[32];
    {
        uint8_t prefix[5] = {0x5a, uint8_t(chunks), uint8_t(chunks >> 8), uint8_t(chunks >> 16), uint8_t(chunks >> 24)};
        Sha256 h;
        h.update(prefix, 5);
        h.update(digests.data(), digests.size());
        h.final(top);
    }

    const uint32_t kAlgEcdsaSha256 = 0x0201;
    Bytes digestEntry;
    digestEntry.u32(kAlgEcdsaSha256);
    digestEntry.raw(lp(std::vector<uint8_t>(top, top + 32)));

    Bytes signedData;
    signedData.raw(lp(lp(digestEntry.v)));       // digests
    signedData.raw(lp(lp(key.certDer)));         // certificates
    signedData.raw(lp({}));                      // additional attributes

    auto signature = ecdsaSign(key.priv, signedData.v.data(), signedData.size());
    Bytes sigEntry;
    sigEntry.u32(kAlgEcdsaSha256);
    sigEntry.raw(lp(signature));

    Bytes signer;
    signer.raw(lp(signedData.v));
    signer.raw(lp(lp(sigEntry.v)));
    signer.raw(lp(key.spkiDer));

    std::vector<uint8_t> v2Value = lp(lp(signer.v));

    Bytes block;
    const uint64_t pairLen = 4 + v2Value.size();
    const uint64_t blockSize = 8 + pairLen + 8 + 16;  // pairs + size + magic
    block.u64(blockSize);
    block.u64(pairLen);
    block.u32(0x7109871a);
    block.raw(v2Value);
    block.u64(blockSize);
    block.raw("APK Sig Block 42", 16);

    // 寫入：內容 + 簽章區塊 + central directory + EOCD（CD 位移要更新）
    eocd.put32(16, static_cast<uint32_t>(cdOffset + block.size()));
    Bytes apk;
    apk.v.reserve(zip.size() + block.size() + cd.size() + eocd.size());
    apk.raw(zip.v);
    apk.raw(block.v);
    apk.raw(cd.v);
    apk.raw(eocd.v);
    return writeFile(out, apk.v.data(), apk.size());
}

} // namespace uni::cli
