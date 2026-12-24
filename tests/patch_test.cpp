// Patches shader files that the trainer saved and disassembles the result: patch_test.exe *.dxbc
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstring>
#include "../src/game/dxbc.h"
int main(int argc, char** argv) {
    int bad = 0, patched = 0;
    for (int i = 1; i < argc; i++) {
        FILE* f = fopen(argv[i], "rb");
        if (!f) { printf("can't open %s\n", argv[i]); return 1; }
        std::vector<uint8_t> code(1 << 20);
        code.resize(fread(code.data(), 1, code.size(), f));
        fclose(f);
        uint32_t lights = FindLights(code.data(), code.size());
        const char* file = argv[i] + strlen(argv[i]);
        while (file > argv[i] && file[-1] != '/' && file[-1] != '\\') file--;
        int output = file[0] == 'p' ? 11 : -1;
        std::vector<uint8_t> out = PatchShader(code.data(), code.size(), output, 13);
        if (out.empty() && output >= 0) out = PatchShader(code.data(), code.size(), output = -1, 13);
        ID3DBlob *text = nullptr, *back = nullptr;
        bool ok = out.empty() ? !lights : SUCCEEDED(D3DDisassemble(out.data(), out.size(), 0, nullptr, &text));
        // The compiler library re-reads the container, which checks the checksum too.
        if (!out.empty()) ok = ok && SUCCEEDED(D3DGetBlobPart(out.data(), out.size(), D3D_BLOB_INPUT_SIGNATURE_BLOB, 0, &back));
        printf("%s %s sun %d sky %d ambient %d lamps %d moon %d output %d \"%s\"\n", ok ? "ok  " : "FAIL", file, lights & 1, lights >> 1 & 1,
               lights >> 2 & 1, lights >> 3 & 1, lights >> kMoon & 1, !out.empty() && output >= 0, GameName(code.data(), code.size()).c_str());
        if (text) {
            std::string name = std::string("patched/") + file + ".asm";
            if (FILE* o = fopen(name.c_str(), "wb")) { fwrite(text->GetBufferPointer(), 1, strlen((char*)text->GetBufferPointer()), o); fclose(o); }
        }
        bad += !ok;
        patched += !out.empty();
    }
    printf("%d files, %d patched, %d failed\n", argc - 1, patched, bad);
    return bad;
}
