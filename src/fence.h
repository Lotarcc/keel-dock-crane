#pragma once
// The game's railing where the steps to the platform go through it. The game keeps its scenery without objects ("FastGeo"), so one piece of it can only be found
// by its place in memory: eight railings of 2 m around the walkway's end are one piece. It is taken out of the picture by the game's own functions and drawn again
// without the bay at the steps. What it does to bodies stays: that part is under the edge of the platform and in the railing that closes the rest of the bay.
// Nothing is called before the place, the turn, the size and the number of copies are what they should be. If a game update moves them, the railing just stays.
#include "rig.h"
#include <windows.h>
#include <psapi.h>
struct Fence {
    static constexpr const char* RAIL =
        "/Game/AssetSets/CoreModularPieces/Walkways_and_Supports/Meshes/SM_Walkway_Platform_Railing_";
    static constexpr double WIDE = 1.0215 /* stretched to fit */, PITCH = 200.02;
    // where things are in a container and in a piece; which functions of a piece
    struct Many {
        char** at;
        int n, max;
    };
    enum { PIECES = 0x230, PLACE = -0x88, COPIES = 0x330, PICTURE = 9, HIDE = 12, SHOW = 13 };
    // seen: how much of its part of the map was drawn; wait: seconds until the next search
    Object owner, rails;
    char* piece = nullptr;
    Transform at;
    bool hidden = false, failed = false;
    int seen = 0, wait = 0, misses = 0;
    template <class T> static bool read(const char* at, T& out) {
        if (!at || IsBadReadPtr(at, sizeof out)) return false;
        memcpy(&out, at, sizeof out);
        return true;
    }
    static bool list(const Object& c, Many& l) {
        return c && read((char*)c.raw().ptr + PIECES, l) && l.n > 0 && l.n <= l.max && l.n < 200000 &&
               !IsBadReadPtr(l.at, l.n * sizeof *l.at);
    }
    static void* function(char* p, int i) { // of the game itself, or none
        static MODULEINFO m{};
        if (!m.SizeOfImage) GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(nullptr), &m, sizeof m);
        auto ours = [](char* q) { return q >= (char*)m.lpBaseOfDll && q < (char*)m.lpBaseOfDll + m.SizeOfImage; };
        char *table = nullptr, *f = nullptr;
        return read(p, table) && ours(table) && read(table + i * sizeof(void*), f) && ours(f) ? f : nullptr;
    }
    static bool drawn(char* p) {
        auto f = (void* (*)(void*))function(p, PICTURE);
        return f && f(p);
    }
    // of some pieces all over it
    static int showing(const Object& c) {
        Many l;
        int n = 0;
        if (list(c, l))
            for (int i = 0, step = std::max(1, l.n / 256); i < l.n; i += step) n += drawn(l.at[i]);
        return n;
    }
    bool there() const {
        Many l;
        if (!list(owner, l)) return false;
        for (int i = 0; i < l.n; ++i)
            if (l.at[i] == piece) return true;
        return false;
    }
    bool find(Vector corner) {
        for (auto& c : keel::find_all("FastGeoContainer")) {
            Many l;
            if (!list(c, l)) continue;
            for (int i = 0; i < l.n; ++i) {
                Transform t;
                Many copies;
                if (!read(l.at[i] + PLACE, t) || length(t.pos - corner) > 5 || std::abs(t.quat[2] - 0.70711) > 1e-3 ||
                    std::abs(t.scale.y - WIDE) > 2e-3 || !read(l.at[i] + COPIES, copies) || copies.n != 8)
                    continue;
                if (!function(l.at[i], PICTURE) || !function(l.at[i], HIDE) || !function(l.at[i], SHOW)) return false;
                owner = c;
                piece = l.at[i];
                at = t;
                return true;
            }
        }
        return false;
    }
    void open(Vector corner) { // again and again: the part of the map may have been away meanwhile
        // the search goes through all scenery
        if (failed || (wait > 0 && wait--)) return;
        if (!there()) {
            owner = {};
            piece = nullptr;
            hidden = false;
            seen = 0;
            if (!find(corner)) {
                wait = std::min(30, 1 << std::min(++misses, 5));
                return;
            }
            misses = 0;
        }
        if (!drawn(piece)) {
            if (hidden) seen = std::max(seen, showing(owner));
            return;
        }
        if (!rails) {
            failed = true;
            Object made = actor(at.pos);
            struct Undo {
                Object& o;
                ~Undo() {
                    if (o) keel::detail::safely([&] { o.call("K2_DestroyActor"); });
                }
            } undo{made};
            place(made, at.pos, {0, 90, 0}); /* all of it or nothing */
            auto add = [&](const char* mesh, double x, double y, double yaw) {
                auto m = keel::load((std::string(RAIL) + mesh + ".SM_Walkway_Platform_Railing_" + mesh).c_str());
                if (!m) throw keel::Error("cannot load a railing");
                Transform t(Vector{x, y * at.scale.y, 0}, yaw, {1, at.scale.y, 1});
                auto c = Invoke(made, "AddComponentByClass")
                             .set("Class", keel::class_of("StaticMeshComponent"))
                             .set("RelativeTransform", t)
                             .run()
                             .get<Object>();
                c.call<bool>("SetStaticMesh", m);
                c.call("SetCollisionEnabled", "NoCollision");
            };
            for (int i = 0; i < 4; ++i) {
                add("200_01", 13, -PITCH * i, 0);
                if (i != 1) add("200_01", 187, -199.11 - PITCH * i, 180);
            }
            add("100_01", 187, -298.93, 180);
            rails = made;
            made = {};
            failed = false;
        }
        ((void (*)(void*, void*))function(piece, HIDE))(piece, nullptr);
        hidden = true;
        seen = showing(owner);
    }
    void close() {
        // only while its part of the map is there as a whole
        bool on = hidden && there() && !drawn(piece) && seen > 0 && showing(owner) >= seen;
        if (on) ((void (*)(void*, void*))function(piece, SHOW))(piece, nullptr);
        if (rails) rails.call("K2_DestroyActor");
        *this = {};
    }
};
