// Teste do leitor de GLB, sem o resto do motor. Compilar no Linux/macOS com:
//   g++ -std=c++17 -I source/common/models -I libraries/cgltf tools/gltftest/gltftest.cpp source/common/models/gltf_rig.cpp -o gltftest
//   ./gltftest modelo.glb

#include "gltf_rig.h"
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
#include <cmath>
int main(int argc, char** argv) {
  for (int a = 1; a < argc; a++) {
    std::ifstream f(argv[a], std::ios::binary);
    std::vector<char> buf((std::istreambuf_iterator<char>(f)), {});
    GltfRig::Rig rig; std::string err;
    if (!rig.Load(buf.data(), buf.size(), err)) { printf("%s: FAIL %s\n", argv[a], err.c_str()); continue; }
    printf("%s: verts=%zu tris=%zu meshes=%zu images=%zu bones=%d clips=%zu\n", argv[a], rig.vertices.size(), rig.indices.size()/3, rig.meshes.size(), rig.images.size(), rig.NumBones(), rig.clips.size());
    printf("  bounds min(%.3f %.3f %.3f) max(%.3f %.3f %.3f)\n", rig.boundsMin[0], rig.boundsMin[1], rig.boundsMin[2], rig.boundsMax[0], rig.boundsMax[1], rig.boundsMax[2]);
    for (auto& m : rig.meshes) printf("  mesh first=%u n=%u image=%d (%s, %zu bytes)\n", m.firstIndex, m.numIndices, m.image, m.image>=0?rig.images[m.image].mimeType.c_str():"-", m.image>=0?rig.images[m.image].data.size():0);
    std::vector<float> m0(rig.NumBones()*16), m1(rig.NumBones()*16);
    for (size_t c = 0; c < rig.clips.size(); c++) {
      auto& cl = rig.clips[c];
      rig.Pose(c, 0, m0.data()); rig.Pose(c, cl.duration*0.5f, m1.data());
      double diff = 0; bool nan = false;
      for (size_t i = 0; i < m0.size(); i++) { diff += fabs(m0[i]-m1[i]); if (std::isnan(m1[i])) nan = true; }
      printf("  clip '%s' dur=%.2fs channels=%zu posediff=%.3f nan=%d\n", cl.name.c_str(), cl.duration, cl.channels.size(), diff, nan);
    }
    // weights sum check
    int bad = 0; for (auto& v : rig.vertices) { int s = v.weight[0]+v.weight[1]+v.weight[2]+v.weight[3]; if (s != 255) bad++; for (int k=0;k<4;k++) if (v.weight[k] && v.joint[k] >= rig.NumBones()) bad++; }
    printf("  bad weights/joints: %d, findclip(walk)=%d\n", bad, rig.FindClip("walk"));
  }
}
