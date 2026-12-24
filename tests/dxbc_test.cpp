// Compiles shaders with Microsoft's compiler, recolors them and checks the result.
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "../src/game/dxbc.h"
struct Case { const char* name; const char* code; bool patchable; };
static const char* kHead = "Texture2D t:register(t0);TextureCube tc:register(t1);SamplerState s:register(s0);cbuffer C:register(b0){float4 a[8];int n;double dd;};struct I{float4 p:SV_Position;float2 uv:TEXCOORD0;};\n";
static const Case kCases[] = {
    {"constant", "float4 main():SV_Target{return float4(1,.5,.2,1);}", true},
    {"textured", "float4 main(I i):SV_Target{return t.Sample(s,i.uv)*a[1];}", true},
    {"early return", "float4 main(I i):SV_Target{[branch]if(i.uv.x>.5)return a[0];float4 c=t.Sample(s,i.uv);[branch]if(c.x>.3)return c*2;return c+a[2];}", true},
    {"discard", "float4 main(I i):SV_Target{float4 c=t.Sample(s,i.uv);clip(c.a-.5);return saturate(-c);}", true},
    {"loop, indexed", "float4 main(I i):SV_Target{float4 c=0;[loop]for(int k=0;k<n;k++)c+=a[k+1]*t.SampleLevel(s,i.uv*k,k);return c;}", true},
    {"lookup table", "static const float4 L[4]={{1,2,3,4},{5,6,7,8},{9,1,2,3},{4,5,6,7}};float4 main(I i):SV_Target{return L[n&3]*i.uv.x;}", true},
    {"temp array", "float4 main(I i):SV_Target{float4 z[4];[loop]for(int k=0;k<4;k++)z[k]=a[k]*i.uv.x;return z[n&3];}", true},
    {"two targets", "void main(I i,out float4 x:SV_Target0,out float4 y:SV_Target1){x=a[0]*i.uv.x;y=a[1];}", true},
    {"rgb only", "float3 main(I i):SV_Target{return normalize(tc.Sample(s,i.uv.xyy).rgb);}", true},
    {"with depth", "void main(I i,out float4 x:SV_Target,out float d:SV_Depth){x=i.uv.xyxy;d=i.uv.x;}", true},
    {"switch", "float4 main(I i):SV_Target{[call]switch(n){case 0:return a[0];case 1:return a[1];default:return i.uv.xyxy;}}", false},
    {"red only", "float main(I i):SV_Target{return i.uv.x;}", false},
    {"integer", "uint4 main(I i):SV_Target{return uint4(1,2,3,4);}", false},
};
int main() {
    int bad = 0;
    for (const char* model : {"ps_4_0", "ps_5_0"}) for (const Case& c : kCases) {
        std::string src = std::string(kHead) + c.code;
        if (!strcmp(model, "ps_4_0")) { size_t d = src.find("double dd;"); src.erase(d, 10); }
        ID3DBlob *code = nullptr, *err = nullptr, *text = nullptr;
        if (FAILED(D3DCompile(src.data(), src.size(), 0, 0, 0, "main", model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err))) {
            printf("SKIP %s %s: %s\n", model, c.name, err ? (char*)err->GetBufferPointer() : ""); continue;
        }
        const uint8_t* p = (const uint8_t*)code->GetBufferPointer(); size_t n = code->GetBufferSize();
        uint32_t sum[4]; DxbcChecksum(p + 20, n - 20, sum);
        bool sumOk = !memcmp(sum, p + 4, 16);
         
        std::vector<uint8_t> out = PatchShader(p, n, 5, 9);
        bool dis = out.empty() || SUCCEEDED(D3DDisassemble(out.data(), out.size(), 0, nullptr, &text));
        // Every truncated copy must be refused without a crash.
        for (size_t k = 0; k < n; k += 4) if (!PatchShader(p, k, 5, 9).empty()) dis = false;
        bool ok = sumOk && dis && out.empty() != c.patchable;
        printf("%s %s %s (checksum %d, patched %d)\n", ok ? "ok  " : "FAIL", model, c.name, sumOk, !out.empty());
        if (!ok) bad++;
        if (text && !strcmp(model, "ps_5_0") && (!strcmp(c.name, "early return") || !strcmp(c.name, "constant"))) {
            const char* q = strstr((char*)text->GetBufferPointer(), "ps_5_0"); puts(q ? q : "?");
        }
    }
    printf("%d failed\n", bad);
    return bad;
}
