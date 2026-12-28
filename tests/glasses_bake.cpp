// Host-only visibility bake. A hole is a front-facing source wall on a ray
// that reaches the sky in the packed scene. Model geometry only, without
// texture transparency or transient animation. See bake_glasses.py.
#include "world_fixture.hpp"
#include "horizontal.hpp"
#include <vector>
#include <algorithm>
#include <array>
#include <unordered_map>
#include <set>
#include <cstring>
using namespace fez;
using namespace std;
using P = array<float, 3>;
P point(Vec3 v) { return {v.x, v.y, v.z}; }
struct Rect {
    P lo, hi;
    int normal = 0, source = 0;
    int axis() const { return lo[0] == hi[0] ? 0 : lo[1] == hi[1] ? 1 : 2; }
};
struct Node {
    P lo, hi;
    int i, j, left, right;
};
vector<Node> tree;
vector<Rect> polygons;
int build(int i, int j) {
    Node b = {polygons[i].lo, polygons[i].hi, i, j, -1, -1};
    for (int k = i + 1; k < j; k++)
        for (int s = 0; s < 3; s++) {
            b.lo[s] = min(b.lo[s], polygons[k].lo[s]);
            b.hi[s] = max(b.hi[s], polygons[k].hi[s]);
        }
    if (j - i > 8) {
        int a = 0;
        for (int s = 1; s < 3; s++)
            if ((b.hi[s] - b.lo[s]) > b.hi[a] - b.lo[a])
                a = s;
        int m = (i + j) / 2;
        nth_element(polygons.begin() + i, polygons.begin() + m, polygons.begin() + j,
                    [a](const Rect &x, const Rect &y) { return x.lo[a] + x.hi[a] < y.lo[a] + y.hi[a]; });
        b.left = build(i, m);
        b.right = build(m, j);
    }
    tree.push_back(b);
    return int(tree.size()) - 1;
}
struct Ray {
    P o, d, inv;
    float actual = 500, nearest = 500;
    int miss = -1;
    void test(int i) {
        if (actual < 500)
            return;
        auto &b = tree[i];
        float t0 = .25f, t1 = max(actual, nearest);
        for (int s = 0; s < 3; s++) {
            float t = (b.lo[s] - o[s]) * inv[s], u = (b.hi[s] - o[s]) * inv[s];
            t0 = max(t0, min(t, u));
            t1 = min(t1, max(t, u));
            if (t1 < t0)
                return;
        }
        if (b.left >= 0) {
            test(b.left);
            test(b.right);
            return;
        }
        for (int k = b.i; k < b.j; k++) {
            auto &f = polygons[k];
            int a = f.axis();
            if (f.normal * d[a] > 0)
                continue;
            float t = (f.lo[a] - o[a]) * inv[a];
            if (t < .25f || t >= max(actual, nearest))
                continue;
            int x = (a + 1) % 3, y = (a + 2) % 3;
            float h = o[x] + t * d[x], v = o[y] + t * d[y];
            if (h < f.lo[x] || h > f.hi[x] || v < f.lo[y] || v > f.hi[y])
                continue;
            if (!f.source) {
                actual = t;
                return;
            }
            if (t < nearest) {
                nearest = t;
                miss = f.source;
            }
        }
    }
};
struct Raw {
    int16_t x0, y0, x1, y1, z, side, owner;
};
int main(int argc, char **argv) {
    assert(argc == 5 && atoi(argv[2]) > 0);
    const bool bake = string(argv[4]) == "bake";
    load(argv[1]);
    FILE *bundle = fopen((string(argv[1]) + "/perspective.bin").c_str(), "rb");
    assert(bundle);
    static horizontal::Data data;
    static vector<Vertex> vv(4 * horizontal::MaxQuads);
    static vector<unsigned> tex(512 * 512);

    for (unsigned id = 0; id < LocationCount; id++) {
        auto &r = g.levels[id];
        g.location = id;
        g.player.grounded = true;
        g.player.background = false;
        g.player.windup = false;
        auto &h = r.info;
        if (!r.outside() || id == AreaQuantum)
            continue;
        if (id % atoi(argv[2]) != unsigned(atoi(argv[3])))
            continue;
        // These use the full exterior sweep instead of a sparse visibility set.
        if (!strcmp(sceneFiles[id], "lighthouse") || !strcmp(sceneFiles[id], "globe") ||
            !strcmp(sceneFiles[id], "mine_a") || !strcmp(sceneFiles[id], "mine_wrap"))
            continue;
        polygons.clear();
        tree.clear();
        FILE *f = fopen((string(argv[1]) + "/" + sceneFiles[id] + ".bin").c_str(), "rb");
        assert(f);
        fseek(f, r.meshOffset, SEEK_SET);
        vector<Vertex> v(h.vertices);
        vector<uint16_t> ii(h.indices + h.walls * 6);
        assert(packed::mesh(f, r, v.data(), ii.data()));
        fclose(f);
        // Ignore any previous sparse bake when regenerating from current game data.
        for (unsigned j = 0; j < h.batches; j++) {
            const auto &group = r.batches[j];
            if (group.start >= r.quadIndices || (bake && (group.mask & 0x800)))
                continue;
            for (unsigned k = group.start; k < group.start + group.count; k += 6) {
                auto base = v.data() + k / 6 * 4;
                auto a = base[0], b = base[2];
                polygons.push_back({{min(a.x, b.x) / 64.f, min(a.y, b.y) / 64.f, min(a.z, b.z) / 64.f},
                                    {max(a.x, b.x) / 64.f, max(a.y, b.y) / 64.f, max(a.z, b.z) / 64.f}});
            }
        }
        auto vertical = polygons.size();
        horizontal::Header hd{};
        horizontal::Entry en{};
        assert(horizontal::locate(bundle, id, en));
        if (en.offset) {
            assert(horizontal::read(bundle, en, hd, data, vv.data(), tex.data(), r.bodyCount));
            for (unsigned n = 0; n < hd.models; ++n) {
                auto &m = data.models[n];
                for (unsigned i = m.first; i < m.first + m.count; i++) {
                    auto p = data.placements[i];
                    for (unsigned k = m.start; k < unsigned(m.start + m.quads); k++) {
                        auto a = vv[4 * k], b = vv[4 * k + 2];
                        polygons.push_back(
                            {{(p.x + min(a.x, b.x)) / 64.f, (p.y + a.y) / 64.f, (p.z + min(a.z, b.z)) / 64.f},
                             {(p.x + max(a.x, b.x)) / 64.f, (p.y + a.y) / 64.f, (p.z + max(a.z, b.z)) / 64.f},
                             m.up ? 1 : -1});
                    }
                }
            }
        }
        for (unsigned j = 0; j < h.batches; ++j) {
            const auto &b = r.batches[j];
            if (b.start < r.quadIndices || !b.mask)
                continue;
            for (unsigned k = b.start; k + 5 < b.start + b.count; k += 6) {
                P mn{500, 500, 500}, mx{-500, -500, -500};
                for (int u = 0; u < 6; u++) {
                    auto &p = v[b.page * PageSize + ii[k + u]];
                    P vec{p.x / 64.f, p.y / 64.f, p.z / 64.f};
                    for (int s = 0; s < 3; s++) {
                        mn[s] = min(mn[s], vec[s]);
                        mx[s] = max(mx[s], vec[s]);
                    }
                }
                if (mn[0] == mx[0] || mn[1] == mx[1] || mn[2] == mx[2])
                    polygons.push_back({mn, mx});
            }
        }
        // Compare coverage in integral trixels before projecting to floats.
        f = fopen(("walls/" + to_string(id) + ".bin").c_str(), "rb");
        assert(f);
        Raw q;
        auto canon = [](const Raw &q) {
            auto a = point(Room::unproject(q.side, q.x0, q.y0, q.z)),
                 b = point(Room::unproject(q.side, q.x1, q.y1, q.z));
            for (int s = 0; s < 3; s++)
                if (b[s] < a[s])
                    swap(a[s], b[s]);
            return Rect{a, b, q.side >= 2 ? -1 : 1, 0};
        };

        unordered_map<uint64_t, vector<pair<int, int>>> cover;
        auto key = [](int axis, int plane, int x) -> uint64_t {
            return (uint64_t(axis) << 48) | (uint64_t(plane + 32768) << 16) | unsigned(x + 32768);
        };
        auto add = [&](const Rect &a, int axis) {
            const int x = 2 - axis;
            for (int i = a.lo[x]; i < a.hi[x]; ++i)
                cover[key(axis, a.lo[axis], i)].emplace_back(a.lo[1], a.hi[1]);
        };
        auto isCovered = [&](const Rect &a, int axis) {
            const int x = 2 - axis;
            for (int i = a.lo[x]; i < a.hi[x]; i++) {
                auto it = cover.find(key(axis, a.lo[axis], i));
                if (it == cover.end())
                    return false;
                int y = a.lo[1];
                do {
                    int stop = y;
                    for (auto pair : it->second)
                        if (pair.first <= y && pair.second > stop)
                            stop = pair.second;
                    if (stop == y)
                        return false;
                    y = stop;
                } while (y < a.hi[1]);
            }
            return true;
        };
        for (int axis : {0, 2}) {
            vector<pair<int, Rect>> all;
            int ref = 0;
            rewind(f);
            for (unsigned j = 0; j < vertical; j++) {
                Rect a = polygons[j];
                if (a.axis() != axis)
                    continue;
                for (int k = 0; k < 3; k++) {
                    a.lo[k] *= 16;
                    a.hi[k] *= 16;
                }
                add(a, axis);
            }
            while (fread(&q, sizeof(q), 1, f) == 1) {
                ++ref;
                if ((q.side & 1 ? 0 : 2) != axis || q.owner)
                    continue;
                auto a = canon(q);
                if (!isCovered(a, axis))
                    all.push_back({ref, a});
            }
            cover.clear();
            // Do not request internal faces shared by two unmoving solids.
            for (int sign : {1, -1}) {
                for (auto &t : all)
                    if (t.second.normal == -sign)
                        add(t.second, axis);
                for (auto &t : all)
                    if (t.second.normal == sign && !isCovered(t.second, axis)) {
                        auto a = t.second;
                        for (int k = 0; k < 3; k++) {
                            a.lo[k] /= 16;
                            a.hi[k] /= 16;
                        }
                        a.source = t.first;
                        polygons.push_back(a);
                    }
                cover.clear();
            }
        }
        fclose(f);
        if (polygons.empty())
            continue;
        int root = build(0, polygons.size());

        set<int> keep;
        unsigned rays = 0, holes = 0;
        auto take = [&](P eye, P aim) {
            Ray ray{eye, aim, {}};
            for (int k = 0; k < 3; k++)
                ray.inv[k] = 1 / aim[k];
            ray.test(root);
            ++rays;
            if (ray.miss > 0 && ray.actual == 500) {
                keep.insert(ray.miss);
                ++holes;
            }
        };
        // A spherical Fibonacci grid avoids oversampling the poles.
        auto sky = [&](P eye, int samples) {
            float angle = 0;
            for (int j = 0; j < samples; j++) {
                float y = (j + .5f) * 1.97f / samples - .967f, r = sqrtf(1 - y * y);
                angle += 2.39996323f;
                if (angle > 6.2831853f)
                    angle -= 6.2831853f;
                P d = {r * sinf(angle), y, r * cosf(angle)};
                P p = eye;
                for (int k = 0; k < 3; k++)
                    p[k] -= d[k] * .10f;
                take(p, d);
            }
        };
        auto views = [&](P eye, bool stereo, bool diagonal = false) {
            const int width = diagonal ? 80 : 100;
            const float tangent = tanf(float(M_PI / 5));
            const float step = tangent / (width * .3f), pixel = tangent / 120.f;
            for (int a = 0; a < 4; ++a) {
                const float angle = (a + .5f) * float(M_PI / 2);
                auto pose = [&](float x, float y, float z) {
                    if (!diagonal)
                        return point(Room::unproject(a, x, y, z));
                    return P{x * cosf(angle) + z * sinf(angle), y, -x * sinf(angle) + z * cosf(angle)};
                };
                for (int l = 0; l < 3; l++) {
                    float pitch = l == 0 ? -.625f : l == 1 ? 0.f : .7f;
                    if (diagonal)
                        pitch = l == 0 ? -.56f : l == 1 ? .075f : .63f;
                    else if (stereo)
                        pitch = asinf(pitch);
                    float s = sinf(pitch), c = cosf(pitch);
                    P camera = pose(0, s * .1f, c * .1f);
                    for (int k = 0; k < 3; k++)
                        camera[k] += eye[k];
                    for (int e = stereo ? -1 : 0; e <= int(stereo); e += 2) {
                        P origin = pose(-e * 14.f * .25f * pixel, 0, 0);
                        for (int k = 0; k < 3; k++)
                            origin[k] += camera[k];
                        for (int x = 0; x < width; x++)
                            for (int y = 0; y < width * 3 / 5; y++) {
                                float u = (x + .5f - width / 2) * step, v = (y + .5f - width * .3f) * step;
                                take(origin, pose(u + e * 6.f * pixel, v * c - s, -c - v * s));
                            }
                    }
                }
            }
        };
        r.side = r.front();
        g.player.pos = h.spawn;
        if (!h.portals)
            views(point(g.sightPoint()), false);
        for (unsigned j = 0; j < h.portals; j++) {
            r.side = r.doors[j].side;
            g.player.pos = r.doorway(r.doors[j]);
            views(point(g.sightPoint()), false);
        }
        // Also exercise the actual camera after entry scripts and gravity.
        for (unsigned j = 0; j < h.portals; j++) {
            g.newGame();
            begin(id, j);
            g.history.global |= WorldHistory::FirstPerson;
            g.progress.hints |= 1u << MapHelp;
            g.player.pos = r.doorway(r.doors[j]);
            g.settleWater();
            g.entryActions();
            g.markGround();
            for (int t = 0; t < 180; t++)
                g.tick({});
            Input in{};
            in.view = true;
            g.tick(in);
            for (int t = 0; t < 35; t++)
                g.tick({});
            if (g.sight.active && g.sight.blend >= 1) {
                views(point(g.sightPoint()), true);
                views(point(g.sightPoint()), true, true);
            }
        }
        g.newGame();
        begin(id, 0);
        set<array<int, 3>> checked;

        r.side = r.front();
        g.player.pos = h.spawn;
        // Offset the head within the doorway. Narrow bevels may only be
        // exposed while walking from the door to the edge of a platform.
        for (unsigned j = 0; j <= h.portals; j++) {
            if (j < h.portals) {
                r.side = r.doors[j].side;
                g.player.pos = r.doorway(r.doors[j]);
            }
            auto eye = point(g.sightPoint());
            for (int k = 0; k < 4; k++) {
                float a = k * 1.57f + .6f;
                sky({eye[0] + .20f * cosf(a), eye[1] + .01f, eye[2] + .20f * sinf(a)}, 36000);
            }
            for (int k = 0; k < 3; k++) {
                float a = k * 2.13f;
                sky({eye[0] + .37f * cosf(a), eye[1] + .045f, eye[2] + .37f * sinf(a)}, 44000);
            }
        }
        unsigned entryHoles = holes;
        if (bake) {
            r.side = r.front();
            g.player.pos = h.spawn;
            sky(point(g.sightPoint()), 75000);
            for (unsigned j = 0; j < h.portals; j++) {
                r.side = r.doors[j].side;
                g.player.pos = r.doorway(r.doors[j]);
                auto o = point(g.sightPoint());
                sky(o, 160000);
                // Sample all potentially exposed vertical surfaces at sub-block resolution
                for (auto &q : polygons)
                    if (q.source && (o[q.axis()] - q.lo[q.axis()]) * q.normal > 0) {
                        P d;
                        for (float u : {0.12f, 0.5f, 0.88f})
                            for (float v : {0.08f, 0.5f, 0.92f}) {
                                float len = 0;
                                for (int k = 0; k < 3; k++) {
                                    d[k] = q.lo[k] + (q.hi[k] - q.lo[k]) * (k == 1 ? v : u) - o[k];
                                    len += d[k] * d[k];
                                }
                                if (len < .0225f)
                                    continue;
                                float inv = 1 / sqrtf(len);
                                P p = o;
                                for (int k = 0; k < 3; k++) {
                                    d[k] *= inv;
                                    p[k] -= d[k] * .1f;
                                }
                                take(p, d);
                            }
                    }
            }
            // Also sample ledges with headroom, once per half-block.
            for (unsigned side = 0; side < 4; side++) {
                auto range = r.views[side];
                r.side = side;
                for (unsigned u = 0; u < range.count; ++u) {
                    auto p = r.platforms[range.first + u];
                    if (!p.solid() || p.motion || p.shape() || p.harmful() || p.maskOnly() || p.thin() ||
                        p.hi - p.lo < .6f)
                        continue;
                    float x = (p.lo + p.hi) / 2;
                    bool ok = true;
                    for (unsigned j = 0; j < range.count; ++j) {
                        auto z = r.platforms[range.first + j];
                        if (!z.solid() || z.motion || z.shape() || z.maskOnly() || z.thin() ||
                            z.depth < p.depth - .5f)
                            continue;
                        if (z.lo >= x + .23f || z.hi <= x - .23f || z.bottom() >= p.y + 1.25f ||
                            z.y <= p.y + .01f)
                            continue;
                        ok = false;
                        break;
                    }
                    if (!ok)
                        continue;
                    g.player.pos = r.point(x, p.y, p.depth);
                    auto h = g.player.pos;
                    if (!checked.insert({int(2 * h.x), int(2 * h.y), int(2 * h.z)}).second)
                        continue;

                    const auto eye = point(g.sightPoint());

                    sky(eye, 3100);
                }
            }
        }
        fprintf(stderr, "%u %s rays=%u gaps=%u entry=%u selected=%zu\n", id, sceneFiles[id], rays, holes,
                entryHoles, keep.size());
        for (auto q : keep)
            printf("%u %d\n", id, q);
        fflush(stdout);
    }
    fclose(bundle);
}
