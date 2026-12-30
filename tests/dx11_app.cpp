// Stand-in for the game: draws a sky, a sun and a blended fire into an HDR texture, brightens it
// with a compute shader and tone maps it to the screen.
// Usage: dx11_app.exe [deferred]   F6 resizes the window, F7 crashes.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <MinHook.h>
static IDXGISwapChain* chain; static ID3D11Device* dev; static ID3D11DeviceContext* ctx;
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (m == WM_KEYDOWN) printf("game got key %u\n", unsigned(w));
    if (m == WM_LBUTTONDOWN) printf("game got click\n");
    if (m == WM_KEYDOWN && w == VK_F6) SetWindowPos(h, 0, 0, 0, 900, 700, SWP_NOMOVE);
    if (m == WM_KEYDOWN && w == VK_F7) *(volatile int*)16 = 1;
    if (m == WM_SIZE && chain) {
        ctx->ClearState();
        printf("resize %s\n", SUCCEEDED(chain->ResizeBuffers(0, LOWORD(l), HIWORD(l), DXGI_FORMAT_UNKNOWN, 0)) ? "ok" : "FAILED");
    }
    return DefWindowProcW(h, m, w, l);
}
static ID3DBlob* Compile(const char* src, const char* model) {
    ID3DBlob *b = nullptr, *e = nullptr;
    if (FAILED(D3DCompile(src, strlen(src), 0, 0, 0, "main", model, 0, 0, &b, &e))) { printf("compile: %s\n", e ? (char*)e->GetBufferPointer() : "?"); ExitProcess(1); }
    return b;
}
// A stand-in for a game capture: like OBS it patches the start of Present, after the trainer did, and
// copies the back buffer to capture.ppm there now and then.
static HRESULT(STDMETHODCALLTYPE* realPresent)(IDXGISwapChain*, UINT, UINT);
static HRESULT STDMETHODCALLTYPE CapturedPresent(IDXGISwapChain* c, UINT sync, UINT flags) {
    static int frame;
    if (++frame % 8 == 0) {
        ID3D11Texture2D *back, *copy; c->GetBuffer(0, IID_PPV_ARGS(&back));
        D3D11_TEXTURE2D_DESC d; back->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        dev->CreateTexture2D(&d, 0, &copy); ctx->CopyResource(copy, back);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(ctx->Map(copy, 0, D3D11_MAP_READ, 0, &m))) {
            std::string out = "P6 " + std::to_string(d.Width) + " " + std::to_string(d.Height) + " 255\n";
            for (UINT y = 0; y < d.Height; y++) for (UINT x = 0; x < d.Width; x++) out.append((char*)m.pData + y * m.RowPitch + x * 4, 3);
            ctx->Unmap(copy, 0);
            if (FILE* f = fopen("capture.ppm", "wb")) { fwrite(out.data(), 1, out.size(), f); fclose(f); }
        }
        copy->Release(); back->Release();
    }
    return realPresent(c, sync, flags);
}
int main(int argc, char** argv) {
    bool captured = false;
    for (int i = 1; i < argc; i++) captured |= !strcmp(argv[i], "capture");
    setvbuf(stdout, nullptr, _IONBF, 0);
    LoadLibraryA("uplay_r1_loader64.dll");  // a made-up one, when there is one
    bool deferred = false, hud = false;  // hud: green bars over the picture, as the game draws its HUD
    for (int i = 1; i < argc; i++) deferred |= !strcmp(argv[i], "deferred"), hud |= !strcmp(argv[i], "hud");
    WNDCLASSW wc = {}; wc.lpfnWndProc = Proc; wc.lpszClassName = L"dx11app"; wc.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&wc);
    HWND h = CreateWindowW(L"dx11app", L"dx11app", WS_POPUP | WS_VISIBLE, 0, 0, 800, 600, 0, 0, wc.hInstance, 0);
    DXGI_SWAP_CHAIN_DESC d = {}; d.BufferCount = 2; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.OutputWindow = h; d.SampleDesc.Count = 1; d.Windowed = TRUE;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(0, D3D_DRIVER_TYPE_HARDWARE, 0, 0, 0, 0, D3D11_SDK_VERSION, &d, &chain, &dev, 0, &ctx);
    if (FAILED(hr)) { printf("no device %lx\n", hr); return 1; }
    void* presentAt = (*(void***)chain)[8];  // read before the trainer changes the table
    printf("app ready\n");
    SetForegroundWindow(h);
    Sleep(4000);  // the loader attaches here, before the shaders are made, as at a real game start

    ID3DBlob* vb = Compile("float4 main(uint i:SV_VertexID):SV_Position{return float4(i==2?3:-1,i==1?3:-1,0,1);}", "vs_5_0");
    // The sun's disc is thousands of times too bright for the screen, as in the game. The last one is its glow.
    const char* src[4] = {
        "float4 main(float4 p:SV_Position):SV_Target{return float4(0.2,0.45,0.9,1)*(1-p.y/1200);}",
        "cbuffer CCelestialBodyShaderParameterProvider:register(b6){float3 pad;float3 SunRadiance;};float4 main(float4 p:SV_Position):SV_Target{if(length(p.xy-float2(650,120))>50)discard;return float4(float3(4820,3610,2782)+SunRadiance,1);}",
        "float4 main(float4 p:SV_Position):SV_Target{float a=saturate(1-length(p.xy-float2(650,450))/120);return float4(1,0.45,0.1,a);}",
        "Texture2D FlareDiffuseSampler:register(t9);float4 main(float4 p:SV_Position):SV_Target{float a=saturate(1-length(p.xy-float2(650,120))/110);return float4(1,.9,.7,a)+FlareDiffuseSampler.Load(int3(0,0,0)).xyzx;}"};
    ID3D11VertexShader* vs; dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), 0, &vs);
    ID3D11PixelShader* ps[4];
    for (int i = 0; i < 4; i++) { ID3DBlob* b = Compile(src[i], "ps_5_0"); dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), 0, &ps[i]); }
    D3D11_BLEND_DESC bd = {}; auto& r = bd.RenderTarget[0]; r.BlendEnable = TRUE; r.SrcBlend = D3D11_BLEND_SRC_ALPHA; r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD; r.SrcBlendAlpha = D3D11_BLEND_ONE; r.DestBlendAlpha = D3D11_BLEND_ZERO; r.RenderTargetWriteMask = 15;
    ID3D11BlendState* blend; dev->CreateBlendState(&bd, &blend);
    ID3D11DeviceContext* dc = ctx;
    if (deferred && FAILED(dev->CreateDeferredContext(0, &dc))) { printf("no deferred context\n"); return 1; }
    ID3DBlob* tb = Compile("Texture2D t:register(t0);cbuffer C:register(b0){float4 exposure;};float4 main(float4 p:SV_Position):SV_Target{return t.Load(int3(p.xy,0))*exposure.x;}", "ps_5_0");
    ID3DBlob* hb = Compile("float4 main():SV_Target{return float4(0.1,0.8,0.2,1);}", "ps_5_0"); ID3D11PixelShader* hudPs; dev->CreatePixelShader(hb->GetBufferPointer(), hb->GetBufferSize(), 0, &hudPs);
    ID3D11PixelShader* tone; dev->CreatePixelShader(tb->GetBufferPointer(), tb->GetBufferSize(), 0, &tone);
    // Four squares at the bottom left show light values under the names that Far Cry 5 uses:
    // sunlight, sky, a lamp and the light from the sky.
    const char* kSky = "struct ComputedSkyParameters{float r[9],g[9],b[9];float3 sun,disk,moon;float r2[9],g2[9],b2[9];float pad;};";
    std::string producer = std::string(kSky) + "RWStructuredBuffer<ComputedSkyParameters> g_SkyParamBuffer:register(u0);cbuffer C:register(b0){float4 c;};"
        "[numthreads(1,1,1)]void main(){[unroll]for(int i=0;i<9;i++){float3 v=c.x*float3(.4,.8,1.2)*(i==0?1:c.y);"
        "g_SkyParamBuffer[0].r[i]=v.x;g_SkyParamBuffer[0].r2[i]=v.x;g_SkyParamBuffer[0].g[i]=v.y;g_SkyParamBuffer[0].g2[i]=v.y;g_SkyParamBuffer[0].b[i]=v.z;g_SkyParamBuffer[0].b2[i]=v.z;}}";
    std::string light = std::string(kSky) + "struct LightingData{float3 pos;float r;float3 color;float att;float3 dir;uint flags;float4 tr;float2 spot;float unused,ies;float4 clip[4];};"
        "Texture2D<float4> t:register(t0);StructuredBuffer<ComputedSkyParameters> SkyParamBuffer:register(t1);StructuredBuffer<LightingData> LightsLightingData:register(t2);"
        "RWTexture2D<float4> o:register(u0);cbuffer CTileLightingParameterProvider:register(b0){float4 Params;float4 SunColor;};"
        "cbuffer CBrunetonSkyParameterProvider:register(b1){float4 pad[10];float4 TintAndMultiply;};"
        "cbuffer CViewportShaderParameterProvider:register(b2){float4 camera[124];};Texture2D<float> Depth:register(t3);Texture2D<float4> G0:register(t4),G1:register(t5);Texture2D<float> Lamp:register(t6);"
        "[numthreads(8,8,1)]void main(uint3 i:SV_DispatchThreadID){float3 c=t.Load(int3(i.xy,0)).rgb*2;"
        "if(Depth.Load(int3(i.xy,0))>camera[123].x)c*=0.4;"
        "if(camera[122].x>0){float4 n=G1.Load(int3(i.xy,0)),g=G0.Load(int3(i.xy,0));float3 d=n.xyz*2-1;if(n.w>0){float q=g.y-.498;c=(g.x+((i.x&1)==(i.y&1)?float3(q,-q,-q):float3(-q,q,-q))*.8);c=c*c*(.4+1.4*saturate(dot(normalize(d),normalize(float3(-.5,-.7,.6)))));}"
        "if(i.x>=540&&i.y<260)c=saturate(Lamp.Load(int3((i.xy-uint2(540,0))*2,0))*25)*float3(1,.8,.5);}"
        "if(i.y>=500&&i.x<400){uint k=i.x/100;LightingData l=LightsLightingData[i.y/600];ComputedSkyParameters s=SkyParamBuffer[0];"
        "c=k==0?SunColor.rgb*(1+Params.x):k==1?float3(.2,.4,.8)*(1+i.y/600)*TintAndMultiply.rgb:k==2?l.color*l.att+l.pos:float3(s.r[0],s.g[0],s.b[0]);}"
        "o[i.xy]=float4(c,1);}";
    ID3DBlob* cb = Compile(light.c_str(), "cs_5_0");
    ID3DBlob* sb = Compile(producer.c_str(), "cs_5_0");
    ID3D11ComputeShader* skyLight; dev->CreateComputeShader(sb->GetBufferPointer(), sb->GetBufferSize(), 0, &skyLight);
    auto buffer = [&](UINT bytes, UINT bind, UINT stride, const void* data) {
        D3D11_BUFFER_DESC bd = {bytes, D3D11_USAGE_DEFAULT, bind, 0, stride ? UINT(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED) : 0, stride};
        D3D11_SUBRESOURCE_DATA init = {data, 0, 0}; ID3D11Buffer* b = 0;
        dev->CreateBuffer(&bd, data ? &init : 0, &b); return b;
    };
    float sunValues[8] = {0, 0, 0, 0, 1, 0.8f, 0.6f, 1}, skyValues[44] = {}, lamp[36] = {};
    skyValues[40] = skyValues[41] = skyValues[42] = 1.5f;
    lamp[4] = 1.2f; lamp[5] = 0.6f; lamp[6] = 0.2f; lamp[7] = 1;
    ID3D11Buffer* light0[2] = {buffer(32, D3D11_BIND_CONSTANT_BUFFER, 0, sunValues), buffer(176, D3D11_BIND_CONSTANT_BUFFER, 0, skyValues)};
    ID3D11Buffer* skyBuffer = buffer(256, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 256, 0);
    ID3D11Buffer* lampBuffer = buffer(144, D3D11_BIND_SHADER_RESOURCE, 144, lamp);
    ID3D11UnorderedAccessView* skyUav; dev->CreateUnorderedAccessView(skyBuffer, 0, &skyUav);
    ID3D11ShaderResourceView* lightSrv[2]; dev->CreateShaderResourceView(skyBuffer, 0, &lightSrv[0]); dev->CreateShaderResourceView(lampBuffer, 0, &lightSrv[1]);
    ID3D11ComputeShader* cs; dev->CreateComputeShader(cb->GetBufferPointer(), cb->GetBufferSize(), 0, &cs);
    // The camera and depth as Far Cry 5 gives them to its lighting: at (1000, 2000, 51.5), looking along Y, Z is up.
    // Clip space is dot(row, position), and depth is 0.1 / distance. The numbers fit tests/fake_entities.cpp.
    float camera[124][4] = {{1 / .75f}, {0, 1}, {0, 0, 0, 1}, {0, 0, 10, 0}, {1, 0, 0, 1000}, {0, 0, 1, 2000}, {0, 1, 0, 51.5f}, {0, 0, 0, 1}};
    const float vp4[4][4] = {{.75f, 0, 0, -750}, {0, 0, 1, -51.5f}, {0, 0, 0, .1f}, {0, 1, 0, -2000}}, eye[4] = {1000, 2000, 51.5f, 0};
    memcpy(camera[16], vp4, sizeof(vp4));
    // "far" as the third word: the view ends after 40 m, so depth is a little less than 0.1 / distance. In the game it is 10 km.
    if (argc > 3 && !strcmp(argv[3], "far")) { const float less = 0.1f / 40; camera[16 + 2][1] = -less; camera[16 + 2][3] += less * 2000; camera[3][3] = 10 * less; }
    // "lens" as the third word: the middle of the lens is below the middle of the screen, as in Far Cry 5.
    if (argc > 3 && !strcmp(argv[3], "lens")) for (int i = 0; i < 4; i++) camera[16 + 1][i] -= 0.1f * vp4[3][i]; memcpy(camera[43], eye, sizeof(eye));
    // The same without the camera's place, now and in the last frame, and the size of the picture.
    for (int i = 0; i < 4; i++) {
        memcpy(camera[20 + i], camera[16 + i], 16);
        for (int k = 0; k < 3; k++) camera[20 + i][3] += camera[16 + i][k] * eye[k];
        memcpy(camera[24 + i], camera[20 + i], 16);
    }
    memcpy(camera[44], eye, sizeof(eye));
    camera[40][0] = 800; camera[40][1] = 600; camera[40][2] = 1 / 800.f; camera[40][3] = 1 / 600.f;
    // "shade" as the third word: shows what was prepared for the lighting, and what the lamp's shadow map got.
    const bool shade = argc > 3 && !strcmp(argv[3], "shade");
    camera[122][0] = shade;
    ID3D11Buffer* cameraBuffer = buffer(sizeof(camera), D3D11_BIND_CONSTANT_BUFFER, 0, camera);
    D3D11_TEXTURE2D_DESC sd = {800, 600, 1, 1, DXGI_FORMAT_R32G8X24_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Texture2D* sceneDepth; dev->CreateTexture2D(&sd, 0, &sceneDepth);
    D3D11_DEPTH_STENCIL_VIEW_DESC dd = {}; dd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    D3D11_SHADER_RESOURCE_VIEW_DESC rd = {}; rd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; rd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; rd.Texture2D.MipLevels = 1;
    ID3D11DepthStencilView* sceneDsv; dev->CreateDepthStencilView(sceneDepth, &dd, &sceneDsv);
    ID3D11ShaderResourceView* sceneSrv; dev->CreateShaderResourceView(sceneDepth, &rd, &sceneSrv);
    D3D11_DEPTH_STENCIL_DESC always = {}; always.DepthEnable = TRUE; always.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; always.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ID3D11DepthStencilState* alwaysState; dev->CreateDepthStencilState(&always, &alwaysState);
    // A wall in front of the people in the middle and on the right.
    ID3DBlob* zb = Compile("float main(float4 p:SV_Position):SV_Depth{return p.x>360&&p.x<510&&p.y>250?.1/5:0;}", "ps_5_0");
    ID3D11PixelShader* depthPs; dev->CreatePixelShader(zb->GetBufferPointer(), zb->GetBufferSize(), 0, &depthPs);
    // Two people made of balls, drawn like the game draws characters: a vertex shader with bones and three targets for the
    // lighting. The one on the right gets no model, as if the game had skipped it.
    ID3DBlob* mv = Compile("cbuffer CBlendMatricesCurrentParameterProvider:register(b0){float4 bone[4];};cbuffer CViewportShaderParameterProvider:register(b1){float4 camera[124];};"
        "struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};static const float4 kBall[5]={float4(0,0,1.15,.45),float4(0,0,1.68,.13),float4(.12,0,.5,.45),float4(-.12,0,.5,.45),float4(.35,0,1.2,.3)};"
        "O main(uint i:SV_VertexID,uint k:SV_InstanceID){O o;uint q=i/6,c=i%6;float u=(q%24+(c==1||c==2||c==4))/24.*6.2832,v=(q/24+(c==2||c==4||c==5))/12.*3.1416;"
        "float3 n=float3(sin(v)*cos(u),sin(v)*sin(u),cos(v));float4 b=kBall[k%5];float3 r=k%5==1?b.www:k%5==0?float3(.24,.18,.45):float3(.1,.1,b.w);"
        "o.l=n;o.n=normalize(n/r);float4 w=float4(b.xyz+n*r+bone[k/5].xyz,1);o.p=float4(dot(camera[16],w),dot(camera[17],w),dot(camera[18],w),dot(camera[19],w));return o;}", "vs_5_0");
    ID3DBlob* mp = Compile("cbuffer Character_Clothing:register(b1){float4 shade;};struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "void main(O i,out float4 a:SV_Target0,out float4 b:SV_Target1,out float4 c:SV_Target2){a=float4(frac(i.l.z*4)>.5?.75:.35,.5,.5,0)+shade;b=float4(normalize(i.n)*.498+.498,1);c=0;}", "ps_5_0");
    ID3D11VertexShader* modelVs; dev->CreateVertexShader(mv->GetBufferPointer(), mv->GetBufferSize(), 0, &modelVs);
    ID3D11PixelShader* modelPs; dev->CreatePixelShader(mp->GetBufferPointer(), mp->GetBufferSize(), 0, &modelPs);
    // An animal (the balls again, around other places) and a vehicle, which has no bones and another material.
    ID3DBlob* av = Compile("cbuffer CBlendMatricesCurrentParameterProvider:register(b0){float4 bone[4];};cbuffer CViewportShaderParameterProvider:register(b1){float4 camera[124];};"
        "struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "O main(uint i:SV_VertexID,uint k:SV_InstanceID){O o;uint q=i/6,c=i%6;float u=(q%24+(c==1||c==2||c==4))/24.*6.2832,v=(q/24+(c==2||c==4||c==5))/12.*3.1416;"
        "float3 n=float3(sin(v)*cos(u),sin(v)*sin(u),cos(v));o.l=n;o.n=n;float4 w=float4(float3(1001+.15*k,2007,50.6)+n*.22+bone[0].w,1);"
        "o.p=float4(dot(camera[16],w),dot(camera[17],w),dot(camera[18],w),dot(camera[19],w));return o;}", "vs_5_0");
    ID3DBlob* cv = Compile("cbuffer CViewportShaderParameterProvider:register(b1){float4 camera[124];};struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "O main(uint i:SV_VertexID){O o;uint f=i/6,c=i%6;float2 q=float2(c==1||c==2||c==4,c==2||c==4||c==5)*2-1;float s=f%2?1:-1;float3 n=0,p;"
        "if(f<2){n.x=s;p=float3(s,q);}else if(f<4){n.y=s;p=float3(q.x,s,q.y);}else{n.z=s;p=float3(q,s);}"
        "o.l=p;o.n=n;float4 w=float4(p*float3(2,1,.8)+float3(996,2014,50.8),1);o.p=float4(dot(camera[16],w),dot(camera[17],w),dot(camera[18],w),dot(camera[19],w));return o;}", "vs_5_0");
    ID3DBlob* cp = Compile("cbuffer Vehicle_Paint:register(b1){float4 shade;};struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "void main(O i,out float4 a:SV_Target0,out float4 b:SV_Target1,out float4 c:SV_Target2){a=float4(.6,.5,.5,0)+shade;b=float4(normalize(i.n)*.498+.498,1);c=0;}", "ps_5_0");
    ID3D11VertexShader *animalVs, *carVs; ID3D11PixelShader* carPs;
    dev->CreateVertexShader(av->GetBufferPointer(), av->GetBufferSize(), 0, &animalVs);
    dev->CreateVertexShader(cv->GetBufferPointer(), cv->GetBufferSize(), 0, &carVs);
    dev->CreatePixelShader(cp->GetBufferPointer(), cp->GetBufferSize(), 0, &carPs);
    // The player's arms and a weapon, close to the camera.
    ID3DBlob* hv = Compile("cbuffer CBlendMatricesCurrentParameterProvider:register(b0){float4 bone[4];};cbuffer CViewportShaderParameterProvider:register(b1){float4 camera[124];};"
        "struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "O main(uint i:SV_VertexID,uint k:SV_InstanceID){O o;uint q=i/6,c=i%6;float u=(q%24+(c==1||c==2||c==4))/24.*6.2832,v=(q/24+(c==2||c==4||c==5))/12.*3.1416;"
        "float3 n=float3(sin(v)*cos(u),sin(v)*sin(u),cos(v)),r=float3(.05,.3,.05);o.l=n;o.n=normalize(n/r);float4 w=float4(float3(k?1000.32:999.9,2000.55,51.28)+n*r+bone[3].w,1);"
        "o.p=float4(dot(camera[16],w),dot(camera[17],w),dot(camera[18],w),dot(camera[19],w));return o;}", "vs_5_0");
    ID3DBlob* gv = Compile("cbuffer Swing:register(b0){float4 swing;};cbuffer CSceneTransformParameterProvider:register(b3){row_major float4x4 WorldMatrix;};cbuffer CViewportShaderParameterProvider:register(b1){float4 camera[124];};struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "O main(uint i:SV_VertexID){O o;uint f=i/6,c=i%6;float2 q=float2(c==1||c==2||c==4,c==2||c==4||c==5)*2-1;float s=f%2?1:-1;float3 n=0,p;"
        "if(f<2){n.x=s;p=float3(s,q);}else if(f<4){n.y=s;p=float3(q.x,s,q.y);}else{n.z=s;p=float3(q,s);}"
        "o.l=p;o.n=n;float3 g=p*float3(.03,.35,.05);float a=swing.x;g=float3(g.x*cos(a)-g.y*sin(a),g.x*sin(a)+g.y*cos(a),g.z);o.n=float3(n.x*cos(a)-n.y*sin(a),n.x*sin(a)+n.y*cos(a),n.z);float4 w=float4(g+float3(1000.15-swing.y,2000.85,51.33+swing.z),1);w.xyz+=float3(WorldMatrix[0].w,WorldMatrix[1].w,WorldMatrix[2].w)-float3(1000.15,2000.85,51.33);o.p=float4(dot(camera[16],w),dot(camera[17],w),dot(camera[18],w),dot(camera[19],w));return o;}", "vs_5_0");
    ID3DBlob* gp = Compile("cbuffer Weapon_Metal:register(b1){float4 shade;};struct O{float4 p:SV_Position;float3 n:NORMAL;float3 l:LOCAL;};"
        "void main(O i,out float4 a:SV_Target0,out float4 b:SV_Target1,out float4 c:SV_Target2){a=float4(.4,.5,.5,0)+shade;b=float4(normalize(i.n)*.498+.498,1);c=0;}", "ps_5_0");
    ID3D11VertexShader *handsVs, *gunVs; ID3D11PixelShader* gunPs;
    dev->CreateVertexShader(hv->GetBufferPointer(), hv->GetBufferSize(), 0, &handsVs);
    dev->CreateVertexShader(gv->GetBufferPointer(), gv->GetBufferSize(), 0, &gunVs);
    dev->CreatePixelShader(gp->GetBufferPointer(), gp->GetBufferSize(), 0, &gunPs);
    const float bones[16] = {998, 2006, 50, 0, 1000, 2008, 50, 0, 999.4f, 2002.5f, 50, 0}, none[4] = {};
    ID3D11Buffer* modelBuffers[2] = {buffer(sizeof(bones), D3D11_BIND_CONSTANT_BUFFER, 0, bones), cameraBuffer};
    ID3D11Buffer* swingBuffer = buffer(16, D3D11_BIND_CONSTANT_BUFFER, 0, none);
    // Like the game, the gun has a camera of its own with the hands' field of view, whose 1 / tan is 1 / tan(.5) here.
    // It zooms, as it does when the player aims.
    const float held[16] = {1, 0, 0, 1000.15f, 0, 1, 0, 2000.85f, 0, 0, 1, 51.33f, 0, 0, 0, 1};
    ID3D11Buffer* gunCamera = buffer(sizeof(camera), D3D11_BIND_CONSTANT_BUFFER, 0, camera);
    ID3D11Buffer* heldBuffer = buffer(sizeof(held), D3D11_BIND_CONSTANT_BUFFER, 0, held);
    ID3D11Buffer* shadeBuffer = buffer(16, D3D11_BIND_CONSTANT_BUFFER, 0, none);
    always.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11DepthStencilState* nearState; dev->CreateDepthStencilState(&always, &nearState);
    ID3D11RenderTargetView* gbuffer[3];
    ID3D11ShaderResourceView* gviews[3] = {};
    D3D11_TEXTURE2D_DESC gd = {800, 600, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    for (int i = 0; i < 3; i++) {
        gd.Format = i == 1 ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
        ID3D11Texture2D* g; dev->CreateTexture2D(&gd, 0, &g); dev->CreateRenderTargetView(g, 0, &gbuffer[i]);
        if (i < 2) dev->CreateShaderResourceView(g, 0, &gviews[i]);
    }
    // A lamp to the right, looking along -X at the player's body.
    float lamp2[124][4] = {}; const float lampAt[4] = {1004, 2002.5f, 51.2f, 0}, lampRows[4][4] = {{0, 2, 0, 0}, {0, 0, 2, 0}, {0, 0, 0, .1f}, {-1, 0, 0, 0}};
    memcpy(lamp2[20], lampRows, sizeof(lampRows)); memcpy(lamp2[43], lampAt, sizeof(lampAt));
    for (int i = 0; i < 4; i++) { memcpy(lamp2[16 + i], lampRows[i], 16); for (int k = 0; k < 3; k++) lamp2[16 + i][3] -= lampRows[i][k] * lampAt[k]; }
    ID3D11Buffer* lampCamera = buffer(sizeof(lamp2), D3D11_BIND_CONSTANT_BUFFER, 0, lamp2);
    D3D11_TEXTURE2D_DESC ld = {520, 520, 1, 1, DXGI_FORMAT_R32G8X24_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Texture2D* lampDepth; dev->CreateTexture2D(&ld, 0, &lampDepth); ID3D11DepthStencilView* lampDsv; dev->CreateDepthStencilView(lampDepth, &dd, &lampDsv);
    dev->CreateShaderResourceView(lampDepth, &rd, &gviews[2]);
    D3D11_RASTERIZER_DESC both = {}; both.FillMode = D3D11_FILL_SOLID; both.CullMode = D3D11_CULL_NONE; both.DepthClipEnable = TRUE;
    ID3D11RasterizerState* bothSides; dev->CreateRasterizerState(&both, &bothSides);
    // The sky as the game paints it: a compute shader with the same names, wherever there is no depth. Its colors are made up.
    ID3DBlob* kb = Compile("cbuffer CViewportShaderParameterProvider:register(b0){float4 v[57];};cbuffer CBrunetonAtmosphereComputeParameterProvider:register(b1){float4 a[5];};"
        "cbuffer CBrunetonSkyParameterProvider:register(b2){float4 s[26];};StructuredBuffer<float4> ExposureBuffer:register(t0);Texture3D<float4> g_CompressedSSampler:register(t1);"
        "Texture2D<float> DepthBuffer:register(t8);Texture2D<float> SSLROutputTextureAlpha:register(t9);RWTexture2D<float4> HDRColorTarget:register(u0);RWTexture2D<float4> SSLROutputTexture:register(u1);"
        "[numthreads(8,8,1)]void main(uint3 i:SV_DispatchThreadID){if(DepthBuffer.Load(int3(i.xy,0))>0)return;"
        "HDRColorTarget[i.xy]=float4(float3(.2,.45,.9)*(1-i.y*a[4].w*.5)*(ExposureBuffer[0].x*1e-6+1)*v[56].y*(s[16].w+1)+g_CompressedSSampler.Load(int4(0,0,0,0)).a,1);SSLROutputTexture[i.xy/2]=SSLROutputTextureAlpha.Load(int3(i.xy/2,0));}", "cs_5_0");
    ID3D11ComputeShader* skyPaint; dev->CreateComputeShader(kb->GetBufferPointer(), kb->GetBufferSize(), 0, &skyPaint);
    float skyCamera[57][4] = {}, atmosphere[5][4] = {{1 / .75f, 0, 10000, .1f}, {0, 0, 20000, 1.2f}, {0, 1, 515, .00515f}, {0, 0, 10, 1e-4f}, {800, 600, 1 / 800.f, 1 / 600.f}};
    float bruneton[26][4] = {}; const float exposureNow[4] = {.005f, 0, 0, 1};
    memcpy(skyCamera[43], eye, sizeof(eye)); skyCamera[56][1] = 1;
    bruneton[16][2] = .5f; for (int i = 0; i < 3; i++) bruneton[17][i] = 60000;
    skyCamera[56][1] = 1; bruneton[14][2] = -.5f;
    ID3D11Buffer* skyConstants[3] = {buffer(sizeof(skyCamera), D3D11_BIND_CONSTANT_BUFFER, 0, skyCamera), buffer(sizeof(atmosphere), D3D11_BIND_CONSTANT_BUFFER, 0, atmosphere), buffer(sizeof(bruneton), D3D11_BIND_CONSTANT_BUFFER, 0, bruneton)};
    ID3D11Buffer* exposureBuffer = buffer(16, D3D11_BIND_SHADER_RESOURCE, 16, exposureNow);
    unsigned char scattering[4 * 4 * 4 * 4]; for (int i = 0; i < 256; i++) scattering[i] = i % 4 == 3 ? 0 : 150;
    D3D11_TEXTURE3D_DESC vd = {4, 4, 4, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    D3D11_SUBRESOURCE_DATA vi = {scattering, 16, 64};
    ID3D11Texture3D* scatteringTexture; dev->CreateTexture3D(&vd, &vi, &scatteringTexture);
    D3D11_TEXTURE2D_DESC md = {400, 300, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    ID3D11Texture2D *mirror, *mirrorAlpha; dev->CreateTexture2D(&md, 0, &mirror); md.Format = DXGI_FORMAT_R8_UNORM; dev->CreateTexture2D(&md, 0, &mirrorAlpha);
    ID3D11ShaderResourceView* skyViews[10] = {}; ID3D11UnorderedAccessView* mirrorUav;
    dev->CreateShaderResourceView(exposureBuffer, 0, &skyViews[0]); dev->CreateShaderResourceView(scatteringTexture, 0, &skyViews[1]);
    dev->CreateShaderResourceView(mirrorAlpha, 0, &skyViews[9]); dev->CreateUnorderedAccessView(mirror, 0, &mirrorUav); skyViews[8] = sceneSrv;
    // A compressed texture with mips on a strip at the left edge, for replacing it.
    std::string bc[9]; D3D11_SUBRESOURCE_DATA mips[9];
    for (int m = 0; m < 9; m++) {
        const int side = 256 >> m, across = (side + 3) / 4;
        for (int y = 0; y < across; y++) for (int x = 0; x < across; x++) {
            const bool light = (x * 8 / across + y * 8 / across) & 1;
            const unsigned char block[8] = {(unsigned char)(light ? 0xff : 0x10), (unsigned char)(light ? 0x87 : 0x42), 0, 0, 0, 0, 0, 0};
            bc[m].append(reinterpret_cast<const char*>(block), 8);
        }
        mips[m] = {bc[m].data(), UINT(across * 8), 0};
    }
    D3D11_TEXTURE2D_DESC wd = {256, 256, 9, 1, DXGI_FORMAT_BC1_UNORM_SRGB, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Texture2D* wallTexture; dev->CreateTexture2D(&wd, mips, &wallTexture);
    ID3D11ShaderResourceView* wallView; dev->CreateShaderResourceView(wallTexture, 0, &wallView);
    ID3DBlob* wb = Compile("Texture2D WallDiffuse:register(t3);SamplerState s:register(s0);float4 main(float4 p:SV_Position):SV_Target{if(p.x>60||p.y<100||p.y>400)discard;return float4(WallDiffuse.Sample(s,(p.xy-float2(0,100))/60).rgb,1);}", "ps_5_0");
    ID3D11PixelShader* wallPs; dev->CreatePixelShader(wb->GetBufferPointer(), wb->GetBufferSize(), 0, &wallPs);
    const float exposure[4] = {0.5f, 0, 0, 0};
    D3D11_BUFFER_DESC cd = {16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0}; D3D11_SUBRESOURCE_DATA init = {exposure, 0, 0};
    ID3D11Buffer* constants; dev->CreateBuffer(&cd, &init, &constants);
    struct Target { ID3D11Texture2D* t; ID3D11RenderTargetView* rtv; ID3D11ShaderResourceView* srv; ID3D11UnorderedAccessView* uav; } hdr[2];
    D3D11_TEXTURE2D_DESC td = {900, 700, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    td.Width = 800; td.Height = 600;
    for (Target& x : hdr) { dev->CreateTexture2D(&td, 0, &x.t); dev->CreateRenderTargetView(x.t, 0, &x.rtv); dev->CreateShaderResourceView(x.t, 0, &x.srv); dev->CreateUnorderedAccessView(x.t, 0, &x.uav); }
    td.Format = DXGI_FORMAT_D32_FLOAT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D* dt; dev->CreateTexture2D(&td, 0, &dt); ID3D11DepthStencilView* dsv; dev->CreateDepthStencilView(dt, 0, &dsv);

    // Recenter the mouse like a shooter, through a path that a SetCursorPos hook does not see.
    auto recenter = (BOOL(WINAPI*)(int, int))(void*)GetProcAddress(LoadLibraryW(L"win32u.dll"), "NtUserSetCursorPos");
    if (argc > 2 && !strcmp(argv[1], "size")) {  // a larger window, for menus that need the room: size 1280x720
        int width = 0, height = 0;
        if (sscanf(argv[2], "%dx%d", &width, &height) == 2) SetWindowPos(h, 0, 0, 0, width, height, SWP_NOZORDER | SWP_NOMOVE);
    }
    printf("scene ready, recenter %d\n", recenter != nullptr);
    for (MSG m;;) {
        while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) return 0; TranslateMessage(&m); DispatchMessageW(&m); }
        if (recenter && GetForegroundWindow() == h) recenter(400, 300);
        RECT rc; GetClientRect(h, &rc);
        D3D11_VIEWPORT vp = {0, 0, float(rc.right), float(rc.bottom), 0, 1};
        ID3D11Texture2D* b; ID3D11RenderTargetView* v; chain->GetBuffer(0, IID_PPV_ARGS(&b));
        dev->CreateRenderTargetView(b, 0, &v); b->Release();
        D3D11_VIEWPORT sv = {0, 0, 800, 600, 0, 1};
        dc->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
        dc->RSSetViewports(1, &sv); dc->OMSetRenderTargets(1, &hdr[0].rtv, dsv);
        dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->IASetInputLayout(0); dc->VSSetShader(vs, 0, 0);
        for (int i = 0; i < 4; i++) {
            dc->OMSetBlendState(i >= 2 ? blend : 0, 0, ~0u); dc->PSSetShader(ps[i], 0, 0);
            dc->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
            if (i == 1) dc->DrawInstanced(3, 1, 0, 0); else dc->Draw(3, 0);
            if (i) continue;
            ID3D11UnorderedAccessView *skyTargets[2] = {hdr[0].uav, mirrorUav}, *noTargets[2] = {}; ID3D11ShaderResourceView* noViews[10] = {};
            dc->OMSetRenderTargets(0, 0, 0); dc->CSSetShader(skyPaint, 0, 0); dc->CSSetConstantBuffers(0, 3, skyConstants);
            dc->CSSetShaderResources(0, 10, skyViews); dc->CSSetUnorderedAccessViews(0, 2, skyTargets, 0); dc->Dispatch(100, 75, 1);
            dc->CSSetUnorderedAccessViews(0, 2, noTargets, 0); dc->CSSetShaderResources(0, 10, noViews);
            dc->OMSetRenderTargets(1, &hdr[0].rtv, dsv);
        }
        dc->OMSetBlendState(0, 0, ~0u); dc->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
        dc->PSSetShader(wallPs, 0, 0); dc->PSSetShaderResources(3, 1, &wallView); dc->Draw(3, 0);
        dc->OMSetRenderTargets(0, 0, sceneDsv); dc->OMSetDepthStencilState(alwaysState, 0); dc->OMSetBlendState(0, 0, ~0u);
        dc->PSSetShader(depthPs, 0, 0); dc->Draw(3, 0);
        if (shade) {
            D3D11_VIEWPORT lv = {0, 0, 520, 520, 0, 1};
            const float nothing[4] = {};
            for (auto* g : gbuffer) dc->ClearRenderTargetView(g, nothing);
            dc->ClearDepthStencilView(lampDsv, D3D11_CLEAR_DEPTH, 0, 0);
            dc->OMSetRenderTargets(0, 0, lampDsv); dc->OMSetDepthStencilState(nearState, 0); dc->RSSetViewports(1, &lv); dc->PSSetShader(0, 0, 0);
            dc->VSSetShader(carVs, 0, 0); dc->VSSetConstantBuffers(1, 1, &lampCamera); dc->Draw(36, 0); dc->Draw(36, 0);
            dc->RSSetViewports(1, &sv);
        }
        dc->OMSetRenderTargets(3, gbuffer, sceneDsv); dc->OMSetDepthStencilState(nearState, 0); dc->RSSetState(bothSides);
        dc->VSSetShader(modelVs, 0, 0); dc->VSSetConstantBuffers(0, 2, modelBuffers); dc->PSSetShader(modelPs, 0, 0); dc->PSSetConstantBuffers(1, 1, &shadeBuffer);
        dc->DrawInstanced(24 * 12 * 6, shade ? 10 : 15, 0, 0);  // the third is the player's own body
        dc->VSSetShader(animalVs, 0, 0); dc->DrawInstanced(24 * 12 * 6, 6, 0, 0);
        dc->VSSetShader(handsVs, 0, 0); dc->DrawInstanced(24 * 12 * 6, 2, 0, 0);
        // Every three seconds the gun is held in another way, see CurrentGrip in fake_entities.cpp.
        bool other = GetTickCount64() / 3000 % 2;
        const float swing[4] = {other ? .5f : 0, other ? .1f : 0, other ? .08f : 0};
        dc->UpdateSubresource(swingBuffer, 0, 0, swing, 0, 0); dc->VSSetConstantBuffers(0, 1, &swingBuffer); dc->VSSetConstantBuffers(3, 1, &heldBuffer);
        float gunView[124][4]; memcpy(gunView, camera, sizeof(gunView));
        for (int row : {16, 17, 20, 21, 24, 25}) for (float& v : gunView[row]) v *= (other ? 1.6f : 1) / std::tan(.5f) / .75f;
        dc->UpdateSubresource(gunCamera, 0, 0, gunView, 0, 0); dc->VSSetConstantBuffers(1, 1, &gunCamera);
        dc->VSSetShader(gunVs, 0, 0); dc->PSSetShader(gunPs, 0, 0); dc->Draw(36, 0); dc->VSSetConstantBuffers(1, 1, &cameraBuffer);
        dc->VSSetShader(carVs, 0, 0); dc->PSSetShader(carPs, 0, 0); dc->Draw(36, 0);
        dc->OMSetDepthStencilState(0, 0); dc->RSSetState(0); dc->VSSetShader(vs, 0, 0);
        dc->OMSetRenderTargets(0, 0, 0);
        dc->CSSetShader(skyLight, 0, 0); dc->CSSetConstantBuffers(0, 1, &constants); dc->CSSetUnorderedAccessViews(0, 1, &skyUav, 0); dc->Dispatch(1, 1, 1);
        dc->CSSetShader(cs, 0, 0); dc->CSSetConstantBuffers(0, 2, light0); dc->CSSetConstantBuffers(2, 1, &cameraBuffer); dc->CSSetShaderResources(3, 1, &sceneSrv);
        dc->CSSetShaderResources(0, 1, &hdr[0].srv); dc->CSSetUnorderedAccessViews(0, 1, &hdr[1].uav, 0); dc->CSSetShaderResources(1, 2, lightSrv); dc->CSSetShaderResources(4, 3, gviews); dc->Dispatch(100, 75, 1);
        ID3D11ShaderResourceView* noSrv = 0, *noLight[3] = {}; dc->CSSetShaderResources(4, 3, noLight); ID3D11UnorderedAccessView* noUav = 0;
        dc->CSSetShaderResources(0, 1, &noSrv); dc->CSSetShaderResources(3, 1, &noSrv); dc->CSSetShaderResources(1, 2, noLight); dc->CSSetUnorderedAccessViews(0, 1, &noUav, 0);
        dc->RSSetViewports(1, &vp); dc->OMSetRenderTargets(1, &v, 0); dc->OMSetBlendState(0, 0, ~0u);
        dc->PSSetShader(tone, 0, 0); dc->PSSetConstantBuffers(0, 1, &constants); dc->PSSetShaderResources(0, 1, &hdr[1].srv); dc->Draw(3, 0);
        dc->PSSetShaderResources(0, 1, &noSrv);
        for (int i = 0; hud && i < 3; i++) {
            D3D11_VIEWPORT bar = {vp.Width * 0.05f, vp.Height * (0.45f + 0.1f * i), vp.Width * 0.6f, vp.Height * 0.04f, 0, 1};
            dc->RSSetViewports(1, &bar); dc->PSSetShader(hudPs, 0, 0); dc->Draw(3, 0);
        }
        dc->RSSetViewports(1, &vp);
        if (deferred) { ID3D11CommandList* l; dc->FinishCommandList(FALSE, &l); ctx->ExecuteCommandList(l, FALSE); l->Release(); }
        v->Release();
        static int frames;
        if (captured && ++frames == 10) { void* at = presentAt; MH_Initialize(); MH_CreateHook(at, (void*)&CapturedPresent, (void**)&realPresent); MH_EnableHook(at); }
        chain->Present(1, 0); Sleep(10);
    }
}
