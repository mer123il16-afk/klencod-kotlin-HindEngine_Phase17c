#include "hind/render/SceneRenderer.h"

#include <fstream>
#include <sstream>

#include "hind/editor/EditorCamera.h"
#include "hind/render/Builtin.h"
#include "hind/render/ImageDecode.h"
#include "hind/render/Material.h"
#include "hind/render/RenderScene.h"

namespace hind {

struct SceneRenderer::Resolver : RenderResolver {
    GlRenderer& gl;
    Project* project = nullptr;
    std::unordered_map<Guid, uint32_t> meshes;      // 0 = فشل (يُخزَّن لتجنب إعادة المحاولة كل إطار)
    std::unordered_map<Guid, uint32_t> textures;
    struct Mat { bool ok = false; RenderMaterial rm; };
    std::unordered_map<Guid, Mat> mats;
    std::vector<std::string> warnings;
    std::unordered_map<Guid, Json> models;                 // وصف .hmodel المقروء (null = غير موجود)
    std::unordered_map<std::string, uint32_t> partMeshes;  // "<guid>_<meshIndex>" -> شبكة
    std::unordered_map<std::string, uint32_t> fileTex;     // اسم ملف صورة مضمّنة -> خامة GPU

    // ---- تسليخ الشخصيات
    std::unordered_map<Guid, ModelRig> rigs;
    struct SkinInst { uint32_t gpu = 0; MeshData base; };
    std::unordered_map<std::string, SkinInst> skinInsts;
    std::unordered_map<std::string, std::vector<Mat4>> poseCache;
    void beginFrame() override { poseCache.clear(); }
    const ModelRig* rigFor(const Guid& model) {
        auto it = rigs.find(model);
        if (it != rigs.end()) return it->second.empty() ? nullptr : &it->second;
        ModelRig r; if (project) { if (!readHanim(project->root() / "Library" / "Converted" / (model.toString() + ".hanim"), r)) r = ModelRig(); }
        return (rigs[model] = std::move(r)).empty() ? nullptr : &rigs[model];
    }
    uint32_t resolveSkinnedPart(const GameObject& part, const SkeletalAnimator& an, const GameObject& root, int partIdx, RenderMaterial& mat, bool& hasMat) override {
        hasMat = false;
        auto* mr = part.getComponent<MeshRenderer>(); if (!mr || mr->mesh.isNull()) return 0;
        const Guid& model = mr->mesh;
        const Json& d = modelDesc(model);
        const Json& ins = d.at("instances");
        if (!d.isObject() || partIdx < 0 || static_cast<size_t>(partIdx) >= ins.size() || ins[partIdx].at("skin").asInt(-1) < 0) return 0;
        const ModelRig* rig = rigFor(model); if (!rig) return 0;
        int skin = ins[partIdx].at("skin").asInt(0);
        // مادة الجزء عبر المسار العادي (يُنشئ الشبكة الساكنة أيضاً — نستعملها لقراءة MeshData الأساسية فقط)
        resolveMeshPart(model, partIdx, mat, hasMat);
        std::string rkey = root.id().toString();
        auto pc = poseCache.find(rkey + "_" + std::to_string(skin));
        if (pc == poseCache.end()) {
            RigPose pose; pose.clip = rig->findClip(an.clip); pose.time = an.time; pose.loop = an.loop;
            pose.prevClip = rig->findClip(an.prevClip); pose.prevTime = an.prevTime; pose.prevLoop = an.prevLoop; pose.blend = an.fade;
            std::vector<Mat4> jm; evalRigPose(*rig, skin, pose, jm);
            pc = poseCache.emplace(rkey + "_" + std::to_string(skin), std::move(jm)).first;
        }
        int mi = ins[partIdx].at("mesh").asInt(-1);
        std::string key = part.id().toString();
        auto si = skinInsts.find(key);
        if (si == skinInsts.end()) {
            SkinInst inst; std::string err;
            Result r = readHmesh(project->root() / "Library" / "Converted" / (model.toString() + "_" + std::to_string(mi) + ".hmesh"), inst.base);
            if (!r || !inst.base.skinned()) { skinInsts[key] = SkinInst(); return 0; }
            inst.gpu = gl.createMesh(inst.base, &err);
            si = skinInsts.emplace(key, std::move(inst)).first;
        }
        if (!si->second.gpu) return 0;
        std::vector<float> P, N; skinMeshCpu(si->second.base, pc->second, P, N);
        gl.updateMeshVertices(si->second.gpu, P, N, si->second.base.uvs);
        return si->second.gpu;
    }

    explicit Resolver(GlRenderer& g) : gl(g) {}

    void clear() {
        for (auto& kv : meshes) if (kv.second) gl.destroyMesh(kv.second);
        for (auto& kv : textures) if (kv.second) gl.destroyTexture(kv.second);
        for (auto& kv : partMeshes) if (kv.second) gl.destroyMesh(kv.second);
        for (auto& kv : fileTex) if (kv.second) gl.destroyTexture(kv.second);
        for (auto& kv : skinInsts) if (kv.second.gpu) gl.destroyMesh(kv.second.gpu);
        skinInsts.clear(); rigs.clear(); poseCache.clear();
        partMeshes.clear(); fileTex.clear(); models.clear();
        meshes.clear(); textures.clear(); mats.clear(); warnings.clear();
    }

    uint32_t resolveMesh(const Guid& g) override {
        auto it = meshes.find(g);
        if (it != meshes.end()) return it->second;
        uint32_t id = 0;
        BuiltinMesh kind;
        if (isBuiltinMeshGuid(g, &kind)) {
            id = gl.createMesh(makeBuiltinMesh(kind));
        } else if (project) {
            const AssetRecord* rec = project->assets().findByGuid(g);
            if (rec) {
                auto p0 = project->root() / "Library" / "Converted" / (g.toString() + "_0.hmesh");
                std::error_code ec;
                if (std::filesystem::exists(p0, ec)) {
                    MeshData m; Result r = readHmesh(p0, m);
                    std::string err;
                    if (!r) warnings.push_back("الشبكة " + rec->path + ": " + r.error);
                    else if (!(id = gl.createMesh(m, &err))) warnings.push_back("الشبكة " + rec->path + ": " + err);
                    if (id && std::filesystem::exists(project->root() / "Library" / "Converted" / (g.toString() + "_1.hmesh"), ec))
                        warnings.push_back("النموذج " + rec->path + " يحوي أكثر من شبكة؛ تُعرض الشبكة الأولى فقط (دعم النماذج متعددة الأجزاء قادم)");
                } else {
                    warnings.push_back("النموذج " + rec->path + " لم يُحوَّل بعد (أعد الاستيراد)");
                }
            }
        }
        meshes[g] = id;
        return id;
    }

    const Json& modelDesc(const Guid& g) {
        auto it = models.find(g);
        if (it != models.end()) return it->second;
        Json j;
        if (project) {
            std::string txt;
            if (fs::readFile(project->root() / "Library" / "Converted" / (g.toString() + ".hmodel"), txt, nullptr, 32u << 20)) {
                if (!Json::parse(txt, j) || j.at("format").asString() != "hindmodel") j = Json();
            }
        }
        return models.emplace(g, std::move(j)).first->second;
    }

    uint32_t resolveFileTexture(const std::string& file) {
        auto it = fileTex.find(file);
        if (it != fileTex.end()) return it->second;
        uint32_t id = 0; ImageRGBA img; std::string err;
        if (!decodeImageFile(project->root() / "Library" / "Converted" / file, img, &err)) warnings.push_back("الصورة " + file + ": " + err);
        else if (!(id = gl.createTexture(img.rgba.data(), img.w, img.h, true, true))) warnings.push_back("الصورة " + file + ": فشل رفعها إلى GPU");
        fileTex[file] = id;
        return id;
    }

    uint32_t resolveMeshPart(const Guid& model, int part, RenderMaterial& mat, bool& hasMat) override {
        hasMat = false;
        const Json& d = modelDesc(model);
        const Json& ins = d.at("instances");
        if (!d.isObject() || part < 0 || static_cast<size_t>(part) >= ins.size()) {
            warnings.push_back("النموذج " + model.toString() + ": لا يوجد وصف (.hmodel)؛ أعد الاستيراد");
            return 0;
        }
        int mi = ins[part].at("mesh").asInt(-1);
        std::string key = model.toString() + "_" + std::to_string(mi);
        auto it = partMeshes.find(key);
        uint32_t id = 0;
        if (it != partMeshes.end()) id = it->second;
        else {
            MeshData m; std::string err;
            Result r = readHmesh(project->root() / "Library" / "Converted" / (key + ".hmesh"), m);
            if (!r) warnings.push_back("الشبكة " + key + ": " + r.error);
            else if (!(id = gl.createMesh(m, &err))) warnings.push_back("الشبكة " + key + ": " + err);
            partMeshes[key] = id;
        }
        int ma = ins[part].at("material").asInt(-1);
        const Json& mats_ = d.at("materials");
        if (id && ma >= 0 && static_cast<size_t>(ma) < mats_.size()) {
            const Json& m = mats_[ma];
            mat = RenderMaterial();
            if (m.at("color").size() == 4) {
                mat.baseColor = {m.at("color")[0].asFloat(1), m.at("color")[1].asFloat(1), m.at("color")[2].asFloat(1)};
                mat.alpha = std::max(0.0f, std::min(1.0f, m.at("color")[3].asFloat(1)));
            }
            mat.metallic = std::max(0.0f, std::min(0.15f, m.at("metallic").asFloat(0)));   // لا توجد إضاءة بيئة (IBL): المعدن الكامل يظهر أسود
            mat.roughness = std::max(0.04f, std::min(1.0f, m.at("roughness").asFloat(1)));
            std::string tf = m.at("texture").asString();
            if (!tf.empty() && tf.find('/') == std::string::npos && tf.find("..") == std::string::npos) {
                mat.baseColorTexture = resolveFileTexture(tf);
                if (mat.baseColorTexture) mat.baseColor = {1, 1, 1};     // الخامة تحمل اللون (ضرب بعامل المادة يُهمل هنا لتفادي التعتيم)
            }
            mat.doubleSided = true;
            hasMat = true;
        }
        return id;
    }

    uint32_t resolveTexture(const Guid& g, const std::string& matName) {
        auto it = textures.find(g);
        if (it != textures.end()) return it->second;
        uint32_t id = 0;
        const AssetRecord* rec = project ? project->assets().findByGuid(g) : nullptr;
        if (!rec) {
            warnings.push_back("الخامة " + matName + ": ملف الصورة غير موجود");
        } else {
            ImageRGBA img; std::string err;
            if (!decodeImageFile(project->root() / rec->path, img, &err)) warnings.push_back("الصورة " + rec->path + ": " + err);
            else if (!(id = gl.createTexture(img.rgba.data(), img.w, img.h, true, true))) warnings.push_back("الصورة " + rec->path + ": فشل رفعها إلى GPU");
        }
        textures[g] = id;
        return id;
    }

    bool resolveMaterial(const Guid& g, RenderMaterial& out) override {
        auto it = mats.find(g);
        if (it == mats.end()) {
            Mat m;
            const AssetRecord* rec = project ? project->assets().findByGuid(g) : nullptr;
            if (rec) {
                std::error_code ec;
                auto path = project->root() / rec->path;
                auto sz = std::filesystem::file_size(path, ec);
                if (ec || sz > 4u * 1024 * 1024) {
                    warnings.push_back("الخامة " + rec->path + ": تعذّرت القراءة أو الحجم كبير");
                } else {
                    std::ifstream f(path, std::ios::binary);
                    std::stringstream ss; ss << f.rdbuf();
                    Json j; std::string err; MaterialDesc d;
                    if (!Json::parse(ss.str(), j, &err)) warnings.push_back("الخامة " + rec->path + ": JSON غير صالح");
                    else if (!parseMaterial(j, d, &err)) warnings.push_back("الخامة " + rec->path + ": " + err);
                    else {
                        m.ok = true; m.rm = d.render;
                        if (d.cutout) warnings.push_back("الخامة " + rec->path + ": وضع cutout غير مدعوم بعد؛ تُرسم معتمة");
                        if (!d.baseColorTexture.isNull()) m.rm.baseColorTexture = resolveTexture(d.baseColorTexture, rec->path);
                    }
                }
            }
            it = mats.emplace(g, m).first;
        }
        if (!it->second.ok) return false;
        out = it->second.rm;
        return true;
    }
};

SceneRenderer::SceneRenderer(GlRenderer& gl) : gl_(gl), res_(new Resolver(gl)) {}
SceneRenderer::~SceneRenderer() { if (res_) res_->clear(); }

void SceneRenderer::setProject(Project* p) { clearCache(); project_ = p; res_->project = p; }
void SceneRenderer::clearCache() { res_->clear(); }

RenderEnv SceneRenderer::daylight() {
    RenderEnv e; e.enabled = true;
    e.skyZenith = {0.10f, 0.26f, 0.60f}; e.skyHorizon = {0.58f, 0.68f, 0.80f}; e.ground = {0.20f, 0.17f, 0.13f};
    e.sunDir = Vec3(-0.45f, -0.75f, -0.35f).normalized(); e.sunColor = {1.0f, 0.90f, 0.72f};
    e.fogDensity = 0.012f; e.ambientBoost = 1.0f;
    return e;
}

bool SceneRenderer::renderWith(Scene& scene, RenderFrame& frame, bool defaultLight, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    res_->warnings.clear();
    ExtractResult x = extractRenderScene(scene, *res_);
    frame.lights = x.lights;
    if (frame.lights.empty() && defaultLight) {
        RenderLight l; l.kind = RenderLight::Directional; l.direction = Vec3(-0.4f, -1.0f, -0.3f).normalized(); l.intensity = 2.5f;
        frame.lights.push_back(l);
    }
    frame.ambient = gameAmbient();
    frame.env = env_;
    if (env_.enabled) {
        for (const RenderLight& l : frame.lights) if (l.kind == RenderLight::Directional) { frame.env.sunDir = l.direction; break; }
        frame.ambient = {0, 0, 0};
        if (frame.shadowMapSize < 2048) frame.shadowMapSize = 2048;
    }
    RenderStats st = gl_.render(frame, x.objects, w, h, fbo);
    if (info) {
        info->stats = st; info->objects = (int)x.objects.size(); info->lights = (int)frame.lights.size(); info->missingMeshes = x.missingMeshes;
        info->warnings = res_->warnings;
        info->warnings.insert(info->warnings.end(), x.warnings.begin(), x.warnings.end());
    }
    return true;
}

bool SceneRenderer::renderEditor(Scene& scene, const EditorCamera& cam, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    if (!gl_.ready() || w <= 0 || h <= 0) { if (info) info->error = "العارض غير جاهز"; return false; }
    RenderFrame f; f.clear[0] = 0.16f; f.clear[1] = 0.16f; f.clear[2] = 0.18f; f.clear[3] = 1;
    buildEditorFrame(cam, (float)w / (float)h, f);
    return renderWith(scene, f, true, w, h, fbo, info);
}

bool SceneRenderer::renderGame(Scene& scene, int w, int h, unsigned fbo, SceneRenderInfo* info) {
    if (!gl_.ready() || w <= 0 || h <= 0) { if (info) info->error = "العارض غير جاهز"; return false; }
    RenderFrame f; f.clear[0] = 0.19f; f.clear[1] = 0.30f; f.clear[2] = 0.47f; f.clear[3] = 1;
    if (!buildCameraFrame(scene, (float)w / (float)h, f)) {
        f.clear[0] = f.clear[1] = f.clear[2] = 0.05f;
        gl_.render(f, {}, w, h, fbo);
        if (info) info->error = "لا توجد كاميرا نشطة في المشهد";
        return false;
    }
    return renderWith(scene, f, false, w, h, fbo, info);
}

}  // namespace hind
