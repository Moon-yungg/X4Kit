#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>
struct Info { bool ok = false; std::string error; size_t tris = 0, verts = 0, mats = 0, tex = 0, embedded = 0, bones = 0, uvsets = 0, colors = 0, targets = 0; double lo[3]{1e30,1e30,1e30}, hi[3]{-1e30,-1e30,-1e30}; double area = 0;
  void add(double x, double y, double z) { double v[3]{x,y,z}; for (int i=0;i<3;++i) lo[i]=std::min(lo[i],v[i]),hi[i]=std::max(hi[i],v[i]); } };
#ifdef USE_ASSIMP
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/config.h>
#include <assimp/postprocess.h>
const char* kName = "assimp";
Info load(const std::vector<unsigned char>& d, const char* hint) {
  Info r; Assimp::Importer imp;
  imp.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
  imp.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ANIMATIONS, false);
  const aiScene* s = imp.ReadFileFromMemory(d.data(), d.size(), aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_GlobalScale, hint);
  if (!s) { r.error = imp.GetErrorString(); return r; }
  r.ok = true; r.mats = s->mNumMaterials; r.embedded = s->mNumTextures;
  for (unsigned i=0;i<s->mNumMaterials;++i) for (int t=1;t<AI_TEXTURE_TYPE_MAX;++t) r.tex += s->mMaterials[i]->GetTextureCount((aiTextureType)t);
  auto walk = [&](auto& self, const aiNode* n, aiMatrix4x4 m) -> void { m = m * n->mTransformation;
    for (unsigned i=0;i<n->mNumMeshes;++i) { auto* me = s->mMeshes[n->mMeshes[i]]; r.verts += me->mNumVertices; r.bones += me->mNumBones; r.uvsets=std::max<size_t>(r.uvsets,me->GetNumUVChannels()); r.colors=std::max<size_t>(r.colors,me->GetNumColorChannels()); r.targets += me->mNumAnimMeshes;
      std::vector<aiVector3D> p(me->mNumVertices); for (unsigned v=0;v<me->mNumVertices;++v) { p[v] = m * me->mVertices[v]; r.add(p[v].x,p[v].y,p[v].z); }
      for (unsigned f=0;f<me->mNumFaces;++f) if (me->mFaces[f].mNumIndices==3) { ++r.tris; auto* x=me->mFaces[f].mIndices; r.area += ((p[x[1]]-p[x[0]])^(p[x[2]]-p[x[0]])).Length()/2; } }
    for (unsigned i=0;i<n->mNumChildren;++i) self(self, n->mChildren[i], m); };
  walk(walk, s->mRootNode, aiMatrix4x4()); return r; }
#else
#include "ufbx.h"
const char* kName = "ufbx";
Info load(const std::vector<unsigned char>& d, const char* hint) {
  Info r; ufbx_load_opts o{}; o.target_axes = ufbx_axes_right_handed_y_up; o.target_unit_meters = 1; o.space_conversion = UFBX_SPACE_CONVERSION_ADJUST_TRANSFORMS; o.ignore_animation = true; o.temp_allocator.memory_limit = 3ull<<30; o.result_allocator.memory_limit = 3ull<<30;
  o.file_format = std::string(hint)=="obj" ? UFBX_FILE_FORMAT_OBJ : UFBX_FILE_FORMAT_UNKNOWN; o.obj_search_mtl_by_filename=false;
  ufbx_error e; ufbx_scene* s = ufbx_load_memory(d.data(), d.size(), &o, &e);
  if (!s) { char b[512]; ufbx_format_error(b, sizeof b, &e); r.error = b; std::replace(r.error.begin(), r.error.end(), '\n', ' '); return r; }
  r.ok = true; r.mats = s->materials.count; for (auto* t : s->textures) r.embedded += t->content.size > 0;
  for (auto* m : s->materials) r.tex += m->textures.count;
  std::vector<uint32_t> tri;
  for (auto* m : s->meshes) { r.uvsets=std::max(r.uvsets,m->uv_sets.count); r.colors=std::max(r.colors,m->color_sets.count); for (auto* sk : m->skin_deformers) r.bones += sk->clusters.count; for (auto* b : m->blend_deformers) r.targets += b->channels.count; tri.resize(m->max_face_triangles*3);
    for (auto* n : m->instances) { std::vector<ufbx_vec3> p(m->num_vertices); for (size_t v=0;v<m->num_vertices;++v) p[v]=ufbx_transform_position(&n->geometry_to_world, m->vertices[v]); r.verts += m->num_vertices;
      for (auto f : m->faces) { uint32_t k = ufbx_triangulate_face(tri.data(), tri.size(), m, f); for (uint32_t t=0;t<k;++t) { auto a=p[m->vertex_indices[tri[t*3]]],b=p[m->vertex_indices[tri[t*3+1]]],c=p[m->vertex_indices[tri[t*3+2]]]; ++r.tris; for (auto& v : {a,b,c}) r.add(v.x,v.y,v.z); double u[3]{b.x-a.x,b.y-a.y,b.z-a.z},w[3]{c.x-a.x,c.y-a.y,c.z-a.z}; double x=u[1]*w[2]-u[2]*w[1],y=u[2]*w[0]-u[0]*w[2],z=u[0]*w[1]-u[1]*w[0]; r.area += std::sqrt(x*x+y*y+z*z)/2; } } } }
  ufbx_free_scene(s); return r; }
#endif
size_t peak() { PROCESS_MEMORY_COUNTERS c{}; GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c); return c.PeakPagefileUsage; }
std::vector<unsigned char> rd(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
int main(int argc, char** argv) {
  SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS); _set_abort_behavior(0, _WRITE_ABORT_MSG|_CALL_REPORTFAULT);
  std::string mode = argv[1]; std::ifstream lf(argv[2]); std::vector<std::string> files; for (std::string l; std::getline(lf, l);) if (!l.empty()) { if (l.back()=='\r') l.pop_back(); files.push_back(l); }
  auto now = [] { return std::chrono::steady_clock::now(); };
  auto ext = [](const std::string& f) { return f.substr(f.rfind('.')+1); };
  if (mode == "scan") { size_t from = argc>3 ? atoi(argv[3]) : 0; for (size_t i=from;i<files.size();++i) { auto d = rd(files[i]); auto t = now(); Info r; try { r = load(d, ext(files[i]).c_str()); } catch (const std::exception& e) { r.error = std::string("EXC ")+e.what(); }
      double ms = std::chrono::duration<double,std::milli>(now()-t).count();
      printf("%s\t%d\t%.1f\t%zu\t%zu\t%zu\t%zu\t%zu\t%zu\t%zu\t%zu\t%.5g\t%.5g %.5g %.5g %.5g %.5g %.5g\t%s\n", files[i].c_str(), r.ok, ms, r.tris, r.mats, r.tex, r.embedded, r.bones, r.uvsets, r.colors, r.targets, r.area, r.lo[0],r.lo[1],r.lo[2],r.hi[0],r.hi[1],r.hi[2], r.error.substr(0,200).c_str()); fflush(stdout); } return 0; }
  // fuzz: files, seconds, seed; the input at hand is kept on disk so a crash leaves it behind
  double secs = atof(argv[3]); unsigned seed = atoi(argv[4]); std::string keep = argv[5]; std::mt19937 g(seed); auto t0 = now(); size_t n=0, ok=0, slow=0, exc=0; double worst=0;
  while (std::chrono::duration<double>(now()-t0).count() < secs) { auto& name = files[g()%files.size()]; auto d = rd(name); if (d.empty()||d.size()>400000) continue; int k = 1 + g()%8; for (int i=0;i<k;++i) { size_t at=g()%d.size(); switch(g()%6) { case 0: d[at]^=1<<(g()%8); break; case 1: d[at]=(unsigned char)g(); break; case 2: { unsigned v[]={0,0xffffffff,0x7fffffff,0x80000000,1,0x10000}; unsigned x=v[g()%6]; memcpy(&d[at],&x,std::min<size_t>(4,d.size()-at)); break; } case 3: d.resize(at+1); break; case 4: { size_t l=std::min<size_t>(g()%64,d.size()-at); size_t to=g()%(d.size()-l+1); memmove(&d[to],&d[at],l); break; } default: { size_t l=std::min<size_t>(g()%200,d.size()-at); d.erase(d.begin()+at,d.begin()+at+l); if(d.empty()) d.push_back(0);} } }
    { std::ofstream f(keep, std::ios::binary); f.write((char*)d.data(), d.size()); }
    auto t = now(); try { ok += load(d, ext(name).c_str()).ok; } catch (const std::exception&) { ++exc; } double s = std::chrono::duration<double>(now()-t).count(); if (s>worst) worst=s; if (s>1) { ++slow; if (slow<4) printf("slow %.1f s %s\n", s, name.c_str()); } ++n; }
  printf("%s: %zu runs, %zu read, %zu over 1 s (worst %.2f), %zu exceptions, peak %zu MB\n", kName, n, ok, slow, worst, exc, peak()>>20); return 0; }
