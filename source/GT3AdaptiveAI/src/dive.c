/* GT3 Adaptive AI - the dive: the car right behind you lunges for a place at a corner.
 *
 * At turn-in, with the attacker inside DiveRange behind you, it looks at the room you
 * leave (measured on the road surface by the hooks: kerbs are track, grass / gravel /
 * sand / no road are not):
 *   CLEAN DIVE      a car width + margin on the inside      -> late brake up the inside
 *   AROUND OUTSIDE  a car width + margin on the outside, and it is quicker -> round you
 *   RISKY DIVE      0.6 .. 1 car width on the inside       -> two wheels over the edge
 *   HOLD            otherwise
 * Every driver can make every move.  Boldness (bravery, aggression, a grudge, the last
 * laps) decides how often it commits and how small a gap it accepts; racecraft decides
 * how well it executes: the brake point (late and right, too late = runs wide, too early
 * = never gets alongside) and the line (holds its side, or drifts into you / leaves the
 * door open).  Going off is punished by the game's own grass and gravel, a botched dive
 * that hits you by the stewards. */
#include "core.h"
#include <math.h>
#include <stdio.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static double unit(unsigned h) { return (h & 0xFFFFFF) / (double)0x1000000; }

static const char *MOVE[] = { "-", "clean dive up the inside", "around the outside", "risky dive", "hold" };
const char *dive_move_name(int m) { return MOVE[m < 0 || m > 4 ? 0 : m]; }

double dive_boldness(AiCore *k, int i)
{
    AiChar *h = &k->ch[i];
    double b = 0.55 * h->B + 0.35 * h->A + 0.10;
    if (h->nemesis || h->grudge > 1.0) b += 0.15;
    int p = k->player;
    if (p >= 0 && k->totalLaps > 0 && k->car[p].countedLaps >= k->totalLaps - 1) b += 0.15;   /* last lap */
    return clampd(b, 0.0, 1.0);
}

double dive_racecraft(AiCore *k, int i) { return clampd(k->ch[i].R, 0.0, 1.0); }

/* the room on side s (+1 left of the attacker's heading line, -1 right) */
static double room(AiCar *c, int s) { return s > 0 ? c->roomL : c->roomR; }

static void finish(AiCore *k, int i, const char *how)
{
    AiCar *c = &k->car[i];
    k->log("dive: car %d %s (%s)", i, how, dive_move_name(c->diveMove));
    if (c->diveMove >= 1 && c->diveMove <= 3) {
        if (how[0] == 'c') k->divesWon++;
    }
    c->diveMove = 0; c->diveUntil = 0;
    c->evUntil = k->now;                      /* the brake-point change ends with the move */
}

/* Called from ai_block_offset while car i is attacking you from behind.
 * playerLine: your offset from i's line (+ left); turnSide: inside of the turn (+1 left,
 * -1 right, 0 none); gap: m (<0: i is behind you); aiClosing: km/h (+: i catching you).
 * 1: the dive owns the line (*want, *lim, *wide set). */
int dive_line(AiCore *k, int i, double playerLine, int turnSide, double gap, double aiClosing,
              double *want, double *lim, double *wide)
{
    const AiConfig *g = &k->cfg;
    AiCar *c = &k->car[i];
    int p = k->player;
    if (!g->dive || p < 0 || i == p || !c->isAI) return 0;
    double now = k->now, carW = g->carWidth;

    /* a move in progress */
    if (c->diveMove >= 1 && c->diveMove <= 3) {
        AiCar *pc = &k->car[p];
        if (c->D > pc->D + g->carLength) { finish(k, i, "completed the pass"); return 0; }
        if (c->wasOut) { finish(k, i, "went off"); return 0; }
        if (c->turning) { c->diveTurned = 1; c->diveExitT = now; }
        if (now > c->diveUntil || (c->diveTurned && !c->turning && now - c->diveExitT > g->diveExitHold * 1000.0)) {
            finish(k, i, "was held off");
            /* poor racecraft: runs wide on the exit of the failed lunge */
            if (unit(hash3((unsigned)i, c->diveEp, 0x5EEDu)) < 0.6 * (1.0 - dive_racecraft(k, i)))
                *wide = -c->diveSide * g->pressureWide * 1.5;
            return 0;
        }
        if (c->slipUntil < now + 500.0) c->slipUntil = now + 500.0;   /* the attack lasts while the move does */
        double r = room(c, c->diveSide);
        double reach;
        if (c->diveMove == 3) reach = fmin(1.1 * carW, r + 0.5 * carW);   /* two wheels off */
        else reach = fmin(c->diveMove == 2 ? 1.15 * carW : 1.1 * carW, r);
        if (reach < 0.6 * carW) reach = 0.6 * carW;
        *lim = 2.6 * carW;
        *want = clampd(playerLine + c->diveSide * (reach + c->diveErrLat), -*lim, *lim);
        return 1;
    }

    /* a new decision: once per corner, at turn-in, close behind you, room measured */
    if (!turnSide || !c->turning || gap >= 0 || -gap > g->diveRange) return 0;
    if (c->episode == c->diveEp || now - c->roomT > 400.0) return 0;
    c->diveEp = c->episode;
    double b = dive_boldness(k, i), R = dive_racecraft(k, i);
    double need = carW + g->diveMargin;
    double in = room(c, turnSide), out = room(c, -turnSide);
    unsigned e = c->episode;
    int move = 4;
    if (in >= need && unit(hash3((unsigned)i, e, 0xD1u)) < 0.45 + 0.50 * b) move = 1;
    else if (out >= need && aiClosing > 2.0 && unit(hash3((unsigned)i, e, 0xD2u)) < 0.15 + 0.45 * b) move = 2;
    else if (in < need && in >= g->diveRiskyMin * carW && unit(hash3((unsigned)i, e, 0xD3u)) < 0.05 + 0.55 * b) move = 3;
    k->divesTried += move != 4;
    if (move == 4) return 0;

    c->diveMove = move;
    c->diveSide = move == 2 ? -turnSide : turnSide;
    c->diveUntil = now + g->diveSeconds * 1000.0;
    c->diveTurned = 1; c->diveExitT = now;
    /* execution by racecraft */
    double craftErr = 1.0 - R;
    c->diveErrLat = (unit(hash3((unsigned)i, e, 0xE1u)) - 0.35) * 0.8 * craftErr;
    double brake;                                   /* % corner speed while the move lasts */
    if (unit(hash3((unsigned)i, e, 0xE2u)) < 0.6 * craftErr)
        brake = 4.0 + 4.0 * unit(hash3((unsigned)i, e, 0xE3u));         /* too late: runs wide */
    else if (unit(hash3((unsigned)i, e, 0xE4u)) < 0.5 * craftErr)
        brake = -3.0 * craftErr;                                         /* too early: no overlap */
    else
        brake = g->attackBoost * (0.5 + R);                              /* late and right */
    if (move == 2) brake += 1.0;                    /* carries speed round the outside */
    c->evMult = 1.0 + brake / 100.0;
    c->evUntil = c->diveUntil;
    k->log("dive: car %d %s, room in %.1f m out %.1f m, %.1f m behind (boldness %.2f, racecraft %.2f, brake %+.1f%%, line %+.2f m)",
           i, dive_move_name(move), in, out, -gap, b, R, brake, c->diveErrLat);
    return dive_line(k, i, playerLine, turnSide, gap, aiClosing, want, lim, wide);
}
