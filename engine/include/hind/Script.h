#pragma once
// السكربتات (المرحلة 9): Lua 5.4 مدمج ومعزول (لا io/os/package/debug/ملفات/كود أصلي)،
// بحدود تعليمات وذاكرة، وواجهة محدودة للمشهد. السكربت = ملف .lua بدوال اختيارية:
//   start()، update(dt)، on_trigger_enter(other)، on_trigger_stay(other)، on_trigger_exit(other)
#include <memory>
#include <string>
#include <vector>

#include "hind/Component.h"
#include "hind/FileSystem.h"
#include "hind/Ids.h"
#include "hind/Physics.h"
#include "hind/Scene.h"

namespace hind {

class Project;

struct ScriptLimits {
    size_t maxSourceBytes = 1u << 20;        // 1MB لكل سكربت
    long maxInstructions = 1000000;          // لكل استدعاء (start/update/callback/الشيفرة العليا)
    size_t maxMemoryBytes = 64u << 20;       // لكل آلة Lua
    size_t maxLogLines = 1000;
};

struct ScriptError { std::string script, message; };

// مدخلات اللاعب في كل إطار: عصا حركة، أزرار، وتغيّر النظر (سحب) منذ آخر إطار.
struct PlayInput { float h = 0, v = 0; bool jump = false, fire = false, reload = false, aim = false; float lookX = 0, lookY = 0; };

// عنصر واجهة (HUD) تكتبه السكربتات ويرسمه التطبيق: نص أو شريط. الإحداثيات كسور من الشاشة (0..1).
struct HudItem { std::string id, text; bool bar = false; float x = 0, y = 0, w = 0, h = 0, size = 16, frac = 1, r = 1, g = 1, b = 1; };

// كاميرا يضبطها السكربت (hind.set_camera): تدور حول الهدف.
struct CameraRig { bool set = false; Vec3 target; float yawDeg = 0, pitchDeg = 20, distance = 6; };

// مكوّن يربط كائناً بأصل .lua
class Script : public Component {
public:
    Guid source;
    bool enabled = true;
    const char* typeName() const override { return "Script"; }
    Json serialize() const override;
    bool deserialize(const Json& d, std::string* err) override;
    std::unique_ptr<Component> clone() const override { return std::make_unique<Script>(*this); }
};

class ScriptEngine {
public:
    explicit ScriptEngine(Scene& scene, PhysicsWorld* physics = nullptr, ScriptLimits limits = {}, unsigned seed = 1234);
    ~ScriptEngine();
    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;

    // يترجم وينفّذ الشيفرة العليا؛ عند أي فشل لا يُسجَّل السكربت ويُعاد الخطأ (باسم السكربت والسطر).
    Result attach(GameObject* go, const std::string& name, const std::string& source);
    // يحمّل سكربتات كل الكائنات النشطة التي لديها Script مفعّل؛ الأخطاء تُسجَّل في errors(). يعيد عدد الناجح.
    int attachSceneScripts(Project& project);

    bool update(float dt);   // dt ∈ [0, 1]؛ يستدعي start() مرة واحدة ثم update(dt) لكل سكربت سليم
    void notifyTrigger(const Guid& a, const Guid& b, TriggerEvent::Kind kind);

    // مدخلات اللاعب (عصا + زر قفز) تقرؤها السكربتات عبر hind.axis("horizontal"|"vertical") وhind.button("jump")
    void setInput(float horizontal, float vertical, bool jump);
    void setInput(const PlayInput& in);
    const std::vector<HudItem>& hud() const;
    CameraRig camera() const;
    // اتجاه الحركة النسبي للكاميرا (hind.set_move_yaw): الأمام = اتجاه نظر الكاميرا بزاوية yaw. strafe=true يمنع تدوير الشخصية تلقائياً.
    bool moveYaw(float& yawDeg, bool& strafe) const;

    const std::vector<std::string>& logs() const;
    const std::vector<ScriptError>& errors() const;
    size_t scriptCount() const;
    size_t activeScriptCount() const;   // غير المعطَّلة بسبب خطأ
    double time() const;

    struct Impl;   // تفاصيل داخلية (غير مكشوفة)
private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace hind
