#pragma once
// The player's own body in the cab, much as the game does it with its vehicles: it is put on the seat every frame, its animation gets the layer of a seated
// pilot, and that layer takes the hands to two places it is told.
#include "rig.h"
struct Body {
    static constexpr const char* DRIVER =
        "/Game/Characters/Mannequins/Animations/ABP_Manny_GyroCopter.ABP_Manny_GyroCopter_C";
    Object pawn, pose, second;
    bool sits = false, free_turn = false;
    int weapon = -1;
    Vector from;
    double from_yaw = 0;
    static double soft(double t) {
        t = std::clamp(t, 0., 1.);
        return t * t * (3 - 2 * t);
    }
    static Object holster(const Object& p) {
        return p && p.has("WeaponHolsterComponent") ? p.get<Object>("WeaponHolsterComponent") : Object{};
    }
    void begin(const Object& p) {
        *this = {};
        pawn = p;
        if (auto h = holster(p)) {
            weapon = h.call<int>("GetActiveSlot");
            if (weapon >= 0) h.call<bool>("SetActiveSlot", -1, false);
        }
    }
    bool walk(Vector way, double left) const { // the game's own walking. In world directions
        if (left < 7) return true;
        Invoke(pawn, "AddMovementInput")
            .set("WorldDirection", way * (1 / left))
            .set("ScaleValue", (float)std::clamp(left / 90, 0.3, 0.5))
            .set("bForce", true)
            .run();
        return false;
    }
    void layer(bool on) {
        auto m = pawn.get<Object>("Mesh"), c = keel::load(DRIVER);
        if (!m || !c) return;
        m.call(on ? "LinkAnimClassLayers" : "UnlinkAnimClassLayers", c);
        pose = {};
        if (on)
            for (auto& o : keel::find_all("ABP_Manny_GyroCopter_C"))
                if (o.path().starts_with(m.path() + ".")) pose = o;
    }
    // in the world. The game takes them from its own vehicle, and this is none
    void hands(const Transform& left, const Transform& right) const {
        if (pose) {
            pose.set("Left Hand", left);
            pose.set("Right Hand", right);
        }
    }
    // The character has a second body in the physics world which the game keeps together with the first. It has to
    // stay switched on: without collision
    // it falls through the world and takes the player along. So it only stops touching things, and is put where the
    // player is.
    void ghost(bool on) {
        if (auto b = second = keel::find((pawn.path() + ".CollisionCylinderPhysical").c_str())) {
            if (on)
                b.call("SetCollisionResponseToAllChannels", "ECR_Ignore");
            else
                b.call("SetCollisionProfileName", "Pawn", true);
        }
    }
    void sit(Vector at, double yaw) { // at, yaw: where it stands, in cab coordinates
        from = at;
        from_yaw = yaw;
        if (sits) return;
        sits = true;
        auto m = pawn.get<Object>("CharacterMovement");
        m.call("StopMovementImmediately");
        m.call("DisableMovement");
        ghost(true);
        free_turn = pawn.get<bool>("bUseControllerRotationYaw");
        pawn.set("bUseControllerRotationYaw", false);
        layer(true);
    }
    void turn_mesh(double yaw) const {
        if (auto m = pawn.get<Object>("Mesh"))
            Invoke(m, "K2_SetRelativeRotation")
                .set("NewRotation", Rotator{0, yaw - 90, 0})
                .set("bTeleport", true)
                .run();
    }
    // the game remembers which way the character faces and turns it back every frame unless it walks, so the visible
    // body is turned inside it
    void put(Vector p, double yaw) const {
        auto r = facing(pawn);
        place(pawn, p, r);
        turn_mesh(yaw - r.yaw);
        if (second) {
            Invoke(second, "K2_SetWorldLocationAndRotation")
                .set("NewLocation", p)
                .set("NewRotation", r)
                .set("bTeleport", true)
                .run();
            Invoke(second, "SetPhysicsLinearVelocity").set("NewVel", Vector{}).run();
        }
    }
    void rise() { // back to walking
        if (!sits) return;
        sits = false;
        if (!pawn) return;
        layer(false);
        ghost(false);
        turn_mesh(0);
        pawn.set("bUseControllerRotationYaw", free_turn);
        pawn.get<Object>("CharacterMovement").call("SetMovementMode", "MOVE_Walking", 0);
    }
    void end() {
        rise();
        if (weapon >= 0)
            if (auto h = holster(pawn)) h.call<bool>("SetActiveSlot", weapon, false);
        *this = {};
    }
};
