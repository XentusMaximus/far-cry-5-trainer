// The game's HUD. It comes from two places. CFCXHudService has two movies for each player, which it can hide itself. The
// crosshair, compass, health and the like are in a layout of the newer UI. That one is known by the crosshair in it, and is
// not drawn. The game's menus have layouts of their own.
#include "internal.h"
#include "hud.h"

namespace entities {

using LayoutRenderFn = void (*)(Object* layout);
using MovieFn = void (*)(Object* movie);

volatile LONG g_hideHud, g_hudWorks = 1;
LayoutRenderFn g_layoutRender;
MovieFn g_showMovie, g_hideMovie;
void* volatile g_hudPlayer;  // what plays the layout with the crosshair, while the HUD is hidden
bool g_hudHidden;            // only used by the thread of the game's menus and displays

bool HidesHud() { return g_hideHud && g_state == LONG(State::kRunning); }

void HudFailed() {
    g_hudPlayer = nullptr;
    if (InterlockedExchange(&g_hudWorks, 0)) Log("HUD: it is not built as expected, so it is left alone until the next start");
}

// The movies of the service. While the game hides them itself, they stay hidden.
int HideMovies(bool hide) {
    Object* service = At<Object*>(g_game.base, kHudService);
    if (!service || At<uint8_t*>(At<void*>(service, 0), kHudShowAll.table) != g_game.base + kHudShowAll.function) return 0;
    const Object* players = At<Object*>(service, kHudPlayers);
    const uint32_t count = At<uint32_t>(service, kHudPlayers + 12) & 0x7fffffff;
    int done = 0;
    for (uint32_t i = 0; i < count && i < 4; i++) {
        Object* player = At<Object*>(players, i * kHudPlayerSize + 8);
        if (!player || (!hide && At<uint64_t>(player, kHudReasons) & kHudGameHides)) continue;
        for (int at : kHudMovies) {
            Object* movie = At<Object*>(player, size_t(at));
            if (!movie || !At<Object*>(movie, 8)) continue;
            (hide ? g_hideMovie : g_showMovie)(movie);  // does nothing if it already is
            done++;
        }
    }
    return done;
}

// What plays the movie that a clip belongs to, or null.
void* PlayerOfClip(Object* clip) {
    Object* handle = clip ? At<Object*>(clip, kClipHandle) : nullptr;
    Object* node = handle ? At<Object*>(handle, 0) : nullptr;
    Object* file = node ? At<Object*>(node, kNodeFile) : nullptr;
    return file ? At<void*>(file, kFilePlayer) : nullptr;
}

// After each update of the game's crosshair.
void FollowHud(Object* logic) {
    if (!g_hudWorks || !g_layoutRender || !g_hideMovie) return;
    const bool hide = HidesHud();
    if (!hide && !g_hudHidden) return;
    auto follow = [&] {
        Object* element = At<Object*>(logic, kReticleElement);
        void* player = hide && element && At<int>(element, kElementState) == kElementReady ? PlayerOfClip(At<Object*>(element, kReticleClip)) : nullptr;
        g_hudPlayer = player;
        const int movies = HideMovies(hide);
        static bool logged;
        if (hide && player && !logged) Log("HUD: hidden, %d movies and the layout with the crosshair", movies);
        logged = logged || (hide && player);
        g_hudHidden = hide;
    };
    if (!Guarded(follow)) HudFailed();
}

void LayoutRender(Object* layout) {
    bool hidden = false;
    if (void* player = HidesHud() ? g_hudPlayer : nullptr) {
        auto look = [&] {
            Object* movie = At<Object*>(layout, kLayoutMovie);
            if (!movie || At<void*>(movie, 8) != player) return;
            // The same that the game does when it hides a layout: its picture is not put on the screen any more.
            if (Object* picture = At<Object*>(layout, kLayoutPicture)) reinterpret_cast<MovieFn>(At<void**>(picture, 0)[kPictureClear])(picture);
            hidden = true;
        };
        if (!Guarded(look)) HudFailed();
        static volatile LONG logged;
        if (hidden && !InterlockedExchange(&logged, 1)) Log("HUD: a layout is left out");
    }
    if (hidden) return;
    TintLayout(layout);
    g_layoutRender(layout);
}

// For this and for the colors of the HUD.
bool HookLayouts() {
    static const bool done = Is(kLayoutRender, kLayoutRenderIndex) && Swap(kLayoutRender, kLayoutRenderIndex, &LayoutRender, g_layoutRender);
    return done;
}

void InstallHud() {
    const bool ok = g_reticleUpdate && Resolve(kShowMovie, g_showMovie) && Resolve(kHideMovie, g_hideMovie) && HookLayouts();
    InterlockedExchange(&g_hudWorks, ok);
    if (!ok) Log("HUD: it was not found, so it stays");
}

void SetHudHidden(bool hidden) { InterlockedExchange(&g_hideHud, hidden); }
bool HudWorks() { return g_hudWorks != 0; }

}  // namespace entities
