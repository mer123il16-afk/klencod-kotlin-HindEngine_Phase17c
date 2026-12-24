#include <algorithm>
#include <cmath>
#include <cstring>

#include "hind/import/MeshData.h"

namespace hind {
namespace {

// يأخذ عينة قناة عند زمن t (خطي، وslerp للدوران)
void sampleChannel(const RigChannel& c, float t, float* out) {
    int comps = c.path == 1 ? 4 : 3;
    size_t n = c.times.size();
    if (n == 1 || t <= c.times.front()) { std::memcpy(out, c.values.data(), comps * 4); return; }
    if (t >= c.times.back()) { std::memcpy(out, c.values.data() + (n - 1) * comps, comps * 4); return; }
    size_t hi = std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin(), lo = hi - 1;
    float span = c.times[hi] - c.times[lo], a = span > 1e-9f ? (t - c.times[lo]) / span : 0.0f;
    const float* A = c.values.data() + lo * comps; const float* B = c.values.data() + hi * comps;
    if (c.path == 1) {
        float dot = A[0] * B[0] + A[1] * B[1] + A[2] * B[2] + A[3] * B[3], sgn = dot < 0 ? -1.0f : 1.0f; dot = std::fabs(dot);
        float k0, k1;
        if (dot > 0.9995f) { k0 = 1 - a; k1 = a * sgn; }
        else { float th = std::acos(std::min(1.0f, dot)), sn = std::sin(th); k0 = std::sin((1 - a) * th) / sn; k1 = std::sin(a * th) / sn * sgn; }
        float q[4]; float l = 0;
        for (int i = 0; i < 4; ++i) { q[i] = A[i] * k0 + B[i] * k1; l += q[i] * q[i]; }
        l = std::sqrt(l); if (l < 1e-9f) l = 1;
        for (int i = 0; i < 4; ++i) out[i] = q[i] / l;
    } else for (int i = 0; i < 3; ++i) out[i] = A[i] + (B[i] - A[i]) * a;
}

float wrapTime(const RigClip& c, float t, bool loop) {
    if (c.duration <= 1e-6f) return 0;
    if (loop) { t = std::fmod(t, c.duration); if (t < 0) t += c.duration; return t; }
    return std::max(0.0f, std::min(t, c.duration));
}

struct LocalTRS { Vec3 t; Quat r; Vec3 s; };

void applyClip(const ModelRig& rig, int clipIdx, float time, bool loop, std::vector<LocalTRS>& out, std::vector<char>& touched) {
    if (clipIdx < 0 || static_cast<size_t>(clipIdx) >= rig.clips.size()) return;
    const RigClip& clip = rig.clips[clipIdx]; float t = wrapTime(clip, time, loop);
    for (const RigChannel& c : clip.channels) {
        if (c.node < 0 || static_cast<size_t>(c.node) >= out.size() || c.times.empty()) continue;
        float v[4]; sampleChannel(c, t, v); touched[c.node] = 1;
        if (c.path == 0) out[c.node].t = {v[0], v[1], v[2]}; else if (c.path == 1) out[c.node].r = Quat(v[0], v[1], v[2], v[3]); else out[c.node].s = {v[0], v[1], v[2]};
    }
}

}  // namespace

void evalRigPose(const ModelRig& rig, int skin, const RigPose& pose, std::vector<Mat4>& jointMats) {
    jointMats.clear();
    if (skin < 0 || static_cast<size_t>(skin) >= rig.skins.size()) return;
    const RigSkin& sk = rig.skins[skin];
    size_t n = rig.nodes.size();
    std::vector<LocalTRS> a(n), b;
    std::vector<char> ta(n, 0), tb;
    for (size_t i = 0; i < n; ++i) a[i] = {rig.nodes[i].t, rig.nodes[i].r, rig.nodes[i].s};
    applyClip(rig, pose.clip, pose.time, pose.loop, a, ta);
    if (pose.prevClip >= 0 && pose.blend < 1.0f) {     // مزج مع المقطع السابق
        b.resize(n); tb.assign(n, 0);
        for (size_t i = 0; i < n; ++i) b[i] = {rig.nodes[i].t, rig.nodes[i].r, rig.nodes[i].s};
        applyClip(rig, pose.prevClip, pose.prevTime, pose.prevLoop, b, tb);
        float w = std::max(0.0f, pose.blend);
        for (size_t i = 0; i < n; ++i) {
            const LocalTRS& p = b[i]; LocalTRS& c = a[i];
            c.t = p.t + (c.t - p.t) * w; c.s = p.s + (c.s - p.s) * w;
            Quat q0 = p.r, q1 = c.r; float d = q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w; if (d < 0) q1 = {-q1.x, -q1.y, -q1.z, -q1.w};
            c.r = Quat(q0.x + (q1.x - q0.x) * w, q0.y + (q1.y - q0.y) * w, q0.z + (q1.z - q0.z) * w, q0.w + (q1.w - q0.w) * w).normalized();
        }
    }
    std::vector<Mat4> world(n); std::vector<char> done(n, 0);
    // الآباء قد يأتون بعد الأبناء في الترتيب: نحل بالتكرار مع حارس عمق
    for (size_t i = 0; i < n; ++i) {
        std::vector<int> chain;
        for (int k = static_cast<int>(i); k >= 0 && !done[k]; k = rig.nodes[k].parent) { chain.push_back(k); if (chain.size() > n) break; }
        for (size_t q = chain.size(); q-- > 0;) {
            int k = chain[q]; Mat4 local = Mat4::trs(a[k].t, a[k].r, a[k].s);
            int pr = rig.nodes[k].parent; world[k] = pr >= 0 ? world[pr] * local : local; done[k] = 1;
        }
    }
    jointMats.resize(sk.joints.size());
    for (size_t j = 0; j < sk.joints.size(); ++j) jointMats[j] = world[sk.joints[j]] * (j < sk.ibm.size() ? sk.ibm[j] : Mat4());
}

void skinMeshCpu(const MeshData& m, const std::vector<Mat4>& jm, std::vector<float>& outPos, std::vector<float>& outNor) {
    size_t vc = m.vertexCount();
    outPos.assign(m.positions.size(), 0.0f); outNor.assign(m.normals.size(), 0.0f);
    bool hasN = m.normals.size() == m.positions.size();
    for (size_t v = 0; v < vc; ++v) {
        float px = m.positions[v * 3], py = m.positions[v * 3 + 1], pz = m.positions[v * 3 + 2];
        float nx = hasN ? m.normals[v * 3] : 0, ny = hasN ? m.normals[v * 3 + 1] : 0, nz = hasN ? m.normals[v * 3 + 2] : 0;
        float ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
        for (int k = 0; k < 4; ++k) {
            float w = m.weights[v * 4 + k]; if (w <= 0) continue;
            size_t j = m.joints[v * 4 + k]; if (j >= jm.size()) continue;
            const float* M = jm[j].m;
            ax += w * (M[0] * px + M[4] * py + M[8] * pz + M[12]); ay += w * (M[1] * px + M[5] * py + M[9] * pz + M[13]); az += w * (M[2] * px + M[6] * py + M[10] * pz + M[14]);
            bx += w * (M[0] * nx + M[4] * ny + M[8] * nz); by += w * (M[1] * nx + M[5] * ny + M[9] * nz); bz += w * (M[2] * nx + M[6] * ny + M[10] * nz);
        }
        outPos[v * 3] = ax; outPos[v * 3 + 1] = ay; outPos[v * 3 + 2] = az;
        if (hasN) { float l = std::sqrt(bx * bx + by * by + bz * bz); if (l < 1e-9f) l = 1; outNor[v * 3] = bx / l; outNor[v * 3 + 1] = by / l; outNor[v * 3 + 2] = bz / l; }
    }
}

// ---- .hanim
Result writeHanim(const std::filesystem::path& p, const ModelRig& rig) {
    std::string b;
    auto u32 = [&](uint32_t v) { b.append(reinterpret_cast<const char*>(&v), 4); };
    auto f32 = [&](const float* f, size_t n) { b.append(reinterpret_cast<const char*>(f), n * 4); };
    auto str = [&](const std::string& s) { u32(static_cast<uint32_t>(s.size())); b += s; };
    b.append("HANM", 4); u32(1);
    u32(static_cast<uint32_t>(rig.nodes.size()));
    for (auto& n : rig.nodes) { str(n.name); u32(static_cast<uint32_t>(n.parent + 1)); float v[10] = {n.t.x, n.t.y, n.t.z, n.r.x, n.r.y, n.r.z, n.r.w, n.s.x, n.s.y, n.s.z}; f32(v, 10); }
    u32(static_cast<uint32_t>(rig.skins.size()));
    for (auto& s : rig.skins) { u32(static_cast<uint32_t>(s.joints.size())); for (int j : s.joints) u32(static_cast<uint32_t>(j)); for (auto& m : s.ibm) f32(m.m, 16); }
    u32(static_cast<uint32_t>(rig.clips.size()));
    for (auto& c : rig.clips) {
        str(c.name); f32(&c.duration, 1); u32(static_cast<uint32_t>(c.channels.size()));
        for (auto& ch : c.channels) { u32(static_cast<uint32_t>(ch.node)); u32(static_cast<uint32_t>(ch.path)); u32(static_cast<uint32_t>(ch.times.size())); f32(ch.times.data(), ch.times.size()); f32(ch.values.data(), ch.values.size()); }
    }
    std::string err;
    if (!fs::writeFileAtomic(p, b, &err)) return Result::Fail(err);
    return Result::Ok();
}

Result readHanim(const std::filesystem::path& p, ModelRig& out) {
    std::string b, err;
    if (!fs::readFile(p, b, &err, 256u << 20)) return Result::Fail(err);
    size_t o = 0; bool bad = false;
    auto need = [&](size_t n) { if (o + n > b.size()) { bad = true; return false; } return true; };
    auto u32 = [&]() { uint32_t v = 0; if (need(4)) { std::memcpy(&v, b.data() + o, 4); o += 4; } return v; };
    auto f32 = [&](float* f, size_t n) { if (need(n * 4)) { std::memcpy(f, b.data() + o, n * 4); o += n * 4; } };
    auto str = [&]() { uint32_t n = u32(); std::string s; if (!bad && n < 4096 && need(n)) { s.assign(b, o, n); o += n; } else bad = true; return s; };
    if (b.size() < 8 || b.compare(0, 4, "HANM") != 0) return Result::Fail("ملف أنيميشن تالف");
    o = 4; if (u32() != 1) return Result::Fail("إصدار الأنيميشن غير مدعوم");
    ModelRig r;
    uint32_t nn = u32(); if (nn > 100000) return Result::Fail("ملف أنيميشن تالف");
    for (uint32_t i = 0; i < nn && !bad; ++i) { RigNode n; n.name = str(); n.parent = static_cast<int>(u32()) - 1; float v[10]; f32(v, 10); n.t = {v[0], v[1], v[2]}; n.r = Quat(v[3], v[4], v[5], v[6]); n.s = {v[7], v[8], v[9]}; if (n.parent >= static_cast<int>(nn)) bad = true; r.nodes.push_back(n); }
    uint32_t ns = u32(); if (ns > 1000) return Result::Fail("ملف أنيميشن تالف");
    for (uint32_t i = 0; i < ns && !bad; ++i) { RigSkin s; uint32_t nj = u32(); if (nj > 4096) { bad = true; break; } for (uint32_t j = 0; j < nj; ++j) { uint32_t jn = u32(); if (jn >= nn) bad = true; s.joints.push_back(static_cast<int>(jn)); } for (uint32_t j = 0; j < nj && !bad; ++j) { Mat4 m; f32(m.m, 16); s.ibm.push_back(m); } r.skins.push_back(std::move(s)); }
    uint32_t nc = u32(); if (nc > 10000) return Result::Fail("ملف أنيميشن تالف");
    for (uint32_t i = 0; i < nc && !bad; ++i) {
        RigClip c; c.name = str(); f32(&c.duration, 1); uint32_t nch = u32(); if (nch > 100000) { bad = true; break; }
        for (uint32_t k = 0; k < nch && !bad; ++k) {
            RigChannel ch; ch.node = static_cast<int>(u32()); ch.path = static_cast<int>(u32()); uint32_t nt = u32();
            if (nt > 10000000 || ch.path > 2 || ch.node >= static_cast<int>(nn)) { bad = true; break; }
            ch.times.resize(nt); f32(ch.times.data(), nt); ch.values.resize(static_cast<size_t>(nt) * (ch.path == 1 ? 4 : 3)); f32(ch.values.data(), ch.values.size());
            c.channels.push_back(std::move(ch));
        }
        r.clips.push_back(std::move(c));
    }
    if (bad) return Result::Fail("ملف أنيميشن تالف (قص/حجم)");
    out = std::move(r); return Result::Ok();
}

}  // namespace hind
