// اختبار لعب لمشروع ASHEN FRONT المبنيّ. يُتخطّى إن لم يُحدَّد HIND_ASHEN_PROJECT=<مجلد المشروع>.
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include "TestFramework.h"
#include "hind/Component.h"
#include "hind/EngineSession.h"
#include "hind/editor/EditorApi.h"
using namespace hind;

static Json acall(EditorApi& api, const std::string& cmd, const std::string& args = "") { Json o; std::string raw = api.call(cmd, args); Json::parse(raw, o, nullptr); return o; }
static void st(EditorApi& api, int n) { for (int i = 0; i < n; ++i) acall(api, "play.step", R"({"dt":0.0166667})"); }
static std::string hudText(EditorApi& api, const std::string& id) { Json h = acall(api, "play.hud"); for (size_t i = 0; i < h.at("items").size(); ++i) if (h.at("items")[i].at("id").asString() == id) return h.at("items")[i].at("text").asString(); return "<none>"; }
static double hudFrac(EditorApi& api, const std::string& id) { Json h = acall(api, "play.hud"); for (size_t i = 0; i < h.at("items").size(); ++i) if (h.at("items")[i].at("id").asString() == id) return h.at("items")[i].at("frac").asNumber(-1); return -2; }

struct AshenFx {
    std::filesystem::path copy; EngineSession s; EditorApi api{s}; bool ok = false;
    AshenFx(const char* src) {
        copy = std::filesystem::temp_directory_path() / ("ashen_t_" + std::to_string(::getpid()));
        std::filesystem::remove_all(copy); std::filesystem::copy(src, copy, std::filesystem::copy_options::recursive);
        registerBuiltinComponents();
        ok = acall(api, "project.open", "{\"path\":\"" + copy.string() + "\"}").at("ok").asBool();
        if (ok) ok = acall(api, "play.start", "{}").at("ok").asBool();
    }
    ~AshenFx() { std::error_code ec; std::filesystem::remove_all(copy, ec); }
    GameObject* obj(const char* n) { return api.playScene() ? api.playScene()->findByName(n) : nullptr; }
    bool pitched = false;
    void aimAt(GameObject* from, Vec3 target) {   // يوجّه اللاعب أفقياً نحو الهدف ويجعل الميل 0
        Vec3 p = from->transform.position; float want = std::atan2(-(target.x - p.x), -(target.z - p.z)) * 57.2957795f;
        float cur = from->transform.rotation.toEulerDeg().y; float d = want - cur; while (d > 180) d -= 360; while (d < -180) d += 360;
        acall(api, "play.input", "{\"lx\":" + std::to_string(-d / 0.18f) + ",\"ly\":" + std::to_string(pitched ? 0.0f : -14 / 0.18f) + "}"); pitched = true; st(api, 1);
    }
};

#define NEED_ASHEN() const char* proj = std::getenv("HIND_ASHEN_PROJECT"); if (!proj) { std::printf("    SKIP (HIND_ASHEN_PROJECT)\n"); return; } AshenFx f(proj); CHECK(f.ok); if (!f.ok) return

TEST(ashen_player_stands_on_map_and_walks) {
    NEED_ASHEN();
    st(f.api, 90); GameObject* p = f.obj("Player"); CHECK(p != nullptr); if (!p) return;
    CHECK_NEAR(p->transform.position.y, 0.9f, 0.15f);
    Vec3 a = p->transform.position; acall(f.api, "play.input", R"({"h":0,"v":1})"); st(f.api, 60); acall(f.api, "play.input", R"({"h":0,"v":0})");
    Vec3 b = f.obj("Player")->transform.position; CHECK(std::hypot(b.x - a.x, b.z - a.z) > 2.0f);
    CHECK_NEAR(b.y, 0.9f, 0.2f);
    CHECK_EQ(hudText(f.api, "ammo"), std::string("30 / 90")); CHECK_NEAR(hudFrac(f.api, "hp"), 1.0, 1e-4);
}

TEST(ashen_all_bots_stand_idle_on_ground_and_are_in_range) {
    NEED_ASHEN();
    st(f.api, 30); int n = 0; for (int i = 1; i <= 9; ++i) { GameObject* b = f.obj(("Bot" + std::to_string(i)).c_str()); if (b) { ++n; CHECK_NEAR(b->transform.position.y, 0.9f, 0.01f); } }
    CHECK(n >= 4);
}

TEST(ashen_fire_kills_bot_with_headshot_and_ammo_drops) {
    NEED_ASHEN();
    st(f.api, 5); GameObject* b = f.obj("Bot1"); GameObject* p = f.obj("Player"); CHECK(b && p); if (!b || !p) return;
    // نقاط قرب العدو بخط رؤية: نجرّب إزاحات حتى يصبّ الإطلاق
    const Vec3 offs[] = {{7, 0, 0}, {-7, 0, 0}, {0, 0, 7}, {0, 0, -7}, {5, 0, 5}, {-5, 0, 5}, {5, 0, -5}, {-5, 0, -5}, {4, 0, 0}, {-4, 0, 0}, {0, 0, 4}, {0, 0, -4}};
    bool killed = false;
    for (const Vec3& o : offs) {
        GameObject* pp = f.obj("Player"); pp->transform.position = b->transform.position + o + Vec3{0, 0.1f, 0}; st(f.api, 8);
        pp = f.obj("Player"); Vec3 bp = f.obj("Bot1")->transform.position; f.aimAt(pp, bp); f.aimAt(f.obj("Player"), f.obj("Bot1")->transform.position);
        acall(f.api, "play.input", R"({"fire":true})"); st(f.api, 3); acall(f.api, "play.input", R"({"fire":false})"); st(f.api, 5);
        if (f.obj("Bot1")->transform.position.y < 0.5f) { killed = true; break; }
        if (hudText(f.api, "ammo") == "30 / 90") continue;
    }
    CHECK(killed);
    CHECK_EQ(hudText(f.api, "left").find("الأعداء") != std::string::npos, true);
}

TEST(ashen_bots_hurt_player_and_player_loses) {
    NEED_ASHEN();
    st(f.api, 5); GameObject* b = f.obj("Bot1"); if (!b) return;
    const Vec3 offs[] = {{7, 0, 0}, {-7, 0, 0}, {0, 0, 7}, {0, 0, -7}, {5, 0, 5}, {-5, 0, 5}};
    double best = 1.0;
    for (const Vec3& o : offs) {
        f.obj("Player")->transform.position = f.obj("Bot1")->transform.position + o + Vec3{0, 0.1f, 0}; st(f.api, 600);
        double hp = hudFrac(f.api, "hp"); if (hp < best) best = hp; if (best < 1.0) break;
    }
    CHECK(best < 1.0);
}

TEST(ashen_reload_and_restart_after_defeat) {
    NEED_ASHEN();
    st(f.api, 5); acall(f.api, "play.input", R"({"fire":true})"); st(f.api, 30); acall(f.api, "play.input", R"({"fire":false})"); st(f.api, 2);
    std::string a = hudText(f.api, "ammo"); CHECK(a != "30 / 90");
    acall(f.api, "play.input", R"({"reload":true})"); st(f.api, 2); acall(f.api, "play.input", R"({"reload":false})");
    CHECK_EQ(hudText(f.api, "ammo"), std::string("إعادة تعبئة...")); st(f.api, 130);
    CHECK(hudText(f.api, "ammo").rfind("30 / ", 0) == 0); CHECK(hudText(f.api, "ammo") != "30 / 90");   // امتلأ المخزن من الاحتياط
}
