/* GT3 Adaptive AI - the rear-view mirror's zoom.
 *
 * The game draws the mirror with one fixed zoom: in its wide, short rectangle that is a
 * ~125 degree view across, so a car half a second back is a few pixels in the middle and
 * anything to the side is pulled out of shape.  Here the zoom follows the car that
 * matters: the nearest car behind you (with hysteresis) is framed at MirrorFrame of the
 * mirror's half width, so a car 0.5 s back fills a good part of it and reads as being
 * deep behind; a car on your bumper or alongside widens the view so it stays in it; with
 * nobody behind the mirror rests at MirrorZoomIdle.  The zoom only scales the picture
 * evenly (the aspect is the game's, unchanged), moves smoothly (critically damped, in
 * log steps, rate-limited), and never goes wider than the game's own. */
#include "core.h"
#include <math.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

void mirror_reset(MirrorZoom *z)
{
    z->logZ = log(z->idle > 1.0 ? z->idle : 1.0); z->vel = 0; z->target = -1; z->targetD = 0;
    z->hx = 0; z->hy = 0; z->px = 0; z->py = 0; z->hValid = 0; z->posValid = 0;
}

/* tanH0: the game's own half-width tangent of the mirror view; pos: [n][2] car positions
 * (the game's ground plane), valid[n]; me: your car; dt: s.  Returns the zoom multiplier. */
double mirror_zoom_step(AiCore *k, MirrorZoom *z, double tanH0, const float (*pos)[2],
                        const int *valid, int n, int me, double dt)
{
    const AiConfig *g = &k->cfg;
    double zmax = g->mirrorZoomMax < 1.0 ? 1.0 : g->mirrorZoomMax;
    double idle = clampd(g->mirrorZoomIdle, 1.0, zmax);
    z->idle = idle;
    if (g->mirrorZoom == 2) {                         /* fixed: one narrower view, no following */
        z->target = -1; z->targetD = 0;
        double f = clampd(g->mirrorFixedZoom, 1.0, 10.0);
        z->logZ = log(f); z->vel = 0;
        return f;
    }
    dt = clampd(dt, 0.0, 0.1);
    if (me < 0 || me >= n || !valid[me]) return exp(z->logZ);
    /* your heading from your own movement */
    double mx = pos[me][0], my = pos[me][1];
    if (!z->posValid) { z->px = mx; z->py = my; z->posValid = 1; }
    else {
        double dx = mx - z->px, dy = my - z->py, dl = sqrt(dx * dx + dy * dy);
        if (dl > 0.5 && dl < 60.0) {
            if (!z->hValid) { z->hx = dx / dl; z->hy = dy / dl; z->hValid = 1; }
            else { z->hx += (dx / dl - z->hx) * 0.5; z->hy += (dy / dl - z->hy) * 0.5; }
            z->px = mx; z->py = my;
        } else if (dl >= 60.0) { z->px = mx; z->py = my; }
    }
    double hl = sqrt(z->hx * z->hx + z->hy * z->hy);
    double want = idle;
    if (z->hValid && hl > 0.3) {
        double fx = z->hx / hl, fy = z->hy / hl;
        /* the nearest car behind, within range; keep the current one unless clearly beaten */
        int best = -1; double bestD = 1e9, bestLat = 0, curD = -1, curLat = 0;
        for (int j = 0; j < n; j++) {
            if (j == me || !valid[j]) continue;
            double dx = pos[j][0] - mx, dy = pos[j][1] - my;
            double along = dx * fx + dy * fy, lat = -dx * fy + dy * fx;
            if (along > -1.0) continue;                  /* not behind you */
            double D = -along;
            if (D > g->mirrorZoomRange || fabs(lat) > 12.0) continue;
            if (j == z->target) { curD = D; curLat = lat; }
            if (D < bestD) { bestD = D; best = j; bestLat = lat; }
        }
        if (z->target >= 0 && curD > 0 && !(best >= 0 && best != z->target && bestD < 0.85 * curD)) {
            best = z->target; bestD = curD; bestLat = curLat;
        }
        z->target = best; z->targetD = best >= 0 ? bestD : 0;
        if (best >= 0) {
            double frame = clampd(g->mirrorFrame, 0.2, 1.0);
            double need = (fabs(bestLat) + 1.3) / (bestD > 1.5 ? bestD : 1.5) / frame;
            want = clampd(tanH0 / need, 1.0, zmax);
        }
    }
    /* critically damped in log steps, rate-limited; widening (to keep a car that comes
     * alongside in view) three times as quick as closing in */
    double zt = log(want);
    int out = zt < z->logZ;
    double T = g->mirrorZoomTime > 0.05 ? g->mirrorZoomTime : 0.05;
    if (out) T /= 3.0;
    double w = 2.0 / T;
    double a = w * w * (zt - z->logZ) - 2.0 * w * z->vel;
    z->vel += a * dt;
    double rate = g->mirrorZoomRate > 0.05 ? g->mirrorZoomRate : 0.05;
    z->vel = clampd(z->vel, -3.0 * rate, rate);
    z->logZ += z->vel * dt;
    z->logZ = clampd(z->logZ, 0.0, log(zmax));
    return exp(z->logZ);
}
