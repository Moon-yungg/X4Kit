#include "x4/mesh.h"

#include <algorithm>
#include <format>

namespace x4 {

void Bounds::add(const float* p) {
    for (int i = 0; i < 3; ++i) {
        if (empty || p[i] < min[i]) min[i] = p[i];
        if (empty || p[i] > max[i]) max[i] = p[i];
    }
    empty = false;
}

Bounds bounds(const Mesh& m) {
    Bounds b;
    for (std::size_t v = 0; v < m.vertex_count(); ++v) b.add(&m.positions[v * 3]);
    return b;
}

std::array<float, 3> Transform::rotate(const std::array<float, 3>& v) const {
    // v' = q v q*, expanded: v + 2w (u x v) + 2 u x (u x v)
    const float x = rot[0], y = rot[1], z = rot[2], w = rot[3];
    float tx = 2 * (y * v[2] - z * v[1]);
    float ty = 2 * (z * v[0] - x * v[2]);
    float tz = 2 * (x * v[1] - y * v[0]);
    return {v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx)};
}

std::array<float, 3> Transform::apply(const std::array<float, 3>& v) const {
    auto r = rotate(v);
    return {r[0] + pos[0], r[1] + pos[1], r[2] + pos[2]};
}

Transform Transform::operator*(const Transform& c) const {
    Transform t;
    t.pos = apply(c.pos);
    const auto& a = rot;
    const auto& b = c.rot;
    t.rot = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
             a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    return t;
}

Transform Transform::inverse() const {
    Transform t;
    t.rot = {-rot[0], -rot[1], -rot[2], rot[3]};
    t.pos = t.rotate({-pos[0], -pos[1], -pos[2]});
    return t;
}

std::string obj_material_name(const std::string& name) {
    if (name.empty()) return "default";
    std::string s = name;
    for (auto& c : s)
        if (static_cast<unsigned char>(c) <= ' ' || c == '#') c = '_';
    return s;
}

void ObjWriter::add(const Mesh& m, const std::string& name, const Transform& t, bool left_handed) {
    const float zs = left_handed ? -1.0f : 1.0f;
    const std::size_t n = m.vertex_count();
    const bool has_n = m.normals.size() == n * 3, has_uv = m.uvs.size() == n * 2;
    body_ += std::format("o {}\n", obj_material_name(name));
    // left-handed game space -> right-handed OBJ: negate z. Mirroring flips the triangles' orientation, so the game's
    // clockwise front faces come out counter-clockwise, as OBJ expects, with the index order kept.
    for (std::size_t v = 0; v < n; ++v) {
        auto p = t.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
        p[2] *= zs;
        bounds_.add(p.data());
        body_ += std::format("v {:.6g} {:.6g} {:.6g}", p[0], p[1], p[2]);
        if (vertex_colors) {
            const bool tinted = m.colors.size() == n * 4;  // else white: a file has colours on all vertices or on none
            for (int c = 0; c < 3; ++c) body_ += std::format(" {:.4g}", tinted ? m.colors[v * 4 + c] / 255.0f : 1.0f);
        }
        body_ += '\n';
    }
    if (has_n)
        for (std::size_t v = 0; v < n; ++v) {
            auto d = t.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]});
            body_ += std::format("vn {:.4g} {:.4g} {:.4g}\n", d[0], d[1], zs * d[2]);
        }
    if (has_uv)  // Direct3D's v runs down, OBJ's up
        for (std::size_t v = 0; v < n; ++v) body_ += std::format("vt {:.6g} {:.6g}\n", m.uvs[v * 2], 1.0f - m.uvs[v * 2 + 1]);

    std::vector<MeshGroup> groups = m.groups;
    if (groups.empty()) groups.push_back({{}, 0, static_cast<std::uint32_t>(m.indices.size())});
    for (auto& g : groups) {
        std::string mat = obj_material_name(g.material);
        if (std::find(materials_.begin(), materials_.end(), mat) == materials_.end()) materials_.push_back(mat);
        body_ += "usemtl " + mat + "\n";
        std::size_t end = std::min<std::size_t>(std::size_t(g.first) + g.count, m.indices.size());
        for (std::size_t i = g.first; i + 3 <= end; i += 3) {
            std::size_t f[3] = {m.indices[i], m.indices[i + 1], m.indices[i + 2]};
            if (f[0] >= n || f[1] >= n || f[2] >= n) continue;  // readers check this; never write a bad reference
            if (f[0] == f[1] || f[1] == f[2] || f[0] == f[2]) continue;  // degenerate (strip restarts, padding)
            body_ += "f";
            for (auto k : f) {
                std::size_t vi = vertices_ + k + 1, ti = uvs_ + k + 1, ni = normals_ + k + 1;
                if (has_uv && has_n) body_ += std::format(" {}/{}/{}", vi, ti, ni);
                else if (has_uv) body_ += std::format(" {}/{}", vi, ti);
                else if (has_n) body_ += std::format(" {}//{}", vi, ni);
                else body_ += std::format(" {}", vi);
            }
            body_ += "\n";
            ++triangles_;
        }
    }
    vertices_ += n;
    if (has_n) normals_ += n;
    if (has_uv) uvs_ += n;
}

std::string ObjWriter::obj(const std::string& mtl_file) const {
    std::string s = "# x4kit-cli: right-handed, y up (XMF: game z negated), v = 1 - file v\n";
    if (!mtl_file.empty()) s += "mtllib " + mtl_file + "\n";
    return s + body_;
}

std::string ObjWriter::mtl(const std::function<std::string(const std::string&)>& describe) const {
    std::string s = "# x4kit-cli: material names from the game\n";
    for (auto& m : materials_) {
        std::string body = describe ? describe(m) : std::string();
        if (body.empty()) body = "Kd 0.7 0.7 0.7\nKa 0 0 0\nKs 0.2 0.2 0.2\nNs 30\n";
        s += "newmtl " + m + "\n" + body + "\n";
    }
    return s;
}

}  // namespace x4
