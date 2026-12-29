// Saves, loads and undoes sets of colors, in a configs folder beside this program.
#include "cheats/visuals.h"
#include "game/fade.h"
#include "game/shaders.h"
#include "menu/configs.h"
#include "menu/crosshair.h"
#include "menu/hitmarker.h"
#include "menu/tracermark.h"

#include <cstdio>
#include <cstring>

static int g_saves;
namespace visuals { void Save() { g_saves++; } }
namespace crosshair { void Save() { g_saves++; } }
namespace hitmarker { void Save() { g_saves++; } }
namespace tracermark { void Save() {} }

static int g_failed;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); g_failed++; } } while (0)

static void Put(const char* file, const char* text) {
    if (FILE* f = fopen(file, "wb")) { fputs(text, f); fclose(f); }
}

int main() {
    DeleteFileA("FarCry5Trainer.ini"); DeleteFileA("fades.ini");
    for (const char* n : {"red night", "bad", "strange", "gr\xC3\xBCn"}) { wchar_t w[64], p[96]; MultiByteToWideChar(CP_UTF8, 0, n, -1, w, 64); swprintf(p, 96, L"configs\\%ls.ini", w); DeleteFileW(p); }
    Put("FarCry5Trainer.ini", "version 1\ngroup Sky 1 0.1 0.2 0.3 0.4 0.5\ngroup Sun 1 0 0 0 0 0\nshader Sky 00000000000000aa\n");
    static float chams[3] = {1, 0, 0};
    shaders::Load(nullptr); fade::Add("hostile.visible", chams); fade::Load(nullptr); configs::Load(nullptr);
    using namespace shaders;
    CHECK(groups[kClouds].enabled && groups[kClouds].color[2] == 0.3f && !groups[kSun].enabled && !groups[kSky].enabled);  // an old file
    CHECK(strstr(Write().c_str(), "shader Clouds 00000000000000aa"));

    CHECK(configs::Clean(" a/b:c?. ") == "abc" && configs::Clean("con") == "" && configs::Clean("lpt1.x") == "" && configs::Clean("..") == "" && configs::Clean("gr\xC3\xBCn") == "gr\xC3\xBCn");
    CHECK(configs::Clean(std::string(200, 'x')).size() == 40);
    CHECK(configs::List().empty() && !configs::CanUndo());

    groups[kFire].enabled = true; groups[kFire].color[0] = 0.25f; groups[kFire].brightness = 7;
    fade::Of(groups[kSky].color)->on = true; fade::Of(groups[kSky].color)->seconds = 12;
    fade::Of(chams)->on = true;
    CHECK(configs::Save("red night") && configs::Save("gr\xC3\xBCn") && configs::List().size() == 2);
    const std::string saved = Write();

    auto change = [&] {
        groups[kFire].enabled = false; groups[kFire].color[0] = 1; chams[0] = 0.5f; chams[1] = 0.5f;
        fade::Of(groups[kSky].color)->on = false; fade::Of(chams)->on = false;
        Read("shader Smoke 00000000000000bb\n");
    };
    change();
    const std::string changed = Write();
    CHECK(changed != saved && strstr(changed.c_str(), "bb") && !strstr(changed.c_str(), "00aa"));
    g_saves = 0;
    CHECK(configs::Open("red night", true, true) && g_saves == 3 && Write() == saved);
    CHECK(groups[kFire].enabled && groups[kFire].color[0] == 0.25f && groups[kFire].brightness == 7 && chams[0] == 1 && chams[1] == 0);
    CHECK(fade::Of(groups[kSky].color)->on && fade::Of(groups[kSky].color)->seconds == 12 && fade::Of(chams)->on);
    CHECK(configs::CanUndo()); configs::Undo();
    CHECK(!configs::CanUndo() && Write() == changed && chams[0] == 0.5f && !fade::Of(chams)->on && !fade::Of(groups[kSky].color)->on);
    CHECK(configs::Open("red night", false, true) && Write() == changed && chams[0] == 1 && !fade::Of(groups[kSky].color)->on);  // only one half
    change();
    CHECK(configs::Open("gr\xC3\xBCn", true, false) && Write() == saved && chams[0] == 0.5f);

    // Files from others.
    Put("configs\\bad.ini", "hello\ngroup Fire 1 0 0 0 0 0\n");
    CHECK(!configs::Open("bad", true, true) && !configs::Open("nothing", true, true) && Write() == saved);
    Put("configs\\strange.ini", "\xEF\xBB\xBFIceWare colors 1\r\ngroup Fire 1 9 -1 0.5 5 1000\r\ngroup Nobody 1 0 0 0 0 0\r\ngroup Sky 1 nan 0 0 0 0\r\nshader Nobody 12\r\nshader Lamps 13\r\ncolor hostile.visible 5 inf 0 1 1\r\ncolor hostile.visible 5 -5 0.5 1 9999\r\ncolor nobody 1 1 1 1 1");
    const float sky = groups[kSky].color[0];
    CHECK(configs::Open("strange", true, true));
    const Group& fire = groups[kFire];
    CHECK(fire.color[0] == 1 && fire.color[1] == 0 && fire.color[2] == 0.5f && fire.strength == 1 && fire.brightness == 10);
    CHECK(groups[kSky].color[0] == sky && !strstr(Write().c_str(), "shader") && chams[0] == 1 && chams[1] == 0 && chams[2] == 0.5f && fade::Of(chams)->seconds == 6);
    CHECK(configs::Delete("strange") && !configs::Delete("strange") && configs::Delete("red night") && configs::List().size() == 2);
    puts(g_failed ? "FAILED" : "all ok");
    return g_failed;
}
