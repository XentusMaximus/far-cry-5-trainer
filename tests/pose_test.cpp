// Moves models like a made-up body: pose_test.exe file...
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cstdio>
#include "fake_body.h"
#include "game/pose.h"
using namespace model;
static float Away(const Vector& a, const Vector& b) { return std::sqrt(Dot(a - b, a - b)); }
int wmain(int argc, wchar_t** argv) {
    int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    for (int i = 1; i < argc; i++) {
        Model m;
        std::string told;
        if (!Read(factory, argv[i], m, told)) continue;
        // Walking for the preview: one foot is on the ground, the hands hang down, and the knees bend to the back only.
        for (float step = 0; step < 1; step += .05f) {
            std::vector<Affine> nodes;
            pose::Walk(m, step, nodes);
            for (const Affine& a : nodes) CHECK(std::isfinite(a.at.x + a.at.y + a.at.z + a.x.x + a.y.y + a.z.z));
            auto at = [&](int bone) { return nodes[size_t(m.bones[size_t(bone)])].at; };
            auto rest = [&](int bone) { return m.nodes[size_t(m.bones[size_t(bone)])].rest.at.z; };
            CHECK(std::fabs(std::min(at(kLeftFoot).z - rest(kLeftFoot), at(kRightFoot).z - rest(kRightFoot))) < .01f);
            for (int side = 0; side < 2; side++) {
                const int s = kLeft + side * kSide;
                CHECK(at(s + 3).z < at(s + 1).z && at(s + 6).z < at(s + 5).z && at(s + 5).z < at(s + 4).z);
            }
            CHECK(at(kHead).z > 1.3f && at(kHead).z < 1.7f);
        }
        for (int way = 0; way < 4; way++) {
            const bool rest = way & 1, fingers = way & 2;
            float worst = 0, hand = 0, foot = 0, turn = 0, time = 0;
            int where = 0;
            for (float sway = -1; sway <= 1; sway += .25f) {
                const entities::Body b = FakeBody(sway, rest, fingers);
                std::vector<Affine> nodes;
                LARGE_INTEGER t0, t1, f;
                QueryPerformanceCounter(&t0);
                pose::Move(m, b, {}, nodes);
                QueryPerformanceCounter(&t1);
                QueryPerformanceFrequency(&f);
                time = float(t1.QuadPart - t0.QuadPart) * 1000 / float(f.QuadPart);
                auto at = [&](int bone) { return nodes[size_t(m.bones[size_t(bone)])].at; };
                for (int side = 0; side < 2; side++) {
                    const int s = kLeft + side * kSide;
                    for (int limb : {1, 2, 4, 5}) {
                        const float d = std::acos(std::min(1.f, Dot(Unit(at(s + limb + 1) - at(s + limb)), Unit(b.bones[s + limb + 1].at - b.bones[s + limb].at)))) * 57.3f;
                        if (d > worst) { worst = d; where = s + limb; }
                    }
                    hand = std::max(hand, Away(at(s + 3), b.bones[s + 3].at));
                    foot = std::max(foot, std::max(std::fabs(at(s + 6).x - b.bones[s + 6].at.x), std::fabs(at(s + 6).y - b.bones[s + 6].at.y)));
                    // The palm looks the same way: from the little finger to the index finger, and along the middle one.
                    const int k = kLeftFingers + side * 15;
                    if (m.bones[size_t(k + 3)] < 0) continue;
                    const entities::Turn q = b.bones[s + 3].turn, r = b.rest.bones[s + 3].turn, moved = fake::Times(q, {-r.x, -r.y, -r.z, r.w});
                    const Vector games = Unit(fake::Turned(moved, b.rest.bones[k + 3].at - b.rest.bones[k + 12].at));
                    turn = std::max(turn, std::acos(std::min(1.f, Dot(games, Unit(at(k + 3) - at(k + 12))))) * 57.3f);
                }
                for (const Affine& a : nodes) CHECK(std::isfinite(a.at.x + a.at.y + a.at.z + a.x.x + a.y.y + a.z.z));
                CHECK(Away(at(kHips), b.bones[kHips].at) < .2f && Away(at(kHead), b.bones[kHead].at) < .2f);
            }
            // First person: the joints of the arms and the fingers are where the game has them.
            float joints = 0;
            int off = -1;
            for (float sway = -1; sway <= 1; sway += .25f) {
                entities::Body b = FakeBody(sway, rest, fingers);
                b.arms = true;
                std::vector<Affine> nodes;
                pose::Move(m, b, {}, nodes);
                for (const Affine& n : nodes) CHECK(std::isfinite(n.at.x + n.at.y + n.at.z + n.x.x + n.y.y + n.z.z));
                for (int bone = 0; bone < kBones; bone++) {
                    const bool arm = bone >= kLeftFingers || (bone >= kLeft && ((bone - kLeft) % kSide >= 1 && (bone - kLeft) % kSide <= 3));
                    if (!arm || m.bones[size_t(bone)] < 0 || !b.bones[bone].known) continue;
                    const float d = Away(nodes[size_t(m.bones[size_t(bone)])].at, b.bones[bone].at);
                    if (d > joints) { joints = d; off = bone; }
                }
            }
            printf("%ls first person: joints are off by up to %.4f m (%d)\n", argv[i], joints, off);
            CHECK(joints < .03f);
            printf("%ls %s%s: limbs differ by up to %.0f degrees (%d), hands %.3f m, feet %.3f m, palms %.0f degrees, %.3f ms\n", argv[i], rest ? "with rest" : "places only", fingers ? ", fingers" : "", worst, where, hand, foot, turn, time);
            CHECK(worst < 50 && hand < .03f && foot < .03f && (!rest || turn < 30));
        }
    }
    puts(bad ? "failed" : "all ok");
    return bad;
}
