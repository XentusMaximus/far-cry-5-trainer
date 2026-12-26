// Reads and plays the sounds of the hit sound. Usage: sound_test.exe [sound files]. Exits with 0 when all of them could be read.
#include "../src/menu/hitsound.cpp"

namespace entities { long HitCount(bool) { return 0; } }

int main(int argc, char** argv) {
    using namespace hitsound;
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int bad = 0;
    Player p;
    auto play = [&](const char* name, Sound s) {
        p.DropVoices();
        const WAVEFORMATEX f = FormatOf(s);
        printf("%s: %u Hz, %u channels, %u bits, %.2f s", name, unsigned(f.nSamplesPerSec), f.nChannels, f.wBitsPerSample, double(s.data.size()) / f.nAvgBytesPerSec);
        p.sound = std::move(s);
        printf(", played %d\n", p.Play(0.5f));
        Sleep(700);
    };
    for (const char* name : kOurs) play(name, Make(name));
    for (int i = 1; i < argc; i++) {
        Sound s;
        const std::wstring path = Wide(argv[i]);
        const bool wav = ReadWav(path, s), ok = wav || ReadMedia(path, s);
        if (!ok) printf("%s: could not be read\n", argv[i]), bad++;
        else play(argv[i], s);
    }
    p.Close();
    return bad;
}
