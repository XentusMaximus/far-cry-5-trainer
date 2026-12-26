// Reads models and tells what was understood: model_test.exe file...  Without files it checks the names of bones.
#include <windows.h>
#include <wincodec.h>
#include <cstdio>
#include "game/model.h"
using namespace model;
int wmain(int argc, wchar_t** argv) {
    int bad = 0;
    const struct { const char* name; int bone; } names[] = {
        {"mixamorig:LeftArm", kLeftArm}, {"mixamorig9:RightUpLeg", kRightUpLeg}, {"LeftShoulder", -2}, {"mixamorig:LeftHandIndex1", kLeftFingers + 3}, {"mixamorig:LeftHandIndex4", -1},
        {"upperarm_r", kRightArm}, {"lowerarm_l", kLeftForeArm}, {"thigh_l", kLeftUpLeg}, {"calf_twist_01_l", -1}, {"ball_r", kRightToe}, {"index_03_r", kRightFingers + 5}, {"index_metacarpal_l", -1},
        {"ValveBiped.Bip01_R_Calf", kRightLeg}, {"Bip01 L Thigh", kLeftUpLeg}, {"Bip001 Pelvis", kHips}, {"Bip01 Head", kHead},
        {"J_Bip_L_UpperArm", kLeftArm}, {"J_Bip_R_LowerLeg", kRightLeg}, {"J_Bip_C_UpperChest", kSpine}, {"J_Sec_Hair1_01", -1},
        {"upper_arm.L", kLeftArm}, {"forearm.R", kRightForeArm}, {"DEF-thigh.L", kLeftUpLeg}, {"hand_ik.L", -1}, {"f_index.02.L", kLeftFingers + 4}, {"thumb.01.R", kRightFingers},
        {"Left elbow", kLeftForeArm}, {"Left wrist", kLeftHand}, {"Right ankle", kRightFoot}, {"Hips", kHips}, {"Shoulder_L", -2}, {"IndexFinger1_L", kLeftFingers + 3},
        {"CC_Base_L_Upperarm", kLeftArm}, {"CC_Base_R_Forearm", kRightForeArm}, {"lThigh", kLeftUpLeg}, {"head_end", -1}, {"HeadTop_End", -1}, {"LeftToeBase", kLeftToe}, {"arm", -1}, {"hair_l", -1}};
    if (argc < 2) for (auto& n : names) {
        const int got = BoneNamed(n.name);
        if (n.bone == -2 ? got < 0 : got != n.bone) { printf("FAIL %s: %d and not %d\n", n.name, got, n.bone); bad++; }
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    for (int i = 1; i < argc; i++) {
        Model m;
        std::string told;
        const DWORD start = GetTickCount();
        const bool ok = Read(factory, argv[i], m, told);
        printf("%ls: %s %s (%lu ms)\n", argv[i], ok ? "ok" : "no", told.c_str(), GetTickCount() - start);
        if (!ok) continue;
        int fingers = 0;
        for (int b = kLeftFingers; b < kBones; b++) fingers += m.bones[size_t(b)] >= 0;
        printf("  %zu vertices, %zu triangles, %zu parts, %zu joints, %zu pictures, sole %.2f, %d finger bones\n", m.vertices.size(), m.indices.size() / 3, m.parts.size(), m.joints.size(), m.pictures.size(), m.sole, fingers);
        for (int b : {kHips, kSpine, kSpine1, kSpine2, kNeck, kHead, kLeftArm, kLeftHand, kLeftLeg, kLeftFoot, kLeftToe}) {
            if (m.bones[size_t(b)] < 0) { printf("  [none]"); continue; }
            const Node& n = m.nodes[size_t(m.bones[size_t(b)])];
            printf("  %s %.2f %.2f %.2f\n", n.name.c_str(), n.rest.at.x, n.rest.at.y, n.rest.at.z);
        }
        float low[3] = {9, 9, 9}, high[3] = {-9, -9, -9};
        for (const Vertex& v : m.vertices) {
            Vector p = {};
            for (int k = 0; k < 4; k++) p = p + (m.nodes[size_t(m.joints[v.joints[k]].node)].rest * m.joints[v.joints[k]].into).Move(v.at) * (v.weights[k] / 255.f);
            const float a[3] = {p.x, p.y, p.z};
            for (int c = 0; c < 3; c++) { low[c] = std::min(low[c], a[c]); high[c] = std::max(high[c], a[c]); }
        }
        printf("  from %.2f %.2f %.2f to %.2f %.2f %.2f\n", low[0], low[1], low[2], high[0], high[1], high[2]);
    }
    puts(bad ? "failed" : "all ok");
    return bad;
}
