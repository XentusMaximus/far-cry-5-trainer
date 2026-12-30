#include "bound.h"

#include "avatar.h"
#include "log.h"
#include "sky.h"
#include "cheats/visuals.h"

namespace bound {

std::atomic<bool> wanted{true};

static constexpr unsigned kContexts = 64;
static Context g_contexts[kContexts];
static std::atomic<bool> g_wrong{false};

static void ForgetVertex(Context& c) { c.skinned = -1, c.slot = -2; }
static void ForgetPixel(Context& c) { c.kind = c.thing = -1; }
static void ForgetTargets(Context& c) { c.wrongSize = 0, c.notScreen = nullptr; }

// Its place stays the same for good. Null when there are too many.
static Context* Find(void* context) {
    unsigned at = unsigned(reinterpret_cast<uintptr_t>(context) >> 6) * 2654435761u >> 26;
    for (unsigned i = 0; i < kContexts; i++, at = (at + 1) % kContexts) {
        Context& c = g_contexts[at];
        void* key = c.key.load(std::memory_order_acquire);
        if (key == context) return &c;
        if (key) continue;
        // Only the thread that uses this context looks for it, but another one may take the same place.
        if (c.key.compare_exchange_strong(key, context)) {
            ForgetVertex(c), ForgetPixel(c), ForgetTargets(c);
            return &c;
        }
    }
    return nullptr;
}

void SetVertex(ID3D11DeviceContext* context, ID3D11VertexShader* shader) {
    Context* c = Find(context);
    if (!c) return;
    if (c->vs != shader || !c->knowsVs) ForgetVertex(*c);
    c->vs = shader;
    c->knowsVs = true;
}

void SetPixel(ID3D11DeviceContext* context, ID3D11PixelShader* shader) {
    Context* c = Find(context);
    if (!c) return;
    if (c->ps != shader || !c->knowsPs) ForgetPixel(*c);
    c->ps = shader;
    c->knowsPs = true;
}

void SetTargets(ID3D11DeviceContext* context) {
    if (Context* c = Find(context)) ForgetTargets(*c);
}

void Distrust() {
    if (!g_wrong.exchange(true)) Log("Speed: the shaders can't be noted, so DirectX is asked at every draw");
}

void Forget(ID3D11DeviceContext* context) {
    if (Context* c = Find(context)) c->knowsVs = c->knowsPs = false, ForgetTargets(*c);
}

static void Ask(ID3D11DeviceContext* context, ID3D11VertexShader*& vs, ID3D11PixelShader*& ps) {
    vs = nullptr, ps = nullptr;
    context->VSGetShader(&vs, nullptr, nullptr);
    context->PSGetShader(&ps, nullptr, nullptr);
    if (vs) vs->Release();
    if (ps) ps->Release();
}

Draw::Draw(ID3D11DeviceContext* context) {
    m_at = wanted.load(std::memory_order_relaxed) && !g_wrong.load(std::memory_order_relaxed) ? Find(context) : nullptr;
    if (m_at && m_at->knowsVs && m_at->knowsPs) {
        if (++m_at->draws % 256) return;
        // Something could change the shaders without passing the hooks, so this is checked now and then.
        ID3D11VertexShader* vs;
        ID3D11PixelShader* ps;
        Ask(context, vs, ps);
        if (vs == m_at->vs && ps == m_at->ps) return;
        if (!g_wrong.exchange(true)) Log("Speed: the noted shaders are not the ones that are set, so DirectX is asked again");
    }
    m_at = &m_asked;
    Ask(context, m_asked.vs, m_asked.ps);
    ForgetVertex(m_asked), ForgetPixel(m_asked), ForgetTargets(m_asked);
}

bool Draw::Skinned() {
    if (m_at->skinned < 0) m_at->skinned = m_at->vs && visuals::IsSkinnedShader(m_at->vs);
    return m_at->skinned > 0;
}
int Draw::Kind() {
    if (m_at->kind < 0) m_at->kind = m_at->ps ? char(visuals::KindOf(m_at->ps)) : 0;
    return m_at->kind;
}
int Draw::Slot() {
    if (m_at->slot == -2) m_at->slot = m_at->vs ? avatar::SlotOf(m_at->vs) : -1;
    return m_at->slot;
}
int Draw::Thing() {
    if (m_at->thing < 0) m_at->thing = m_at->ps ? char(sky::ThingOf(m_at->ps)) : 0;
    return m_at->thing;
}

}  // namespace bound
