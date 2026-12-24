#pragma once
// أنواع العرض المستقلة عن OpenGL (تُستخدم في استخراج المشهد واختباره دون GPU).
#include <cstdint>
#include <vector>

#include "hind/Math.h"

namespace hind {

struct RenderLight {
    enum Kind { Directional = 0, Point = 1, Spot = 2 };
    Kind kind = Directional;
    Vec3 position;              // للنقطي والمخروطي
    Vec3 direction{0, -1, 0};   // اتجاه انتشار الضوء (من الضوء نحو المشهد)
    Vec3 color{1, 1, 1};        // خطي
    float intensity = 1.0f;
    float range = 10.0f;        // للنقطي والمخروطي
    float spotAngleDeg = 30.0f; // الزاوية الكاملة للمخروط
    bool castShadows = false;   // يُطبّق على أول ضوء اتجاهي فقط
};

struct RenderMaterial {
    Vec3 baseColor{1, 1, 1};    // خطي
    float alpha = 1.0f;         // <1 → شفاف (يُرسم بعد المعتم من الخلف للأمام)
    float metallic = 0.0f;
    float roughness = 1.0f;
    Vec3 emission{0, 0, 0};
    uint32_t baseColorTexture = 0;  // من GlRenderer::createTexture (0 = لا شيء)
    bool doubleSided = false;
};

struct RenderObject {
    uint32_t mesh = 0;
    Mat4 world;
    RenderMaterial material;
    bool castShadows = true;
    bool receiveShadows = true;
    bool shadowOnly = false;    // يلقي ظلاً ولا يُرسم
};

// بيئة واقعية خفيفة (بديل IBL): سماء متدرجة + قرص شمس، إضاءة نصف كروية، ضباب، وانعكاس بيئي للمعادن/اللمعان.
struct RenderEnv {
    bool enabled = false;
    Vec3 skyZenith{0.12f, 0.30f, 0.62f};     // خطي
    Vec3 skyHorizon{0.62f, 0.70f, 0.80f};
    Vec3 ground{0.16f, 0.13f, 0.10f};
    Vec3 sunDir{-0.4f, -0.8f, -0.3f};        // اتجاه انتشار ضوء الشمس
    Vec3 sunColor{1.0f, 0.92f, 0.78f};
    float fogDensity = 0.0f;                 // أسّي مربّع: 1-exp(-(d*k)^2)
    float ambientBoost = 1.0f;
};

struct RenderFrame {
    RenderEnv env;
    Mat4 view, proj;
    Vec3 cameraPos;
    Vec3 ambient{0.03f, 0.03f, 0.03f};  // إضاءة محيطية خطية (بلا IBL)
    float clear[4] = {0.1f, 0.1f, 0.1f, 1.0f};  // يُكتب كما هو (فضاء العرض)
    std::vector<RenderLight> lights;     // أول 4 فقط تُستخدم
    int shadowMapSize = 1024;
};

}  // namespace hind
