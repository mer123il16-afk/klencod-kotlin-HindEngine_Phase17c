// نموذج GLB متعدد الأجزاء: استيراد → model.instantiate → عرض حقيقي بالألوان والخامة المضمّنة.
#include <cstdlib>
#include <fstream>

#include "../PngWriter.h"
#include "../TestFramework.h"
#include "GlTestUtil.h"
#include "hind/Component.h"
#include "hind/EngineSession.h"
#include "hind/editor/EditorApi.h"
#include "hind/import/ImportManager.h"
#include "hind/render/SceneRenderer.h"

using namespace hind;
namespace stdfs = std::filesystem;
#define NEED_GL() do { if (!glCtx().ok) { std::printf("    SKIP (%s)\n", glCtx().info.c_str()); return; } } while (0)

namespace {
void pu32(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s.push_back((char)((v >> (8 * i)) & 255)); }
void pu16(std::string& s, uint16_t v) { s.push_back((char)(v & 255)); s.push_back((char)(v >> 8)); }
void pf(std::string& s, float f) { uint32_t u; std::memcpy(&u, &f, 4); pu32(s, u); }
std::string glb(const std::string& jsonIn, const std::string& bin) {
    std::string j = jsonIn; while (j.size() % 4) j.push_back(' ');
    std::string b = bin; while (b.size() % 4) b.push_back('\0');
    std::string s = "glTF"; pu32(s, 2); pu32(s, 12 + 8 + (uint32_t)j.size() + 8 + (uint32_t)b.size());
    pu32(s, (uint32_t)j.size()); s += "JSON"; s += j; pu32(s, (uint32_t)b.size()); s += std::string("BIN\0", 4); s += b; return s;
}
Json okj(EditorApi& a, const std::string& c, const std::string& args) { return a.call(c, [&] { Json j; Json::parse(args, j); return j; }()); }
bool isOk(const Json& j) { return j.at("ok").asBool(false); }
}  // namespace

// مربعان بعرض 2 يمين ويسار: الأيسر مادة حمراء، الأيمن مادة بخامة PNG مضمّنة خضراء.
static std::string twoQuadGlb() {
    std::string bin;
    auto quad = [&](float cx) {   // 4 رؤوس: pos(48) + uv(32) + idx(12) = 92 بايت
        float p[12] = {cx - 1, -1, 0, cx + 1, -1, 0, cx + 1, 1, 0, cx - 1, 1, 0}; for (float f : p) pf(bin, f);
        float uv[8] = {0, 1, 1, 1, 1, 0, 0, 0}; for (float f : uv) pf(bin, f);
        for (uint16_t i : {0, 1, 2, 0, 2, 3}) pu16(bin, i);
    };
    quad(0); quad(0);
    std::vector<uint8_t> png = testpng::encode(1, 1, 8, 6, {0, 255, 0, 255}, 4);
    size_t pngOff = bin.size(); bin.append(png.begin(), png.end());
    std::string j =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],"
        "\"nodes\":[{\"mesh\":0,\"name\":\"Left\",\"translation\":[-1.2,0,0]},{\"mesh\":1,\"name\":\"Right\",\"translation\":[1.2,0,0]}],"
        "\"materials\":[{\"name\":\"Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1],\"metallicFactor\":0,\"roughnessFactor\":0.8}},"
        "{\"name\":\"Tex\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0},\"metallicFactor\":0,\"roughnessFactor\":0.8}}],"
        "\"textures\":[{\"source\":0}],\"images\":[{\"bufferView\":6,\"mimeType\":\"image/png\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":1},\"indices\":2,\"material\":0}]},"
        "{\"primitives\":[{\"attributes\":{\"POSITION\":3,\"TEXCOORD_0\":4},\"indices\":5,\"material\":1}]}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[-1,-1,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},{\"bufferView\":2,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[-1,-1,0],\"max\":[1,1,0]},"
        "{\"bufferView\":4,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},{\"bufferView\":5,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":32},{\"buffer\":0,\"byteOffset\":80,\"byteLength\":12},"
        "{\"buffer\":0,\"byteOffset\":92,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":140,\"byteLength\":32},{\"buffer\":0,\"byteOffset\":172,\"byteLength\":12},"
        "{\"buffer\":0,\"byteOffset\":" + std::to_string(pngOff) + ",\"byteLength\":" + std::to_string(png.size()) + "}],"
        "\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}]}";
    return glb(j, bin);
}

static void setupAndRender(const stdfs::path& glbSrc, const std::string& args, const std::function<void(EngineSession&, EditorApi&, GlRenderer&, SceneRenderer&)>& body) {
    TempDir d; EngineSession s; EditorApi api(s); registerBuiltinComponents();
    CHECK(isOk(okj(api, "project.create", "{\"path\":\"" + (d.path / "p").string() + "\",\"name\":\"G\"}")));
    stdfs::create_directories(d.path / "p/Assets");
    stdfs::copy_file(glbSrc, d.path / "p/Assets/m.glb");
    ScanReport sr0; s.project()->assets().scan(sr0);
    const AssetRecord* rec = s.project()->assets().findByPath("Assets/m.glb"); CHECK(rec != nullptr); if (!rec) return;
    AssetImportResult ir = importAsset(*s.project(), *rec, true); CHECK(ir.status == ImportStatus::Imported || ir.status == ImportStatus::Partial);
    Json r = okj(api, "model.instantiate", args); CHECK(isOk(r)); if (!isOk(r)) return;
    GlRenderer gl; std::string e; CHECK(gl.init(&e)); SceneRenderer sr(gl); sr.setProject(s.project());
    body(s, api, gl, sr);
}

TEST(gl_glb_multipart_model_renders_each_part_with_its_material) {
    NEED_GL();
    TempDir tmp; { std::ofstream f(tmp.path / "m.glb", std::ios::binary); std::string g = twoQuadGlb(); f.write(g.data(), (std::streamsize)g.size()); }
    setupAndRender(tmp.path / "m.glb", R"({"asset":"Assets/m.glb","name":"Two","colliders":true})", [&](EngineSession& s, EditorApi& api, GlRenderer&, SceneRenderer& sr) {
        GameObject* root = nullptr; for (GameObject* g : s.scene().traverse()) if (g->name() == "Two") root = g;
        CHECK(root != nullptr); if (!root) return;
        CHECK_EQ(root->children().size(), 2u);
        for (GameObject* c : root->children()) { CHECK(c->getComponent<BoxCollider>() != nullptr); CHECK(c->getComponent<MeshRenderer>()->part >= 0); }
        GameObject* cam = s.scene().createObject("Cam"); cam->addComponent<Camera>(); cam->transform.position = {0, 0, 6};
        GameObject* l = s.scene().createObject("L"); auto* lc = l->addComponent<Light>(); lc->intensity = 3; lc->castShadows = false;
        const int W = 128, H = 64; SceneRenderInfo info;
        CHECK(sr.renderGame(s.scene(), W, H, 0, &info)); CHECK_EQ(info.objects, 2); CHECK_EQ(info.missingMeshes, 0);
        auto px = readPixels(W, H);
        Vec3 left = pxCol(px, W, 57, 26), right = pxCol(px, W, 70, 26);
        CHECK(left.x > 0.4f && left.y < 0.15f && left.z < 0.15f);          // أحمر
        CHECK(right.y > 0.4f && right.x < 0.15f && right.z < 0.15f);       // أخضر من الخامة المضمّنة
        (void)api;
    });
}

// فحص يدوي بملف حقيقي: HIND_PROBE_GLB=/path/to.glb HIND_PROBE_OUT=/tmp/x.ppm (يُتخطّى افتراضياً)
TEST(probe_render_real_glb_if_requested) {
    const char* g = std::getenv("HIND_PROBE_GLB"); if (!g) return; NEED_GL();
    setupAndRender(g, R"({"asset":"Assets/m.glb","name":"Model","colliders":true})", [&](EngineSession& s, EditorApi& api, GlRenderer&, SceneRenderer& sr) {
        Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f}; int n = 0, cols = 0;
        for (GameObject* o : s.scene().traverse()) { if (o->getComponent<MeshRenderer>()) { Vec3 p = o->worldMatrix().transformPoint({0, 0, 0}); mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)}; mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)}; ++n; } if (o->getComponent<BoxCollider>()) ++cols; }
        std::printf("    parts=%d colliders=%d bounds (%.1f %.1f %.1f)-(%.1f %.1f %.1f)\n", n, cols, mn.x, mn.y, mn.z, mx.x, mx.y, mx.z);
        Vec3 c = (mn + mx) * 0.5f; float R = std::max(mx.x - mn.x, mx.z - mn.z) * 0.6f + 5;
        GameObject* cam = s.scene().createObject("Cam"); cam->addComponent<Camera>()->fovDeg = 55; cam->transform.position = {c.x + R * 0.5f, c.y + R * 0.7f, c.z + R * 0.9f};
        { Vec3 d = (c - cam->transform.position).normalized(); float yaw = std::atan2(-d.x, -d.z) * 57.2957795f, pitch = std::asin(d.y) * 57.2957795f;
          cam->transform.rotation = Quat::fromAxisAngle({0, 1, 0}, yaw * 0.0174532925f) * Quat::fromAxisAngle({1, 0, 0}, pitch * 0.0174532925f); }
        GameObject* l = s.scene().createObject("Sun"); auto* lc = l->addComponent<Light>(); lc->intensity = 3; lc->castShadows = false; l->transform.rotation = Quat::fromEulerDeg({-50, 30, 0});
        const int W = 960, H = 540; SceneRenderInfo info;
        sr.renderGame(s.scene(), W, H, 0, &info);
        std::printf("    objects=%d missing=%d warnings=%zu\n", info.objects, info.missingMeshes, info.warnings.size());
        for (size_t i = 0; i < info.warnings.size() && i < 5; ++i) std::printf("    warn: %s\n", info.warnings[i].c_str());
        auto px = readPixels(W, H);
        const char* out = std::getenv("HIND_PROBE_OUT");
        if (out) { std::ofstream f(out, std::ios::binary); f << "P6\n" << W << " " << H << "\n255\n"; for (int y = H - 1; y >= 0; --y) for (int x = 0; x < W; ++x) { f.put((char)px[(y * W + x) * 4]); f.put((char)px[(y * W + x) * 4 + 1]); f.put((char)px[(y * W + x) * 4 + 2]); } }
        (void)api;
    });
}

// يعرض لقطة لعب حقيقية من مشروع ASHEN FRONT: HIND_ASHEN_PROJECT=<مجلد> HIND_PROBE_OUT=<ملف.ppm> HIND_GL_W/H
TEST(probe_render_ashen_gameplay_frame) {
    const char* pj = std::getenv("HIND_ASHEN_PROJECT"); if (!pj) return; NEED_GL();
    TempDir d; stdfs::copy(pj, d.path / "p", stdfs::copy_options::recursive);
    EngineSession s; EditorApi api(s); registerBuiltinComponents();
    CHECK(isOk(okj(api, "project.open", "{\"path\":\"" + (d.path / "p").string() + "\"}"))); CHECK(isOk(okj(api, "play.start", "{}")));
    GlRenderer gl; std::string e; CHECK(gl.init(&e)); SceneRenderer sr(gl); sr.setProject(s.project()); if (!std::getenv("HIND_NO_ENV")) sr.setEnvironment(SceneRenderer::daylight());
    GameObject* b = api.playScene()->findByName("Bot1"); GameObject* p = api.playScene()->findByName("Player"); CHECK(b && p); if (!b || !p) return;
    p->transform.position = b->transform.position + Vec3{0, 0.1f, 6};
    for (int i = 0; i < 60; ++i) api.call(std::string("play.step"), std::string("{\"dt\":0.0166667}"));

    SceneRenderInfo info; const int W = std::getenv("HIND_GL_W") ? std::atoi(std::getenv("HIND_GL_W")) : 128, H = std::getenv("HIND_GL_H") ? std::atoi(std::getenv("HIND_GL_H")) : 128;
    CHECK(sr.renderEditor(*api.playScene(), api.viewCamera(), W, H, 0, &info));
    std::printf("    objects=%d missing=%d warnings=%zu\n", info.objects, info.missingMeshes, info.warnings.size());
    auto px = readPixels(W, H); const char* out = std::getenv("HIND_PROBE_OUT");
    if (out) { std::ofstream f(out, std::ios::binary); f << "P6\n" << W << " " << H << "\n255\n"; for (int y = H - 1; y >= 0; --y) for (int x = 0; x < W; ++x) { f.put((char)px[(y * W + x) * 4]); f.put((char)px[(y * W + x) * 4 + 1]); f.put((char)px[(y * W + x) * 4 + 2]); } }
}

// الجندي يتحرك فعلاً: نفس الكاميرا، زمنان مختلفان من مقطع المشي ⇒ صورتان مختلفتان؛ ومقطع الموت يختلف عن الوقوف.
TEST(ashen_soldier_skeletal_animation_changes_rendered_pixels) {
    const char* pj = std::getenv("HIND_ASHEN_PROJECT"); if (!pj) return; NEED_GL();
    TempDir d; stdfs::copy(pj, d.path / "p", stdfs::copy_options::recursive);
    EngineSession s; EditorApi api(s); registerBuiltinComponents();
    CHECK(isOk(okj(api, "project.open", "{\"path\":\"" + (d.path / "p").string() + "\"}"))); CHECK(isOk(okj(api, "play.start", "{}")));
    GlRenderer gl; std::string e; CHECK(gl.init(&e)); SceneRenderer sr(gl); sr.setProject(s.project());
    const int W = 128, H = 128;
    GameObject* p = api.playScene()->findByName("Player"); CHECK(p != nullptr); if (!p) return;
    GameObject* sol = nullptr; for (GameObject* c : p->children()) if (c->getComponent<SkeletalAnimator>()) sol = c;
    CHECK(sol != nullptr); if (!sol) return;
    auto shot = [&](const char* clip, float t, bool loop) {
        api.call(std::string("play.step"), std::string("{\"dt\":0.0166667}"));          // السكربت قد يبدّل المقطع؛ نفرض المقطع بعد الخطوة مباشرة
        auto* sa = sol->getComponent<SkeletalAnimator>(); sa->clip = clip; sa->time = t; sa->loop = loop; sa->fade = 1.0f; sa->prevClip.clear();
        SceneRenderInfo info; sr.renderEditor(*api.playScene(), api.viewCamera(), W, H, 0, &info); return readPixels(W, H);
    };
    auto diff = [&](const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) { int n = 0; for (size_t i = 0; i + 3 < a.size() && i < b.size(); i += 4) if (std::abs(a[i] - b[i]) + std::abs(a[i + 1] - b[i + 1]) + std::abs(a[i + 2] - b[i + 2]) > 30) ++n; return n; };
    auto idle = shot("idle_loop", 0.5f, true);
    auto w1 = shot("walk_loop", 0.1f, true);
    auto w2 = shot("walk_loop", 0.5f, true);
    auto dead = shot("death", 1.5f, false);
    std::printf("    diff idle/walk=%d walk/walk=%d idle/death=%d\n", diff(idle, w1), diff(w1, w2), diff(idle, dead));
    CHECK(diff(w1, w2) > 40);
    CHECK(diff(idle, dead) > 150);
    auto dead2 = shot("death", 9.0f, false);       // مقطع غير متكرر يثبت على آخر إطار
    CHECK_EQ(diff(dead, dead2), 0);
    if (const char* out = std::getenv("HIND_ANIM_OUT")) { std::ofstream f(out, std::ios::binary); f << "P6\n" << W * 4 << " " << H << "\n255\n";
        const std::vector<unsigned char>* imgs[4] = {&idle, &w1, &w2, &dead};
        for (int y = H - 1; y >= 0; --y) for (int k = 0; k < 4; ++k) for (int x = 0; x < W; ++x) { size_t o = ((size_t)y * W + x) * 4; f.put((char)(*imgs[k])[o]); f.put((char)(*imgs[k])[o + 1]); f.put((char)(*imgs[k])[o + 2]); } }
}
