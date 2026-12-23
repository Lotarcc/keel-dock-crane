// Where the trolley, the turntable and the arm have to be so that the hook hangs over a point. No engine types, so it is tested on its own.
#pragma once
#include <algorithm>
#include <cmath>
struct Reach {
    double r_min = 400, r_max = 2940;      // from the turning axis to the hook
    double t_min = 220850, t_max = 222490; // run of the trolley along the boom (world y)
    // the arm passes the crane's own legs outside this corner; leg_x = 0: no legs
    double leg_x = 830, leg_y = 220850;
};
// trolley y, direction of the arm in degrees (0 = +x, 90 = +y), distance to the hook
struct Pose {
    double t = 0, yaw = 90, r = 400;
};
// u: hook x from the middle of the boom, v: hook y. False when the legs are in the way at any trolley position.
inline bool trolley(const Reach& q, double u, double v, double& t) {
    // straight across the boom if possible, else just far enough back
    double a = std::abs(u), want = v - std::sqrt(std::max(0.0, q.r_min * q.r_min - u * u));
    if (q.leg_x > 0 && v < q.leg_y) {
        if (a <= q.leg_x) return false;
        double k = q.leg_x / a;
        want = std::max(want, (q.leg_y - k * v) / (1 - k));
        if (want > q.t_max) return false;
    }
    t = std::clamp(want, q.t_min, q.t_max);
    return true;
}
// Solves for a point, or for the nearest one the arm can reach, which is written back.
inline bool fit(const Reach& q, double& u, double& v, Pose& p) {
    for (int i = 0; i < 4; ++i) {
        double t;
        if (!trolley(q, u, v, t)) return false;
        double y = v - t, r = std::hypot(u, y);
        if (r < 1) return false;
        if (r >= q.r_min - 1e-3 && r <= q.r_max + 1e-3) {
            p = {t, std::atan2(y, u) * 57.295779513082321, r};
            return true;
        }
        double k = std::clamp(r, q.r_min, q.r_max) / r;
        u *= k;
        v = t + y * k;
    }
    return false;
}
// How much of a step of the hook (0..1) keeps the turntable and the trolley within what they can do in that time. Near the corner of the legs a small step needs a lot of both.
inline double pace(
    const Reach& q, const Pose& now, double u, double v, double du, double dv, double turn_max, double roll_max) {
    double f = 1;
    for (int i = 0; i < 12; ++i) {
        double x = u + du * f, y = v + dv * f;
        Pose p;
        if (!fit(q, x, y, p)) return f;
        double a = std::abs(std::remainder(p.yaw - now.yaw, 360.0)), t = std::abs(p.t - now.t),
               g = std::min(turn_max / std::max(1e-9, a), roll_max / std::max(1e-9, t));
        if (g >= 0.999) return f;
        f *= std::max(0.02, std::min(g, 0.9));
    }
    return 0;
}
struct Flat {
    double x, y;
};
inline double gap(Flat a, Flat b, Flat c, Flat d) { // between two lines on the ground plan
    auto far_ = [](Flat p, Flat s, Flat e) {
        double x = e.x - s.x, y = e.y - s.y, l = x * x + y * y,
               k = l > 0 ? std::clamp(((p.x - s.x) * x + (p.y - s.y) * y) / l, 0.0, 1.0) : 0;
        return std::hypot(p.x - s.x - k * x, p.y - s.y - k * y);
    };
    auto side = [](Flat p, Flat q, Flat r) { return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); };
    if (side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0) return 0;
    return std::min({far_(a, c, d), far_(b, c, d), far_(c, a, b), far_(d, a, b)});
}
