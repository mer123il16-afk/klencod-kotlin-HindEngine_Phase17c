// يبني مشروع «ASHEN FRONT» جاهزاً من الأصول (GLB فقط) + سكربتات Lua. الاستعمال:
//   hind_ashen_builder <مجلد_الأصول_models> <مجلد_السكربتات> <مجلد_المشروع_الناتج>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <iostream>
#include "hind/Component.h"
#include "hind/EngineSession.h"
#include "hind/editor/EditorApi.h"
#include "hind/import/ImportManager.h"
using namespace hind;
namespace stdfs = std::filesystem;

static EditorApi* g_api;
static Json call(const std::string& cmd, const Json& a) {
    Json out; std::string raw = g_api->call(cmd, a.dump());
    if (!Json::parse(raw, out, nullptr) || !out.at("ok").asBool()) { std::fprintf(stderr, "فشل %s: %s\n", cmd.c_str(), raw.c_str()); std::exit(2); }
    return out;
}
static Json arr3(float x, float y, float z) { Json a = Json::array(); a.push(Json((double)x)); a.push(Json((double)y)); a.push(Json((double)z)); return a; }
static std::string create(const std::string& name, const std::string& parent = "", const std::string& prim = "") {
    Json a = Json::object(); a.set("name", Json(name)); if (!parent.empty()) a.set("parent", Json(parent)); if (!prim.empty()) a.set("primitive", Json(prim));
    return call("create", a).at("id").asString();
}
static void place(const std::string& id, Vec3 p, Vec3 rot = {0, 0, 0}, Vec3 sc = {1, 1, 1}) {
    Json a = Json::object(); a.set("id", Json(id)); a.set("position", arr3(p.x, p.y, p.z)); a.set("rotationEuler", arr3(rot.x, rot.y, rot.z)); a.set("scale", arr3(sc.x, sc.y, sc.z)); call("setTransform", a);
}
static int addComp(const std::string& id, const std::string& type) {
    Json a = Json::object(); a.set("id", Json(id)); a.set("type", Json(type)); call("addComponent", a);
    Json i = Json::object(); i.set("id", Json(id)); Json ins = call("inspector", i); int idx = -1;
    for (size_t k = 0; k < ins.at("components").size(); ++k) if (ins.at("components")[k].at("type").asString() == type) idx = ins.at("components")[k].at("index").asInt();
    return idx;
}
static void setComp(const std::string& id, int idx, const Json& data) { Json a = Json::object(); a.set("id", Json(id)); a.set("index", Json(idx)); a.set("data", data); call("setComponent", a); }
static void importOne(Project& pr, const std::string& rel) {
    ScanReport sr; pr.assets().scan(sr); const AssetRecord* r = pr.assets().findByPath(rel);
    if (!r) { std::fprintf(stderr, "لم يُعثر على %s\n", rel.c_str()); std::exit(2); }
    AssetImportResult ir = importAsset(pr, *r, true);
    std::printf("استيراد %s: %s\n", rel.c_str(), (ir.status == ImportStatus::Imported || ir.status == ImportStatus::Partial) ? "تم" : "فشل");
    if (!(ir.status == ImportStatus::Imported || ir.status == ImportStatus::Partial)) std::exit(2);
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: models scripts out\n"); return 1; }
    stdfs::path models = argv[1], scripts = argv[2], out = argv[3];
    stdfs::remove_all(out);
    registerBuiltinComponents();
    EngineSession s; EditorApi api(s); g_api = &api;
    { Json a = Json::object(); a.set("path", Json(out.string())); a.set("name", Json("ASHEN FRONT")); call("project.create", a); }
    stdfs::create_directories(out / "Assets/Models"); stdfs::create_directories(out / "Assets/Scripts");
    stdfs::copy_file(models / "military_base.glb", out / "Assets/Models/military_base.glb");
    stdfs::copy_file(models / "soldier_lite.glb", out / "Assets/Models/soldier_lite.glb");
    for (auto n : {"Player", "Bot"}) { Json a = Json::object(); a.set("name", Json(n)); call("script.create", a); }
    std::string playerGuid, botGuid;
    for (auto n : {"Player", "Bot"}) {
        std::ifstream f(scripts / (std::string(n) + ".lua"), std::ios::binary); std::string text((std::istreambuf_iterator<char>(f)), {});
        if (text.empty()) { std::fprintf(stderr, "سكربت فارغ %s\n", n); return 2; }
        Json w = Json::object(); w.set("path", Json(std::string("Assets/Scripts/") + n + ".lua")); w.set("text", Json(text)); call("script.write", w);
    }
    { Json a = Json::object(); a.set("name", Json("Player_")); }
    importOne(*s.project(), "Assets/Models/military_base.glb");
    importOne(*s.project(), "Assets/Models/soldier_lite.glb");
    { ScanReport sr; s.project()->assets().scan(sr);
      const AssetRecord* p = s.project()->assets().findByPath("Assets/Scripts/Player.lua"); const AssetRecord* b = s.project()->assets().findByPath("Assets/Scripts/Bot.lua");
      if (!p || !b) return 2; playerGuid = p->guid.toString(); botGuid = b->guid.toString(); }

    // الخريطة + أرضية اصطدام + سماء
    Json mi = Json::object(); mi.set("asset", Json("Assets/Models/military_base.glb")); mi.set("name", Json("Map")); mi.set("colliders", Json(true));
    Json mr = call("model.instantiate", mi); std::printf("الخريطة: أجزاء=%d مصادمات=%d\n", mr.at("parts").asInt(), mr.at("colliders").asInt());
    std::string ground = create("Ground"); place(ground, {-5, -0.5f, -2}, {0, 0, 0}, {70, 1, 46}); addComp(ground, "BoxCollider");
    std::string sun = create("Sun"); { int li = addComp(sun, "Light"); Json d = Json::object(); d.set("intensity", Json(2.4)); d.set("castShadows", Json(true)); setComp(sun, li, d); place(sun, {0, 20, 0}, {-48, 35, 0}); }
    std::string cam = create("Main Camera"); addComp(cam, "Camera"); place(cam, {0, 6, 10}, {-20, 0, 0});

    // مواقع حرة للأعداء: نفحص تقاطع الصندوق مع كل BoxCollider للخريطة
    struct Box { Vec3 mn, mx; }; std::vector<Box> boxes;
    for (GameObject* g : s.scene().traverse()) if (auto* bc = g->getComponent<BoxCollider>()) {
        if (g->name() == "Ground") continue; Mat4 w = g->worldMatrix(); Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
        for (int k = 0; k < 8; ++k) { Vec3 c = bc->center + Vec3{(k & 1 ? 0.5f : -0.5f) * bc->size.x, (k & 2 ? 0.5f : -0.5f) * bc->size.y, (k & 4 ? 0.5f : -0.5f) * bc->size.z}; Vec3 p = w.transformPoint(c);
            mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)}; mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)}; }
        boxes.push_back({mn, mx}); }
    auto free = [&](float x, float z, float r) { for (auto& b : boxes) if (x > b.mn.x - r && x < b.mx.x + r && z > b.mn.z - r && z < b.mx.z + r && b.mx.y > 0.2f && b.mn.y < 2.2f) return false; return true; };
    Vec3 spawn{0, 1.0f, 0}; if (!free(0, 0, 1.2f)) { std::fprintf(stderr, "نقطة ظهور اللاعب محجوبة\n"); return 3; }
    std::vector<Vec3> bots;
    for (float z = -17; z <= 12 && bots.size() < 7; z += 1.5f) for (float x = -18; x <= 8.5f && bots.size() < 7; x += 1.5f) {
        if (!free(x, z, 1.1f)) continue; if (std::hypot(x - spawn.x, z - spawn.z) < 11) continue;
        bool far = true; for (auto& b : bots) if (std::hypot(x - b.x, z - b.z) < 6) far = false;
        if (far) bots.push_back({x, 0.9f, z});
    }
    std::printf("أعداء: %zu\n", bots.size()); if (bots.size() < 4) { std::fprintf(stderr, "مواقع قليلة\n"); return 3; }

    auto soldier = [&](const std::string& parent, const std::string& nm) {
        Json a = Json::object(); a.set("asset", Json("Assets/Models/soldier_lite.glb")); a.set("name", Json(nm)); a.set("parent", Json(parent)); a.set("colliders", Json(false)); a.set("clip", Json("idle_loop"));
        std::string id = call("model.instantiate", a).at("id").asString(); place(id, {0, -0.9f, 0}, {0, 180, 0}, {0.95f, 0.95f, 0.95f}); };
    std::string pl = create("Player"); place(pl, spawn); addComp(pl, "CharacterController");
    { int si = addComp(pl, "Script"); Json d = Json::object(); d.set("source", Json(playerGuid)); setComp(pl, si, d); }
    soldier(pl, "Soldier");
    for (size_t i = 0; i < bots.size(); ++i) {
        std::string b = create("Bot" + std::to_string(i + 1)); place(b, bots[i]);
        int bi = addComp(b, "BoxCollider"); Json d = Json::object(); d.set("size", arr3(0.7f, 1.8f, 0.7f)); setComp(b, bi, d);
        int si = addComp(b, "Script"); Json sd = Json::object(); sd.set("source", Json(botGuid)); setComp(b, si, sd);
        soldier(b, "Soldier");
    }
    call("project.save", Json::object());
    std::printf("تم بناء المشروع في %s\n", out.c_str());
    return 0;
}
