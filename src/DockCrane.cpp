// Operate the dock cranes: pick up shipping containers, carry them with whatever is inside, and stack them where you like.
#include "rig.h"
#include "reach.h"
#include "fence.h"
#include "body.h"
#include "power.h"
#include <keel/ground.hpp>
#include <keel/hints.hpp>
#include <algorithm>
#include <deque>
#include <set>
#include <sstream>
static const char* const KINDS[] = {"Large", "Large_Closed", "Large_double", "Large_Forklift", "Large_Forklift_B"};

// ---------------------------------------------------------------- containers
// in the container's own space; seat: where the spreader sits, between the four corner castings
struct Box {
    Vector mid, half, seat;
};
static bool is_moved(const Object& c) {
    return c.get<Object>("RootComponent").get<std::string>("Mobility") == "Movable";
}
static void make_movable(const Object& c) { // placed containers are static scenery until something wants to move them
    for (auto& s : keel::components(c, "SceneComponent"))
        if (s && s.get<std::string>("Mobility") != "Movable") s.call("SetMobility", "Movable");
    Invoke kids(c, "GetAllChildActors");
    kids.set("bIncludeDescendants", true).run();
    for (auto& k : kids.get<std::vector<Object>>("ChildActors"))
        if (k) ::make_movable(k);
}
static Box measure(const Object& c) {
    // the shell, and the corner castings
    Vector lo[2], hi[2], at = where(c);
    double yaw = facing(c).yaw;
    for (int i : {0, 1}) lo[i] = {1e9, 1e9, 1e9}, hi[i] = {-1e9, -1e9, -1e9};
    for (auto& m : keel::components(c, "StaticMeshComponent")) {
        // not doors, which may be open
        auto shell = m ? m.get<Object>("StaticMesh") : Object{};
        if (!shell) continue;
        auto n = shell.name();
        if (n.find("Container") == n.npos || n.find("Door") != n.npos) continue;
        int k = n.find("Lock") != n.npos;
        Invoke b(m, "GetLocalBounds");
        b.run();
        Vector e[2] = {b.get<Vector>("Min"), b.get<Vector>("Max")}, p = m.call<Vector>("K2_GetComponentLocation"),
               s = m.call<Vector>("K2_GetComponentScale");
        auto r = m.call<Rotator>("K2_GetComponentRotation");
        for (int i = 0; i < 8; ++i) {
            auto v = turn(turn({e[i & 1].x * s.x, e[i >> 1 & 1].y * s.y, e[i >> 2].z * s.z}, r) + p - at, -yaw);
            lo[k] = {std::min(lo[k].x, v.x), std::min(lo[k].y, v.y), std::min(lo[k].z, v.z)};
            hi[k] = {std::max(hi[k].x, v.x), std::max(hi[k].y, v.y), std::max(hi[k].z, v.z)};
        }
    }
    if (lo[0].x > hi[0].x) throw keel::Error("cannot measure " + c.name());
    bool locks = lo[1].x < hi[1].x;
    Vector seat = (lo[locks] + hi[locks]) * 0.5;
    seat.z = locks ? hi[1].z - 21.9 : hi[0].z;
    return {(lo[0] + hi[0]) * 0.5, (hi[0] - lo[0]) * 0.5, seat};
}
static std::vector<Object> containers() {
    std::vector<Object> r;
    for (auto k : KINDS)
        for (auto& c : keel::find_all(("BP_Inventory_Container_" + std::string(k) + "_C").c_str()))
            if (c.get<Object>("RootComponent")) r.push_back(c);
    return r;
}

// ---------------------------------------------------------------- the hoist
// model: turntable below the boom, arm flange below the turntable, highest hook below the boom
static constexpr double TABLE = 76, FLANGE = -133, TOP = 577;
struct Crane {
    double x, rail;
    std::string switch_name; // of the building that feeds it; empty: it always runs
    Object room;             // waits for that switch
    bool live = true;        // there is current
    Reach reach;             // rail: underside of the boom beams the trolley hangs on
    // bottom of the spreader, its direction, and the arm that goes with it
    Vector hook{};
    double yaw = 0;
    Pose pose;
    // lag hides the small jump when it clamps on; lead is how far the carriage is ahead of the swinging load
    Vector lag{}, lead{}, leadv{};
    double lag_yaw = 0;
    // grip: locking pins 0 out .. 1 through the castings; hold: seconds to wait
    double grip = 0, hold = 0;
    Rig rig;
    Fence fence;
    bool climbed = false;
    bool monitor = true; // built with one
    double touch = 0;
    Vector touch_at; /* a hand goes to a button */
    double busy = 0, door = 0, locker = 0, wipe = 0, spin = 0;
    bool door_open = false, locker_open = false, wiper = false, fast = false, stop = false, lamp = true,
         cab_light = true, beacon = true;
    std::map<std::string, double> press;
    double lever[4]{};
};
static std::vector<Crane> cranes;
static Crane* active; // active: being operated
struct Loose {
    Object actor;
    Vector at;
    Rotator rot;
    bool physics;
};
// from: where it was picked up; back: it is there for the moment, see remember_positions
static struct {
    Object box;
    Crane* by = nullptr;
    Box size;
    Rotator rot;
    double flip = 0;
    std::vector<Loose> inside;
    Vector from;
    Rotator from_rot;
    bool back = false;
} load;
// 1: on foot, 2: at the seat, which is back and turned to the door, 3: seated at the controls
enum View { CAB, OUTSIDE, HOOK };
static View view = CAB;
static double walk = 3;
// on the way in or out; which point of the way is next
enum Phase { WALK_IN, SIT_DOWN, DRIVE, STAND_UP, WALK_OUT };
static Phase phase = DRIVE;
static Body driver;
static size_t step_to;
static double phase_for;
static Object cam, pawn, player;
static double cam_yaw, cam_pitch = -35, cam_dist = 1800, cam_near = 1, look_yaw, look_pitch, blend;
static Vector cam_at;
static Rotator cam_rot;
static Vector speed;
static double spin;
// not freed by itself: at exit the engine is gone first
static const char* const NO_POWER = "No power. The warehouse has to be connected first";
static constexpr double EMERGENCY = 0.25; // how fast it still is without current
static std::string note, aim;
static double note_left;
static Invoke* sweep;
struct Goal {
    Vector at;
    double yaw;
};
static std::deque<Goal> goals;
static double stuck_for;
static void drop_sweep() {
    delete sweep;
    sweep = nullptr;
}
static void say(const std::string& s) {
    note = s;
    note_left = 3;
}
static void sound(const char* n, Vector p, double volume = 1) {
    try {
        std::string f = std::string("/Game/Audio/SFX/") + n;
        if (auto s = keel::load(f + "." + f.substr(f.rfind('/') + 1)))
            Invoke(keel::statics("GameplayStatics"), "PlaySoundAtLocation")
                .set("WorldContextObject", keel::world())
                .set("Sound", s)
                .set("Location", p)
                .set("VolumeMultiplier", volume)
                .set("PitchMultiplier", 1.0)
                .run();
    } catch (const keel::Error&) {}
}
#define SYSTEMS "World/Systems/"

// top of the turntable
static Vector axis(const Crane& c) { return {c.x, c.pose.t, c.rail - TABLE}; }
// cab coordinates to the world
static Vector in_cab(const Crane& c, Vector p) { return axis(c) + turn(p, c.pose.yaw); }
static bool locking(const Crane&);
// the seat moves with somebody on it
static const double TURNED = 40;
static double seat_out(double walk) { return 1 - std::clamp((walk - 2.45) / 0.55, 0., 1.); }
// back on its rails, then round to the door
static Transform seat_at(double out) {
    auto s = [](double t) {
        t = std::clamp(t, 0., 1.);
        return t * t * (3 - 2 * t);
    };
    return at(pivot("seat") - Vector{48 * s(out / 0.65), 0, 0}, {0, TURNED * s((out - 0.4) / 0.6), 0});
}
// out of its frame, then along the rail
static Vector door_at(const Crane& c) {
    auto s = [](double t) {
        t = std::clamp(t, 0., 1.);
        return t * t * (3 - 2 * t);
    };
    return {92 * s((c.door - 0.12) / 0.88), 9 * s(c.door / 0.2), 0};
}
static void show(Crane& c, double dt) {
    Rig& r = c.rig;
    if (!r) return;
    Vector p = c.hook + c.lag;
    Vector u = axis(c);
    double yaw = c.pose.yaw;
    // the carriage runs ahead of the load, the sections slide out as needed
    Vector b = turn(p - u, -yaw), l = turn(c.lead, -yaw);
    double out = c.pose.r + l.x, ext = std::max(108.0, out - 1120);
    place(r.frame, {u.x, u.y, c.rail}, {});
    place(r.upper, u, {0, yaw, 0});
    place(r.hook, p, {0, c.yaw + c.lag_yaw, 0});
    auto& P = r.part;
    for (int i = 0; i < 16; ++i) {
        double s = i & 1 ? 1 : -1, o = i & 2 ? 1 : -1;
        r.wheels[i].put(at({s * 391.7 + o * 25, (i & 4 ? 130 : -130) + (i & 8 ? 18. : -18.), 15},
            {0, o > 0 ? 0. : 180., -c.pose.t / 9 * o * 180 / PI}));
    }
    P["arm2"].put(Transform(Vector{ext / 2, 0, 0}));
    P["arm3"].put(Transform(Vector{ext, 0, 0}));
    P["carriage"].put(Transform(Vector{out, 0, FLANGE}));
    P["block"].put(Transform(b));
    for (int i = 0; i < 8; ++i) {
        double x = i & 1 ? 36 : -36, y = i & 2 ? 30 : -30;
        r.sheaves[i].put(at({x, y, i < 4 ? -46. : 78.}, {p.z / 11.5 * 180 / PI, 0, 0}));
        r.ropes[i].put(between(
            {out + x + (i < 4 ? 9.4 : -9.4), y, FLANGE - 46}, {b.x + x + (i < 4 ? 9.4 : -9.4), b.y + y, b.z + 78}));
    }
    double g = c.grip * c.grip * (3 - 2 * c.grip);
    for (int i = 0; i < 4; ++i) {
        double s = i & 1 ? 1 : -1;
        r.pins[i].put(at({s * (41 + g * 59), i & 2 ? 145.3 : -145.3, 9}, {0, s > 0 ? 0. : 180., 0}));
    }
    // the cab: everything that moves in it
    auto ease = [&](double& v, double to, double rate) {
        double d = to - v, s = rate * dt;
        v = std::abs(d) <= s ? to : v + (d > 0 ? s : -s);
    };
    auto smooth = [](double t) { return t * t * (3 - 2 * t); };
    ease(c.door, c.door_open, 1.6);
    ease(c.locker, c.locker_open, 2.2);
    ease(c.grip, locking(c) && length(c.lag) < 1 && std::abs(c.lag_yaw) < 0.4, 1.8);
    for (auto& [k, v] : c.press) ease(v, 0, 5);
    c.wipe = c.live && (c.wiper || c.wipe > 0.02) ? std::fmod(c.wipe + dt * 0.45, 1.0) : 0;
    if (active == &c && c.beacon && c.live) c.spin = std::fmod(c.spin + dt * 220, 360);
    P["seat"].put(seat_at(&c == active ? seat_out(walk) : 1));
    P["door"].put(Transform(pivot("door") + door_at(c)));
    double turn_handle = std::max(c.press["door"], c.door > 0 && c.door < 0.25 ? 1 - c.door * 4 : 0.);
    P["handle"].put(at(pivot("handle") - pivot("door"), {-35 * turn_handle, 0, 0}));
    P["locker"].put(at(pivot("locker"), {0, -82 * smooth(c.locker), 0}));
    P["stick_l"].put(at(pivot("stick_l"), {-17 * c.lever[0], 0, 17 * c.lever[1]}));
    P["stick_r"].put(at(pivot("stick_r"), {-17 * c.lever[2], 0, 17 * c.lever[3]}));
    for (auto n : {"btn_grab", "btn_park", "btn_horn", "btn_speed", "btn_stop"}) {
        bool in = (c.fast && !strcmp(n, "btn_speed")) || (c.stop && !strcmp(n, "btn_stop"));
        P[n].put(Transform(pivot(n) - Vector{0, 0, 1.7 * std::max(in ? 0.75 : 0.0, c.press[n])}));
    }
    for (auto [n, on] : {std::pair{"sw_cab", c.cab_light}, {"sw_work", c.lamp}, {"sw_beacon", c.beacon}})
        P[n].put(at(pivot(n), {on ? 14. : -14., 0, 0}));
    P["wiper"].put(about(pivot("wiper"), {1, 0, -29.6 / 210}, -58 * std::cos(c.wipe * 2 * PI)));
    P["beacon"].put(at(pivot("beacon"), {0, c.spin, 0}));
    double power = keel::config_num("options.light", 3);
    bool on = c.live && c.lamp && power > 0, inside = c.live && c.cab_light;
    r.lamp.set(on ? 12.f : 0.05f);
    r.cab_light.set(inside ? 6.f : 0.05f);
    r.beacon.set(active == &c && c.beacon && c.live ? 14.f : 0.1f);
    if (int lit = on + 2 * inside; lit != r.lit) {
        r.lit = lit;
        r.work.call("SetIntensity", on ? (float)power : 0.f);
        r.inside.call("SetIntensity", inside ? 2.5f : 0.f);
    }
}
static Vector folded_at(const Crane& c) { return {c.x, c.reach.t_max, c.rail - TABLE}; }
static bool folded(const Crane& c) {
    return std::abs(c.pose.t - c.reach.t_max) < 3 && std::abs(around(c.pose.yaw - 90)) < 0.6;
}
// in cab coordinates of the folded crane
static Vector feet_in(const Crane& c, const Object& p) {
    return turn(where(p) - folded_at(c), -90) - Vector{0, 0, 100};
}
static bool on_landing(const Crane& c, Vector q) {
    return c.rig && c.rig.way.down && q.x > 90 && q.x < 545 && q.y > 95 && q.y < 200 && std::abs(q.z - Way::LOW) < 60;
}
static void put_player(const Crane& c, const Object& p, Vector feet) {
    place(p, folded_at(c) + turn(feet + Vector{0, 0, 103}, 90), facing(p));
}
// where one stands after leaving the cab, folded or not, and where the body waits meanwhile: on something that is
// there without this mod
static const Vector LANDING{150, 150, Way::LOW}, PLATFORM{345, Way::MID, Way::DECK}, WALKWAY{60, 400, 252};
static bool going_out, folding_first; // on the way from the seat to the landing; the crane folds before that
// lets the ladder down when the crane is folded and nobody drives it, and helps with stepping off at its top
static void way(Crane& c, double dt) {
    // the door closes before the landing passes it
    Way& w = c.rig.way;
    if (!w.actor) return;
    bool in = &c == active && phase == DRIVE, up = !folded(c) || (in && (w.lift > 0 || c.door == 0));
    double to = up ? 1 : 0, s = dt / 1.6;
    w.lift = std::abs(to - w.lift) <= s ? to : w.lift + (to > w.lift ? s : -s);
    w.set_down(!up && w.lift == 0);
    auto p = keel::player_pawn();
    bool on = false;
    if (p && w.down && &c != active && p.is_a("VoyageCharacter")) {
        Vector q = feet_in(c, p);
        if (q.x > 320 && q.x < 530 && std::abs(q.y - Way::MID) < 60 && q.z > Way::LOW - 50 && q.z < Way::DECK + 260)
            on = p.call<bool>("IsUsingLadder");
        if (on) {
            w.from_below |= q.z < Way::DECK - 40;
            if (w.from_below && q.z > Way::DECK + 2) {
                p.call("ExitLadderIfUsing");
                on = false;
            }
        } else
            w.from_below = false;
        if (w.climbing && !on && q.z > Way::DECK - 70) w.step = 1, w.from = q;
        if (w.step > 0) {
            w.step = std::max(0., w.step - dt / 0.3);
            double k = 1 - w.step * w.step * (3 - 2 * w.step);
            put_player(c, p, w.from + (PLATFORM - w.from) * k);
        }
    } else
        w.step = 0;
    w.climbing = on;
    w.set_open(on || w.step > 0);
    w.show();
}
static void build(Crane& c) {
    c.monitor = keel::config_bool("options.monitor", true);
    c.rig.build(c.hook, folded_at(c), c.monitor);
    c.rig.power(c.live);
    c.rig.way.lift = folded(c) ? 0 : 1;
    show(c, 0);
    way(c, 0);
}

// ---------------------------------------------------------------- moving
static bool locking(const Crane& c) { return load.by == &c && load.box; }
static Vector load_origin(const Crane& c) { return c.hook - turn(load.size.seat, load.rot.yaw); }
static void put_load(Vector o, Rotator r) {
    place(load.box, o, r);
    for (auto& l : load.inside)
        if (l.actor) place(l.actor, o + turn(l.at, r.yaw), {l.rot.pitch, l.rot.yaw + r.yaw, l.rot.roll});
}
static void carry(Crane& c) {
    if (!load.box) return;
    load.rot.yaw = c.yaw + load.flip;
    load.back = false;
    put_load(load_origin(c), load.rot);
}
// soft: things the crane pushes through, found as it meets them; past: things it is getting out of; ignored: all that
// the sweep leaves out
static std::vector<Object> soft, past, ignored;
// what sweeps hit, by path; the part that stopped the last one
static std::map<std::string, Object> met;
static Object bumped;
static void ignore_load() {
    std::erase_if(soft, [](auto& o) { return !o; });
    auto v = soft;
    for (auto& o : past)
        if (o) v.push_back(o);
    if (load.box) {
        v.push_back(load.box);
        Invoke k(load.box, "GetAllChildActors");
        k.set("bIncludeDescendants", true).run();
        for (auto& o : k.get<std::vector<Object>>("ChildActors")) v.push_back(o);
        for (auto& l : load.inside)
            if (l.actor) v.push_back(l.actor);
    }
    ignored = v;
    drop_sweep();
    sweep = new Invoke(keel::statics("KismetSystemLibrary"), "BoxTraceSingleByProfile");
    sweep->set("WorldContextObject", keel::world())
        .set("ProfileName", "BlockAllDynamic")
        .set("ActorsToIgnore", v)
        .set("bIgnoreSelf", true);
}
// would the spreader, or what hangs from it, run into something?
static bool blocked(const Crane& c, Vector by, double yaw, bool turning = false) {
    // the engine must not be handed something that is gone
    if (!sweep || std::any_of(ignored.begin(), ignored.end(), [](auto& o) { return !o; })) ignore_load();
    Vector h = load.by == &c ? load.size.half : Vector{192, 152, 45};
    Vector m = c.hook + (load.by == &c ? turn(load.size.mid - load.size.seat, yaw + load.flip) : Vector{0, 0, h.z});
    // touching a wall must not stop it going down, nor the ground stop it going sideways
    Vector gap = turning ? Vector{4, 4, 4} : by.z ? Vector{10, 10, 4} : Vector{4, 4, 10};
    for (int tries = 0; tries < 20; ++tries) {
        if (!sweep->set("Start", m)
                .set("End", m + by)
                .set("HalfSize", h - gap)
                .set("orientation", Rotator{0, yaw, 0})
                .run()
                .get<bool>())
            return false;
        auto hit = sweep->get<std::string>("OutHit");
        auto a = hit.find(",Component=\""), b = hit.find('\'', a), e = hit.find('\'', b + 1);
        bumped = {};
        if (a == hit.npos || b == hit.npos || e == hit.npos) return true;
        auto& what = met[hit.substr(b + 1, e - b - 1)];
        if (!what) what = keel::find(hit.substr(b + 1, e - b - 1).c_str());
        auto actor = what ? what.outer() : Object{};
        bumped = what;
        if (!actor) return true;
        auto cls = actor.cls().name(), part = what.name();
        bool yields = false, small = false;
        std::istringstream names(keel::config("options.push_through", "EggSack Swarm Lever"));
        for (std::string n; names >> n;) {
            yields |= cls.find(n) != cls.npos;
            small |= part.find(n) != part.npos;
        }
        // e.g. a door lever sticking out: stops hands and players, not cranes
        if (small && !yields) {
            what.call("SetCollisionResponseToChannel", "ECC_WorldDynamic", "ECR_Ignore");
            continue;
        }
        if (!yields) return true;
        soft.push_back(actor);
        ignore_load();
    }
    return true;
}
// after blocked(): how much what it hit pushes upwards, 1 = a floor, 0 = a wall, -1 = a ceiling
static double push() {
    auto hit = sweep->get<std::string>("OutHit");
    auto n = hit.find(",Normal=("), z = hit.find(",Z=", n);
    return n == hit.npos || z == hit.npos ? 0 : atof(hit.c_str() + z + 3);
}
static bool shaky() { // after blocked(): is it something that may drive or roll away?
    if (!bumped) return false;
    auto o = bumped.outer();
    return (o && o.is_a("Pawn")) ||
           (bumped.is_a("PrimitiveComponent") && bumped.call<bool>("IsSimulatingPhysics", "None"));
}
static std::string obstacle() { // after blocked()
    auto o = bumped ? bumped.outer() : Object{};
    if (!o || o.cls().name().find("Container_Large") == std::string::npos) return "Something is in the way";
    auto m = bumped.is_a("StaticMeshComponent") ? bumped.get<Object>("StaticMesh") : Object{};
    return m && m.name().find("Door") != std::string::npos ? "The open door of another container is in the way"
                                                           : "Another container is in the way";
}
// would the arms, or what hangs from them, touch another crane's?
static bool meets(const Crane& c, Vector to, const Pose& p) {
    auto tip = [](const Crane& k, const Pose& q) {
        double r = std::max(1330.0, q.r + 110);
        return Flat{k.x + r * std::cos(q.yaw * PI / 180), q.t + r * std::sin(q.yaw * PI / 180)};
    };
    for (auto& k : cranes) {
        if (&k == &c || std::abs(k.x - c.x) > 7000 || !k.rig) continue;
        Flat a{c.x, p.t}, b{k.x, k.pose.t};
        double now = gap({c.x, c.pose.t}, tip(c, c.pose), b, tip(k, k.pose)),
               then = gap(a, tip(c, p), b, tip(k, k.pose));
        if (then < 150 && then < now + 1e-6) return true;
        double was = std::hypot(c.hook.x - k.hook.x, c.hook.y - k.hook.y),
               is = std::hypot(to.x - k.hook.x, to.y - k.hook.y);
        if (is < 640 && is < was - 1e-6) return true;
    }
    return false;
}
static bool shift(Crane& c, Vector s) { // one straight step of the hook, if the arm reaches and nothing is in the way
    double u = c.hook.x + s.x - c.x, v = c.hook.y + s.y;
    Pose p = c.pose;
    if ((s.x || s.y) && !fit(c.reach, u, v, p)) return false;
    Vector n{s.x || s.y ? c.x + u : c.hook.x, s.x || s.y ? v : c.hook.y, std::min(c.hook.z + s.z, c.rail - TOP)},
        d = n - c.hook;
    if (length(d) < 1e-4 || ((s.x || s.y) && meets(c, n, p)) || blocked(c, d, c.yaw)) return false;
    c.hook = n;
    c.pose = p;
    return true;
}
static bool move(Crane& c, Vector d, double dyaw, double dt = 1) {
    // some containers are placed slightly inside others: those may only go up at first, or down when it is above
    static const Vector nudge{0, 0, 0.5};
    bool stuck = blocked(c, nudge, c.yaw), hit = false;
    double way = stuck && push() < -0.5 ? -1 : 1;
    if (dyaw) {
        if (!blocked(c, nudge, c.yaw + dyaw, true))
            c.yaw = around(c.yaw + dyaw);
        else
            hit = true;
    }
    // the arm turns and the trolley rolls only so fast
    if (double u = c.hook.x + d.x - c.x, v = c.hook.y + d.y; d.x || d.y)
        if (Pose p; fit(c.reach, u, v, p)) {
            double k = c.fast ? 1.5 : 1, f = pace(c.reach, c.pose, c.hook.x - c.x, c.hook.y, d.x, d.y,
                                             keel::config_num("speed.slew", 32) * k * dt, 900 * k * dt);
            d.x *= f;
            d.y *= f;
        }
    // away from those, but not into anything else
    for (int i = 0;
        stuck && i < 4 && bumped && (i == 0 || (blocked(c, nudge, c.yaw) && (push() < -0.5 ? -1 : 1) == way)); ++i)
        if (auto o = bumped.outer()) {
            past.push_back(o);
            ignore_load();
        }
    auto go = [&](Vector s, int tries) {
        if (length(s) < 1e-6) return true;
        for (int i = 0; i < tries; ++i, s = s * 0.5)
            if (!(stuck && s.z * way <= 0) && shift(c, s)) return i == 0;
        return false;
    };
    if (!go({0, 0, d.z}, 5)) hit = true;
    if (!go({d.x, d.y, 0}, 2)) {
        hit = true;
        go({d.x, 0, 0}, 4);
        go({0, d.y, 0}, 4);
    }
    if (past.size()) {
        past.clear();
        ignore_load();
    }
    return !hit;
}
static bool standing(const Crane& c) {
    // not counting what presses from above
    bool yes = false;
    for (int i = 0; i < 4 && blocked(c, {0, 0, -40}, c.yaw); ++i) {
        double p = push();
        yes = p > 0.6;
        if (p > -0.5 || !bumped || !bumped.outer()) break;
        past.push_back(bumped.outer());
        ignore_load();
    }
    if (past.size()) {
        past.clear();
        ignore_load();
    }
    return yes;
}

// containers around, to help lining up
struct Seen {
    Object o;
    Vector at;
    double yaw;
    Box size;
    bool known = false;
};
static std::vector<Seen> seen;
static void look_around(const Crane& c) {
    seen.clear();
    for (auto& o : containers())
        if (!(o == load.box)) {
            Vector p = where(o);
            if (std::hypot(p.x - c.x, p.y - c.pose.t) < 5000) seen.push_back({o, p, facing(o).yaw, {}});
        }
}
static Seen* below(const Crane& c) { // the highest container under the hook
    double low = c.hook.z - (load.box ? 2 * load.size.half.z : 0) + 40, best = -1e9;
    Seen* r = nullptr;
    for (auto& s : seen) {
        if (std::abs(s.at.x - c.hook.x) > 420 || std::abs(s.at.y - c.hook.y) > 420 || !s.o) continue;
        if (!s.known) {
            s.size = measure(s.o);
            s.known = true;
        }
        Vector d = turn(c.hook - s.at, -s.yaw) - s.size.mid;
        double top = s.at.z + s.size.mid.z + s.size.half.z;
        if (std::abs(d.x) < s.size.half.x && std::abs(d.y) < s.size.half.y && top < low && top > best)
            best = top, r = &s;
    }
    return r;
}

// whatever is loose inside or on the roof comes along
static std::vector<Loose> contents(const Object& box, const Box& size, Vector p0, Rotator r) {
    std::vector<Loose> inside;
    auto me = keel::player_pawn();
    Invoke q(keel::statics("KismetSystemLibrary"), "BoxOverlapActorsWithOrientation");
    q.set("WorldContextObject", keel::world())
        .set("BoxPos", p0 + turn(size.mid + Vector{0, 0, 100}, r.yaw))
        .set("BoxExtent", size.half + Vector{0, 0, 95})
        .set("orientation", Rotator{0, r.yaw, 0})
        .set("ObjectTypes",
            "(ObjectTypeQuery1,ObjectTypeQuery2,ObjectTypeQuery3,ObjectTypeQuery4,ObjectTypeQuery5,ObjectTypeQuery6)")
        .set("ActorClassFilter", keel::class_of("Actor"))
        .set("ActorsToIgnore", std::vector<Object>{box})
        .run();
    for (auto& a : q.get<std::vector<Object>>("OutActors")) {
        if (!a || a == me || a.cls().name().starts_with("BP_Inventory_Container_Large") ||
            a.call<Object>("GetAttachParentActor") || a.call<Object>("GetParentActor"))
            continue;
        bool ours = false;
        for (auto& k : cranes) ours |= a == k.rig.frame || a == k.rig.upper || a == k.rig.hook;
        if (ours) continue;
        auto root = a.get<Object>("RootComponent");
        if (!root || root.get<std::string>("Mobility") != "Movable") continue;
        Vector p = turn(where(a) - p0, -r.yaw), d = p - size.mid;
        if (std::abs(d.x) > size.half.x || std::abs(d.y) > size.half.y || d.z < -size.half.z - 20) continue;
        Rotator ar = facing(a);
        bool phys = root.is_a("PrimitiveComponent") && root.call<bool>("IsSimulatingPhysics", "None");
        if (phys) root.call("SetSimulatePhysics", false);
        inside.push_back({a, p, {ar.pitch, ar.yaw - r.yaw, ar.roll}, phys});
    }
    return inside;
}
static bool grab_there; // once the hook has moved over the middle of the container
static bool grab(Crane& c) {
    if (!c.live) {
        say(NO_POWER);
        return false;
    }
    if (load.box) return false;
    Object best;
    Box size{};
    double near_ = 1e9;
    auto all = containers();
    for (auto& o : all) {
        Vector p = where(o);
        if (std::hypot(p.x - c.hook.x, p.y - c.hook.y) > 700 || p.z > c.hook.z || p.z < c.hook.z - 700) continue;
        Box b = measure(o);
        Vector d = turn(c.hook - p, -facing(o).yaw) - b.mid;
        double gap_ = d.z - b.half.z;
        if (std::abs(d.x) < b.half.x && std::abs(d.y) < b.half.y && gap_ > -150 && gap_ < 150 && length(d) < near_)
            near_ = length(d), best = o, size = b;
    }
    if (!best) {
        say("Lower the hook onto a container first");
        return false;
    }
    Vector p0 = where(best);
    Rotator r = facing(best);
    double top = p0.z + size.seat.z;
    for (auto& o : all) {
        if (o == best) continue;
        Vector p = where(o);
        if (p.z < top - 60 || p.z > top + 60) continue;
        Vector d = turn(p - p0, -r.yaw) - size.mid;
        if (std::abs(d.x) < size.half.x + 150 && std::abs(d.y) < size.half.y + 100) {
            say("Another container stands on this one. Lift the top one first");
            return false;
        }
    }
    Vector h = p0 + turn(size.seat, r.yaw);
    double u = h.x - c.x, v = h.y;
    Pose pose;
    if (!fit(c.reach, u, v, pose) || std::hypot(u - h.x + c.x, v - h.y) > 1) {
        say("The arm does not reach the middle of this container");
        return false;
    }
    if (std::hypot(c.hook.x - h.x, c.hook.y - h.y) > 30) {
        double z = std::max(c.hook.z, h.z + 30);
        goals = {{{c.hook.x, c.hook.y, z}, c.yaw}, {{h.x, h.y, z}, c.yaw}};
        grab_there = true;
        say("Lining up");
        return false;
    }
    ::make_movable(best);
    auto inside = contents(best, size, p0, r);
    double shown = c.yaw + c.lag_yaw, flip = std::abs(around(shown - r.yaw)) > 90 ? 180 : 0;
    c.lag = c.hook + c.lag - h;
    c.hook = h;
    c.pose = pose;
    c.yaw = around(r.yaw + flip);
    c.lag_yaw = around(shown - c.yaw);
    speed = {};
    spin = 0;
    goals.clear();
    load = {};
    load.box = best;
    load.by = &c;
    load.size = size;
    load.rot = r;
    load.flip = flip;
    load.inside = std::move(inside);
    load.from = p0;
    load.from_rot = r;
    ignore_load();
    c.hold = 0.6;
    sound(SYSTEMS "Sys_Containers/CUE_Container_Shipping_Close", h);
    look_around(c);
    say(load.inside.empty() ? "Container locked on"
                            : "Container locked on, with " + std::to_string(load.inside.size()) + " loose object(s)");
    return true;
}
static void let_go() {
    for (auto& l : load.inside)
        if (l.actor && l.physics) l.actor.get<Object>("RootComponent").call("SetSimulatePhysics", true);
    load = {};
    goals.clear();
    ignore_load();
}
static void settle(Crane& c) { // the last bit down, so that nothing is left floating
    Vector h = c.hook;
    for (int i = 0; i < 40 && c.hook.z > h.z - 45; ++i) {
        double z = c.hook.z;
        move(c, {0, 0, -4}, 0);
        if (c.hook.z > z - 0.1) break;
    }
    c.lag.z += h.z - c.hook.z;
    carry(c);
}
static bool release(Crane& c, bool force = false) {
    if (!load.box) {
        let_go();
        return true;
    }
    if (load.back) carry(c); // a save has just put it back
    if (!force && keel::config_bool("options.safe_release", true)) {
        if (!standing(c)) {
            say("Lower it onto something first");
            return false;
        }
        if (shaky()) {
            say("What is below could move away. Put it on something solid");
            return false;
        }
        settle(c);
    }
    let_go();
    c.hold = 0.6;
    sound(SYSTEMS "Sys_Containers/CUE_Container_Shipping_Open", c.hook);
    look_around(c);
    say("Released");
    return true;
}
// straight down until it stands on something; if nothing is there, back to where it came from
static void set_down() {
    if (!load.box) return;
    Crane& c = *load.by;
    ignore_load();
    Vector top = c.hook;
    for (int i = 0; i < 400 && !standing(c); ++i) move(c, {0, 0, -30}, 0);
    if (standing(c)) {
        settle(c);
        c.lag = {};
        c.lag_yaw = 0;
    } else {
        c.hook = top;
        put_load(load.from, load.from_rot);
    }
    release(c, true);
    c.hold = 0;
}
static bool folding; // the goals are those of folding, which also works without current
static void park(Crane& c) {
    if (c.stop) {
        say("Release the emergency stop first");
        return;
    }
    if (load.box) {
        say("Put the container down first");
        return;
    }
    double top = c.rail - TOP;
    Vector home{c.x, c.reach.t_max + 1300, top};
    goals.clear();
    goals.push_back({{c.hook.x, c.hook.y, top}, c.yaw});
    if (c.reach.leg_x > 0 && c.hook.y < c.reach.leg_y) goals.push_back({{c.hook.x, c.reach.leg_y + 500, top}, c.yaw});
    goals.push_back({home, 0});
    folding = true;
    say(c.live ? "Folding the crane" : "Folding the crane on the emergency drive");
}

// ---------------------------------------------------------------- operating
static bool down(const char* key, const char* fallback) {
    return player.call<bool>("IsInputKeyDown", keel::config((std::string("keys.") + key).c_str(), fallback));
}
static bool pressed(const char* key, const char* fallback) {
    return player.call<bool>("WasInputKeyJustPressed", keel::config((std::string("keys.") + key).c_str(), fallback));
}
static double since = 1; // since the last look for cranes nearby
// ours take their place meanwhile
static void weapon_hints(bool on) {
    if (auto h = keel::find_first("BP_VoyageIngameHud_C"))
        for (auto n : {"EquipmentActionRoot", "CentralActionRoot"})
            if (auto o = h.get<Object>(n)) o.call("SetRenderOpacity", on ? 1.f : 0.f);
}
static Object horn;
static void quiet_horn() {
    if (horn) horn.call("FadeOut", 0.15f, 0.f, "Linear");
    horn = {};
}
static bool home(Crane&);
// one gets in at the folded crane only, so it is never left any other way
static void home_again(Crane& c) {
    if (load.by == &c) set_down();
    if (folded(c)) return;
    home(c);
    c.yaw = 0;
}
static Object old_cam; // the camera of the last ride while the picture still blends
// walked: out through the door, so the body is where it should be
static void leave(bool at_once = false, bool walked = false) {
    if (!active) return;
    Crane& c = *active;
    active = nullptr;
    auto body = keel::player_pawn();
    if (c.rig) c.rig.way.pass(false);
    if (!at_once) home_again(c);
    driver.end();
    if (body && body == pawn && c.climbed && c.rig && !walked) {
        if (at_once)
            put_player(c, body, WALKWAY);
        else {
            c.rig.way.lift = 0;
            way(c, 0);
            if (player) player.call("SetControlRotation", Rotator{-8, c.pose.yaw + 90, 0});
            put_player(c, body, LANDING);
        }
    }
    c.climbed = going_out = folding_first = false;
    phase = DRIVE;
    walk = 3;
    c.busy = 2;
    c.touch = 0;
    quiet_horn();
    c.rig.quiet();
    weapon_hints(true);
    for (auto& l : c.lever) l = 0;
    goals.clear();
    speed = {};
    spin = 0;
    aim.clear();
    if (pawn && player) pawn.call("EnableInput", player);
    // the pawn may be a new one
    if (player) {
        player.call("SetIgnoreMoveInput", false);
        player.call("SetIgnoreLookInput", false);
        if (auto now = keel::player_pawn())
            Invoke(player, "SetViewTargetWithBlend")
                .set("NewViewTarget", now)
                .set("BlendTime", at_once || walked ? 0. : 0.4)
                .run();
    }
    if (old_cam) old_cam.call("K2_DestroyActor");
    old_cam = {};
    if (cam) {
        auto o = cam;
        if (at_once)
            o.call("K2_DestroyActor");
        else
            old_cam = o, keel::after(1, [o] {
                if (o && !(active && cam == o)) o.call("K2_DestroyActor");
            });
    }
    cam = {};
}
// the eyes at the controls; the feet in front of the seat and before the door
static const Vector EYE{205, 0, -231}, STAND{122, 62, Way::INSIDE}, OUTSIDE_DOOR{150, 122, Way::LOW};
// the middle of the body from the foot of the seat; the hand from the foot of a stick
static const Vector SEATED{14, 0, 65}, GRIP{-13.5, 1.5, 28};
// speed of the head; how far the eyes still are from their place
static double look_vy, look_vp;
static Vector eye_off;
// goes round the head when looking back, or it would look at the own helmet
static Vector eye() {
    return EYE + eye_off + turn(Vector{24, 0, 0}, look_yaw - std::clamp(look_yaw, -40., 40.)) - Vector{24, 0, 0};
}
static void set_view(View);
static void move_door(Crane&, bool);
static void camera(Crane&, double);
static double hook_pitch(const Crane&);
// gently in and out, as a head does
static void turn_head(const Crane& c, double yaw, double pitch, double dt, double w = 5) {
    auto to = [&](double& x, double& v, double goal) {
        for (double left = std::min(dt, 0.1); left > 0; left -= 0.01) {
            double h = std::min(left, 0.01);
            v += (w * w * (goal - x) - 2 * w * v) * h;
            x += v * h;
        }
    };
    to(look_yaw, look_vy, yaw);
    to(look_pitch, look_vp, pitch);
    player.call("SetControlRotation", Rotator{look_pitch, c.pose.yaw + look_yaw, 0});
}
// in the cab, between standing in front of the seat and sitting at the controls
static double body_yaw(double walk) {
    return driver.from_yaw +
           around(TURNED * Body::soft((seat_out(walk) - 0.4) / 0.6) - driver.from_yaw) * Body::soft((walk - 2) / 0.45);
}
static void sit(Crane& c) { // the body on that way, and the hands between the legs and the sticks
    Transform t = seat_at(seat_out(walk));
    double yaw = body_yaw(walk), turned = TURNED * Body::soft((seat_out(walk) - 0.4) / 0.6),
           k = Body::soft((walk - 2) / 0.45), on = Body::soft((walk - 2.6) / 0.4);
    Vector in = t.pos + turn(SEATED, turned), body = driver.from + (in - driver.from) * k;
    if (driver.sits) driver.put(in_cab(c, body), c.pose.yaw + yaw);
    Transform hand[2];
    for (int i = 0; i < 2; ++i) {
        double s = i ? 1 : -1, m = c.touch > 0 && (c.touch_at.y > 0) == (i == 1)
                                       ? Body::soft(std::min(c.touch, 0.5 - c.touch) / 0.16)
                                       : 0;
        Rotator tilt{-17 * c.lever[i * 2], 0, 17 * c.lever[i * 2 + 1]};
        Vector lap = body + turn(Vector{32, s * 15, 12}, yaw),
               stick = pivot(i ? "stick_r" : "stick_l") + turn(Vector{GRIP.x, s * GRIP.y, GRIP.z}, tilt),
               p = lap + (stick - lap) * on;
        p = p + (c.touch_at + Vector{-15, 0, 6} - p) * m;
        hand[i] = at(in_cab(c, p), Rotator{0, c.pose.yaw + yaw + (i ? 180 : 0), i ? 0. : 180.});
    }
    driver.hands(hand[0], hand[1]);
}
// on the seat the look goes ahead of the body, but the game would turn the body along when it is more than 45 degrees
// ahead
static void face(const Crane& c, double pitch, double dt) {
    double to = body_yaw(std::clamp(walk + (phase == SIT_DOWN ? 0.1 : -0.1), 2., 3.)), now = body_yaw(walk);
    turn_head(c, look_yaw + around(to - look_yaw), pitch, dt, 11);
    look_yaw = now + std::clamp(around(look_yaw - now), -40., 40.);
}
static void get_out(Crane& c) { // fold, then out through the door
    if (going_out || phase != DRIVE) return;
    if (!c.climbed) {
        leave();
        return;
    }
    if (load.by == &c && load.box) {
        say("Put the container down first");
        return;
    }
    if (!folded(c)) {
        park(c);
        folding_first = goals.size() > 0;
        return;
    }
    if (view != CAB) set_view(CAB);
    folding_first = false;
    going_out = true;
    phase = STAND_UP;
    phase_for = 0;
    step_to = 0;
    goals.clear();
    speed = {};
    spin = 0;
    aim.clear();
    look_vy = look_vp = 0;
    move_door(c, true);
    driver.from = STAND + Vector{0, 0, 102};
    driver.from_yaw = 90;
    look_yaw = std::clamp(look_yaw, -40., 40.);
    player.call("SetControlRotation", Rotator{look_pitch, c.pose.yaw + look_yaw, 0});
    Invoke(player, "SetViewTargetWithBlend").set("NewViewTarget", pawn).set("BlendTime", 0.35).run();
}
static void take_seat(Crane& c) { // at the controls: from here the camera is ours, starting where the eyes are
    phase = DRIVE;
    walk = 3;
    move_door(c, false);
    Invoke v(player, "GetPlayerViewPoint");
    v.run();
    eye_off = c.climbed ? turn(v.get<Vector>("Location") - axis(c), -c.pose.yaw) - EYE : Vector{};
    blend = 0;
    camera(c, 0);
    Invoke(player, "SetViewTargetWithBlend").set("NewViewTarget", cam).set("BlendTime", c.climbed ? 0. : 0.5).run();
    if (keel::config("camera.view", "cab") == "outside") set_view(OUTSIDE);
}
static bool on_the_way(Crane& c, double dt) { // in or out. True when it has left
    phase_for += dt;
    auto go = [&](Vector to) {
        Vector d = to - feet_in(c, pawn);
        d.z = 0;
        if (phase_for > 2.5) {
            put_player(c, pawn, to);
            d = {};
        }
        if (!driver.walk(turn(d, 90), length(d))) return false;
        phase_for = 0;
        return true;
    };
    if (phase == WALK_IN) {
        walk = 1;
        turn_head(c, -90, -14, dt);
        if (c.door < 0.8) {
            phase_for = 0;
            return false;
        }
        if (go(step_to ? STAND : OUTSIDE_DOOR) && ++step_to == 2) {
            phase = SIT_DOWN;
            walk = 2;
            c.rig.way.pass(true, true);
            driver.sit(turn(where(pawn) - axis(c), -c.pose.yaw), around(facing(pawn).yaw - c.pose.yaw));
            sit(c); /* at once: until it is told, the pose reaches for the origin of the world */
        }
    } else if (phase == SIT_DOWN) {
        walk = std::min(3., walk + dt / 2.3);
        face(c, -14 + (std::max(-40.0, hook_pitch(c)) + 14) * Body::soft((walk - 2.6) / 0.4), dt);
        sit(c);
        if (walk == 3 && phase_for > 2.5) take_seat(c);
    } else if (phase == STAND_UP) {
        if (walk > 2.5 || c.rig.way.down) walk = std::max(2., walk - dt / 2);
        face(c, -12, dt);
        sit(c);
        if (walk == 2 && c.door > 0.8) {
            c.rig.way.pass(true);
            driver.rise();
            phase = WALK_OUT;
            phase_for = 0;
        }
    } else if (phase == WALK_OUT) {
        walk = 1;
        turn_head(c, 90, -8, dt);
        if (go(step_to ? LANDING : OUTSIDE_DOOR) && ++step_to == 2) {
            leave(false, true);
            return true;
        }
    }
    return false;
}

static double own_fov = 90, eye_fov = 90;
static double hook_pitch(const Crane& c) {
    Vector d = turn(c.hook + Vector{0, 0, 40} - in_cab(c, EYE), -c.pose.yaw);
    return std::atan2(d.z, std::hypot(d.x, d.y)) * 180 / PI;
}
static void set_view(View v) {
    view = v;
    blend = 1;
    if (v == CAB) {
        look_yaw = 0;
        look_pitch = std::max(-70.0, hook_pitch(*active));
    }
}
static void enter(Crane& c) {
    leave();
    player = keel::player_controller();
    pawn = keel::player_pawn();
    if (!player || !pawn) return;
    if (!c.rig) build(c);
    Invoke v(player, "GetPlayerViewPoint");
    v.run();
    Rotator to = v.get<Rotator>("Rotation");
    own_fov = player.get<Object>("PlayerCameraManager").call<float>("GetFOVAngle");
    eye_fov = own_fov;
    c.climbed = on_landing(c, feet_in(c, pawn));
    going_out = folding_first = false;
    weapon_hints(false);
    active = &c;
    if (load.by != &c) set_down();
    if (load.box) { // it may have been unpacked or filled meanwhile
        auto was = std::move(load.inside);
        load.inside = contents(load.box, load.size, where(load.box), facing(load.box));
        for (auto& o : was)
            if (o.actor && o.physics) {
                bool still = false;
                for (auto& l : load.inside)
                    if (l.actor == o.actor) still = l.physics = true;
                if (!still) o.actor.get<Object>("RootComponent").call("SetSimulatePhysics", true);
            }
    }
    ignore_load();
    look_around(c);
    cam_dist = keel::config_num("camera.distance", 1800);
    cam_yaw = facing(player).yaw;
    cam_near = 1;
    set_view(CAB);
    look_yaw = c.climbed ? around(to.yaw - 90) : 0;
    look_pitch = c.climbed ? to.pitch : std::max(-40.0, hook_pitch(c));
    look_vy = look_vp = 0;
    blend = 0;
    eye_off = {};
    cam_at = in_cab(c, EYE);
    cam = keel::spawn(keel::class_of("CameraActor"), Transform(cam_at));
    place(cam, cam_at, {look_pitch, c.pose.yaw + look_yaw, 0});
    auto lens = cam.get<Object>("CameraComponent");
    lens.set("bConstrainAspectRatio", false);
    lens.call("SetFieldOfView", (float)own_fov);
    player.call("SetIgnoreMoveInput", true);
    player.call("SetIgnoreLookInput", true);
    pawn.call("DisableInput", player);
    say("");
    if (c.climbed) {
        driver.begin(pawn);
        phase = WALK_IN;
        phase_for = 0;
        step_to = 0;
        walk = 1;
        c.door_open = true;
        c.rig.way.pass(true);
    } else
        take_seat(c);
}
struct Spot {
    Crane* c = nullptr;
    bool in = false;
    const char* says = "";
}; // what E does here
static Spot spot() {
    auto p = keel::player_pawn();
    if (!p) return {};
    for (auto& c : cranes)
        if (c.rig) {
            if (!folded(c) || !on_landing(c, feet_in(c, p))) continue;
            Invoke v(keel::player_controller(), "GetPlayerViewPoint");
            v.run();
            Vector e = turn(v.get<Vector>("Location") - folded_at(c), -90);
            auto r = v.get<Rotator>("Rotation");
            Vector d = turn({1, 0, 0}, Rotator{r.pitch, r.yaw - 90, 0});
            double t = d.y < -0.05 ? (95 - e.y) / d.y : 1e9;
            if (t > 160) continue; /* right in front of it */
            Vector h = e + d * t;
            if (h.z < Way::LOW || h.z > -160) continue;
            if (h.x > 98 && h.x < 202) {
                if (!c.door_open) return {&c, false, "Open the door"};
                if (c.door > 0.8) return {&c, true, "Get into the cab"};
            } else if (c.door_open && h.x > 202 && h.x < 300)
                return {&c, false, "Close the door"};
        }
    return {};
}

// things in the cab that can be clicked: what, where (in cab coordinates), how big, what it says
struct Control {
    const char* id;
    Vector at;
    double size;
    std::string says;
};
static std::vector<Control> controls(const Crane& c) {
    bool open = c.door > 0.5;
    Vector handle = open ? Vector{150, 95, -280} : pivot("handle"),
           lid = c.locker > 0.5 ? Vector{106, -86, -318} : Vector{82, -66, -316};
    return {{"btn_grab", {194, 50, -301}, 4, load.box ? "Let go" : "Pick up"},
        {"btn_park", {194, 38, -301}, 4, "Fold the crane"}, {"btn_horn", {194, -38, -301}, 4, "Horn"},
        {"btn_speed", {194, -50, -301}, 4, c.fast ? "Normal speed" : "High speed"},
        {"btn_stop", {230, 44, -301}, 5, c.stop ? "Release the emergency stop" : "Emergency stop"},
        {"sw_cab", {282, -11, -181}, 4, "Cab light"}, {"sw_work", {282, 0, -181}, 4, "Work light"},
        {"sw_beacon", {282, 11, -181}, 4, "Warning light"}, {"wiper", {318, 0, -174}, 6, "Wiper"},
        {"monitor", {256, 59, -294}, 17, "Hook camera"},
        {"door", handle, open ? 34. : 9., c.door_open ? "Close the door" : "Open the door"},
        {"locker", lid, 16, c.locker_open ? "Close the cupboard" : "Open the cupboard"}};
}
static void move_door(Crane& c, bool open) {
    if (open == c.door_open) return;
    c.door_open = open;
    c.busy = 2;
    sound(open ? SYSTEMS "Sys_Doors/SW_Sys_Door_Gen_Sml_OpenStart_01"
               : SYSTEMS "Sys_Doors/SW_Sys_Door_Gen_Sml_CloseStop_01",
        in_cab(c, {150, 95, -280}));
}
static void act(Crane& c, const std::string& id) {
    c.press[id] = 1;
    for (auto& t : controls(c))
        if (id == t.id && t.at.x < 262 && t.at.x > 150 && t.at.z < -290) c.touch = 0.5, c.touch_at = t.at;
    Vector p = cam_at;
    auto click = [&] { sound("UI/UI_PecoTerminal/CUE_UI_PicoTerminal_Button", p); };
    if (id == "btn_grab") {
        click();
        if (c.stop)
            say("Release the emergency stop first");
        else if (load.box)
            release(c);
        else if (!c.live)
            say(NO_POWER);
        else
            grab(c);
    } else if (id == "btn_park") {
        click();
        park(c);
    } else if (id == "btn_speed") {
        click();
        c.fast = !c.fast;
    } else if (id == "btn_stop") {
        c.stop = !c.stop;
        goals.clear();
        sound(c.stop ? SYSTEMS "Sys_Device_Gen/CUE_Sys_Gen_Lever_Down" : SYSTEMS "Sys_Device_Gen/CUE_Sys_Gen_Lever_Up",
            p);
        say(c.stop ? "Emergency stop" : "Ready");
    } else if (id == "sw_cab") {
        click();
        c.cab_light = !c.cab_light;
    } else if (id == "sw_work") {
        click();
        c.lamp = !c.lamp;
    } else if (id == "sw_beacon") {
        click();
        c.beacon = !c.beacon;
    } else if (id == "wiper") {
        click();
        c.wiper = !c.wiper;
    } else if (id == "monitor") {
        click();
        if (c.live)
            set_view(HOOK);
        else
            say(NO_POWER);
    } else if (id == "door")
        move_door(c, !c.door_open);
    else if (id == "locker") {
        c.locker_open = !c.locker_open;
        sound(c.locker_open ? SYSTEMS "Sys_Containers/CUE_Sys_Container_Gen_Small_Open"
                            : SYSTEMS "Sys_Containers/CUE_Sys_Container_Gen_Small_Close",
            p);
    } else if (id == "btn_horn") {
        quiet_horn();
        if (!c.live)
            say(NO_POWER);
        else if (auto s = keel::load(
                     "/Game/Audio/SFX/World/Systems/Sys_Horn/SW_Sys_Horn_01_Loop_Main.SW_Sys_Horn_01_Loop_Main"))
            horn = Invoke(keel::statics("GameplayStatics"), "SpawnSoundAttached")
                       .set("Sound", s)
                       .set("AttachToComponent", c.rig.upper.get<Object>("RootComponent"))
                       .set("bStopWhenAttachedToDestroyed", true)
                       .set("VolumeMultiplier", 0.8f)
                       .set("PitchMultiplier", 0.8f)
                       .set("bAutoDestroy", true)
                       .run()
                       .get<Object>();
    }
}
static void aim_at(Crane& c, const std::vector<Control>& all) { // the control in the middle of the picture
    aim.clear();
    if (view != CAB || phase != DRIVE) return;
    Vector from = eye(), dir = turn({1, 0, 0}, Rotator{look_pitch, look_yaw, 0});
    double best = 1;
    for (auto& t : all) {
        if (t.size <= 0) continue;
        Vector d = t.at - from;
        double along = d.x * dir.x + d.y * dir.y + d.z * dir.z;
        if (along < 5 || along > 260) continue;
        double off = length(d - dir * along) / (t.size * 1.25);
        if (off < best) best = off, aim = t.id;
    }
}
static double clear_view(Vector from, Vector to) { // how far the camera can go back before something is in between
    Invoke t(keel::statics("KismetSystemLibrary"), "SphereTraceSingle");
    std::vector<Object> skip{pawn};
    if (load.box) skip.push_back(load.box);
    if (!t.set("WorldContextObject", keel::world())
            .set("Start", from)
            .set("End", to)
            .set("Radius", 25.0)
            .set("TraceChannel", "TraceTypeQuery2")
            .set("ActorsToIgnore", skip)
            .set("bIgnoreSelf", true)
            .run()
            .get<bool>())
        return 1;
    auto h = t.get<std::string>("OutHit");
    auto i = h.find("Time=");
    return i == h.npos ? 1 : std::clamp(atof(h.c_str() + i + 5), 0.05, 1.0);
}
static void camera(Crane& c, double dt) {
    Vector p;
    Rotator r;
    if (view == CAB) {
        eye_off = eye_off * std::exp(-dt * 3);
        p = in_cab(c, eye());
        r = {look_pitch, c.pose.yaw + look_yaw, 0};
    } else if (view == HOOK) {
        p = in_cab(c, {c.pose.r, 0, FLANGE - 75});
        r = {-89.5, c.pose.yaw, 0};
    } else {
        Vector focus = c.hook + Vector{0, 0, load.box ? -100. : 60.},
               back = turn({1, 0, 0}, Rotator{cam_pitch, cam_yaw, 0}) * -cam_dist;
        double k = clear_view(focus + Vector{0, 0, 120}, focus + back);
        cam_near = k < cam_near ? k : cam_near + (k - cam_near) * std::min(1.0, dt * 3);
        p = focus + back * cam_near;
        r = {cam_pitch, cam_yaw, 0};
    }
    if (blend > 0) {
        blend = std::max(0.0, blend - dt * 2.2);
        double k = 1 - std::pow(0.0008, dt);
        if (blend > 0) {
            p = cam_at + (p - cam_at) * k;
            r = {cam_rot.pitch + around(r.pitch - cam_rot.pitch) * k, cam_rot.yaw + around(r.yaw - cam_rot.yaw) * k, 0};
        }
    }
    cam_at = p;
    cam_rot = r;
    place(cam, p, r);
}
static int pictures;  // taken by the hook camera, for the tests
static bool night() { // the sun is below the horizon
    static Object sun;
    if (!sun)
        for (auto& l : keel::find_all("DirectionalLightComponent"))
            if (l.name() == "Sun") sun = l;
    return sun && sun.call<Rotator>("K2_GetComponentRotation").pitch > -12;
}
static void operate(float dt) {
    Crane& c = *active;
    if (!pawn || !player || !cam || !c.rig || keel::player_pawn().raw().ptr != pawn.raw().ptr) {
        leave();
        return;
    }
    if (pressed("use", "E")) {
        get_out(c);
        if (!active) return;
    }
    if (folding_first && goals.empty()) {
        folding_first = false;
        if (folded(c)) {
            get_out(c);
            if (!active) return;
        }
    }
    if (phase == DRIVE && pressed("view", "V")) set_view(view == CAB ? OUTSIDE : CAB);
    Invoke m(player, "GetInputMouseDelta");
    m.run();
    double s = keel::config_num("camera.sensitivity", 1) * 2, mx = m.get<float>("DeltaX") * s,
           my = m.get<float>("DeltaY") * s;
    if (view == CAB) {
        look_yaw = std::clamp(look_yaw + mx, -175.0, 175.0);
        look_pitch = std::clamp(look_pitch + my, -88.0, 70.0);
    } else if (view == OUTSIDE) {
        cam_yaw += mx;
        cam_pitch = std::clamp(cam_pitch + my, -85.0, 20.0);
    }
    if (pressed("zoom_in", "MouseScrollUp")) cam_dist = std::max(700.0, cam_dist * 0.88);
    if (pressed("zoom_out", "MouseScrollDown")) cam_dist = std::min(6000.0, cam_dist / 0.88);
    if (phase != DRIVE) {
        if (on_the_way(c, dt)) return;
    } else {
        double f = eye_fov + (keel::config_num("camera.fov", 90) - eye_fov) * std::min(1.0, dt * 3.0);
        if (std::abs(f - eye_fov) > 0.001)
            cam.get<Object>("CameraComponent").call("SetFieldOfView", (float)(eye_fov = f));
    }
    c.touch = std::max(0., c.touch - dt);
    auto all = controls(c);
    aim_at(c, all);
    bool seated = phase == DRIVE;
    if (view == CAB && pressed("grab", "LeftMouseButton") && aim.size())
        act(c, aim);
    else if (pressed("grab", "LeftMouseButton") && seated)
        act(c, "btn_grab");
    if (horn && !down("grab", "LeftMouseButton")) quiet_horn();

    auto pair = [](bool a, bool b) { return (a ? 1. : 0.) - (b ? 1. : 0.); };
    double k = c.fast || down("fast", "LeftShift") ? keel::config_num("speed.fast", 2.5) : 1,
           travel = keel::config_num("speed.travel", 600) * k, hoist = keel::config_num("speed.hoist", 400) * k,
           turning = keel::config_num("speed.turn", 35) * k;
    double fwd = pair(down("forward", "W"), down("back", "S")), side = pair(down("right", "D"), down("left", "A")),
           up = pair(down("raise", "SpaceBar"), down("lower", "LeftControl")),
           rot = pair(down("turn_right", "R"), down("turn_left", "Q"));
    if (seated && c.stop && (fwd || side || up || rot)) say("Release the emergency stop first");
    if (!seated || c.stop) fwd = side = up = rot = 0;
    if (!c.live) { // the emergency drive only lowers a load, and folds
        if (fwd || side || rot || up > 0 || (up && !load.box))
            say(load.box ? "No power. The emergency drive can only lower the container" : NO_POWER);
        fwd = side = rot = 0;
        if (up > 0 || !load.box) up = 0;
        if (!folding) goals.clear();
    }
    if (fwd || side || up || rot) goals.clear();
    // from the cab: along the arm and around
    Vector want = turn({fwd, side, 0}, view == OUTSIDE ? cam_yaw : c.pose.yaw);
    if (double l = length(want); l > 1) want = want * (1 / l);
    want = want * travel;
    want.z = hoist * up;
    double want_spin = turning * rot;
    {
        double e = std::min(1.0, dt * 9.0), to[4] = {fwd, side, up, rot};
        for (int i = 0; i < 4; ++i) c.lever[i] += (to[i] - c.lever[i]) * e;
    }
    if (c.stop) {
        goals.clear();
        speed = {};
        spin = 0;
    }
    if (goals.size()) {
        auto& g = goals.front();
        Vector d = g.at - c.hook;
        double a = around(g.yaw - c.yaw);
        want = {std::clamp(d.x * 3, -900., 900.), std::clamp(d.y * 3, -900., 900.), std::clamp(d.z * 3, -700., 700.)};
        want_spin = std::clamp(a * 3, -45., 45.);
        if (length(d) < 2 && std::abs(a) < 0.3) {
            goals.pop_front();
            stuck_for = 0;
            if (goals.empty()) {
                speed = {};
                spin = want_spin = 0;
                want = {};
                if (grab_there) grab_there = false, grab(c);
            }
        }
        // line up with the container below while going down, and turn the empty spreader its way
    } else if (keel::config_bool("options.assist", true) && !rot && seated && !c.stop && c.live)
        if (auto b = below(c)) {
            Vector d = b->at + turn(b->size.seat, b->yaw) - c.hook;
            double a = std::remainder(b->yaw - c.yaw, 180),
                   height = c.hook.z - (load.box ? 2 * load.size.half.z : 0) - (b->at.z + b->size.seat.z),
                   flat = std::hypot(d.x, d.y);
            if (height < 600 && (!load.box || (up < 0 && std::abs(a) < 12 && flat < 60)))
                want_spin = std::clamp(a * 3, -40., 40.);
            if (height < 600 && up < 0 && !fwd && !side && flat < (load.box ? 60 : 150)) {
                want.x = std::clamp(d.x * 3, -150., 150.);
                want.y = std::clamp(d.y * 3, -150., 150.);
            }
        }
    if (goals.empty()) grab_there = folding = false;
    if (!c.live) want = want * EMERGENCY, want_spin *= EMERGENCY;
    // not while the pins move or the ladder is down
    if (c.hold > 0) c.hold -= dt;
    if (c.hold > 0 || c.grip != (locking(c) ? 1 : 0) || c.rig.way.lift < 1) {
        want = {};
        want_spin = 0;
    }
    double e = std::min(1.0, dt * 3.5);
    Vector old = speed;
    speed = speed + (want - speed) * e;
    spin += (want_spin - spin) * e;
    bumped = {};
    if (length(speed) < 1 && length(want) < 1) speed = {};
    if (std::abs(spin) < 0.05 && std::abs(want_spin) < 0.05) spin = 0;
    // the plates of the spreader go round the castings: wait above them until it is lined up
    if (!load.box && speed.z < 0)
        if (auto b = below(c)) {
            Vector d = b->at + turn(b->size.seat, b->yaw) - c.hook;
            if (d.z < 0 && (std::hypot(d.x, d.y) > 3 || std::abs(std::remainder(b->yaw - c.yaw, 180)) > 1))
                speed.z = std::max(speed.z, std::min(0.0, (d.z + 26) * 5));
        }
    Vector before = c.hook;
    double old_yaw = c.pose.yaw, was = c.yaw, step = std::min<double>(dt, 0.05);
    if (step > 0 && (length(speed) > 0 || spin)) {
        move(c, speed * step, spin * step, step);
        Vector v = (c.hook - before) * (1 / step);
        for (auto a : {&Vector::x, &Vector::y, &Vector::z})
            if (std::abs(v.*a) < std::abs(speed.*a) * 0.5) speed.*a = v.*a;
        if (c.yaw == was) spin = 0;
    }
    // from the cab the momentum goes round with the arm
    if (view != OUTSIDE && goals.empty()) speed = turn(speed, around(c.pose.yaw - old_yaw));
    if (goals.size()) {
        if (length(c.hook - before) < 0.02 && !spin && c.hold <= 0 && c.rig.way.lift == 1 &&
            c.grip == (locking(c) ? 1 : 0))
            stuck_for += dt;
        else
            stuck_for = 0;
        if (stuck_for > 1.5) {
            goals.clear();
            stuck_for = 0;
            say(obstacle());
        }
    } else if (static double held; true) { // driving against something: say what it is
        held = bumped && step > 0 && (length(want) > 0 || want_spin) && !(up < 0 && !fwd && !side) &&
                       length(c.hook - before) < 0.02 && c.yaw == was
                   ? held + dt
                   : 0;
        if (held > 0.8) {
            say(obstacle());
            held = -2;
        }
    }
    // the load swings a little after the carriage
    if (dt > 0) {
        Vector target = (speed - old) * (0.05 / dt);
        target.z = 0;
        if (double l = length(target); l > 45) target = target * (45 / l);
        double w = 3.2;
        double h = std::min<double>(dt, 0.03);
        c.leadv = c.leadv + ((target - c.lead) * (w * w) - c.leadv * 1.6) * h;
        c.lead = c.lead + c.leadv * h;
    }
    if (load.by == &c) carry(c);
    double fade = std::exp(-dt * 7.0);
    if (!locking(c) || c.lag.z < 0 || (std::hypot(c.lag.x, c.lag.y) < 1 && std::abs(c.lag_yaw) < 0.4))
        c.lag.z *= fade; /* over the castings first, then down onto them */
    c.lag.x *= fade;
    c.lag.y *= fade;
    c.lag_yaw *= fade;
    show(c, dt);
    double flat = std::hypot(speed.x, speed.y) / 900, vert = std::abs(speed.z) / 700;
    Rig::play(c.rig.travel, c.rig.travel_now, std::min(0.9, std::max(flat, std::abs(spin) / 90)),
        0.8 + 0.3 * std::min(1.0, flat));
    Rig::play(c.rig.hoist, c.rig.hoist_now, std::min(0.8, vert * 1.2), 0.7 + 0.4 * std::min(1.0, vert));
    double each = 1 / keel::config_num("options.monitor_fps", 20);
    if (c.live && c.rig.eye && keel::config_bool("options.monitor", true) && (c.rig.since_picture += dt) > each) {
        c.rig.since_picture = std::fmod(c.rig.since_picture, each);
        c.rig.look(night(), c.lamp && keel::config_num("options.light", 3) > 0);
        if (view != HOOK || c.rig.dark) c.rig.eye.call("CaptureScene"), ++pictures;
    }
    // the body looks where the player looks, as far as a neck goes
    if (phase == DRIVE) {
        player.call("SetControlRotation", Rotator{view == CAB ? look_pitch : -10,
                                              c.pose.yaw + (view == CAB ? std::clamp(look_yaw, -40., 40.) : 0), 0});
        sit(c);
        camera(c, dt);
    }
}
static keel::KeyHint rows[8] = {keel::KeyHint{keel::KeyHint::Row}, keel::KeyHint{keel::KeyHint::Row},
    keel::KeyHint{keel::KeyHint::Row}, keel::KeyHint{keel::KeyHint::Row}, keel::KeyHint{keel::KeyHint::Row},
    keel::KeyHint{keel::KeyHint::Row}, keel::KeyHint{keel::KeyHint::Row}, keel::KeyHint{keel::KeyHint::Row}},
                     prompt{keel::KeyHint::Prompt}, message{keel::KeyHint::Prompt};
static std::string prompt_key, prompt_says; // on foot
static void remove_hints() {
    for (auto& r : rows) r.remove();
    prompt.remove();
    message.remove();
}
static void draw(const keel::Canvas& c) {
    if (!active && prompt_says.empty() && (note_left <= 0 || note.empty())) {
        for (auto& r : rows) r.hide();
        prompt.hide();
        message.hide();
        return;
    }
    float u = c.height / 1080.f;
    double wide = c.width / keel::screen_scale(), high = c.height / keel::screen_scale();
    auto key = [](const char* n, const char* d) { return keel::config((std::string("keys.") + n).c_str(), d); };
    std::string pk = prompt_key, ps = prompt_says;
    if (active && phase == DRIVE) {
        bool in = view != OUTSIDE;
        struct {
            std::string says, a, b;
        } r[8] = {{in ? "further / closer" : "away / towards you", key("forward", "W"), key("back", "S")},
            {in ? "swing the arm" : "left / right", key("left", "A"), key("right", "D")},
            {"raise / lower", key("raise", "SpaceBar"), key("lower", "LeftControl")},
            {"turn the hook", key("turn_left", "Q"), key("turn_right", "R")},
            {load.box ? "let go" : "pick up", key("grab", "LeftMouseButton")}, {"faster", key("fast", "LeftShift")},
            {view == CAB ? "view from outside" : "back to the cab", key("view", "V")}, {"get out", key("use", "E")}};
        for (int i = 0; i < 8; ++i)
            rows[i].show(18 + 250 * (i / 4), high - 232 + 36 * (i % 4), r[i].says, r[i].a, r[i].b);
        // what it points at
        pk.clear();
        ps.clear();
        if (view == CAB && !aim.empty())
            for (auto& t : controls(*active))
                if (aim == t.id) pk = key("grab", "LeftMouseButton"), ps = t.says;
        // the hook camera, wherever you look
        if (view != HOOK && active->live && active->rig.picture && keel::config_bool("options.monitor", true) &&
            keel::config_bool("options.monitor_on_screen", true)) {
            float w = (float)keel::config_num("options.monitor_size", 480) * u, h = w * 360 / 528,
                  l = c.width - w - 30 * u, t = 60 * u, b = 5 * u;
            c.rect(l - b, t - b, w + 2 * b, h + 2 * b, {0.02f, 0.02f, 0.02f, 0.9f});
            c.image(active->rig.picture, l, t, w, h, active->rig.tint);
        }
        // in the dark the eye alone would see nothing
        if (view == HOOK && active->rig.dark) {
            float h = c.width * 360.f / 528;
            c.image(active->rig.picture, 0, (c.height - h) / 2, (float)c.width, h, active->rig.tint);
        }
        if (view == HOOK) {
            float mx = c.width / 2.f, my = c.height / 2.f;
            for (float d : {-1.f, 1.f}) {
                c.rect(mx + d * 60 * u - 20 * u, my - 1 * u, 40 * u, 2 * u, {0.3f, 1, 0.5f, 0.8f});
                c.rect(mx - 1 * u, my + d * 60 * u - 20 * u, 2 * u, 40 * u, {0.3f, 1, 0.5f, 0.8f});
            }
        }
    } else
        for (auto& r : rows) r.hide();
    if (ps.empty())
        prompt.hide();
    else
        prompt.show(wide / 2, high / 2 + 40, ps, pk);
    if (note_left > 0 && !note.empty())
        message.show(wide / 2, high * 0.74, note);
    else
        message.hide();
}

// ---------------------------------------------------------------- remembering positions
// The game asks every placed actor whether its position belongs in the save, and containers say no. Moved ones now say yes.
// On loading the game asks again before it applies the position, which only works on something movable.
static void remember_positions() {
    // Loaded here, at the main menu: containers restore themselves the moment a save opens, so the hooks must be in
    // place before that.
    for (auto k : KINDS) {
        std::string n = "BP_Inventory_Container_" + std::string(k);
        if (!keel::load("/Game/Blueprints/Interactives/Containers/" + n + "." + n + "_C"))
            keel::log("cannot load " + n + ", its position will not be remembered");
    }
    static std::string saving;
    static std::map<std::string, Vector> loading;
    keel::on_tick([](float) { saving.clear(); });
    for (std::string k : KINDS) {
        std::string c = "BP_Inventory_Container_" + k + "_C.";
        // these two are made from Large and only have the last function themselves
        bool own = k != "Large_double" && k != "Large_Forklift";
        if (own)
            keel::hook((c + "OnPersistentActorPreSave").c_str(), [](keel::Call& c) {
                // saved in the middle of a lift: as if it had not been picked up. The next frame takes it back to the
                // hook
                saving = c.self().path();
                if (load.box && !load.back) {
                    load.back = true;
                    put_load(load.from, load.from_rot);
                }
            });
        if (own)
            keel::hook_after((c + "PersistTranform").c_str(), [](keel::Call& c) {
                auto o = c.self();
                auto id = o.path();
                if (is_moved(o)) { // asked while saving: this one has been moved
                    if (keel::config_bool("options.remember_positions", true)) c.set_result(true);
                    return;
                }
                if (saving == id) return;
                loading[id] = where(o);
                o.get<Object>("RootComponent").set("Mobility", "Movable");
                c.set_result(true);
            });
        if (own)
            keel::hook_after((c + "PersistComponentTranform").c_str(), [](keel::Call& c) {
                auto o = c.self();
                if (is_moved(o) && c.get<Object>("Component") == o.get<Object>("RootComponent") &&
                    keel::config_bool("options.remember_positions", true))
                    c.set_result(true);
            });
        keel::hook_after((c + "OnPersistentActorPostLoad").c_str(), [](keel::Call& c) {
            auto o = c.self();
            auto i = loading.find(o.path());
            if (i == loading.end()) return;
            bool moved = length(where(o) - i->second) > 1;
            loading.erase(i);
            o.get<Object>("RootComponent").set("Mobility", "Static");
            if (moved) ::make_movable(o);
        });
    }
}

// back at the controls at once, without the walk through the door
static void sit_again(Crane& c) {
    enter(c);
    if (active != &c || !c.climbed) return;
    put_player(c, pawn, STAND);
    c.rig.way.pass(true, true);
    driver.sit(turn(where(pawn) - axis(c), -c.pose.yaw), around(facing(pawn).yaw - c.pose.yaw));
    walk = 3;
    sit(c);
    take_seat(c);
    eye_off = {}; // the picture is still where the player came from
    camera(c, 0);
}
// The landing and the cab are gone in a game without this mod, and not there yet when a save opens: whoever saves there
// is remembered on the walkway, and is back in the crane as soon as it stands.
static void remember_player() {
    for (size_t i = 0; i < cranes.size(); ++i) {
        auto name = "dock-crane-" + std::to_string(i + 1);
        auto frame = [i] {
            return cranes[i].rig ? std::optional(keel::Frame{folded_at(cranes[i]), {0, 90, 0}}) : std::nullopt;
        };
        auto leave_it = [i](auto& p) { return put_player(cranes[i], p, WALKWAY), true; };
        const Vector body{0, 0, 103}; // from the feet to its middle
        keel::keep_on({.name = name + "-seat",
            .frame = frame,
            .spot =
                [i, body](auto&, Vector) {
                    return &cranes[i] == active && cranes[i].climbed ? std::optional(LANDING + body) : std::nullopt;
                },
            .leave = leave_it,
            .back = [i](auto&) { sit_again(cranes[i]); }});
        keel::keep_on({.name = name,
            .frame = frame,
            .spot = [i, body](auto& p, Vector at) -> std::optional<Vector> {
                Vector q = feet_in(cranes[i], p);
                if (!p.is_a("VoyageCharacter") || q.x < 30 || q.x > 545 || q.y < -100 || q.y > 200 ||
                    q.z < Way::LOW - 60 || q.z > Way::DECK + 260 || (q.y > 0 && q.x < 230 && q.z > 200 && q.z < 300))
                    return {};
                // who climbs the ladder starts again on the landing
                return on_landing(cranes[i], q) || q.z > Way::DECK - 40 || (q.x < 320 && q.z > 200) ? at
                                                                                                    : LANDING + body;
            },
            .leave = leave_it});
    }
    keel::on_save_write([] {
        if (!load.box || load.back) return; // also what is loose in it, which may be saved first
        load.back = true;
        put_load(load.from, load.from_rot);
    });
}

// ---------------------------------------------------------------- setup
static bool home(Crane& c) {
    double u = 0, v = c.reach.t_max + 1300;
    if (!fit(c.reach, u, v, c.pose)) return false;
    c.hook = {c.x + u, v, c.rail - TOP};
    return true;
}
static void read_cranes() {
    auto two = [](const std::string& k, double& a, double& b, bool needed = true) {
        auto t = keel::config(k.c_str());
        if (t.empty() && !needed) return;
        std::istringstream s(t);
        if (!(s >> a >> b)) throw keel::Error("config: " + k + " needs two numbers");
    };
    for (int i = 1;; ++i) {
        std::string n = "crane" + std::to_string(i) + ".";
        if (keel::config((n + "x").c_str()).empty()) break;
        Crane c{};
        c.x = keel::config_num((n + "x").c_str(), 0);
        c.rail = keel::config_num((n + "beam_z").c_str(), 3447);
        two(n + "trolley_y", c.reach.t_min, c.reach.t_max, false);
        c.reach.leg_x = 0;
        two(n + "leg_corner", c.reach.leg_x, c.reach.leg_y, false);
        c.switch_name = keel::config((n + "power").c_str());
        if (c.reach.t_min > c.reach.t_max) throw keel::Error("config: " + n + "trolley_y must go from low to high");
        if (!home(c)) throw keel::Error("config: " + n + "the arm has no room");
        c.live = c.switch_name.empty();
        cranes.push_back(std::move(c));
    }
}
// The rooms are loaded with the part of the world around the player. While none is there the last answer counts.
static void feel_power(Crane& c, float dt) {
    static float wait;
    bool was = c.live;
    if (c.switch_name.empty() || !keel::config_bool("options.need_power", true))
        c.live = true;
    else {
        if (!c.room && (wait -= dt) <= 0) {
            wait = 2;
            for (auto& v : keel::find_all("VoyageLocationVolume"))
                if (power::waits_only_for(v.get<std::string>("RuntimeRequirements"), c.switch_name)) {
                    c.room = v;
                    break;
                }
        }
        if (c.room) c.live = c.room.get<bool>("bRequirementsMet");
    }
    if (c.live == was) return;
    c.busy = std::max(c.busy, 0.5); // the lights follow, also when nobody drives
    c.rig.power(c.live);
    if (&c != active) return;
    sound(c.live ? SYSTEMS "Sys_Device_Gen/CUE_Sys_Gen_Lever_Up" : SYSTEMS "Sys_Device_Gen/CUE_Sys_Gen_Lever_Down",
        eye());
    if (!c.live) {
        quiet_horn();
        if (view == HOOK) set_view(CAB);
        if (!folding) goals.clear();
    }
    say(c.live ? "The power is back" : load.box ? "Power failure. The brakes hold the container" : NO_POWER);
}
static bool in_game() {
    auto w = keel::world();
    return w && keel::player_pawn();
}
static std::string this_world() { // nothing in the main menu
    auto w = keel::world();
    auto p = keel::player_pawn();
    return w && p && p.is_a("VoyageCharacter") ? w.path() + " " + std::to_string((uintptr_t)w.raw().ptr) : "";
}
// Containers get their places back while a save opens. Without this mod they did not, and the next save would keep that.
static void warn_if_late() {
    if (auto w = this_world(); !w.empty() && keel::recall("world") != w)
        keel::notify("Load your save again before you save. Containers you moved are back at their old places.", 20);
    keel::on_unload([] { keel::remember("world", this_world()); });
}
KEEL_MOD {
    read_cranes();
    warn_if_late();
    remember_player();
    keel::on_tick([](float) {
        static bool done;
        if (done || !keel::world()) return;
        done = true;
        remember_positions();
        model();
        preload();
    }); // now, at the main menu, so that nothing stutters later
    keel::on_world([](Object) {
        active = nullptr;
        going_out = folding_first = grab_there = false;
        old_cam = {};
        driver = {};
        phase = DRIVE;
        walk = 3;
        since = 1;
        load = {};
        cam = {};
        horn = {};
        goals.clear();
        seen.clear();
        drop_sweep();
        soft.clear();
        ignored.clear();
        met.clear();
        speed = {};
        spin = 0;
        for (auto& c : cranes) {
            Crane n{};
            n.x = c.x;
            n.rail = c.rail;
            n.reach = c.reach;
            n.switch_name = c.switch_name;
            n.live = n.switch_name.empty();
            home(n);
            c = n;
        }
    });
    keel::on_tick([](float dt) {
        note_left -= dt;
        for (auto& c : cranes)
            if (c.rig) feel_power(c, dt), way(c, dt);
        for (auto& c : cranes)
            if (&c != active && c.rig && c.busy > 0) {
                c.busy -= dt;
                c.lead = {};
                show(c, dt);
            }
        if (load.by && !load.box) {
            let_go();
            say("The container is gone");
        } else if (load.by && load.back && load.by != active)
            carry(*load.by);
        prompt_says.clear();
        if (active) {
            operate(dt);
            return;
        }
        if (!in_game()) return;
        if ((since += dt) > 1) {
            since = 0;
            Vector p = where(keel::player_pawn());
            for (auto& c : cranes) {
                bool close = length(p - c.hook) < 30000;
                // the monitor was switched on or off
                if (c.rig && c.monitor != keel::config_bool("options.monitor", true) && load.by != &c) c.rig.remove();
                if (close && !c.rig) build(c);
                if (close) c.fence.open(folded_at(c) + Vector{-493.6, 10.32, 254.61});
                if (!close && c.rig && load.by != &c) c.rig.remove(), c.fence.close();
            }
        }
        if (auto s = spot(); s.c && (player = keel::player_controller())) {
            prompt_says = s.says;
            prompt_key = keel::config("keys.use", "E");
            if (pressed("use", "E")) {
                if (s.in)
                    enter(*s.c);
                else
                    move_door(*s.c, !s.c->door_open);
            }
        }
    });
    keel::on_draw(draw);
    keel::command("crane",
        "crane on <number> | off | out | goto x y z [yaw] | grab | release | park | view cab|outside|hook | look yaw "
        "pitch | use <control> | state | under | above",
        [](std::string a) -> std::string {
            std::istringstream s(a);
            std::string w;
            s >> w;
            char b[400];
            if (w == "on") {
                size_t n = 1;
                s >> n;
                if (!n || n > cranes.size() || !in_game()) return "no such crane";
                enter(cranes[n - 1]);
            } else if (w == "off")
                leave();
            else if (active && w == "out")
                get_out(*active);
            else if (!active && w != "state")
                return "not operating a crane";
            else if (w == "goto") {
                if (!active->live) return NO_POWER;
                Goal g{active->hook, active->yaw};
                if (!(s >> g.at.x >> g.at.y >> g.at.z)) return "goto x y z [yaw]";
                if (double y; s >> y) g.yaw = y;
                goals = {g};
                stuck_for = 0;
                return "moving";
            } else if (w == "grab") {
                grab(*active);
                return note;
            } else if (w == "release") {
                release(*active);
                return note;
            } else if (w == "park")
                park(*active);
            else if (w == "view") {
                s >> w;
                set_view(w == "outside" ? OUTSIDE : w == "hook" ? HOOK : CAB);
            } else if (w == "look") {
                double y, p;
                if (!(s >> y >> p)) return "look yaw pitch";
                if (view == CAB)
                    look_yaw = y, look_pitch = p;
                else
                    cam_yaw = y, cam_pitch = p;
                if (double d; s >> d) cam_dist = d;
            } else if (w == "use") {
                s >> w;
                for (auto& t : controls(*active))
                    if (w == t.id && t.size > 0) {
                        act(*active, w);
                        return t.says;
                    }
                return "no such control";
            }
            if (!active) return "idle";
            if (w == "under") return standing(*active) ? sweep->get<std::string>("OutHit") : "nothing";
            if (w == "above")
                return blocked(*active, {0, 0, 40}, active->yaw) ? sweep->get<std::string>("OutHit") : "nothing";
            auto& c = *active;
            Vector h = c.hook;
            snprintf(b, sizeof b,
                "hook %.0f %.0f %.0f yaw %.1f, %s, %s, %d inside, standing %d, trolley %.0f arm %.1f reach %.0f, walk "
                "%.1f, aim %s, door %.1f, pictures %d, power %s",
                h.x, h.y, h.z, c.yaw, goals.size() ? "moving" : "still", load.box ? load.box.name().c_str() : "empty",
                (int)load.inside.size(), (int)standing(c), c.pose.t, c.pose.yaw, c.pose.r, walk, aim.c_str(), c.door,
                pictures, c.live ? "on" : "off");
            return b;
        });
}
KEEL_UNLOAD { // leave nothing behind, and nothing hanging
    keel::detail::safely([] {
        auto p = keel::player_pawn();
        if (p && p.is_a("VoyageCharacter") && p.call<bool>("IsUsingLadder"))
            for (auto& c : cranes)
                if (c.rig && c.rig.way.climbing) {
                    p.call("ExitLadderIfUsing");
                    break;
                }
    });
    // the floors go away with the mod
    keel::detail::safely([] {
        leave(true);
        auto p = keel::player_pawn();
        if (p && p.is_a("VoyageCharacter"))
            for (auto& c : cranes) {
                Vector q = c.rig ? feet_in(c, p) : Vector{};
                if (c.rig && q.x > 90 && q.x < 545 && q.y > 80 && q.y < 195 && q.z > Way::LOW - 60 &&
                    q.z < Way::DECK + 260)
                    put_player(c, p, WALKWAY);
            }
    });
    keel::detail::safely([] {
        if (old_cam) old_cam.call("K2_DestroyActor");
    });
    keel::detail::safely([] { set_down(); });
    keel::detail::safely([] { remove_hints(); });
    keel::detail::safely([] {
        for (auto& c : cranes) c.rig.remove();
        drop_sweep();
    });
    for (auto& c : cranes) keel::detail::safely([&] { c.fence.close(); });
}
