#include "hitsound.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shellapi.h>
#include <xaudio2.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "cheats/damage.h"
#include "game/log.h"

namespace hitsound {
namespace {

constexpr int kVoices = 8;             // so many can overlap
constexpr ULONGLONG kApart = 40;       // milliseconds. The pellets of a shotgun are one sound
constexpr size_t kMostSeconds = 10;
constexpr float kPi = 3.14159265f;
const char* const kOurs[] = {"Tick", "Bell", "Pop"};

struct Sound {
    std::vector<uint8_t> format;  // a WAVEFORMATEX and what follows it
    std::vector<uint8_t> data;
};

std::wstring g_file, g_folder;
bool g_suspended;
long g_seen[2];
ULONGLONG g_last;
HANDLE g_play;               // an event
std::atomic<float> g_volume;

SRWLOCK g_lock = SRWLOCK_INIT;  // guards these
struct Lock { Lock() { AcquireSRWLockExclusive(&g_lock); } ~Lock() { ReleaseSRWLockExclusive(&g_lock); } };
std::string g_wanted, g_problem;
std::vector<std::string> g_files;

template <typename T>
void Drop(T*& p) { if (p) p->Release(); p = nullptr; }

std::wstring Wide(const std::string& text) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), &out[0], int(out.size()));
    return out;
}
std::string Narrow(const std::wstring& text) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), &out[0], int(out.size()), nullptr, nullptr);
    return out;
}

bool IsSound(const std::wstring& name) {
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    for (const wchar_t* e : {L".wav", L".mp3", L".m4a", L".aac", L".flac", L".wma"}) if (!_wcsicmp(&name[dot], e)) return true;
    return false;
}

// ---------------------------------------------------------------- the sounds, all on the thread that plays them

Sound Make(const std::string& name) {
    constexpr int kRate = 48000;
    const float seconds = name == "Bell" ? 0.6f : 0.12f;
    std::vector<int16_t> samples(size_t(seconds * kRate));
    for (size_t i = 0; i < samples.size(); i++) {
        const float t = float(i) / kRate, start = std::min(t / 0.001f, 1.0f);
        float v;
        if (name == "Bell") {  // overtones as in struck metal
            v = 0;
            const float parts[4][3] = {{1, 0.5f, 7}, {2.76f, 0.3f, 12}, {5.4f, 0.15f, 20}, {8.93f, 0.08f, 30}};
            for (const auto& p : parts) v += p[1] * std::sin(2 * kPi * 1050 * p[0] * t) * std::exp(-t * p[2]);
        } else if (name == "Pop") {  // falls from high to low
            v = std::sin(2 * kPi * (220 * t + 700 * (1 - std::exp(-t * 60)) / 60)) * std::exp(-t * 32);
        } else {
            v = (0.7f * std::sin(2 * kPi * 2400 * t) + 0.3f * std::sin(2 * kPi * 3700 * t)) * std::exp(-t * 75);
        }
        samples[i] = int16_t(std::max(-1.0f, std::min(v * start, 1.0f)) * 30000);
    }
    WAVEFORMATEX f = {WAVE_FORMAT_PCM, 1, kRate, kRate * 2, 2, 16, 0};
    Sound out;
    out.format.assign(reinterpret_cast<uint8_t*>(&f), reinterpret_cast<uint8_t*>(&f + 1));
    out.data.assign(reinterpret_cast<uint8_t*>(samples.data()), reinterpret_cast<uint8_t*>(samples.data() + samples.size()));
    return out;
}

const WAVEFORMATEX& FormatOf(const Sound& s) { return *reinterpret_cast<const WAVEFORMATEX*>(s.format.data()); }

bool Finish(Sound& s) {
    if (s.format.size() < sizeof(WAVEFORMATEX)) return false;
    const WAVEFORMATEX& f = FormatOf(s);
    if (!f.nBlockAlign || !f.nSamplesPerSec || !f.nChannels || f.nChannels > 8) return false;
    const size_t most = size_t(f.nSamplesPerSec) * f.nBlockAlign * kMostSeconds;
    s.data.resize(std::min(s.data.size(), most) / f.nBlockAlign * f.nBlockAlign);
    return !s.data.empty();
}

// Plain WAV files are read here, so that they work without Windows' media parts too.
bool ReadWav(const std::wstring& path, Sound& out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    char head[12];
    uint32_t chunk[2];
    out = {};
    bool ok = fread(head, 1, 12, f) == 12 && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4);
    while (ok && out.data.empty() && fread(chunk, 4, 2, f) == 2) {
        const bool format = !memcmp(chunk, "fmt ", 4), data = !memcmp(chunk, "data", 4);
        if (format && (chunk[1] < 16 || chunk[1] > 128)) break;
        if (format || (data && !out.format.empty())) {
            auto& to = format ? out.format : out.data;
            to.resize(std::min<uint32_t>(chunk[1], 32 << 20));
            to.resize(fread(to.data(), 1, to.size(), f));
        }
        else if (_fseeki64(f, chunk[1], SEEK_CUR)) break;
        if (chunk[1] & 1) fgetc(f);
    }
    fclose(f);
    if (!ok || out.format.size() < 16) return false;
    out.format.resize(std::max(out.format.size(), sizeof(WAVEFORMATEX)));
    WORD tag = FormatOf(out).wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && out.format.size() >= 40) memcpy(&tag, &out.format[24], 2);
    return (tag == WAVE_FORMAT_PCM || tag == WAVE_FORMAT_IEEE_FLOAT) && Finish(out);
}

// The rest goes through Media Foundation, loaded here because some editions of Windows come without it.
bool ReadMedia(const std::wstring& path, Sound& out) {
    out = {};
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!plat || !rw) return false;
    auto start = reinterpret_cast<decltype(&MFStartup)>(reinterpret_cast<void*>(GetProcAddress(plat, "MFStartup")));
    auto createType = reinterpret_cast<decltype(&MFCreateMediaType)>(reinterpret_cast<void*>(GetProcAddress(plat, "MFCreateMediaType")));
    auto createReader = reinterpret_cast<decltype(&MFCreateSourceReaderFromURL)>(reinterpret_cast<void*>(GetProcAddress(rw, "MFCreateSourceReaderFromURL")));
    static bool started = start && SUCCEEDED(start(MF_VERSION, MFSTARTUP_LITE));
    if (!started || !createType || !createReader) return false;
    constexpr DWORD kStream = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    IMFSourceReader* reader = nullptr;
    IMFMediaType *want = nullptr, *got = nullptr;
    UINT32 channels = 0, rate = 0, bits = 0;
    bool ok = SUCCEEDED(createReader(path.c_str(), nullptr, &reader)) && SUCCEEDED(createType(&want)) &&
              SUCCEEDED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) && SUCCEEDED(want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) &&
              SUCCEEDED(reader->SetCurrentMediaType(kStream, nullptr, want)) && SUCCEEDED(reader->GetCurrentMediaType(kStream, &got)) &&
              SUCCEEDED(got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) && SUCCEEDED(got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) &&
              SUCCEEDED(got->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits));
    if (ok) {
        WAVEFORMATEX f = {WAVE_FORMAT_PCM, WORD(channels), rate, rate * channels * bits / 8, WORD(channels * bits / 8), WORD(bits), 0};
        out.format.assign(reinterpret_cast<uint8_t*>(&f), reinterpret_cast<uint8_t*>(&f + 1));
        while (out.data.size() < size_t(f.nAvgBytesPerSec) * kMostSeconds) {
            DWORD flags = 0;
            IMFSample* sample = nullptr;
            IMFMediaBuffer* buffer = nullptr;
            if (FAILED(reader->ReadSample(kStream, 0, nullptr, &flags, nullptr, &sample))) break;
            BYTE* bytes;
            DWORD size;
            if (sample && SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && SUCCEEDED(buffer->Lock(&bytes, nullptr, &size))) {
                out.data.insert(out.data.end(), bytes, bytes + size);
                buffer->Unlock();
            }
            Drop(buffer);
            Drop(sample);
            if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) break;
        }
        ok = Finish(out);
    }
    Drop(got);
    Drop(want);
    Drop(reader);
    return ok;
}

// ---------------------------------------------------------------- playing

struct Player {
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voices[kVoices] = {};
    int next = 0;
    Sound sound;

    void DropVoices() {
        for (auto*& v : voices) { if (v) v->DestroyVoice(); v = nullptr; }
    }
    void Close() {
        DropVoices();
        if (master) master->DestroyVoice();
        master = nullptr;
        Drop(engine);
    }
    bool Open() {
        if (voices[0]) return true;
        if (!master) {
            Close();
            static const HMODULE dll = LoadLibraryExW(L"xaudio2_9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            using CreateFn = HRESULT(__stdcall*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
            auto create = dll ? reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(dll, "XAudio2Create"))) : nullptr;
            if (!create || FAILED(create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(engine->CreateMasteringVoice(&master))) {
                master = nullptr;
                Close();
                return false;
            }
        }
        for (auto*& v : voices)
            if (FAILED(engine->CreateSourceVoice(&v, &FormatOf(sound)))) { v = nullptr; DropVoices(); return false; }
        return true;
    }
    bool Play(float volume) {
        // After headphones are unplugged everything fails until it is made anew, so there is a second try.
        for (int again = 0; again < 2; again++, Close()) {
            if (!Open()) continue;
            IXAudio2SourceVoice* v = voices[next++ % kVoices];
            XAUDIO2_BUFFER b = {};
            b.Flags = XAUDIO2_END_OF_STREAM;
            b.AudioBytes = UINT32(sound.data.size());
            b.pAudioData = sound.data.data();
            v->Stop();
            v->FlushSourceBuffers();
            v->SetVolume(volume);
            if (SUCCEEDED(v->SubmitSourceBuffer(&b)) && SUCCEEDED(v->Start())) return true;
        }
        return false;
    }
};

void Tell(const char* problem) {
    Lock lock;
    if (*problem && g_problem != problem) Log("Hit sound: %s", problem);
    g_problem = problem;
}

DWORD WINAPI Thread(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Player player;
    std::string loaded;
    uint64_t written = 0;
    bool ready = false;
    ULONGLONG looked = 0;
    for (;;) {
        const bool play = WaitForSingleObject(g_play, 500) == WAIT_OBJECT_0;
        std::string wanted;
        { Lock lock; wanted = g_wanted; }
        if (GetTickCount64() - looked >= 500 || wanted != loaded) {
            looked = GetTickCount64();
            std::vector<std::string> files;
            uint64_t now = 0;
            WIN32_FIND_DATAW found;
            HANDLE find = FindFirstFileW((g_folder + L"\\*").c_str(), &found);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !IsSound(found.cFileName)) continue;
                    files.push_back(Narrow(found.cFileName));
                    if (files.back() == wanted) now = (uint64_t(found.ftLastWriteTime.dwHighDateTime) << 32 | found.ftLastWriteTime.dwLowDateTime) ^ found.nFileSizeLow;
                } while (FindNextFileW(find, &found));
                FindClose(find);
            }
            { Lock lock; g_files = files; }
            if (wanted != loaded || now != written) {
                player.DropVoices();  // they still read the old sound
                loaded = wanted;
                written = now;
                const std::wstring path = g_folder + L"\\" + Wide(wanted);
                if (!IsFile(wanted)) player.sound = Make(wanted), ready = true;
                else ready = now && (ReadWav(path, player.sound) || ReadMedia(path, player.sound));
                Tell(ready ? "" : now ? "Windows can't read this file as a sound." : "This file is not in the sounds folder.");
            }
        }
        if (play && ready) Tell(player.Play(g_volume) ? "" : "Windows has no sound output that works.");
    }
}

}  // namespace

Settings settings;

bool IsFile(const std::string& sound) {
    return std::none_of(std::begin(kOurs), std::end(kOurs), [&](const char* n) { return sound == n; });
}

std::vector<std::string> Sounds() {
    std::vector<std::string> out(std::begin(kOurs), std::end(kOurs));
    Lock lock;
    out.insert(out.end(), g_files.begin(), g_files.end());
    return out;
}
std::string Problem() { Lock lock; return g_problem; }

void Preview() {
    { Lock lock; g_wanted = settings.sound; }
    g_volume = settings.volume;
    if (g_play) SetEvent(g_play);
}

void SetSuspended(bool suspended) { g_suspended = suspended; }
bool Wanted() { return settings.on && !g_suspended; }

void Poll() {
    const long now[2] = {entities::HitCount(false), entities::HitCount(true)};
    const bool hit = now[0] != g_seen[0] || (settings.others && now[1] != g_seen[1]);
    g_seen[0] = now[0];
    g_seen[1] = now[1];
    if (!hit || !Wanted() || GetTickCount64() - g_last < kApart) return;
    g_last = GetTickCount64();
    Preview();
}

void OpenFolder() {
    // On a thread of its own, as this can take a moment and the game would stand still.
    auto open = [](void*) -> DWORD {
        ShellExecuteW(nullptr, L"open", g_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    };
    if (HANDLE thread = CreateThread(nullptr, 0, open, nullptr, 0, nullptr)) CloseHandle(thread);
}

void Save() {
    FILE* f = g_file.empty() ? nullptr : _wfopen(g_file.c_str(), L"w");
    if (!f) { Log("Could not write hitsound.ini"); return; }
    fprintf(f, "on %d\nothers %d\nvolume %.2f\nsound %s\n", settings.on, settings.others, settings.volume, settings.sound.c_str());
    fclose(f);
}

void Load(HMODULE self) {
    settings.sound = kOurs[0];
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    g_folder = path;
    g_folder.resize(g_folder.find_last_of(L'\\') + 1);
    g_file = g_folder + L"hitsound.ini";
    g_folder += L"sounds";
    CreateDirectoryW(g_folder.c_str(), nullptr);
    if (FILE* f = _wfopen(g_file.c_str(), L"r")) {
        char line[900];
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = 0;
            int on;
            float volume;
            if (sscanf(line, "on %d", &on) == 1) settings.on = on != 0;
            if (sscanf(line, "others %d", &on) == 1) settings.others = on != 0;
            if (sscanf(line, "volume %f", &volume) == 1 && volume >= 0 && volume <= 1) settings.volume = volume;
            // Only a name, so that nothing outside of the folder is read.
            if (!strncmp(line, "sound ", 6) && line[6] && !strpbrk(line + 6, "\\/:")) settings.sound = line + 6;
        }
        fclose(f);
    }
    g_wanted = settings.sound;
    g_volume = settings.volume;
    g_play = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE thread = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr)) CloseHandle(thread);
}

}  // namespace hitsound
