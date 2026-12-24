#include "TestFramework.h"
#include "hind/import/MeshData.h"
using namespace hind;

// عظمتان: الجذر ثابت، الابن يدور 90° حول Z بين 0 و1 ث. رأس واحد على الابن عند (1,0,0) ⇒ يصل إلى (0,1,0) عند t=1.
static ModelRig twoBones() {
    ModelRig r; r.nodes.resize(2); r.nodes[1].parent = 0; r.nodes[1].t = {0, 0, 0};
    RigSkin sk; sk.joints = {0, 1}; sk.ibm = {Mat4(), Mat4()}; r.skins.push_back(sk);
    RigClip c; c.name = "bend"; c.duration = 1;
    RigChannel ch; ch.node = 1; ch.path = 1; ch.times = {0, 1};
    Quat q1 = Quat::fromAxisAngle({0, 0, 1}, 1.5707963f);
    ch.values = {0, 0, 0, 1, q1.x, q1.y, q1.z, q1.w}; c.channels.push_back(ch); r.clips.push_back(c); return r;
}
static MeshData oneVertex() {
    MeshData m; m.positions = {1, 0, 0, 1, 0, 0, 1, 0, 0}; m.normals = {1, 0, 0, 1, 0, 0, 1, 0, 0}; m.indices = {0, 1, 2};
    m.joints = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}; m.weights = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}; return m;
}

TEST(rig_pose_rotates_skinned_vertex_with_bone_and_blends) {
    ModelRig r = twoBones(); MeshData m = oneVertex(); CHECK(m.skinned());
    std::vector<Mat4> jm; std::vector<float> P, N;
    RigPose p; p.clip = 0; p.time = 0; evalRigPose(r, 0, p, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[0], 1.0f, 1e-4f); CHECK_NEAR(P[1], 0.0f, 1e-4f);
    p.loop = false; p.time = 1; evalRigPose(r, 0, p, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[0], 0.0f, 1e-4f); CHECK_NEAR(P[1], 1.0f, 1e-4f); CHECK_NEAR(N[1], 1.0f, 1e-4f);
    p.loop = true; p.time = 0.5f; evalRigPose(r, 0, p, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[0], 0.7071f, 1e-3f);
    p.time = 3.0f; p.loop = false; evalRigPose(r, 0, p, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[1], 1.0f, 1e-4f);   // غير متكرر: يثبت على الأخير
    p.time = 1.5f; p.loop = true; evalRigPose(r, 0, p, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[0], 0.7071f, 1e-3f);      // متكرر: يلتف
    RigPose b; b.clip = 0; b.loop = false; b.time = 1; b.prevClip = 0; b.prevTime = 0; b.blend = 0.5f; evalRigPose(r, 0, b, jm); skinMeshCpu(m, jm, P, N); CHECK_NEAR(P[0], 0.7071f, 2e-2f);  // مزج منتصف
}

TEST(rig_hanim_and_skinned_hmesh_roundtrip) {
    TempDir d; ModelRig r = twoBones();
    CHECK(writeHanim(d.path / "a.hanim", r)); ModelRig back; CHECK(readHanim(d.path / "a.hanim", back));
    CHECK_EQ(back.nodes.size(), size_t(2)); CHECK_EQ(back.clips[0].name, std::string("bend")); CHECK_EQ(back.skins[0].joints.size(), size_t(2)); CHECK_NEAR(back.clips[0].channels[0].values[7], r.clips[0].channels[0].values[7], 1e-6f);
    MeshData m = oneVertex(); CHECK(writeHmesh(d.path / "m.hmesh", m)); MeshData mb; CHECK(readHmesh(d.path / "m.hmesh", mb)); CHECK(mb.skinned()); CHECK_EQ(mb.joints[0], uint16_t(1));
    std::string raw; fs::readFile(d.path / "a.hanim", raw, nullptr, 1 << 20); raw.resize(raw.size() / 2); fs::writeFileAtomic(d.path / "t.hanim", raw, nullptr);
    ModelRig bad; CHECK(!readHanim(d.path / "t.hanim", bad));       // ملف مقطوع يُرفض ولا ينهار
}
