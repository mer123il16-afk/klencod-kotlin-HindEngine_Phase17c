#pragma once
#include <string>
#include <vector>

#include "hind/FileSystem.h"
#include "hind/Json.h"
#include "hind/Math.h"

namespace hind {

// شبكة مجسم بصيغة التشغيل الموحّدة (مستقلة عن الصيغة الأصلية).
struct MeshData {
    std::string name;
    std::vector<float> positions;  // xyz
    std::vector<float> normals;    // xyz أو فارغة
    std::vector<float> uvs;        // uv أو فارغة
    std::vector<uint32_t> indices; // مثلثات
    int material = -1;             // فهرس في ModelData::materials
    std::vector<uint16_t> joints;  // 4 لكل رأس (فارغة إن لم تكن الشبكة مسلّخة)
    std::vector<float> weights;    // 4 لكل رأس
    int skin = -1;                 // فهرس في ModelRig::skins
    bool skinned() const { return !joints.empty() && joints.size() == weights.size() && joints.size() == vertexCount() * 4; }

    size_t vertexCount() const { return positions.size() / 3; }
    size_t triangleCount() const { return indices.size() / 3; }
    void computeBounds(Vec3& mn, Vec3& mx) const;
    void generateFlatNormalsIfMissing();  // يولّد normals ملساء بالوجه إن غابت (يفك اللحام)
    bool validate(std::string* err) const;  // أطوال متسقة، فهارس ضمن المدى، قيم منتهية
};

struct ModelMaterial {
    std::string name;
    float baseColor[4] = {1, 1, 1, 1};
    float metallic = 0, roughness = 1;
    std::string baseColorTexture;  // مسار نسبي آمن أو فارغ
    int baseColorImage = -1;       // فهرس في ModelData::images (صورة مضمّنة في GLB)
};

struct EmbeddedImage { std::string mime; std::vector<uint8_t> bytes; };

struct ModelInstance {  // عقدة تشير إلى شبكة بتحويل عالمي
    std::string name;
    int mesh = -1;
    Mat4 world;
    int skin = -1;          // >=0: شبكة مسلّخة (تُحرّكها عظام ModelRig)
};

// ---- الهيكل العظمي والأنيميشن
struct RigNode { std::string name; int parent = -1; Vec3 t{0, 0, 0}; Quat r; Vec3 s{1, 1, 1}; };
struct RigSkin { std::vector<int> joints; std::vector<Mat4> ibm; };
struct RigChannel { int node = -1; int path = 0; /*0 انتقال، 1 دوران، 2 تحجيم*/ std::vector<float> times; std::vector<float> values; };
struct RigClip { std::string name; float duration = 0; std::vector<RigChannel> channels; };
struct ModelRig {
    std::vector<RigNode> nodes; std::vector<RigSkin> skins; std::vector<RigClip> clips;
    bool empty() const { return skins.empty(); }
    int findClip(const std::string& n) const { for (size_t i = 0; i < clips.size(); ++i) if (clips[i].name == n) return static_cast<int>(i); return -1; }
};
// وضعية: مقطع + زمن (+ مقطع سابق للمزج)
struct RigPose { int clip = -1; float time = 0; bool loop = true; int prevClip = -1; float prevTime = 0; bool prevLoop = true; float blend = 1.0f; /*وزن الحالي*/ };
// يحسب مصفوفات المفاصل (عالمي × ibm) للجلد skin
void evalRigPose(const ModelRig& rig, int skin, const RigPose& pose, std::vector<Mat4>& jointMats);
// يطبّق التسليخ CPU على شبكة: يملأ مواضع/normals المشوَّهة
void skinMeshCpu(const MeshData& m, const std::vector<Mat4>& jointMats, std::vector<float>& outPos, std::vector<float>& outNor);
Result writeHanim(const std::filesystem::path& p, const ModelRig& rig);
Result readHanim(const std::filesystem::path& p, ModelRig& out);

struct ModelData {
    std::vector<MeshData> meshes;
    std::vector<ModelMaterial> materials;
    std::vector<ModelInstance> instances;
    ModelRig rig;
    std::vector<EmbeddedImage> images;      // صور GLB المضمّنة (تُكتب إلى Library/Converted عند الاستيراد)
    std::vector<std::string> externalRefs;  // ملفات يعتمد عليها (خامات، mtl، bin) بمسارات آمنة نسبية للنموذج
    std::vector<std::string> warnings;
    int animations = 0, skins = 0, nodes = 0;
    bool partial = false;  // ميزات غير مدعومة تُجوهلت
    size_t totalVertices() const;
    size_t totalTriangles() const;
    Json info() const;
};

static constexpr size_t kMaxVertices = 10'000'000;
static constexpr size_t kMaxIndices = 60'000'000;

Result loadObj(const std::filesystem::path& p, ModelData& out);
Result loadStl(const std::filesystem::path& p, ModelData& out);
Result loadPly(const std::filesystem::path& p, ModelData& out);
Result loadGltf(const std::filesystem::path& p, ModelData& out);  // .glb و.gltf

// صيغة التشغيل المحوّلة (.hmesh)
Result writeHmesh(const std::filesystem::path& p, const MeshData& m);
Result readHmesh(const std::filesystem::path& p, MeshData& out);

}  // namespace hind
