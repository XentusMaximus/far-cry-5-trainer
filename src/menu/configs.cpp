#include "configs.h"
#include "crosshair.h"
#include "hitmarker.h"
#include "tracermark.h"
#include "cheats/visuals.h"
#include "game/fade.h"
#include "game/log.h"
#include "game/shaders.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace configs {
namespace {

constexpr char kFirstLine[] = "IceWare colors 1";
constexpr char kWorld[] = "light.";  // how the keys of the recolors of the world begin
constexpr char kMenu[] = "menu.";    // the colors of the menu itself are left out, see custom.h
constexpr size_t kLongestName = 40, kLargestFile = 1 << 20;

std::wstring g_folder;
std::string g_before;  // the colors from before the last Open

std::wstring Wide(const std::string& text) {
    std::wstring out(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), &out[0], int(out.size()));
    return out;
}

std::string Narrow(const wchar_t* text, int length) {
    std::string out(WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, text, length, &out[0], int(out.size()), nullptr, nullptr);
    return out;
}

std::wstring File(const std::string& name) { return g_folder + L"\\" + Wide(name) + L".ini"; }

std::string Now() {
    std::string text = std::string(kFirstLine) + "\n" + shaders::Write();
    char line[160];
    for (const fade::Color& c : fade::All()) {
        if (!c.key.compare(0, strlen(kMenu), kMenu)) continue;
        snprintf(line, sizeof(line), "color %s %f %f %f %d %f\n", c.key.c_str(), c.rgb[0], c.rgb[1], c.rgb[2], c.fade->on, c.fade->seconds);
        text += line;
    }
    return text;
}

void Use(const std::string& text, bool world, bool rest) {
    if (world) shaders::Read(text);
    const std::vector<fade::Color> all = fade::All();
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        char key[64];
        float v[3], seconds;
        int on;
        const bool read = sscanf(text.substr(at, end - at).c_str(), "color %63s %f %f %f %d %f", key, &v[0], &v[1], &v[2], &on, &seconds) == 6;
        at = end + 1;
        if (!read || !strncmp(key, kMenu, strlen(kMenu)) || !(strncmp(key, kWorld, strlen(kWorld)) ? rest : world)) continue;
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
        for (const fade::Color& c : all) {
            if (c.key != key) continue;
            for (int i = 0; i < 3; i++) c.rgb[i] = std::min(std::max(v[i], 0.0f), 1.0f);
            c.fade->on = on != 0;
            if (seconds >= 1 && seconds <= 60) c.fade->seconds = seconds;
        }
    }
    shaders::Save();
    visuals::Save();
    crosshair::Save();
    hitmarker::Save();
    tracermark::Save();
    fade::Save();
}

}  // namespace

void Load(HMODULE self) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_folder += L"configs";
}

std::string Clean(const std::string& name) {
    std::wstring out;
    for (wchar_t c : Wide(name)) if (c >= 32 && !wcschr(L"<>:\"/\\|?*", c) && out.size() < kLongestName) out += c;
    if (!out.empty() && out.back() >= 0xD800 && out.back() < 0xDC00) out.pop_back();  // half a character
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    out.erase(0, out.find_first_not_of(L' '));
    // Names that Windows keeps for devices, also with something after a dot.
    std::wstring first = out.substr(0, out.find(L'.'));
    while (!first.empty() && first.back() == L' ') first.pop_back();
    for (const wchar_t* device : {L"CON", L"PRN", L"AUX", L"NUL"}) if (!_wcsicmp(first.c_str(), device)) return "";
    if (first.size() == 4 && (!_wcsnicmp(first.c_str(), L"COM", 3) || !_wcsnicmp(first.c_str(), L"LPT", 3)) && iswdigit(first[3])) return "";
    return Narrow(out.c_str(), int(out.size()));
}

std::vector<std::string> List() {
    std::vector<std::string> names;
    WIN32_FIND_DATAW found;
    HANDLE search = g_folder.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((g_folder + L"\\*.ini").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return names;
    do {
        const int length = int(wcslen(found.cFileName)) - 4;
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && length > 0) names.push_back(Narrow(found.cFileName, length));
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    return names;
}

bool Save(const std::string& name) {
    if (g_folder.empty() || name.empty()) return false;
    CreateDirectoryW(g_folder.c_str(), nullptr);
    // First beside it, so that a full disk does not cost the old one.
    const std::wstring file = File(name), fresh = file + L".new";
    const std::string text = Now();
    FILE* f = _wfopen(fresh.c_str(), L"wb");
    bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f && fclose(f)) ok = false;
    ok = ok && MoveFileExW(fresh.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) {
        Log("Configs: could not write a file, error %lu", GetLastError());
        DeleteFileW(fresh.c_str());
    }
    return ok;
}

bool Open(const std::string& name, bool world, bool rest) {
    FILE* f = _wfopen(File(name).c_str(), L"rb");
    if (!f) return false;
    std::string text(kLargestFile, 0);
    text.resize(fread(&text[0], 1, text.size(), f));
    fclose(f);
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());  // from an editor
    if (!text.compare(0, 3, "\xEF\xBB\xBF")) text.erase(0, 3);
    if (text.compare(0, strlen(kFirstLine), kFirstLine)) return false;
    g_before = Now();
    Use(text, world, rest);
    Log("Configs: loaded one%s%s", world ? ", the world" : "", rest ? ", the other colors" : "");
    return true;
}

bool Delete(const std::string& name) { return DeleteFileW(File(name).c_str()) != 0; }

bool CanUndo() { return !g_before.empty(); }

void Undo() {
    Use(g_before, true, true);
    g_before.clear();
}

void OpenFolder() {
    if (g_folder.empty()) return;
    CreateDirectoryW(g_folder.c_str(), nullptr);
    // On a thread of its own, as this can take a moment and the game would stand still.
    auto open = [](void*) -> DWORD {
        ShellExecuteW(nullptr, L"open", g_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    };
    if (HANDLE thread = CreateThread(nullptr, 0, open, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace configs
