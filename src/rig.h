// The visible crane: parts of model/crane.obj, their materials, lights and sounds.
#pragma once
#include <keel/model.hpp>
#include <cstring>
using keel::Invoke;
using keel::Object;
using keel::Rotator;
using keel::Transform;
using keel::Vector;
static constexpr double PI = 3.14159265358979323846;
static Vector operator+(Vector a, Vector b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static Vector operator-(Vector a, Vector b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static Vector operator*(Vector a, double k) { return {a.x * k, a.y * k, a.z * k}; }
static double length(Vector v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
static Vector turn(Vector v, double yaw) {
    double c = std::cos(yaw * PI / 180), s = std::sin(yaw * PI / 180);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}
static Vector turn(Vector v, Rotator r) { // roll, then pitch, then yaw
    double cp = std::cos(r.pitch * PI / 180), sp = std::sin(r.pitch * PI / 180), cr = std::cos(r.roll * PI / 180),
           sr = std::sin(r.roll * PI / 180);
    double y = v.y * cr + v.z * sr, z = -v.y * sr + v.z * cr;
    return turn(Vector{v.x * cp - z * sp, y, v.x * sp + z * cp}, r.yaw);
}
static double around(double a) { return std::remainder(a, 360); }
static Transform at(Vector p, Rotator r = {}, Vector scale = {1, 1, 1}) {
    double k = PI / 360, sp = std::sin(r.pitch * k), cp = std::cos(r.pitch * k), sy = std::sin(r.yaw * k),
           cy = std::cos(r.yaw * k), sr = std::sin(r.roll * k), cr = std::cos(r.roll * k);
    Transform t(p, 0, scale);
    t.quat[0] = cr * sp * sy - sr * cp * cy;
    t.quat[1] = -cr * sp * cy - sr * cp * sy;
    t.quat[2] = cr * cp * sy - sr * sp * cy;
    t.quat[3] = cr * cp * cy + sr * sp * sy;
    return t;
}
static Transform about(Vector p, Vector axis, double degrees) {
    double s = std::sin(degrees * PI / 360) / length(axis);
    Transform t(p);
    t.quat[0] = axis.x * s;
    t.quat[1] = axis.y * s;
    t.quat[2] = axis.z * s;
    t.quat[3] = std::cos(degrees * PI / 360);
    return t;
}
static Transform between(Vector top, Vector end) { // a rope, modelled 1 m long and hanging down
    // rotates (0, 0, -1) onto d
    Vector d = end - top;
    double l = std::max(1.0, length(d));
    d = d * (1 / l);
    double w = 1 - d.z, n = std::sqrt(d.x * d.x + d.y * d.y + w * w);
    Transform t(top, 0, {1, 1, l / 100});
    t.quat[0] = d.y / n;
    t.quat[1] = -d.x / n;
    t.quat[2] = 0;
    t.quat[3] = w / n;
    return t;
}
static Vector where(const Object& a) { return a.call<Vector>("K2_GetActorLocation"); }
static Rotator facing(const Object& a) { return a.call<Rotator>("K2_GetActorRotation"); }
static void place(const Object& a, Vector p, Rotator r) {
    Invoke(a, "K2_SetActorLocationAndRotation")
        .set("NewLocation", p)
        .set("NewRotation", r)
        .set("bTeleport", true)
        .run();
}

struct Piece {
    Object c;
    Transform now;
    bool placed = false;
    void put(const Transform& t) {
        if (!c || (placed && !memcmp(&now, &t, sizeof t))) return;
        now = t;
        placed = true;
        Invoke(c, "K2_SetRelativeTransform").set("NewTransform", t).set("bTeleport", true).run();
    }
};
static const keel::Model& model() {
    static auto m = keel::Model::load("model/crane.obj");
    return m;
}
static Vector pivot(const char* n) { return model().part(n).pivot; }
static Object actor(Vector p) {
    auto a = keel::spawn(keel::class_of("StaticMeshActor"), Transform(p));
    a.get<Object>("RootComponent").call("SetMobility", "Movable");
    a.call("SetActorEnableCollision", false);
    return a;
}
static Object dynamic(const char* parent) {
    auto p = keel::load(parent);
    if (!p) throw keel::Error(std::string("missing material ") + parent);
    return Invoke(keel::statics("KismetMaterialLibrary"), "CreateDynamicMaterialInstance")
        .set("WorldContextObject", keel::world())
        .set("Parent", p)
        .run()
        .get<Object>();
}
// The paints of the crane are the game's own: its railings, girders and gratings all share one sheet of worn painted steel in different tints. This is the
// version for things that move, whose stains stay on the part instead of the place. The first four have the numbers of the game's originals.
static const keel::Color STAIN{0.042f, 0.03f, 0.026f, 1};
static const char* PANEL = "TrimPanel";
// gloss: higher is rougher. sheet: another of the game's with the same layout
struct Paint {
    const char* name;
    keel::Color tint;
    float metal, gloss, stains, tiling = 2, power = 1.5f;
    keel::Color dirt = STAIN;
    const char* sheet = nullptr;
};
static const Paint PAINTS[] = {{"yellow", {0.911f, 0.42f, 0.038f, 1}, 0, 0.6f, 0.7f},
    {"red", {0.592f, 0.142f, 0.122f, 1}, 0.8f, 0.904f, 0.911f, 3.8f, 1.5f, {0.019f, 0.0135f, 0.0118f, 1}},
    {"grate", {0.328f, 0.328f, 0.328f, 1}, 1, 1.5f, 0.5f, 1}, {"steel", {0.344f, 0.344f, 0.344f, 1}, 1, 0.6f, 0.7f},
    {"wire", {0.42f, 0.42f, 0.42f, 1}, 1, 1, 0.4f},
    {"white", {0.66f, 0.655f, 0.62f, 1}, 0.1f, 0.65f, 0.45f, 1.6f, 1.5f, {0.17f, 0.135f, 0.11f, 1}, PANEL},
    {"grey", {0.2f, 0.215f, 0.225f, 1}, 0, 0.8f, 0.7f},
    {"dark", {0.068f, 0.066f, 0.064f, 1}, 0, 0.8f, 0.6f, 2, 1.5f, {0.13f, 0.11f, 0.09f, 1}},
    {"floor", {0.09f, 0.09f, 0.09f, 1}, 0, 1.6f, 0.9f},
    {"rubber", {0.025f, 0.025f, 0.026f, 1}, 0, 1.9f, 0.3f, 2, 1.5f, {0.012f, 0.011f, 0.01f, 1}, PANEL},
    {"orange", {0.75f, 0.17f, 0.03f, 1}, 0, 0.7f, 0.4f},
    {"label", {0.85f, 0.85f, 0.8f, 1}, 0, 0.9f, 0.25f, 2, 1.5f, STAIN, PANEL},
    {"cup", {0.6f, 0.08f, 0.05f, 1}, 0, 0.5f, 0.1f, 2, 1.5f, STAIN, PANEL},
    {"btn_red", {0.45f, 0.02f, 0.015f, 1}, 0, 0.6f, 0.35f, 2, 1.5f, STAIN, PANEL},
    {"btn_green", {0.02f, 0.24f, 0.05f, 1}, 0, 0.6f, 0.35f, 2, 1.5f, STAIN, PANEL},
    {"btn_yellow", {0.6f, 0.32f, 0.02f, 1}, 0, 0.6f, 0.35f, 2, 1.5f, STAIN, PANEL},
    {"btn_blue", {0.02f, 0.09f, 0.36f, 1}, 0, 0.6f, 0.35f, 2, 1.5f, STAIN, PANEL},
    {"btn_white", {0.55f, 0.55f, 0.52f, 1}, 0, 0.6f, 0.35f, 2, 1.5f, STAIN, PANEL}};
#define STEEL                                                                                                          \
    "/Game/AssetSets/CoreModularPieces/Walkways_and_Supports/Materials/"                                               \
    "MI_Walkway_RailingA_Moving.MI_Walkway_RailingA_Moving"
#define CHAIR "/Game/AssetSets/Workshop/Chair_A/Materials/M_Chair_A_Blue.M_Chair_A_Blue"
static std::string sheet(const char* name, const char* map) {
    auto n = std::string("T_Deco_") + name + map;
    return "/Game/AssetSets/CoreModularPieces/Decorations/Textures/" + n + "." + n;
}
static Object paint(const Paint& p) { // the cranes share them
    // its cloth
    static std::map<std::string, Object> done;
    auto& m = done[p.name];
    if (m) return m;
    if (!strcmp(p.name, "chair")) {
        m = dynamic(CHAIR);
        m.call("SetVectorParameterValue", "MaskedColor", keel::Color{0.03f, 0.06f, 0.13f, 1});
        return m;
    }
    m = dynamic(STEEL);
    m.call("SetVectorParameterValue", "ColorTint", p.tint);
    m.call("SetVectorParameterValue", "DirtColor", p.dirt);
    for (auto [k, v] : {std::pair{"Metallic", p.metal}, {"RoughnessLevel", p.gloss},
             {"WorldAlignedMaskMultiplier", p.stains}, {"WorldAlignedMaskPower", p.power}, {"MaskTiling", p.tiling}})
        m.call("SetScalarParameterValue", k, v);
    if (p.sheet)
        for (auto [k, f] : {std::pair{"BaseColorT", "_BC"}, {"NormalT", "_N"}, {"ORMT", "_ORM"}})
            if (auto t = keel::load(sheet(p.sheet, f).c_str())) m.call("SetTextureParameterValue", k, t);
    return m;
}
#define LIGHT "/Game/External/BigStarStation/Materials/MI_LightEmissive.MI_LightEmissive"
#define GLASS "/Game/AssetSets/Doors/MI_Door_Glass_01.MI_Door_Glass_01"
static void preload() {
    for (std::string n : {std::string(STEEL), std::string(CHAIR), std::string(LIGHT), std::string(GLASS),
             sheet(PANEL, "_BC"), sheet(PANEL, "_N"), sheet(PANEL, "_ORM")})
        if (auto o = keel::load(n.c_str())) keel::keep(o);
}
struct Glow {
    Object m;
    float now = -1;
    void set(float v) {
        if (m && v != now) {
            now = v;
            m.call("SetScalarParameterValue", "emission", v);
        }
    }
};

// The way up to the cab: steps and a platform at the end of the walkway, and half a ladder with a landing that is only let down while the crane is folded.
// In cab coordinates of the folded crane, as in source/crane.py. The numbers of the floors are where the player's feet are.
struct Way {
    static constexpr double MID = 138, LADDER = 515, DECK = 386, LOW = -386, INSIDE = -377, LIFT = 394;
    // lift: 0 let down .. 1 pulled up
    Object actor, climb;
    Piece low;
    std::vector<Piece> cables;
    std::vector<Object> below;
    Object bar, block;
    bool down = false, open = false, passing = false, taken = false;
    double lift = 0;
    // step: 1 .. 0 while stepping from the top of the ladder onto the platform
    bool climbing = false, from_below = false;
    double step = 0;
    Vector from;
    Object solid(Vector lo, Vector hi) {
        auto b = Invoke(actor, "AddComponentByClass")
                     .set("Class", keel::class_of("BoxComponent"))
                     .set("RelativeTransform", Transform((lo + hi) * 0.5))
                     .run()
                     .get<Object>();
        if (!b) throw keel::Error("cannot add a floor");
        b.call("SetBoxExtent", (hi - lo) * 0.5, false);
        b.call("SetCollisionProfileName", "BlockAll", false);
        return b;
    }
    static void touch(const Object& c, bool on) {
        c.call("SetCollisionEnabled", on ? "QueryAndPhysics" : "NoCollision");
    }
    void floors() {
        // steps and platform
        for (int i = 0; i < 3; ++i) solid({111 + 28. * i, 88, 252}, {195, 188, 285 + 33.5 * i});
        solid({195, 88, 378}, {400, 188, DECK});
        for (double y : {82., 190.}) solid({195, y, DECK}, {530, y + 4, DECK + 105});
        solid({526, 86, DECK}, {530, 190, DECK + 105});
        // keeps feet out of the opening unless they are on the ladder
        bar = solid({396, 86, DECK}, {400, 190, DECK + 130});
        bar.call("SetCollisionResponseToAllChannels", "ECR_Ignore");
        bar.call("SetCollisionResponseToChannel", "ECC_Pawn", "ECR_Block");
        block = solid({38, -99, LOW - 4},
            {326, 110,
                -134}); /* the cab, a little thicker than it is: closer than that the eye would look through the door */
        below = {solid({96, 98, LOW - 8}, {540, 192, LOW}), solid({38, -99, LOW - 8}, {326, 99, INSIDE}),
            solid({96, 190, LOW}, {540, 194, LOW + 200}), solid({330, 97, LOW}, {540, 101, LOW + 200}),
            solid({536, 98, LOW}, {540, 192, LOW + 200}), solid({96, 98, LOW}, {100, 192, LOW + 200})};
    }
    // the game's own climbing, on a ladder nobody sees behind the modelled one
    void build(Vector origin, double height) {
        floors();
        Vector top = origin + turn(Vector{LADDER, MID, DECK + 156}, 90);
        auto cls = keel::load("/Game/Blueprints/Props/BP_Ladder.BP_Ladder_C");
        if (!cls) throw keel::Error("cannot load the ladder");
        Transform t = at(top, {0, -90, 0});
        climb = Invoke(keel::statics("GameplayStatics"), "BeginDeferredActorSpawnFromClass")
                    .set("WorldContextObject", keel::world())
                    .set("ActorClass", cls)
                    .set("SpawnTransform", t)
                    .set("CollisionHandlingOverride", "AlwaysSpawn")
                    .run()
                    .get<Object>();
        climb.set("Height", Vector{0, 0, -height});
        Invoke(keel::statics("GameplayStatics"), "FinishSpawningActor")
            .set("Actor", climb)
            .set("SpawnTransform", t)
            .run();
        climb.call("SetActorHiddenInGame", true);
        down = true;
        set_down(false);
    }
    void solids() {
        for (auto& b : below) touch(b, down && !taken);
        touch(block, down && !taken && !passing);
    }
    void set_down(bool on) {
        if (on == down) return;
        down = on;
        solids();
        climb.call("SetActorEnableCollision", on);
    }
    // through: somebody walks through the door. seated: is carried by the crane, and must not be pushed out of a wall
    // or a floor
    void pass(bool through, bool seated = false) {
        if (through == passing && seated == taken) return;
        passing = through;
        taken = seated;
        solids();
    }
    void set_open(bool on) {
        if (on != open) {
            open = on;
            touch(bar, !on);
        }
    }
    void show() {
        double z = lift * lift * (3 - 2 * lift) * LIFT;
        low.put(Transform(Vector{0, 0, z}));
        for (int i = 0; i < 4; ++i) {
            double x = i & 1 ? 532 : 400, y = i & 2 ? 188 : 114;
            cables[i].put(between({x, y, DECK - 8}, {x, y, LOW + 95 + z}));
        }
    }
};

struct Rig {
    Way way;
    Object frame, upper, hook;
    std::map<std::string, Piece> part;
    std::vector<Piece> wheels, sheaves, ropes, pins;
    Glow lamp, cab_light, beacon;
    Object work, inside, eye, picture, screen, travel, hoist;
    bool dark = false;
    float travel_now = 0, hoist_now = 0;
    double since_picture = 0;
    int lit = -1;
    explicit operator bool() const { return (bool)upper; }

    static Object light(
        const Object& a, const char* cls, const Object& parent, Transform t, float power, float radius, keel::Color c) {
        auto l = Invoke(a, "AddComponentByClass")
                     .set("Class", keel::class_of(cls))
                     .set("bManualAttachment", true)
                     .set("RelativeTransform", t)
                     .run()
                     .get<Object>();
        attach(l, parent);
        Piece{l}.put(t);
        l.call("SetIntensityUnits", "Candelas");
        l.call("SetIntensity", power);
        l.call("SetAttenuationRadius", radius);
        l.call("SetLightColor", c, true);
        l.call("SetCastShadows", false);
        return l;
    }
    static void attach(const Object& c, const Object& parent) {
        Invoke(c, "K2_AttachToComponent")
            .set("Parent", parent)
            .set("LocationRule", "KeepRelative")
            .set("RotationRule", "KeepRelative")
            .set("ScaleRule", "KeepRelative")
            .run();
    }
    static Object loop(const char* n, const Object& parent) {
        auto s = keel::load(n);
        if (!s) return {};
        auto c = Invoke(keel::statics("GameplayStatics"), "SpawnSoundAttached")
                     .set("Sound", s)
                     .set("AttachToComponent", parent)
                     .set("bStopWhenAttachedToDestroyed", true)
                     .set("VolumeMultiplier", 0.f)
                     .set("PitchMultiplier", 1.f)
                     .run()
                     .get<Object>();
        if (c) c.call("Stop");
        return c;
    }
    // loops that follow the speed of a motor
    static void play(const Object& c, float& now, double volume, double pitch) {
        if (!c) return;
        float v = (float)volume;
        if (v < 0.03f) {
            if (now) {
                c.call("FadeOut", 0.25f, 0.f, "Linear");
                now = 0;
            }
            return;
        }
        if (!now || !c.call<bool>("IsPlaying")) {
            c.call("Play", 0.f);
            now = -1;
        }
        if (std::abs(v - now) > 0.02f) {
            c.call("SetVolumeMultiplier", v);
            c.call("SetPitchMultiplier", (float)pitch);
            now = v;
        }
    }
    void build(Vector at_, Vector folded, bool monitor) {
        remove();
        std::map<std::string, Object> mat;
        for (auto& p : PAINTS) mat[p.name] = paint(p);
        mat["chair"] = paint({"chair"});
        auto glow = [&](const char* n, keel::Color c, float power) {
            auto m = mat[n] = dynamic(LIGHT);
            m.call("SetVectorParameterValue", "Color", c);
            Glow g{m};
            g.set(power);
            return g;
        };
        lamp = glow("glow_lamp", {1, 0.86f, 0.62f, 1}, 0);
        cab_light = glow("glow_cab", {1, 0.8f, 0.55f, 1}, 0);
        beacon = glow("glow_beacon", {1, 0.3f, 0.02f, 1}, 0);
        glow("glow_dial", {0.1f, 1, 0.3f, 1}, 3);
        mat["glass"] = keel::load(GLASS);
        if (monitor)
            picture = Invoke(keel::statics("KismetRenderingLibrary"), "CreateRenderTarget2D")
                          .set("WorldContextObject", keel::world())
                          .set("Width", 528)
                          .set("Height", 360)
                          .set("Format", "RTF_RGBA8")
                          .run()
                          .get<Object>();
        if (picture) {
            auto m = mat["glow_screen"] = dynamic(
                "/Engine/EngineMaterials/Widget3DPassThrough_Opaque_OneSided.Widget3DPassThrough_Opaque_OneSided");
            m.call("SetTextureParameterValue", "SlateUI", picture);
            screen = m;
        } else
            mat["glow_screen"] = mat["rubber"]; // switched off
        auto add = [&](const Object& a, const char* n, const Object& parent = {}) {
            Piece p{keel::add_model(a, model().part(n), mat)};
            p.c.call("SetCollisionEnabled", "NoCollision");
            if (parent) attach(p.c, parent);
            return p;
        };
        frame = actor(at_);
        upper = actor(at_);
        hook = actor(at_);
        add(frame, "trolley");
        for (int i = 0; i < 16; ++i) wheels.push_back(add(frame, "wheel"));
        for (auto n : {"body", "beacon", "arm1", "arm2", "arm3", "carriage", "block", "cab", "door", "locker", "seat",
                 "stick_l", "stick_r", "btn_grab", "btn_park", "btn_horn", "btn_speed", "btn_stop", "sw_cab", "sw_work",
                 "sw_beacon", "wiper"}) {
            part[n] = add(upper, n);
            part[n].put(Transform(pivot(n)));
        }
        part["handle"] = add(upper, "handle", part["door"].c);
        for (int i = 0; i < 8; ++i)
            sheaves.push_back(add(upper, "sheave", part[i < 4 ? "carriage" : "block"].c)),
                ropes.push_back(add(upper, "rope"));
        add(hook, "spreader");
        for (int i = 0; i < 4; ++i) pins.push_back(add(hook, "pin"));
        way.actor = actor(folded);
        place(way.actor, folded, {0, 90, 0});
        way.actor.call("SetActorEnableCollision", true);
        add(way.actor, "way_top");
        way.low = add(way.actor, "way_low");
        for (int i = 0; i < 4; ++i) way.cables.push_back(add(way.actor, "rope"));
        way.build(folded, 850);
        auto& carriage = part["carriage"].c;
        work =
            light(upper, "SpotLightComponent", carriage, at({0, 0, -60}, {-90, 0, 0}), 0, 6000, {1, 0.93f, 0.82f, 1});
        work.call("SetUseInverseSquaredFalloff", false);
        work.call("SetLightFalloffExponent", 0.5f); /* as bright on the ground as at the hook */
        work.call("SetOuterConeAngle", 38.f);
        work.call("SetInnerConeAngle", 20.f);
        inside = light(
            upper, "PointLightComponent", part["cab"].c, Transform(Vector{170, 0, -185}), 0, 320, {1, 0.85f, 0.65f, 1});
        inside.call("SetCastShadows", true); /* or it shines through the roof */
        inside.call("SetSpecularScale", 0.2f);
        if (picture) {
            eye = Invoke(upper, "AddComponentByClass")
                      .set("Class", keel::class_of("SceneCaptureComponent2D"))
                      .set("bManualAttachment", true)
                      .set("RelativeTransform", Transform())
                      .run()
                      .get<Object>();
            attach(eye, carriage);
            Piece{eye}.put(at({0, 0, -62}, {-89.9, 0, 0}));
            eye.set("bCaptureEveryFrame", false);
            eye.set("bAlwaysPersistRenderingState", true); /* else no exposure: black without the work light */
            eye.set("bCaptureOnMovement", false);
            eye.set("CaptureSource", "SCS_FinalColorLDR");
            eye.set("FOVAngle", 62.0);
            eye.set("TextureTarget", picture);
            // a cheap camera
            std::string off;
            for (auto f : {"LumenGlobalIllumination", "LumenReflections", "ScreenSpaceReflections", "VolumetricFog",
                     "Cloud", "MotionBlur", "Bloom", "AmbientOcclusion", "DistanceFieldAO", "ContactShadows",
                     "DepthOfField", "LensFlares"})
                off += std::string(off.empty() ? "(" : ",") + "(ShowFlagName=\"" + f + "\",Enabled=False)";
            Invoke(eye, "SetShowFlagSettings").set("InShowFlagSettings", off + ")").run();
            eye.set("MaxViewDistanceOverride", 6000.f);
        }
        auto root = upper.get<Object>("RootComponent");
        travel = loop("/Game/Audio/SFX/World/Systems/Sys_Elevators/"
                      "SW_Sys_Platform_Horizontal_Loop_01.SW_Sys_Platform_Horizontal_Loop_01",
            root);
        hoist = loop(
            "/Game/Audio/SFX/World/Systems/Sys_Forklift/SW_Sys_Forklift_Tilt_Loop_Main.SW_Sys_Forklift_Tilt_Loop_Main",
            root);
    }
    // By day, or with the work light on, an ordinary picture. In the dark there is nothing but noise, so it switches
    // to night vision: the bare surfaces, dim.
    keel::Color tint{1, 1, 1, 1};
    // the monitor glows less at night, when eyes are used to the dark
    void look(bool night, bool lit) {
        bool d = night && !lit;
        if (d != dark) {
            dark = d;
            eye.set("CaptureSource", d ? "SCS_BaseColor" : "SCS_FinalColorLDR");
        }
        tint = d ? keel::Color{0.12f, 0.15f, 0.14f, 1} : keel::Color{1, 1, 1, 1};
        float k = night ? (d ? 0.025f : 0.10f) : lit ? 0.35f : 0.55f;
        if (screen && k != shown) {
            shown = k;
            screen.call("SetVectorParameterValue", "TintColorAndOpacity",
                d ? keel::Color{k * 0.85f, k, k * 0.92f, 1} : keel::Color{k, k, k, 1});
        }
    }
    float shown = -1;
    void power(bool on) { // the monitor is black without it
        if (screen && !on) screen.call("SetVectorParameterValue", "TintColorAndOpacity", keel::Color{0, 0, 0, 1});
        shown = -1;
    }
    void quiet() {
        play(travel, travel_now, 0, 1);
        play(hoist, hoist_now, 0, 1);
    }
    void remove() {
        keel::detail::safely([&] { quiet(); });
        for (auto* o : {&frame, &upper, &hook, &way.actor, &way.climb})
            if (*o) o->call("K2_DestroyActor");
        *this = {};
    }
};
