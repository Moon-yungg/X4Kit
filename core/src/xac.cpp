// XAC reader and writer: chunk walk with every count checked against the bytes left (docs/formats/xac.md)
#include "x4/xac.h"

#include <bit>
#include <cstring>
#include <format>

#include "x4/error.h"

namespace x4 {
namespace {

struct Reader {
    std::span<const std::uint8_t> d;
    std::size_t pos = 0;

    std::size_t left() const { return d.size() - pos; }
    void need(std::uint64_t n) const {
        if (n > left()) throw Error(std::format("xac: data ends early at offset {} ({} bytes needed)", pos, n));
    }
    void skip(std::uint64_t n) {
        need(n);
        pos += static_cast<std::size_t>(n);
    }
    std::uint8_t u8() {
        need(1);
        return d[pos++];
    }
    std::uint32_t u32() {
        need(4);
        std::uint32_t v = std::uint32_t(d[pos]) | std::uint32_t(d[pos + 1]) << 8 | std::uint32_t(d[pos + 2]) << 16 |
                          std::uint32_t(d[pos + 3]) << 24;
        pos += 4;
        return v;
    }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    float f32() { return std::bit_cast<float>(u32()); }
    std::uint16_t u16() {
        need(2);
        std::uint16_t v = static_cast<std::uint16_t>(d[pos] | d[pos + 1] << 8);
        pos += 2;
        return v;
    }
    template <std::size_t N>
    void bytes(std::array<std::uint8_t, N>& out) {
        for (auto& b : out) b = u8();
    }
    template <std::size_t N>
    void floats(std::array<float, N>& out) {
        for (auto& v : out) v = f32();
    }
    std::vector<std::uint8_t> blob(std::uint64_t n) {
        need(n);
        std::vector<std::uint8_t> out(d.begin() + static_cast<std::ptrdiff_t>(pos),
                                      d.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += static_cast<std::size_t>(n);
        return out;
    }
    std::string str() {
        std::uint32_t n = u32();
        need(n);
        std::string s(reinterpret_cast<const char*>(d.data() + pos), n);
        pos += n;
        return s;
    }
    // a count of records of at least `min_size` bytes each must fit in what is left
    std::uint32_t count(std::size_t min_size, const char* what) {
        std::uint32_t n = u32();
        if (std::uint64_t(n) * min_size > left()) throw Error(std::format("xac: {} count {} does not fit the file", what, n));
        return n;
    }
};

constexpr std::size_t kNodeMin = 16 + 16 + 12 + 12 + 12 + 8 + 4 + 4 + 4 + 64 + 4 + 4;

void read_nodes(Reader& r, XacActor& a) {
    std::uint32_t n = r.count(kNodeMin, "node");
    a.root_nodes = r.u32();
    a.nodes.resize(n);
    for (auto& node : a.nodes) {
        r.floats(node.rotation);
        r.floats(node.scale_rotation);
        r.floats(node.position);
        r.floats(node.scale);
        r.floats(node.shear);
        node.lods = r.u32();
        node.unknown = r.u32();
        node.parent = r.i32();
        node.children = r.u32();
        node.flags = r.u32();
        r.floats(node.obb);
        node.importance = r.f32();
        node.name = r.str();
    }
    for (std::size_t i = 0; i < a.nodes.size(); ++i)
        if (a.nodes[i].parent >= static_cast<std::int32_t>(n) || a.nodes[i].parent < -1)
            throw Error(std::format("xac: node {} has parent {}", i, a.nodes[i].parent));
}

void read_material(Reader& r, XacActor& a) {
    XacMaterial m;
    r.floats(m.colors);
    m.shine = r.f32();
    m.shine_strength = r.f32();
    m.opacity = r.f32();
    m.ior = r.f32();
    m.double_sided = r.u8();
    m.wireframe = r.u8();
    m.transparency = r.u8();
    std::uint8_t layers = r.u8();
    m.name = r.str();
    for (int i = 0; i < layers; ++i) {
        XacTextureLayer l;
        r.floats(l.transform);
        l.material = r.u16();
        l.map_type = r.u8();
        l.blend = r.u8();
        l.texture = r.str();
        m.layers.push_back(std::move(l));
    }
    a.materials.push_back(std::move(m));
}

void read_mesh(Reader& r, XacActor& a) {
    XacMesh m;
    m.node = r.u32();
    m.range_count = r.u32();
    m.vertex_count = r.u32();
    m.index_count = r.u32();
    std::uint32_t nsub = r.u32();
    std::uint32_t nattr = r.u32();
    m.collision = r.u8() != 0;
    r.bytes(m.padding);
    if (m.node >= a.nodes.size()) throw Error(std::format("xac: mesh node {} of {}", m.node, a.nodes.size()));
    if (std::uint64_t(nattr) * 12 > r.left() || std::uint64_t(nsub) * 16 > r.left())
        throw Error("xac: mesh layer or submesh count does not fit the file");
    for (std::uint32_t i = 0; i < nattr; ++i) {
        XacAttribute at;
        at.type = r.u32();
        at.size = r.u32();
        r.bytes(at.flags);
        at.data = r.blob(std::uint64_t(at.size) * m.vertex_count);
        m.attributes.push_back(std::move(at));
    }
    std::uint64_t vstart = 0, total_indices = 0;
    for (std::uint32_t i = 0; i < nsub; ++i) {
        XacSubMesh s;
        std::uint32_t nidx = r.u32();
        s.vertex_count = r.u32();
        s.material = r.u32();
        s.bones = r.u32();
        s.vertex_start = static_cast<std::uint32_t>(vstart);
        r.need(std::uint64_t(nidx) * 4 + std::uint64_t(s.bones) * 4);
        s.indices.resize(nidx);
        for (auto& x : s.indices) {
            x = r.u32();
            if (std::uint64_t(x) >= s.vertex_count)
                throw Error(std::format("xac: submesh {} index {} >= its {} vertices", i, x, s.vertex_count));
        }
        s.bone_ids.resize(s.bones);
        for (auto& b : s.bone_ids) {
            b = r.u32();
            if (b >= a.nodes.size()) throw Error(std::format("xac: submesh {} names bone {} of {}", i, b, a.nodes.size()));
        }
        vstart += s.vertex_count;
        total_indices += nidx;
        if (vstart > m.vertex_count) throw Error("xac: submeshes hold more vertices than the mesh");
        m.submeshes.push_back(std::move(s));
    }
    if (total_indices != m.index_count)
        a.notes.push_back(std::format("mesh {}: {} indices declared, submeshes hold {}", a.meshes.size(), m.index_count, total_indices));
    a.meshes.push_back(std::move(m));
}

void read_skin(Reader& r, XacActor& a) {
    XacSkin s;
    s.node = r.u32();
    s.local_bones = r.u32();
    s.influences = r.u32();
    s.collision = r.u8() != 0;
    r.bytes(s.padding);
    r.need(std::uint64_t(s.influences) * 8);
    s.table.resize(s.influences);
    for (auto& w : s.table) {
        w.weight = r.f32();
        w.bone = r.u16();
        w.padding = r.u16();
        if (w.bone >= a.nodes.size()) throw Error(std::format("xac: skin weight on bone {} of {}", w.bone, a.nodes.size()));
    }
    // the range table's length is the matching mesh's range count (the last mesh read for that node)
    const XacMesh* mesh = nullptr;
    for (auto& m : a.meshes)
        if (m.node == s.node && m.collision == s.collision) mesh = &m;
    if (!mesh) throw Error(std::format("xac: skin for node {} has no mesh before it", s.node));
    s.ranges = mesh->range_count;
    r.need(std::uint64_t(s.ranges) * 8);
    s.range_table.resize(s.ranges);
    for (auto& g : s.range_table) {
        g.first = r.u32();
        g.count = r.u32();
        if (std::uint64_t(g.first) + g.count > s.influences) throw Error("xac: skin range past the influence table");
    }
    a.skins.push_back(std::move(s));
}

void read_morphs(Reader& r, XacActor& a) {
    std::uint32_t n = r.count(28, "morph target");
    XacMorphs m;
    m.lod = r.u32();
    for (std::uint32_t t = 0; t < n; ++t) {
        XacMorphTarget mt;
        mt.min = r.f32();
        mt.max = r.f32();
        mt.lod = r.u32();
        std::uint32_t deforms = r.u32(), transforms = r.u32();
        mt.phonemes = r.u32();
        mt.name = r.str();
        for (std::uint32_t k = 0; k < deforms; ++k) {
            XacDeform d;
            d.node = r.u32();
            d.min = r.f32();
            d.max = r.f32();
            std::uint32_t nv = r.u32();
            r.need(std::uint64_t(nv) * (6 + 3 + 3 + 4));
            d.positions.resize(std::size_t(nv) * 3);
            for (auto& v : d.positions) v = r.u16();
            d.normals = r.blob(std::uint64_t(nv) * 3);
            d.tangents = r.blob(std::uint64_t(nv) * 3);
            d.vertices.resize(nv);
            for (auto& v : d.vertices) v = r.u32();
            mt.deforms.push_back(std::move(d));
        }
        r.need(std::uint64_t(transforms) * 60);
        mt.transforms.resize(transforms);
        for (auto& tr : mt.transforms)
            for (auto& w : tr) w = r.u32();
        m.targets.push_back(std::move(mt));
    }
    a.morph_targets += n;
    a.morphs.push_back(std::move(m));
}

struct Writer {
    std::vector<std::uint8_t> out;

    void u8(std::uint8_t v) { out.push_back(v); }
    void u16(std::uint16_t v) {
        u8(static_cast<std::uint8_t>(v));
        u8(static_cast<std::uint8_t>(v >> 8));
    }
    void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void i32(std::int32_t v) { u32(static_cast<std::uint32_t>(v)); }
    void f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
    void size(std::size_t n) {
        if (n > 0xffffffffu) throw Error("xac: a table is too large for the format");
        u32(static_cast<std::uint32_t>(n));
    }
    void str(const std::string& s) {
        size(s.size());
        out.insert(out.end(), s.begin(), s.end());
    }
    template <class C>
    void bytes(const C& c) { out.insert(out.end(), c.begin(), c.end()); }
    template <class C>
    void floats(const C& c) { for (float v : c) f32(v); }
};

void write_nodes(Writer& w, const XacActor& a) {
    w.size(a.nodes.size());
    w.u32(a.root_nodes);
    for (auto& n : a.nodes) {
        w.floats(n.rotation);
        w.floats(n.scale_rotation);
        w.floats(n.position);
        w.floats(n.scale);
        w.floats(n.shear);
        w.u32(n.lods);
        w.u32(n.unknown);
        w.i32(n.parent);
        w.u32(n.children);
        w.u32(n.flags);
        w.floats(n.obb);
        w.f32(n.importance);
        w.str(n.name);
    }
}

// the layers go after `declared`, the length the chunk header states (see read_xac)
void write_material(Writer& w, const XacMaterial& m, std::size_t start, std::size_t& declared) {
    if (m.layers.size() > 255) throw Error("xac: a material has more than 255 texture layers");
    w.floats(m.colors);
    w.f32(m.shine);
    w.f32(m.shine_strength);
    w.f32(m.opacity);
    w.f32(m.ior);
    w.u8(m.double_sided);
    w.u8(m.wireframe);
    w.u8(m.transparency);
    w.u8(static_cast<std::uint8_t>(m.layers.size()));
    w.str(m.name);
    declared = w.out.size() - start;
    for (auto& l : m.layers) {
        w.floats(l.transform);
        w.u16(l.material);
        w.u8(l.map_type);
        w.u8(l.blend);
        w.str(l.texture);
    }
}

void write_mesh(Writer& w, const XacMesh& m) {
    w.u32(m.node);
    w.u32(m.range_count);
    w.u32(m.vertex_count);
    w.u32(m.index_count);
    w.size(m.submeshes.size());
    w.size(m.attributes.size());
    w.u8(m.collision ? 1 : 0);
    w.bytes(m.padding);
    for (auto& at : m.attributes) {
        if (at.data.size() != std::size_t(at.size) * m.vertex_count) throw Error("xac: a vertex layer's size does not fit its mesh");
        w.u32(at.type);
        w.u32(at.size);
        w.bytes(at.flags);
        w.bytes(at.data);
    }
    for (auto& s : m.submeshes) {
        w.size(s.indices.size());
        w.u32(s.vertex_count);
        w.u32(s.material);
        w.size(s.bone_ids.size());
        for (auto x : s.indices) w.u32(x);
        for (auto b : s.bone_ids) w.u32(b);
    }
}

void write_skin(Writer& w, const XacActor& a, const XacSkin& s) {
    // read_skin takes the table's length from the mesh, so a skin that disagrees would derail the file
    const XacMesh* mesh = nullptr;
    for (auto& m : a.meshes)
        if (m.node == s.node && m.collision == s.collision) mesh = &m;
    if (!mesh || mesh->range_count != s.range_table.size()) throw Error("xac: a skin does not fit its mesh");
    w.u32(s.node);
    w.u32(s.local_bones);
    w.size(s.table.size());
    w.u8(s.collision ? 1 : 0);
    w.bytes(s.padding);
    for (auto& i : s.table) {
        w.f32(i.weight);
        w.u16(i.bone);
        w.u16(i.padding);
    }
    for (auto& g : s.range_table) {
        w.u32(g.first);
        w.u32(g.count);
    }
}

void write_morphs(Writer& w, const XacMorphs& m) {
    w.size(m.targets.size());
    w.u32(m.lod);
    for (auto& t : m.targets) {
        w.f32(t.min);
        w.f32(t.max);
        w.u32(t.lod);
        w.size(t.deforms.size());
        w.size(t.transforms.size());
        w.u32(t.phonemes);
        w.str(t.name);
        for (auto& d : t.deforms) {
            const std::size_t n = d.vertices.size();
            if (d.positions.size() != n * 3 || d.normals.size() != n * 3 || d.tangents.size() != n * 3)
                throw Error("xac: a morph target's tables differ in length");
            w.u32(d.node);
            w.f32(d.min);
            w.f32(d.max);
            w.size(n);
            for (auto v : d.positions) w.u16(v);
            w.bytes(d.normals);
            w.bytes(d.tangents);
            for (auto v : d.vertices) w.u32(v);
        }
        for (auto& tr : t.transforms)
            for (auto v : tr) w.u32(v);
    }
}

template <class T>
const T& part(const std::vector<T>& v, std::size_t i) {
    if (i >= v.size()) throw Error("xac: the chunk list names a part the actor does not have");
    return v[i];
}

}  // namespace

const XacAttribute* XacMesh::attribute(std::uint32_t type) const {
    for (auto& at : attributes)
        if (at.type == type) return &at;
    return nullptr;
}

XacActor read_xac(std::span<const std::uint8_t> file) {
    Reader r{file};
    r.need(8);
    if (std::memcmp(file.data(), "XAC ", 4) != 0) throw Error("xac: not an XAC file (magic)");
    XacActor a;
    a.major = file[4];
    a.minor = file[5];
    a.multiply_order = file[7];
    if (file[6]) throw Error("xac: big-endian files are not supported");
    if (a.major != 1 || a.minor != 0) throw Error(std::format("xac: version {}.{} (1.0 expected)", a.major, a.minor));
    r.pos = 8;
    while (r.left() > 0) {
        XacChunkInfo c{};
        c.offset = r.pos;
        c.type = r.i32();
        c.length = r.u32();
        c.version = r.i32();
        std::size_t body = r.pos;
        if (c.length > r.left()) throw Error(std::format("xac: chunk {} at {} runs past the end", c.type, c.offset));
        // known chunks are read field by field: a material's texture layers follow it outside its declared length
        switch (c.type) {
        case 7:
            a.reposition_mask = r.u32();
            a.reposition_node = r.i32();
            r.bytes(a.exporter);
            a.retarget_offset = r.f32();
            a.source_app = r.str();
            a.original_file = r.str();
            a.export_date = r.str();
            a.actor_name = r.str();
            break;
        case 11: read_nodes(r, a); break;
        case 13:
            a.material_total = r.i32();
            for (auto& k : a.material_kinds) k = r.u32();
            break;
        case 3: c.index = a.materials.size(); read_material(r, a); break;
        case 1: c.index = a.meshes.size(); read_mesh(r, a); break;
        case 2: c.index = a.skins.size(); read_skin(r, a); break;
        case 12: c.index = a.morphs.size(); read_morphs(r, a); break;
        case 8: {
            c.index = a.lods.size();
            XacLod lod;
            lod.level = r.u32();
            lod.file = r.blob(r.u32());
            a.lods.push_back(std::move(lod));
            break;
        }
        default:
            c.raw = r.blob(c.length);
            a.notes.push_back(std::format("chunk {} v{} ({} bytes) skipped", c.type, c.version, c.length));
        }
        c.used = r.pos - body;
        if (c.used < c.length) {  // read less than declared: trust the length for what follows
            a.notes.push_back(std::format("chunk {} at {}: {} of {} bytes read", c.type, c.offset, c.used, c.length));
            c.raw = r.blob(c.length - c.used);
        }
        a.chunks.push_back(std::move(c));
    }
    if (a.material_total >= 0 && static_cast<std::size_t>(a.material_total) != a.materials.size())
        a.notes.push_back(std::format("{} materials declared, {} found", a.material_total, a.materials.size()));
    for (auto& m : a.meshes)
        for (auto& s : m.submeshes)
            if (s.material >= a.materials.size())
                throw Error(std::format("xac: submesh material {} of {}", s.material, a.materials.size()));
    return a;
}

void set_xac_chunks(XacActor& a) {
    a.chunks.clear();
    auto add = [&](std::int32_t type, std::int32_t version, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            XacChunkInfo c{};
            c.type = type;
            c.version = version;
            c.index = i;
            a.chunks.push_back(std::move(c));
        }
    };
    add(kXacInfo, 2, 1);
    add(kXacNodes, 1, 1);
    add(kXacMaterialTotals, 1, 1);
    add(kXacMaterial, 2, a.materials.size());
    add(kXacMesh, 1, a.meshes.size());
    add(kXacSkin, 3, a.skins.size());
    add(kXacMorphs, 1, a.morphs.size());
    add(kXacLod, 1, a.lods.size());
}

std::vector<std::uint8_t> write_xac(const XacActor& a) {
    Writer w;
    w.bytes(std::string_view("XAC "));
    w.u8(a.major);
    w.u8(a.minor);
    w.u8(0);  // little-endian
    w.u8(a.multiply_order);
    for (auto& c : a.chunks) {
        w.i32(c.type);
        const std::size_t length_at = w.out.size();
        w.u32(0);
        w.i32(c.version);
        const std::size_t body = w.out.size();
        std::size_t declared = 0;
        switch (c.type) {
        case kXacInfo:
            w.u32(a.reposition_mask);
            w.i32(a.reposition_node);
            w.bytes(a.exporter);
            w.f32(a.retarget_offset);
            w.str(a.source_app);
            w.str(a.original_file);
            w.str(a.export_date);
            w.str(a.actor_name);
            break;
        case kXacNodes: write_nodes(w, a); break;
        case kXacMaterialTotals:
            w.i32(a.material_total);
            for (auto k : a.material_kinds) w.u32(k);
            break;
        case kXacMaterial: write_material(w, part(a.materials, c.index), body, declared); break;
        case kXacMesh: write_mesh(w, part(a.meshes, c.index)); break;
        case kXacSkin: write_skin(w, a, part(a.skins, c.index)); break;
        case kXacMorphs: write_morphs(w, part(a.morphs, c.index)); break;
        case kXacLod: {
            auto& lod = part(a.lods, c.index);
            w.u32(lod.level);
            w.size(lod.file.size());
            w.bytes(lod.file);
            break;
        }
        default: break;
        }
        w.bytes(c.raw);
        if (!declared) declared = w.out.size() - body;
        if (declared > 0xffffffffu) throw Error("xac: a chunk is too large for the format");
        for (int i = 0; i < 4; ++i) w.out[length_at + i] = static_cast<std::uint8_t>(declared >> (8 * i));
    }
    return std::move(w.out);
}

std::vector<std::uint32_t> xac_order(const XacActor& a) {
    std::vector<std::uint32_t> out, path;
    std::vector<char> state(a.nodes.size(), 0);  // 1: on the current path, 2: done
    out.reserve(a.nodes.size());
    for (std::uint32_t start = 0; start < a.nodes.size(); ++start) {
        for (std::uint32_t i = start; state[i] != 2;) {
            if (state[i] == 1) throw Error("xac: the skeleton has a cycle");
            state[i] = 1;
            path.push_back(i);
            if (a.nodes[i].parent < 0) break;
            i = static_cast<std::uint32_t>(a.nodes[i].parent);
        }
        for (; !path.empty(); path.pop_back()) {
            out.push_back(path.back());
            state[path.back()] = 2;
        }
    }
    return out;
}

std::vector<std::uint32_t> xac_roots(const XacActor& a) {
    std::vector<std::uint32_t> out(a.nodes.size());
    for (auto i : xac_order(a)) out[i] = a.nodes[i].parent < 0 ? i : out[static_cast<std::size_t>(a.nodes[i].parent)];
    return out;
}

std::vector<XacMatrix> xac_global(const XacActor& a) {
    std::vector<XacMatrix> out(a.nodes.size());
    for (auto i : xac_order(a)) {
        const XacNode& n = a.nodes[i];
        const auto [x, y, z, q] = n.rotation;
        XacMatrix m{1 - 2 * (y * y + z * z), 2 * (x * y + z * q), 2 * (x * z - y * q), 0,
                    2 * (x * y - z * q), 1 - 2 * (x * x + z * z), 2 * (y * z + x * q), 0,
                    2 * (x * z + y * q), 2 * (y * z - x * q), 1 - 2 * (x * x + y * y), 0,
                    n.position[0], n.position[1], n.position[2], 1};
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 3; ++k) m[c * 4 + k] *= n.scale[c];
        if (n.parent >= 0) {
            const XacMatrix& p = out[static_cast<std::size_t>(n.parent)];
            XacMatrix g{};
            for (int c = 0; c < 4; ++c)
                for (int k = 0; k < 4; ++k)
                    for (int j = 0; j < 4; ++j) g[c * 4 + k] += p[j * 4 + k] * m[c * 4 + j];
            m = g;
        }
        out[i] = m;
    }
    return out;
}

Mesh xac_mesh(const XacActor& a, const XacMesh& m) {
    Mesh out;
    const std::size_t n = m.vertex_count;
    auto floats = [&](const XacAttribute* at, std::size_t comps, std::vector<float>& dst) {
        if (!at || at->size != comps * 4 || at->data.size() != n * comps * 4) return false;
        dst.resize(n * comps);
        std::memcpy(dst.data(), at->data.data(), at->data.size());
        return true;
    };
    if (!floats(m.attribute(kXacPosition), 3, out.positions)) throw Error("xac: mesh has no float3 position layer");
    floats(m.attribute(kXacNormal), 3, out.normals);
    floats(m.attribute(kXacUv), 2, out.uvs);
    for (auto& s : m.submeshes) {
        MeshGroup g{a.materials[s.material].name, static_cast<std::uint32_t>(out.indices.size()), 0};
        for (auto x : s.indices) out.indices.push_back(s.vertex_start + x);
        g.count = static_cast<std::uint32_t>(out.indices.size()) - g.first;
        out.groups.push_back(std::move(g));
    }
    return out;
}

bool xac_rigid(const XacActor& a, const XacMesh& m) {
    for (auto& s : a.skins)
        if (s.node == m.node && s.collision == m.collision && s.influences) return false;
    return true;
}

Mesh xac_mesh_right_handed(const XacActor& a, const XacMesh& m) {
    Mesh out = xac_mesh(a, m);
    if (xac_rigid(a, m)) {
        const XacMatrix g = xac_global(a)[m.node];
        auto turn = [&](std::vector<float>& v, float w) {
            for (std::size_t i = 0; i + 2 < v.size(); i += 3) {
                const float x = v[i], y = v[i + 1], z = v[i + 2];
                for (std::size_t k = 0; k < 3; ++k) v[i + k] = g[k] * x + g[4 + k] * y + g[8 + k] * z + g[12 + k] * w;
            }
        };
        turn(out.positions, 1);
        turn(out.normals, 0);
    }
    for (std::size_t i = 2; i < out.positions.size(); i += 3) out.positions[i] = -out.positions[i];
    for (std::size_t i = 2; i < out.normals.size(); i += 3) out.normals[i] = -out.normals[i];
    for (std::size_t i = 0; i + 2 < out.indices.size(); i += 3) std::swap(out.indices[i + 1], out.indices[i + 2]);
    return out;
}

}  // namespace x4
