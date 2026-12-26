// Takes the bones of models away, makes new ones, and compares them: rigger_test.exe file...
#include <windows.h>
#include <wincodec.h>
#include <cstdio>
#include <memory>
#include "game/model.h"
#include "game/rigger.h"
using namespace model;
int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        Model own, made;
        std::string told, why;
        const bool had = Read(factory, argv[i], own, told) && !own.rig;
        const DWORD start = GetTickCount();
        const bool ok = Read(factory, argv[i], made, why, Bones::kMade);
        printf("%ls: %s in %lu ms %s\n", argv[i], ok ? "ok" : "FAIL", GetTickCount() - start, why.c_str());
        if (!ok) { bad++; continue; }
        const auto& m = made.rig->marks.sides;
        printf("  marks");
        for (int k = 0; k < rigger::Marks::kCount; k++) printf("  %.2f %.2f/%.2f %.2f", m[0][k].x, m[0][k].z, m[1][k].x, m[1][k].z);
        puts("");
        if (!had) continue;
        float sum = 0;
        int count = 0;
        static const char* const names[] = {"hips", "spine", "spine1", "spine2", "neck", "head", "clavicle", "shoulder", "elbow", "wrist", "hip", "knee", "ankle", "toe"};
        // Both are as high as each other from the ankles to the head's bone. Compare from the ground up in shares of the whole.
        auto high = [](const Model& x) { float z = -9; for (const Vertex& v : x.vertices) { Vector p = {0, 0, 0}; for (int k = 0; k < 4; k++) p = p + (x.nodes[size_t(x.joints[v.joints[k]].node)].rest * x.joints[v.joints[k]].into).Move(v.at) * (v.weights[k] / 255.f); z = std::max(z, p.z); } return z + x.sole; };
        const float a = 1 / high(own), b = 1 / high(made);
        for (int bone = 0; bone < kLeftFingers; bone++) {
            const int o = own.bones[size_t(bone)], n = made.bones[size_t(bone)];
            if (o < 0 || n < 0) continue;
            const Vector d = made.nodes[size_t(n)].rest.at * b + Vector{0, 0, made.sole * b} - own.nodes[size_t(o)].rest.at * a - Vector{0, 0, own.sole * a};
            const float away = std::sqrt(Dot(d, d));
            sum += away; count++;
            if (away > .035f) printf("  %s%s is off by %.3f %.3f %.3f\n", bone >= kRightShoulder ? "right " : bone >= kLeft ? "left " : "", names[bone >= kRightShoulder ? bone - kSide : bone], d.x, d.y, d.z);
        }
        printf("  mean %.3f of the height\n", sum / float(count));
        if (sum / float(count) > .05f) { bad++; puts("FAIL"); }
    }
    puts(bad ? "failed" : "all ok");
    return bad;
}
