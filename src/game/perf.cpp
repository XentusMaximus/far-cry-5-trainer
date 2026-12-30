#include "perf.h"

#include "log.h"

namespace perf {

volatile LONG measuring;

// Looking at the clock costs about as much as our work at one draw, so only every eighth is measured.
static constexpr int kEvery = 8;
static constexpr int kSlots = 6;  // frames that the graphics card may be behind

struct Slot {
    ID3D11Query *clock, *marks[4];  // the clock's speed, and when: frame begins, visuals begin, visuals end, frame ends
    bool open, waits;
    volatile LONG drawn;            // bits: the marks of the visuals that were set
};
static Slot g_slots[kSlots];
static ID3D11Device* g_device;      // only to compare
static int g_now = -1;
static bool g_failed;
static volatile LONG g_draws;
static volatile LONG64 g_ticks[kParts];
static volatile LONG64 g_kept;
static Numbers g_last;
static LONGLONG g_since, g_told;
static int g_frames, g_cards;
static double g_card, g_ours;
static long long g_again;

static LONGLONG Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double Speed() { static const double s = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / double(f.QuadPart); }(); return s; }

static void Forget() {
    g_since = 0;
    g_frames = g_cards = 0;
    g_card = g_ours = 0;
    g_again = 0;
    InterlockedExchange(&g_draws, 0);
    InterlockedExchange64(&g_kept, 0);
    for (auto& t : g_ticks) InterlockedExchange64(&t, 0);
}

void Measure(bool on) {
    if (on == (measuring != 0)) return;
    Forget();
    g_last = {};
    g_told = 0;
    InterlockedExchange(&measuring, on);
}

Numbers Last() { return g_last; }

void Scope::Start() {
    if (m_part == kDraws && InterlockedIncrement(&g_draws) % kEvery) return;
    m_start = Now();
}
void Scope::Stop() { InterlockedExchangeAdd64(&g_ticks[m_part], (Now() - m_start) * (m_part == kDraws ? kEvery : 1)); }
void Kept(int things) { if (measuring) InterlockedExchangeAdd64(&g_kept, things); }

static void Mark(ID3D11DeviceContext* context, int which) {
    if (g_now < 0 || !g_slots[g_now].open) return;
    Slot& s = g_slots[g_now];
    context->End(s.marks[which]);
    InterlockedOr(&s.drawn, 1 << which);
}
void BeginVisuals(ID3D11DeviceContext* context) { Mark(context, 1); }
void EndVisuals(ID3D11DeviceContext* context) { Mark(context, 2); }

void Reset() {
    for (Slot& s : g_slots) {
        if (s.clock) s.clock->Release();
        for (auto* m : s.marks) if (m) m->Release();
        s = {};
    }
    g_now = -1;
    g_failed = false;
    g_device = nullptr;
}

static bool Make(ID3D11Device* device) {
    const D3D11_QUERY_DESC clock = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, mark = {D3D11_QUERY_TIMESTAMP, 0};
    for (Slot& s : g_slots) {
        if (FAILED(device->CreateQuery(&clock, &s.clock))) return false;
        for (auto*& m : s.marks) if (FAILED(device->CreateQuery(&mark, &m))) return false;
    }
    return true;
}

static void Read(ID3D11DeviceContext* context, Slot& s) {
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock;
    UINT64 at[4] = {};
    if (context->GetData(s.clock, &clock, sizeof(clock), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
    const bool drawn = (s.drawn & 6) == 6;
    for (int i = 0; i < 4; i++)
        if ((i == 0 || i == 3 || drawn) && context->GetData(s.marks[i], &at[i], sizeof(at[i]), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) return;
    s.waits = false;
    if (clock.Disjoint || !clock.Frequency || at[3] < at[0] || at[2] < at[1]) return;
    g_card += 1000.0 * double(at[3] - at[0]) / double(clock.Frequency);
    if (drawn) g_ours += 1000.0 * double(at[2] - at[1]) / double(clock.Frequency);
    g_cards++;
}

void Frame(ID3D11Device* device, ID3D11DeviceContext* context, int again, bool saving) {
    if (g_device && g_device != device) Reset();
    if (g_now >= 0 && g_slots[g_now].open) {
        Slot& s = g_slots[g_now];
        context->End(s.marks[3]);
        context->End(s.clock);
        s.open = false;
        s.waits = true;
    }
    if (!measuring) return;
    if (!g_device) {
        g_device = device;
        g_failed = !Make(device);
        if (g_failed) Log("Speed: the graphics card can't be measured");
    }
    if (!g_failed) {
        for (Slot& s : g_slots) if (s.waits) Read(context, s);
        const int next = (g_now + 1) % kSlots;
        if (!g_slots[next].waits) {
            Slot& s = g_slots[next];
            InterlockedExchange(&s.drawn, 0);
            context->Begin(s.clock);
            context->End(s.marks[0]);
            s.open = true;
            g_now = next;
        }
    }

    const LONGLONG now = Now();
    if (!g_since) { Forget(); g_since = now; return; }
    g_frames++;
    g_again += again;
    const double passed = double(now - g_since) * Speed();
    if (passed < 1000) return;
    const double n = g_frames;
    Numbers r = {};
    r.ready = true;
    r.frame = float(passed / n);
    r.draws = float(double(g_ticks[kDraws]) * Speed() / n);
    r.present = float(double(g_ticks[kPresent]) * Speed() / n);
    r.graphics = g_cards ? float(g_card / g_cards) : -1;
    r.visuals = g_cards ? float(g_ours / g_cards) : -1;
    r.count = int(g_draws / n);
    r.again = int(double(g_again) / n);
    r.kept = int(double(g_kept) / n);
    g_last = r;
    Forget();
    g_since = now;
    if (double(now - g_told) * Speed() > 5000) {
        g_told = now;
        Log("Speed: faster drawing %s, %.2f ms per frame, ours %.2f ms at %d draws and %.2f ms per frame, graphics card %.2f ms with %.2f for the visuals, %d parts again, %d things kept",
            saving ? "on" : "off", r.frame, r.draws, r.count, r.present, r.graphics, r.visuals, r.again, r.kept);
    }
}

}  // namespace perf
