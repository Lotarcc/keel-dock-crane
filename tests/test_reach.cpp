// Offline test of the arm: does it reach what it should, smoothly and clear of the gantry's legs.
#include "../src/power.h"
#include "../src/reach.h"
#include <algorithm>
#include <cstdio>
static int ran, failed;
static void check(const char* what, bool ok) {
    ++ran, failed += !ok;
    if (!ok) printf("FAIL  %s\n", what);
}
static bool near_(double a, double b, double e = 1e-6) { return std::abs(a - b) < e; }
int main() {
    Reach q;
    int bad = 0, solved = 0;
    Pose p;
    for (double x = -3500; x <= 3500; x += 70)
        for (double y = 217000; y <= 226500; y += 70) {
            double u = x, v = y;
            if (!fit(q, u, v, p)) continue;
            ++solved;
            double a = p.yaw / 57.295779513082321;
            // the arm really ends at the hook
            if (!near_(p.r * std::cos(a), u, 1e-3) || !near_(p.t + p.r * std::sin(a), v, 1e-3)) ++bad;
            // within its limits
            if (p.t < q.t_min || p.t > q.t_max || p.r < q.r_min - 0.01 || p.r > q.r_max + 0.01) ++bad;
            // and passes outside the legs
            if (v < q.leg_y && !near_(u, 0)) {
                double at = p.t + (v - p.t) * q.leg_x / std::abs(u);
                if (std::abs(u) <= q.leg_x || at < q.leg_y - 0.01) ++bad;
            }
        }
    check("the crane arm meets the hook, in its limits, clear of the legs", solved > 5000 && !bad);
    double u = 300, v = 219000;
    check("no reaching between the legs", !fit(q, u, v, p));
    u = 0, v = 227000;
    check("a point too far away becomes the nearest one",
        fit(q, u, v, p) && near_(u, 0, 1e-6) && near_(v, q.t_max + q.r_max, 0.01));
    double jump = 0;
    Pose last;
    u = 1000, v = 224000;
    fit(q, u, v, last);
    for (int i = 0; i < 2000; ++i) {
        double k = i / 2000., a = 1000 - 2000 * k, b = 224000 + 500 * std::sin(k * 9);
        if (!fit(q, a, b, p)) {
            jump = 1e9;
            break;
        }
        jump = std::max(jump, std::abs(p.t - last.t) + std::abs(p.yaw - last.yaw));
        last = p;
    }
    check("small steps of the hook are small steps of the arm", jump < 10);
    // round the corner of the legs, a frame at a time: never faster than the motors, and it gets there
    u = 1500;
    v = 221500;
    fit(q, u, v, last);
    int frames = 0;
    double fastest = 0;
    for (; frames < 4000 && v > 220000; ++frames) {
        double du = u > 900 ? -10 : 0, dv = u > 900 ? 0 : -10, f = pace(q, last, u, v, du, dv, 0.6, 15);
        double x = u + du * f, y = v + dv * f;
        if (!fit(q, x, y, p)) break;
        fastest = std::max({fastest, std::abs(p.yaw - last.yaw) / 0.6, std::abs(p.t - last.t) / 15});
        u = x;
        v = y;
        last = p;
    }
    check("the arm keeps its pace round the legs", fastest < 1.01 && frames < 4000);
    Reach open;
    open.leg_x = 0;
    u = 0;
    v = 219000;
    check("a crane without legs reaches between them", fit(open, u, v, p) && near_(u, 0) && near_(v, 219000));
    check("a step out of reach is left to the caller", near_(pace(q, last, 840, 220000, -200, 0, 1, 1), 1));
    check("distance between two arms",
        near_(gap({0, 0}, {10, 0}, {0, 5}, {10, 5}), 5) && gap({0, 0}, {10, 10}, {0, 10}, {10, 0}) == 0 &&
            near_(gap({0, 0}, {10, 0}, {13, 4}, {13, 9}), 5) && near_(gap({0, 0}, {0, 0}, {3, 4}, {3, 4}), 5));
    using power::waits_only_for;
    const char
        *hall = R"((("", (Requirements=(("Main_A", 1.000000))))))",
        *lit = R"((("", (bFilled=True,Requirements=(("Main_A", 1.000000)),RequirementsFills=(("Main_A", 1.000000))))))",
        *office = R"((("", (Requirements=(("Main_A", 1.000000),("Office", 1.000000))))))";
    check("a hall that waits for the main switch", waits_only_for(hall, "Main_A") && waits_only_for(lit, "Main_A"));
    check("a room with its own switch does not count", !waits_only_for(office, "Main_A"));
    check("another switch does not count", !waits_only_for(hall, "Main") && !waits_only_for(hall, "Main_B"));
    check("a room without a switch does not count", !waits_only_for("", "Main_A") && !waits_only_for("()", "Main_A"));
    printf("%d checks, %d failed\n", ran, failed);
    return failed != 0;
}
