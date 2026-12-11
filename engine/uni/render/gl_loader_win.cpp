#include "uni/render/gl.h"
#include "uni/core/log.h"

#define UNI_GL_DEFINE(ret, name, args) PFN_uni_##name name = nullptr;
UNI_GL_FUNCS(UNI_GL_DEFINE)
#undef UNI_GL_DEFINE

namespace {

void* getProc(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    // 部分驅動對失敗回傳 1/2/3/-1 而不是 NULL
    auto v = reinterpret_cast<intptr_t>(p);
    if (v == 0 || v == 1 || v == 2 || v == 3 || v == -1) {
        static HMODULE gl = LoadLibraryW(L"opengl32.dll");
        p = reinterpret_cast<void*>(GetProcAddress(gl, name));
    }
    return p;
}

} // namespace

namespace uni::gl {

bool load() {
    bool ok = true;
#define UNI_GL_LOAD(ret, name, args)                                        \
    name = reinterpret_cast<PFN_uni_##name>(getProc(#name));                \
    if (!name) { UNI_ERROR("OpenGL function missing: %s", #name); ok = false; }
    UNI_GL_FUNCS(UNI_GL_LOAD)
#undef UNI_GL_LOAD
    return ok;
}

} // namespace uni::gl
