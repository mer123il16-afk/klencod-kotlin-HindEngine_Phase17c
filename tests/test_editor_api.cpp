#include <fstream>
#include "TestFramework.h"
#include "hind/editor/EditorApi.h"

using namespace hind;

static Json call(EditorApi& api, const std::string& cmd, const std::string& args = "") {
    Json out;
    std::string err;
    std::string raw = api.call(cmd, args);
    if (!Json::parse(raw, out, &err)) { std::printf("    bad json from %s: %s\n", cmd.c_str(), raw.c_str()); return Json(); }
    return out;
}
static bool ok(const Json& j) { return j.at("ok").asBool(); }

TEST(api_requires_project) {
    EngineSession s;
    EditorApi api(s);
    CHECK(!ok(call(api, "create", R"({"name":"A"})")));
    CHECK(!ok(call(api, "hierarchy")));
    CHECK(ok(call(api, "status")));
    CHECK(!call(api, "status").at("hasProject").asBool());
}

TEST(api_rejects_bad_input) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    CHECK(!ok(call(api, "nonsense")));
    CHECK(!ok(call(api, "create", "{not json")));
    CHECK(!ok(call(api, "select", R"({"id":"zz"})")));
    CHECK(!ok(call(api, "select", R"({"id":"00000000000000000000000000000001"})")));
    CHECK(!ok(call(api, "setTool", R"({"tool":"laser"})")));
    CHECK(!ok(call(api, "setTransform", R"({"id":"abc","position":[1,2,3]})")));
    CHECK(!ok(call(api, "undo")));  // لا شيء للتراجع
    CHECK(!ok(call(api, "layout.setSceneFraction", R"({"value":5})")));
    CHECK(!ok(call(api, "layout.setLanguage", R"({"language":"zz"})")));
    CHECK(!call(api, "create", R"({"name":""})").at("error").asString().empty());
}

TEST(api_full_editing_flow_with_persistence) {
    TempDir d;
    std::string path = (d.path / "p").string();
    std::string camId;
    {
        EngineSession s;
        EditorApi api(s);
        CHECK(ok(call(api, "project.create", R"({"path":")" + path + R"(","name":"Game"})")));
        Json h = call(api, "hierarchy");
        CHECK_EQ(h.at("nodes").size(), 2u);
        CHECK_EQ(h.at("nodes")[0].at("name").asString(), std::string("Main Camera"));
        camId = h.at("nodes")[0].at("id").asString();

        Json c = call(api, "create", R"({"name":"Player"})");
        CHECK(ok(c));
        std::string pid = c.at("id").asString();
        CHECK(call(api, "status").at("dirty").asBool());
        CHECK(ok(call(api, "setTransform", R"({"id":")" + pid + R"(","position":[1,2,3],"rotationEuler":[0,90,0],"scale":[2,2,2]})")));
        Json insp = call(api, "inspector", R"({"id":")" + pid + R"("})");
        CHECK_NEAR(insp.at("transform").at("position")[1].asNumber(), 2, 1e-6);
        CHECK_NEAR(insp.at("transform").at("rotationEuler")[1].asNumber(), 90, 1e-3);
        CHECK(ok(call(api, "addComponent", R"({"id":")" + pid + R"(","type":"Rigidbody"})")));
        CHECK(ok(call(api, "setComponent", R"({"id":")" + pid + R"(","index":0,"data":{"mass":70}})")));
        CHECK(!ok(call(api, "setComponent", R"({"id":")" + pid + R"(","index":0,"data":{"mass":"heavy"}})")));
        CHECK(ok(call(api, "reparent", R"({"id":")" + pid + R"(","parent":")" + camId + R"("})")));
        CHECK_EQ(call(api, "hierarchy").at("nodes")[1].at("depth").asInt(), 1);
        CHECK(ok(call(api, "undo")));  // تراجع عن reparent
        CHECK_EQ(call(api, "hierarchy").at("nodes")[1].at("depth").asInt(), 0);
        CHECK(call(api, "status").at("canRedo").asBool());
        CHECK(ok(call(api, "redo")));
        CHECK(ok(call(api, "project.save")));
        CHECK(!call(api, "status").at("dirty").asBool());
        CHECK(ok(call(api, "layout.setSceneFraction", R"({"value":0.4})")));
        CHECK(ok(call(api, "layout.setLanguage", R"({"language":"en"})")));
        CHECK(ok(call(api, "layout.moveTab", R"({"id":"console","order":0})")));
        CHECK(ok(call(api, "project.close")));
    }
    EngineSession s2;
    EditorApi api2(s2);
    CHECK(ok(call(api2, "project.open", R"({"path":")" + path + R"("})")));
    Json h = call(api2, "hierarchy");
    CHECK_EQ(h.at("nodes").size(), 3u);
    CHECK_EQ(h.at("nodes")[1].at("name").asString(), std::string("Player"));
    CHECK_EQ(h.at("nodes")[1].at("depth").asInt(), 1);  // ابن الكاميرا كما حُفظ
    std::string pid = h.at("nodes")[1].at("id").asString();
    Json insp = call(api2, "inspector", R"({"id":")" + pid + R"("})");
    CHECK_NEAR(insp.at("components")[0].at("data").at("mass").asNumber(), 70, 1e-6);
    Json lay = call(api2, "layout.get").at("layout");
    CHECK_NEAR(lay.at("sceneFraction").asNumber(), 0.4, 1e-6);
    CHECK_EQ(lay.at("language").asString(), std::string("en"));
    CHECK_EQ(lay.at("panels")[0].at("id").asString(), std::string("console"));
    CHECK(!call(api2, "status").at("dirty").asBool());
    CHECK(!call(api2, "status").at("canUndo").asBool());  // تاريخ جديد لكل جلسة
}

TEST(api_touch_editing_via_scene_view) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    Json c = call(api, "create", R"({"name":"Box"})");
    std::string id = c.at("id").asString();
    Editor& ed = s.editor();
    ed.camera.yawDeg = 0; ed.camera.pitchDeg = 0; ed.camera.target = {0, 0, 0}; ed.camera.distance = 20;
    // نقرة على المركز تلتقط الصندوق (الكاميرا الافتراضية في المشهد عند z=-10 لكنها خلفنا)
    ed.clearSelection();
    float sx, sy;
    ed.camera.project({0, 0, 0}, 800, 600, sx, sy);
    Json p = call(api, "pick", "{\"x\":" + std::to_string(sx) + ",\"y\":" + std::to_string(sy) + ",\"w\":800,\"h\":600}");
    CHECK(ok(p));
    CHECK(!p.at("id").asString().empty());
    // اللقطة اختارت شيئاً (الصندوق أو الكاميرا الافتراضية)؛ نختار الصندوق صراحة ثم نسحب
    CHECK(ok(call(api, "select", R"({"id":")" + id + R"("})")));
    GizmoFrame f = ed.gizmoFrame(s.scene().findById(Guid{}) ? nullptr : ed.primary());
    float x0, y0, x1, y1;
    ed.camera.project(f.origin + Vec3(f.size * 0.5f, 0, 0), 800, 600, x0, y0);
    ed.camera.project(f.origin + Vec3(f.size * 0.5f + 3, 0, 0), 800, 600, x1, y1);
    CHECK(ok(call(api, "gizmo.begin", "{\"x\":" + std::to_string(x0) + ",\"y\":" + std::to_string(y0) + ",\"w\":800,\"h\":600}")));
    CHECK(ok(call(api, "gizmo.drag", "{\"x\":" + std::to_string(x1) + ",\"y\":" + std::to_string(y1) + ",\"w\":800,\"h\":600}")));
    CHECK(ok(call(api, "gizmo.end")));
    Json insp = call(api, "inspector", R"({"id":")" + id + R"("})");
    CHECK_NEAR(insp.at("transform").at("position")[0].asNumber(), 3, 0.05);
    CHECK_EQ(call(api, "status").at("undoLabel").asString(), std::string("تحويل"));
    CHECK(!ok(call(api, "gizmo.begin", R"({"x":1,"y":1,"w":800,"h":600})")));
    CHECK(call(api, "camera.orbit", R"({"dx":10,"dy":5})").at("ok").asBool());
    CHECK(!api.renderLines(800, 600).empty());
}

TEST(api_assets_and_console) {
    TempDir d;
    EngineSession s;
    EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    std::ofstream(d.path / "p/Assets/Textures/t.png") << "x";
    Json r = call(api, "project.scan");
    CHECK(ok(r));
    CHECK_EQ(r.at("summary").asString().find("جديد: 1") != std::string::npos, true);
    Json l = call(api, "assets.list", R"({"type":"Texture"})");
    CHECK_EQ(l.at("assets").size(), 1u);
    CHECK_EQ(l.at("assets")[0].at("path").asString(), std::string("Assets/Textures/t.png"));
    CHECK(call(api, "console").at("entries").size() > 0);
    CHECK(ok(call(api, "console.clear")));
    CHECK_EQ(call(api, "console").at("entries").size(), 0u);
}

TEST(session_recovered_scene_is_dirty) {
    TempDir d;
    std::string path = (d.path / "p").string();
    {
        EngineSession s;
        CHECK(s.createProject(path, "G").ok);
        CHECK(s.editor().createObject("Unsaved").ok);
        s.closeProject();
        std::ofstream(d.path / "p/Library/session.lock") << "999999999";
    }
    EngineSession s2;
    CHECK(s2.openProject(path).ok);
    CHECK(s2.dirty());  // المستعاد لم يُحفظ بعد
    CHECK(s2.save().ok);
    CHECK(!s2.dirty());
}

#include "hind/Component.h"
#include "hind/render/Builtin.h"
TEST(api_create_primitive_is_one_undo_step_with_mesh_renderer) {
    TempDir d; EngineSession s; EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    size_t before = s.scene().objectCount();
    Json r = call(api, "create", R"({"name":"My Sphere","primitive":"sphere"})");
    CHECK(ok(r));
    CHECK_EQ(s.scene().objectCount(), before + 1);
    GameObject* g = s.scene().findByName("My Sphere");
    CHECK(g != nullptr);
    if (g) {
        auto* mr = g->getComponent<MeshRenderer>();
        CHECK(mr != nullptr);
        if (mr) { BuiltinMesh k; CHECK(isBuiltinMeshGuid(mr->mesh, &k)); CHECK(k == BuiltinMesh::Sphere); }
        CHECK_EQ(r.at("id").asString(), g->id().toString());
    }
    CHECK(ok(call(api, "undo")));
    CHECK_EQ(s.scene().objectCount(), before);       // خطوة تراجع واحدة تزيل الكائن بمكوّنه
    CHECK(ok(call(api, "redo")));
    CHECK(s.scene().findByName("My Sphere") != nullptr);
    CHECK(s.scene().findByName("My Sphere")->getComponent<MeshRenderer>() != nullptr);
}
TEST(api_create_primitive_rejects_unknown_kind) {
    TempDir d; EngineSession s; EditorApi api(s);
    CHECK(ok(call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})")));
    size_t before = s.scene().objectCount();
    Json r = call(api, "create", R"({"name":"X","primitive":"teapot"})");
    CHECK(!ok(r)); CHECK(!r.at("error").asString().empty());
    CHECK_EQ(s.scene().objectCount(), before);
}

// ---------------------------------------------------------------- Prefab عبر الواجهة
#include "hind/Prefab.h"
namespace {
struct PFx {
    TempDir d; EngineSession s; EditorApi api{s};
    PFx() { call(api, "project.create", R"({"path":")" + (d.path / "p").string() + R"(","name":"G"})"); registerBuiltinComponents(); }
    GameObject* tree() {   // Car > {Body, Seat}
        GameObject* r = s.scene().createObject("Car"); r->transform.position = {1, 0, 0};
        s.scene().createObject("Body", r)->addComponent<MeshRenderer>()->mesh = Guid::generate();
        s.scene().createObject("Seat", r);
        return r;
    }
    Json create(GameObject* g, const std::string& name = "") {
        Json a = Json::object(); a.set("id", Json(g->id().toString())); if (!name.empty()) a.set("name", Json(name));
        return call(api, "prefab.create", a.dump());
    }
};
}  // namespace
TEST(api_prefab_create_writes_asset_links_source_and_rejects_overwrite_and_bad_names) {
    PFx f; GameObject* car = f.tree();
    Json r = f.create(car, "Car"); CHECK(ok(r));
    CHECK(std::filesystem::exists(f.d.path / "p/Assets/Prefabs/Car.hprefab"));
    auto* rec = f.s.project()->assets().findByPath("Assets/Prefabs/Car.hprefab");
    CHECK(rec != nullptr); if (rec) { CHECK(rec->type == AssetType::Prefab); CHECK_EQ(r.at("guid").asString(), rec->guid.toString()); }
    auto* pi = car->getComponent<PrefabInstance>(); CHECK(pi != nullptr); if (pi && rec) CHECK(pi->source == rec->guid);
    CHECK(!ok(f.create(car, "Car")));                       // لا استبدال صامت
    for (const char* bad : {"../x", "a/b", ".hidden", "a\\b"}) CHECK(!ok(f.create(f.s.scene().createObject("T"), bad)));
    CHECK(!ok(call(f.api, "prefab.create", R"({"id":"00000000000000000000000000000001"})")));
}
TEST(api_prefab_instantiate_by_guid_and_path_with_undo) {
    PFx f; GameObject* car = f.tree(); Json c = f.create(car, "Car"); CHECK(ok(c));
    size_t n = f.s.scene().objectCount();
    Json a = Json::object(); a.set("asset", Json(c.at("guid").asString()));
    Json r = call(f.api, "prefab.instantiate", a.dump()); CHECK(ok(r));
    CHECK_EQ(f.s.scene().objectCount(), n + 3);
    GameObject* inst = f.s.scene().findById([&] { Guid g; Guid::parse(r.at("id").asString(), g); return g; }());
    CHECK(inst != nullptr); if (inst) { CHECK(inst != car); CHECK(inst->getComponent<PrefabInstance>() != nullptr); CHECK_EQ(inst->children().size(), 2u); }
    CHECK(ok(call(f.api, "undo"))); CHECK_EQ(f.s.scene().objectCount(), n);
    CHECK(ok(call(f.api, "redo"))); CHECK_EQ(f.s.scene().objectCount(), n + 3);
    CHECK(ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Car.hprefab"})"))); CHECK_EQ(f.s.scene().objectCount(), n + 6);
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Nope.hprefab"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"../../etc/passwd"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({})")));
}
TEST(api_prefab_instantiate_corrupt_asset_fails_cleanly) {
    PFx f; { std::ofstream o(f.d.path / "p/Assets/Bad.hprefab"); o << "{not json"; }
    { std::ofstream o(f.d.path / "p/Assets/Empty.hprefab"); o << R"({"format":"hindprefab","version":1,"objects":[]})"; }
    size_t n = f.s.scene().objectCount();
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Bad.hprefab"})")));
    CHECK(!ok(call(f.api, "prefab.instantiate", R"({"asset":"Assets/Empty.hprefab"})")));
    CHECK_EQ(f.s.scene().objectCount(), n);
}
TEST(api_prefab_instantiate_under_parent) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    GameObject* h = f.s.scene().createObject("Holder");
    Json a = Json::object(); a.set("asset", Json("Assets/Prefabs/Car.hprefab")); a.set("parent", Json(h->id().toString()));
    CHECK(ok(call(f.api, "prefab.instantiate", a.dump()))); CHECK_EQ(h->children().size(), 1u);
    a.set("parent", Json("zz")); CHECK(!ok(call(f.api, "prefab.instantiate", a.dump())));
}
TEST(api_prefab_unpack_removes_link_only) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    Json a = Json::object(); a.set("id", Json(car->id().toString()));
    CHECK(ok(call(f.api, "prefab.unpack", a.dump()))); CHECK(car->getComponent<PrefabInstance>() == nullptr); CHECK_EQ(car->children().size(), 2u);
    CHECK(!ok(call(f.api, "prefab.unpack", a.dump())));       // لم يعد نسخة
    CHECK(ok(call(f.api, "undo"))); CHECK(car->getComponent<PrefabInstance>() != nullptr);
}
TEST(api_prefab_apply_updates_asset_and_new_instances_see_it) {
    PFx f; GameObject* car = f.tree(); CHECK(ok(f.create(car, "Car")));
    car->children()[1]->transform.position = {9, 8, 7};                    // تعديل على Seat
    Json a = Json::object(); a.set("id", Json(car->id().toString()));
    CHECK(ok(call(f.api, "prefab.apply", a.dump())));
    Json r = call(f.api, "prefab.instantiate", R"({"asset":"Assets/Prefabs/Car.hprefab"})"); CHECK(ok(r));
    Guid g; Guid::parse(r.at("id").asString(), g); GameObject* inst = f.s.scene().findById(g);
    CHECK(inst != nullptr); if (inst) CHECK_NEAR(inst->children()[1]->transform.position.x, 9, 1e-6);
    GameObject* plain = f.s.scene().createObject("Plain"); Json b = Json::object(); b.set("id", Json(plain->id().toString()));
    CHECK(!ok(call(f.api, "prefab.apply", b.dump())));                      // ليس نسخة
    std::filesystem::remove(f.d.path / "p/Assets/Prefabs/Car.hprefab");
    CHECK(!ok(call(f.api, "prefab.apply", a.dump())));                      // الأصل حُذف: لا نعيد إنشاءه صامتاً
}
TEST(api_prefab_requires_project) {
    EngineSession s; EditorApi api(s);
    CHECK(!ok(call(api, "prefab.create", R"({"id":"00000000000000000000000000000001"})")));
    CHECK(!ok(call(api, "prefab.instantiate", R"({"asset":"x"})")));
}

// ---------------- المرحلة 7: الفيزياء عبر الـAPI
TEST(api_physics_raycast_hit_miss_and_invalid) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->addComponent<BoxCollider>()->size = {10, 1, 10};
    Json r = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,-1,0]})");
    CHECK(ok(r)); CHECK(r.at("hit").asBool());
    CHECK_EQ(r.at("id").asString(), fl->id().toString()); CHECK_NEAR(r.at("distance").asNumber(), 4.5, 1e-3);
    CHECK_NEAR(r.at("normal").items()[1].asNumber(), 1.0, 1e-3);
    Json m = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,1,0]})");
    CHECK(ok(m)); CHECK(!m.at("hit").asBool());
    Json far = call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,-1,0],"maxDistance":2})");
    CHECK(ok(far)); CHECK(!far.at("hit").asBool());
    CHECK(!ok(call(f.api, "physics.raycast", R"({"origin":[0,5],"direction":[0,-1,0]})")));
    CHECK(!ok(call(f.api, "physics.raycast", R"({"origin":[0,5,0],"direction":[0,0,0]})")));
    CHECK(!ok(call(f.api, "physics.raycast", R"({})")));
}
TEST(api_physics_simulate_returns_states_and_leaves_scene_untouched) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, 0, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0};
    b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>();
    Json r = call(f.api, "physics.simulate", R"({"seconds":4})");
    CHECK(ok(r)); CHECK(r.at("steps").asInt() > 100);
    bool found = false;
    for (auto& o : r.at("bodies").items()) if (o.at("id").asString() == b->id().toString()) {
        found = true; CHECK_NEAR(o.at("position").items()[1].asNumber(), 1.0, 0.03);   // استقرت فوق الأرض
    }
    CHECK(found);
    CHECK_EQ(b->transform.position.y, 5.0f);   // المشهد لم يتغير
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":0})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1000})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1,"dt":0})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({"seconds":1,"dt":5})")));
    CHECK(!ok(call(f.api, "physics.simulate", R"({})")));
}
TEST(api_physics_simulate_reports_trigger_events) {
    PFx f; GameObject* z = f.s.scene().createObject("Zone"); z->transform.position = {0, 3, 0};
    auto* t = z->addComponent<BoxCollider>(); t->size = {4, 2, 4}; t->isTrigger = true;
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 8, 0};
    b->addComponent<SphereCollider>(); b->addComponent<Rigidbody>();
    Json r = call(f.api, "physics.simulate", R"({"seconds":2})");
    CHECK(ok(r)); int enter = 0, exitc = 0;
    for (auto& e : r.at("events").items()) { if (e.at("kind").asString() == "enter") ++enter; if (e.at("kind").asString() == "exit") ++exitc; }
    CHECK_EQ(enter, 1); CHECK_EQ(exitc, 1);
}

// ---------------- المرحلة 8: الأنيميشن عبر الـAPI
TEST(api_animation_create_clip_sample_and_reject_bad) {
    PFx f;
    Json r = call(f.api, "animation.createClip", R"({"name":"Slide","loop":true,"tracks":[{"path":"","property":"position.x","keys":[[0,0],[2,10]]}]})");
    CHECK(ok(r)); CHECK_EQ(r.at("path").asString(), std::string("Assets/Animations/Slide.hanim"));
    Json s = call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Slide.hanim","time":1})");
    CHECK(ok(s)); CHECK_EQ(s.at("values").size(), 1u); CHECK_NEAR(s.at("values")[0].at("value").asNumber(), 5, 1e-4);
    CHECK_EQ(s.at("values")[0].at("property").asString(), std::string("position.x"));
    Json s3 = call(f.api, "animation.sample", std::string(R"({"clip":")") + r.at("guid").asString() + R"(","time":3})");
    CHECK(ok(s3)); CHECK_NEAR(s3.at("values")[0].at("value").asNumber(), 10.0 * 0.5, 1e-4);   // loop: 3 mod 2 = 1 → 5
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"Slide","tracks":[{"path":"","property":"position.x","keys":[[0,0]]}]})")));        // لا استبدال
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"../Evil","tracks":[{"path":"","property":"position.x","keys":[[0,0]]}]})")));
    CHECK(!ok(call(f.api, "animation.createClip", R"({"name":"Bad","tracks":[{"path":"","property":"nope","keys":[[0,0]]}]})")));
    CHECK(!ok(call(f.api, "animation.createClip", R"({"tracks":[]})")));
    CHECK(!ok(call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Nope.hanim","time":1})")));
    CHECK(!ok(call(f.api, "animation.sample", R"({"clip":"Assets/Animations/Slide.hanim","time":"x"})")));
}
TEST(api_animation_create_controller_validates) {
    PFx f;
    Json r = call(f.api, "animation.createController", R"({"name":"Hero","defaultState":"Idle","parameters":[{"name":"go","type":"bool","default":0}],
        "states":[{"name":"Idle","clipName":"idle"},{"name":"Run","clipName":"run"}],
        "transitions":[{"from":"Idle","to":"Run","duration":0.2,"conditions":[{"param":"go","op":"true","value":0}]}]})");
    CHECK(ok(r)); CHECK_EQ(r.at("path").asString(), std::string("Assets/Animations/Hero.hctrl"));
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Hero","defaultState":"Idle","states":[{"name":"Idle"}]})")));   // موجود
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Bad","defaultState":"Nope","states":[{"name":"Idle"}]})")));
    CHECK(!ok(call(f.api, "animation.createController", R"({"name":"Bad2","defaultState":"Idle","states":[{"name":"Idle"}],
        "transitions":[{"from":"Idle","to":"Idle","conditions":[{"param":"zzz","op":"true"}]}]})")));
}

// ---------------- المرحلة 12: Play عبر الـAPI
TEST(api_play_start_step_snapshot_stop_leaves_editor_scene_untouched) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, -0.5f, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0}; b->addComponent<BoxCollider>(); b->addComponent<Rigidbody>();
    CHECK(!ok(call(f.api, "play.step", R"({"dt":0.016})")));                         // لا جلسة
    Json st = call(f.api, "play.status", "{}"); CHECK(ok(st)); CHECK_EQ(st.at("state").asString(), std::string("stopped"));
    CHECK(ok(call(f.api, "play.start", "{}"))); CHECK(!ok(call(f.api, "play.start", "{}")));   // بدء مزدوج
    for (int i = 0; i < 30; ++i) CHECK(ok(call(f.api, "play.step", R"({"dt":0.0166667})")));
    Json snap = call(f.api, "play.snapshot", "{}"); CHECK(ok(snap)); bool found = false;
    for (auto& o : snap.at("objects").items()) if (o.at("name").asString() == "Ball") { found = true; CHECK(o.at("position").items()[1].asNumber() < 5.0); }
    CHECK(found); CHECK_EQ(b->transform.position.y, 5.0f);
    CHECK(ok(call(f.api, "play.pause", R"({"paused":true})"))); CHECK(!ok(call(f.api, "play.step", R"({"dt":0.016})")));
    CHECK_EQ(call(f.api, "play.status", "{}").at("state").asString(), std::string("paused"));
    CHECK(ok(call(f.api, "play.stop", "{}"))); CHECK_EQ(call(f.api, "play.status", "{}").at("state").asString(), std::string("stopped"));
    CHECK(!ok(call(f.api, "play.snapshot", "{}"))); CHECK_EQ(b->transform.position.y, 5.0f);
    CHECK(!ok(call(f.api, "play.step", R"({"dt":-1})")));
}

// ---------------- المراحل 13–15: قوالب وتصدير وProfiler عبر الـAPI
TEST(api_template_list_and_export_game_never_claims_apk) {
    PFx f; Json t = call(f.api, "template.list", "{}"); CHECK(ok(t)); CHECK(t.at("templates").size() >= 3u);
    Json r = call(f.api, "export.game", R"({"name":"v1","package":"com.hind.test"})");
    if (f.s.project()) { CHECK(ok(r)); CHECK_EQ(r.at("apkBuilt").asBool(true), false); CHECK(r.at("notes").size() >= 1u); }
    else CHECK(!ok(r));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"../x","package":"com.hind.test"})")));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"a/b","package":"com.hind.test"})")));
    CHECK(!ok(call(f.api, "export.game", R"({"name":"v2","package":"bad"})")));
}

TEST(api_play_scene_is_rendered_and_moves_while_editor_scene_stays) {
    PFx f; GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, -0.5f, 0}; fl->addComponent<BoxCollider>()->size = {20, 1, 20};
    GameObject* b = f.s.scene().createObject("Ball"); b->transform.position = {0, 5, 0}; b->addComponent<BoxCollider>(); b->addComponent<Rigidbody>();
    CHECK(f.api.playScene() == nullptr);
    std::vector<float> before = f.api.renderLines(800, 600);
    CHECK(ok(call(f.api, "play.start", "{}"))); CHECK(f.api.playScene() != nullptr);
    std::vector<float> a = f.api.renderLines(800, 600); CHECK(!a.empty());
    for (int i = 0; i < 30; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    std::vector<float> c = f.api.renderLines(800, 600); CHECK(a != c);              // الكرة تحركت فتغيّر الرسم
    call(f.api, "play.stop", "{}"); CHECK(f.api.playScene() == nullptr);
    CHECK(f.api.renderLines(800, 600) == before); CHECK_EQ(b->transform.position.y, 5.0f);
}

// ---------------- متحكم الشخصية + مدخلات + سكربتات من الواجهة
static GameObject* mkFloor(PFx& f) { GameObject* fl = f.s.scene().createObject("Floor"); fl->transform.position = {0, -0.5f, 0}; fl->addComponent<BoxCollider>()->size = {40, 1, 40}; return fl; }

TEST(character_controller_lands_walks_and_jumps) {
    PFx f; mkFloor(f);
    GameObject* p = f.s.scene().createObject("Player"); p->transform.position = {0, 3, 0};
    auto* cc = p->addComponent<CharacterController>(); CHECK(cc != nullptr);
    CHECK(ok(call(f.api, "play.start", "{}")));
    for (int i = 0; i < 90; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    GameObject* rp = f.api.playScene()->findById(p->id());
    CHECK_NEAR(rp->transform.position.y, 0.9f, 0.05f);                       // وقفت على الأرض (نصف الارتفاع 0.9)
    call(f.api, "play.input", R"({"h":1,"v":0})");
    for (int i = 0; i < 60; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    CHECK(rp->transform.position.x > 4.0f);                                   // مشت يميناً ~5 م
    call(f.api, "play.input", R"({"h":0,"v":0,"jump":true})");
    call(f.api, "play.step", R"({"dt":0.0166667})");
    call(f.api, "play.input", R"({"h":0,"v":0,"jump":false})");
    float peak = 0; for (int i = 0; i < 40; ++i) { call(f.api, "play.step", R"({"dt":0.0166667})"); peak = std::max(peak, rp->transform.position.y); }
    CHECK(peak > 1.5f);                                                       // قفزت
    for (int i = 0; i < 120; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    CHECK_NEAR(rp->transform.position.y, 0.9f, 0.05f);                        // وهبطت
    CHECK_EQ(p->transform.position.y, 3.0f);                                  // مشهد المحرر لم يتغيّر
}

TEST(character_controller_is_blocked_by_wall) {
    PFx f; mkFloor(f);
    GameObject* w = f.s.scene().createObject("Wall"); w->transform.position = {3, 1, 0}; w->addComponent<BoxCollider>()->size = {1, 4, 10};
    GameObject* p = f.s.scene().createObject("Player"); p->transform.position = {0, 0.9f, 0}; p->addComponent<CharacterController>();
    call(f.api, "play.start", "{}"); call(f.api, "play.input", R"({"h":1,"v":0})");
    for (int i = 0; i < 180; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    CHECK(f.api.playScene()->findById(p->id())->transform.position.x < 2.6f);  // الجدار عند x=2.5 (نصف قطر 0.4)
}

TEST(script_create_attach_and_lua_reads_input) {
    PFx f; mkFloor(f);
    Json c = call(f.api, "script.create", R"({"name":"Mover","template":"move"})");
    CHECK(ok(c)); CHECK(!c.at("guid").asString().empty());
    CHECK(!ok(call(f.api, "script.create", R"({"name":"Mover"})")));                   // لا استبدال
    CHECK(!ok(call(f.api, "script.create", R"({"name":"../x"})")));                    // اسم مسيء
    CHECK(!ok(call(f.api, "script.read", R"({"path":"../../etc/passwd"})")));
    CHECK(!ok(call(f.api, "script.read", R"({"path":"Assets/Scripts/Mover.txt"})")));
    Json r = call(f.api, "script.read", R"({"path":"Assets/Scripts/Mover.lua"})"); CHECK(ok(r)); CHECK(r.at("text").asString().find("hind.axis") != std::string::npos);
    GameObject* g = f.s.scene().createObject("Hero"); g->transform.position = {0, 1, 0};
    Json add = Json::object(); add.set("id", Json(g->id().toString())); add.set("type", Json("Script"));
    CHECK(ok(call(f.api, "addComponent", add.dump())));
    Json set = Json::object(); set.set("id", Json(g->id().toString())); set.set("index", Json(0));
    Json data = Json::object(); data.set("source", Json(c.at("guid").asString())); set.set("data", data);
    CHECK(ok(call(f.api, "setComponent", set.dump())));
    CHECK(ok(call(f.api, "play.start", "{}")));
    call(f.api, "play.input", R"({"h":1,"v":0})");
    for (int i = 0; i < 60; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    CHECK(f.api.playScene()->findById(g->id())->transform.position.x > 4.0f);         // السكربت حرّكه بالعصا
    CHECK_EQ(g->transform.position.x, 0.0f);
    call(f.api, "play.stop", "{}");
    CHECK(ok(call(f.api, "script.write", R"({"path":"Assets/Scripts/Mover.lua","text":"function update(dt) end"})")));
    Json r2 = call(f.api, "script.read", R"({"path":"Assets/Scripts/Mover.lua"})"); CHECK_EQ(r2.at("text").asString(), std::string("function update(dt) end"));
}

TEST(play_camera_follows_character_from_behind_and_editor_camera_untouched) {
    PFx f; mkFloor(f);
    GameObject* p = f.s.scene().createObject("Player"); p->transform.position = {2, 0.9f, 0}; p->addComponent<CharacterController>();
    EditorCamera before = f.api.viewCamera();
    CHECK(f.api.viewCamera().target.x == before.target.x);                      // خارج التشغيل = كاميرا المحرر
    call(f.api, "play.start", "{}"); call(f.api, "play.input", R"({"h":1,"v":0})");
    for (int i = 0; i < 60; ++i) call(f.api, "play.step", R"({"dt":0.0166667})");
    EditorCamera c = f.api.viewCamera();
    float px = f.api.playScene()->findById(p->id())->transform.position.x;
    CHECK_NEAR(c.target.x, px, 1e-4f); CHECK(px > 5.0f);                         // تتبع الشخصية
    CHECK(c.position().z > c.target.z);                                          // من الخلف (+Z)
    CHECK(c.right().x > 0.99f);                                                  // يمين الشاشة = +X (يطابق العصا)
    call(f.api, "play.stop", "{}");
    CHECK(f.api.viewCamera().target.x == before.target.x);
}

// ---------------- أدوات الألعاب: نظر/نار، كاميرا السكربت، HUD، حالة مشتركة، أعداء يتحركون
static void addScript(PFx& f, GameObject* g, const std::string& name, const std::string& text) {
    Json c = call(f.api, "script.create", R"({"name":")" + name + R"("})"); CHECK(ok(c));
    Json w = Json::object(); w.set("path", Json("Assets/Scripts/" + name + ".lua")); w.set("text", Json(text)); CHECK(ok(call(f.api, "script.write", w.dump())));
    Json add = Json::object(); add.set("id", Json(g->id().toString())); add.set("type", Json("Script")); CHECK(ok(call(f.api, "addComponent", add.dump())));
    Json ins = call(f.api, "inspector", "{\"id\":\"" + g->id().toString() + "\"}"); int idx = -1;
    for (size_t i = 0; i < ins.at("components").size(); ++i) if (ins.at("components")[i].at("type").asString() == "Script") idx = ins.at("components")[i].at("index").asInt();
    Json set = Json::object(); set.set("id", Json(g->id().toString())); set.set("index", Json(idx)); Json d = Json::object(); d.set("source", Json(c.at("guid").asString())); set.set("data", d);
    CHECK(ok(call(f.api, "setComponent", set.dump())));
}
static Vec3 posOf(PFx& f, GameObject* g) { return f.api.playScene()->findById(g->id())->transform.position; }
static void steps(PFx& f, int n) { for (int i = 0; i < n; ++i) call(f.api, "play.step", R"({"dt":0.0166667})"); }

TEST(lua_reads_look_accumulated_and_fire_button) {
    PFx f; GameObject* g = f.s.scene().createObject("Aim");
    addScript(f, g, "AimS", "function update(dt)\n local x = hind.axis('lookx'); local y = hind.axis('looky')\n hind.set('lx', x); hind.set('ly', y)\n if hind.button('fire') then hind.set('fired', 1) end\n if hind.button('reload') then hind.set('rl', 1) end\nend\n"
        "local o = self\n");
    GameObject* probe = f.s.scene().createObject("Probe");
    addScript(f, probe, "Probe", "function update(dt)\n self:set_position(hind.get('lx', -1), hind.get('ly', -1), hind.get('fired', 0) + hind.get('rl', 0) * 10)\nend\n");
    call(f.api, "play.start", "{}");
    call(f.api, "play.input", R"({"lx":3,"ly":-2})"); call(f.api, "play.input", R"({"lx":4,"ly":1,"fire":true})");   // إدخالان قبل الإطار: يتراكمان
    steps(f, 1);                                                                                                    // الترتيب: Aim ثم Probe
    Vec3 p = posOf(f, probe); CHECK_NEAR(p.x, 7.0f, 1e-4f); CHECK_NEAR(p.y, -1.0f, 1e-4f); CHECK_NEAR(p.z, 1.0f, 1e-4f);
    call(f.api, "play.input", R"({"fire":false,"reload":true})"); steps(f, 2);
    p = posOf(f, probe); CHECK_NEAR(p.x, 0.0f, 1e-4f);                                                               // النظر لا يتكرر بعد استهلاكه
    CHECK_NEAR(p.z, 11.0f, 1e-4f);
}

TEST(lua_camera_rig_overrides_follow_camera_and_hud_items_reported) {
    PFx f; mkFloor(f);
    GameObject* pl = f.s.scene().createObject("Player"); pl->transform.position = {0, 0.9f, 0}; pl->addComponent<CharacterController>();
    addScript(f, pl, "Rig", "function update(dt)\n hind.set_camera(1,2,3, 90, 10, 5)\n hind.hud_text('hp', 'HP 80', 0.1, 0.9, 20, 1, 0.2, 0.2)\n hind.hud_bar('bar', 0.1, 0.8, 0.3, 0.03, 1.7)\nend\n");
    call(f.api, "play.start", "{}"); steps(f, 2);
    EditorCamera c = f.api.viewCamera();
    CHECK_NEAR(c.target.x, 1.0f, 1e-4f); CHECK_NEAR(c.yawDeg, 90.0f, 1e-4f); CHECK_NEAR(c.distance, 5.0f, 1e-4f); CHECK_NEAR(c.pitchDeg, 10.0f, 1e-4f);
    Json h = call(f.api, "play.hud", "{}"); CHECK(ok(h)); CHECK_EQ(h.at("items").size(), 2u);
    CHECK_EQ(h.at("items")[0].at("text").asString(), std::string("HP 80")); CHECK(h.at("items")[1].at("bar").asBool());
    CHECK_NEAR(h.at("items")[1].at("frac").asNumber(), 1.0, 1e-6);                                                 // الكسر مقصوص إلى [0,1]
    call(f.api, "play.stop", "{}"); CHECK_EQ(call(f.api, "play.hud", "{}").at("items").size(), 0u);
}

TEST(character_moves_relative_to_script_yaw_without_auto_turning) {
    PFx f; mkFloor(f);
    GameObject* pl = f.s.scene().createObject("Player"); pl->transform.position = {0, 0.9f, 0}; pl->addComponent<CharacterController>();
    addScript(f, pl, "Yaw", "function update(dt) hind.set_move_yaw(90, true) end\n");
    call(f.api, "play.start", "{}"); steps(f, 5);
    call(f.api, "play.input", R"({"h":0,"v":1})"); steps(f, 60);
    Vec3 p = posOf(f, pl); CHECK(p.x < -4.0f); CHECK(std::fabs(p.z) < 0.3f);                                         // الأمام عند yaw=90 هو -X
    CHECK_NEAR(f.api.playScene()->findById(pl->id())->transform.rotation.toEulerDeg().y, 0.0f, 1.0f);                  // strafe: بلا تدوير تلقائي
}

TEST(static_collider_follows_script_moved_object_for_raycast) {
    PFx f; GameObject* b = f.s.scene().createObject("Bot"); b->transform.position = {10, 1, 0}; b->addComponent<BoxCollider>();
    addScript(f, b, "Walk", "local t = 0\nfunction update(dt)\n t = t + dt\n self:set_position(10, 1, 20)\nend\n");
    GameObject* s = f.s.scene().createObject("Shooter");
    addScript(f, s, "Shoot", "function update(dt)\n local h = hind.raycast(10, 1, 15, 0, 0, 1, 50)\n local g = hind.raycast(10, 1, -15, 0, 0, -1, 50)\n hind.set('hitNew', h and 1 or 0); hind.set('hitOld', g and 1 or 0)\nend\n");
    GameObject* pr = f.s.scene().createObject("Pr"); addScript(f, pr, "Pr", "function update(dt) self:set_position(hind.get('hitNew',-1), hind.get('hitOld',-1), 0) end\n");
    call(f.api, "play.start", "{}"); steps(f, 3);
    Vec3 p = posOf(f, pr); CHECK_NEAR(p.x, 1.0f, 1e-4f);                                                             // يصيب الموضع الجديد
}

TEST(lua_find_all_dist_and_shared_state_types) {
    PFx f; for (int i = 0; i < 3; ++i) f.s.scene().createObject("Bot_" + std::to_string(i)); f.s.scene().createObject("Other");
    GameObject* g = f.s.scene().createObject("Main");
    addScript(f, g, "Main", "function update(dt)\n local bots = hind.find_all('Bot_')\n hind.set('n', #bots); hind.set('s', 'hi'); hind.set('b', true)\n self:set_position(#bots, hind.dist(0,0,0, 3,4,0), (hind.get('s') == 'hi' and hind.get('b') == true) and 1 or 0)\nend\n");
    call(f.api, "play.start", "{}"); steps(f, 2);
    Vec3 p = posOf(f, g); CHECK_NEAR(p.x, 3.0f, 1e-4f); CHECK_NEAR(p.y, 5.0f, 1e-4f); CHECK_NEAR(p.z, 1.0f, 1e-4f);
}
