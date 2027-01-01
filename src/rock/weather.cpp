#include "rock/weather.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "core/cube.hpp"
#include "flow/flow_model.hpp"
#include "flow/solver.hpp"
#include "rock/locked_air.hpp"

namespace ecumene::rock {

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr int WIND_N = 128, AIR_N = 256;
constexpr double DAYS = 45;          // from still, even air: eddies fill in some two weeks, vapour forgets its start in ten days
constexpr double STEP_DAYS = 0.05;
constexpr double CYCLONE_DAYS = 5;   // a tropical cyclone's age
constexpr double STORM_REACH = 0.14;  // radians, on Earth: some 900 km (as the eddies' size elsewhere)
constexpr double OWN = 0.3;          // how far a place is judged by its surroundings, the rest by the world (ours)
constexpr double CALM = 0.12;        // sd of the world's: less than this is calm air, and stays so (ours)
constexpr float JET = 0.5f;          // the flow's fastest wind, radians per time unit

// The mean over `width` cells each way, across the faces' edges: each face is read on a little beyond them.
std::vector<float> smooth(const std::vector<float> &v, int n, int width)
{
    const int r = width / 2, m = n + 4 * r;   // room for two passes
    std::vector<float> out(v.size()), a(std::size_t(m) * m), b(a.size());
    for (int f = 0; f < 6; f++) {
        for (int j = 0; j < m; j++)
            for (int i = 0; i < m; i++) {
                const int x = i - 2 * r, y = j - 2 * r;
                int g = f, gi = x, gj = y;
                if (x < 0 || y < 0 || x >= n || y >= n) {
                    const FacePoint p = cube_face_point(cube_texel_direction(f, x, y, n));
                    g = p.face, gi = std::clamp(int((p.a * 0.5 + 0.5) * n), 0, n - 1), gj = std::clamp(int((p.b * 0.5 + 0.5) * n), 0, n - 1);
                }
                a[std::size_t(j) * m + i] = v[(std::size_t(g) * n + gj) * n + gi];
            }
        for (int pass = 0; pass < 4; pass++) {   // along, across, and again, so the box leaves no edges of its own
            const std::size_t step = pass % 2 ? m : 1, line = pass % 2 ? 1 : m;
            for (int k = 0; k < m; k++) {
                double s = 0;
                const auto at = [&](int i) -> float & { return a[std::size_t(k) * line + std::size_t(std::clamp(i, 0, m - 1)) * step]; };
                for (int i = -r; i <= r; i++)
                    s += at(i);
                for (int i = 0; i < m; i++) {
                    b[std::size_t(k) * line + std::size_t(i) * step] = float(s / (2 * r + 1));
                    s += at(i + r + 1) - at(i - r);
                }
            }
            a.swap(b);
        }
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++)
                out[(std::size_t(f) * n + j) * n + i] = a[std::size_t(j + 2 * r) * m + i + 2 * r];
    }
    return out;
}
}   // namespace

double steering_wind(double lat_deg, double hadley_deg, double contrast)
{
    // About 600 hPa over Earth, by latitude over the Hadley cell's edge:
    // easterly trades, westerlies strongest half as far again, weak beyond;
    // a fast spinner has more such belts on the way to its poles.
    static constexpr double U[] = {-5, -4.5, 6, 15, 8, 1};   // every half cell
    const double x = std::abs(lat_deg) / hadley_deg * 2;
    double u;
    if (x < 5) {
        const int k = int(x);
        const double t = x - k, s = t * t * (3 - 2 * t);
        u = U[k] + (U[k + 1] - U[k]) * s;
    } else {
        u = 1 + 5 * std::sin((x - 5) * PI / 2);
    }
    const double polar = std::clamp((90 - std::abs(lat_deg)) / 15, 0.0, 1.0);
    return u * polar * (u > 0 ? contrast : 1);
}

Weather run_weather(Device &device, const WeatherInput &in)
{
    flow::FlowParams fp;
    fp.seed = uint32_t(in.seed ^ (in.seed >> 32));
    double fastest = 0;
    const double wave = wave_reach(in.radius_km, in.rotation_h), spun = in.locked ? spin_rules(wave) : 1;
    for (int lat = -90; lat <= 90; lat += 3) {
        double u = steering_wind(lat - in.shift_deg * 0.5, in.hadley_deg, in.contrast);
        if (in.locked)   // no trades: storm belts if it spins fast enough, and an equator the waves from noon drive eastward (Showman and Polvani 2011; its speed is ours)
            u = spun * std::max(u, 0.0) + (3 + 9 * spun) * std::exp(-std::pow(lat * PI / 180 / std::clamp(1.2 * wave, 0.25, 1.0), 2)) * std::cos(lat * PI / 180);
        fp.jetStops.push_back({float(lat), float(u)});
        fastest = std::max(fastest, std::abs(u));
    }
    const double unit_s = JET * in.radius_km * 1000 / fastest, unit_days = unit_s / 86400;
    fp.jetSpeed = JET;
    fp.solver = true;
    fp.storms = 0, fp.smallVortices = 0;
    fp.eddySize = float(std::clamp(1.2 * in.eddy, 0.5, 4.0));   // cells of the storm tracks, ~1000 km on Earth
    fp.eddyAmp = float(13 / fastest);
    if (in.locked)   // a slow spinner has no storm belts to make them, and broad ones gather more speed for the same push
        fp.eddyAmp *= float((0.3 + 0.7 * spun) / std::max(1.0, in.eddy * in.eddy));
    fp.eddyRate = 0.8f;
    fp.eddySizeTail = 0.5f;
    fp.intermittency = 0.5f;
    // Easterly waves in the trades, some 3000 km long on Earth, drifting west
    // with them: they bend the rain belt and draw its cloud out north and south.
    for (int s = -1; s <= 1 && !in.locked; s += 2) {
        const double lat = in.shift_deg + s * 0.3 * in.hadley_deg, turn = 2 * PI * std::cos(lat * PI / 180);
        for (int k = 0; k < 2; k++) {
            const double m = std::max(1.0, std::round(turn / (0.5 * in.eddy) * (k ? 0.6 : 1.0) + (s > 0 ? 1 : 0)));
            fp.waveTrains.push_back({float(lat), float(m), float((k ? 2.5 : 3.5) / fastest), 0.0f, float(0.35 * in.hadley_deg), 1.0f});
        }
    }
    // The storm belts' long waves, some 4000 to 7000 km from trough to trough on Earth: the storms
    // ride on them, and the air they draw poleward and back is drawn out into fronts. Three lengths at once, so they gather in some longitudes and die away in others.
    for (int s = -1; s <= 1 && spun > 0.05; s += 2) {
        const double lat = std::clamp(in.shift_deg * 0.3 + s * 1.5 * in.hadley_deg, -62.0, 62.0), turn = 2 * PI * std::cos(lat * PI / 180);
        static constexpr double LONG[] = {1.0, 0.8, 0.55}, MS[] = {10, 9, 7};
        for (int k = 0; k < 3; k++) {
            const double m = std::max(2.0, std::round(turn / (0.95 * in.eddy * LONG[k])) + (s > 0 ? k : 0));
            fp.waveTrains.push_back({float(lat), float(m), float(spun * MS[k] * std::sqrt(in.contrast) / fastest), 0.0f, float(0.6 * in.hadley_deg), float(0.45 + 0.1 * k)});
        }
    }
    fp.planetOmega = float(2 * PI / (in.rotation_h * 3600) * unit_s);
    flow::FlowModel model;
    model.init(fp);
    model.advance(float(4 * (1 + fp.seed % 1021)));   // the eddies' places go by the time alone (beltEddies): each seed has its own
    flow::SolverParams sp;
    sp.res = WIND_N;
    sp.deformRadius = float(std::clamp(0.1 * in.eddy, 0.02, 2.0));   // the whole depth's, some twice an eddy's
    sp.dragTime = float(3 / unit_days);
    sp.jetSpeed = JET;
    sp.force = float(unit_days / 1.5 * std::max(1.0, in.eddy));   // broad eddies are few: each must turn harder
    flow::Solver solver(device, sp);
    Buffer jet(device, model.jetTable().size() * sizeof(float)), palette(device, model.paletteTable().size() * sizeof(float)),
        block(device, sizeof(flow::FlowUBO));
    jet.upload(model.jetTable());
    palette.upload(model.paletteTable());

    const std::size_t cells = std::size_t(6) * AIR_N * AIR_N;
    Buffer place(device, cells * 16), steady(device, in.locked ? cells * 16 : 16);
    LockedAir noon;
    if (in.locked) {
        noon = locked_air({in.radius_km, in.rotation_h, in.insolation, in.bar}, AIR_N);
        steady.upload(noon.aloft);
    } else {
        steady.upload(std::vector<float>(4, 0.0f));
    }
    std::unique_ptr<Buffer> air[2] = {std::make_unique<Buffer>(device, cells * 16), std::make_unique<Buffer>(device, cells * 16)};
    {
        Kernel::Layout l;
        l.read_buffers = 5, l.buffers = 1, l.uniforms = 1;
        Kernel kernel(device, "weather_place", l);
        struct {
            int32_t n;
            float sea, hadley, shift, monsoon, season_step, locked;   // locked: how fast its air sinks, 5 days being 1
            float pad = 0;
        } u{in.n, float(in.sea_km), float(in.hadley_deg), float(in.shift_deg), float(in.monsoon), float(in.season_step), float(in.locked ? 5 * noon.rise_per_day : 0)};
        Bindings b;
        b.read_buffers = {in.height, in.flood, in.climate, in.table, &steady};
        b.buffers = {&place};
        b.uniforms = {{&u, sizeof u}};
        kernel.run_all_faces(b, AIR_N);
        const std::vector<float> p = place.read<float>();
        std::vector<float> start(cells * 4, 0.0f);
        for (std::size_t t = 0; t < cells; t++)
            start[t * 4] = 0.6f * std::exp(p[t * 4]), start[t * 4 + 3] = p[t * 4];
        air[0]->upload(start);
    }
    Kernel::Layout l;
    l.read_buffers = 4, l.buffers = 1, l.uniforms = 1;
    Kernel kernel(device, "weather_step", l);
    const int steps = int(DAYS / STEP_DAYS), substeps = std::max(1, int(std::ceil(STEP_DAYS / unit_days / 0.03)));
    int cur = 0;
    for (int s = 0; s < steps; s++) {
        const float dt = float(STEP_DAYS / unit_days / substeps);
        for (int k = 0; k < substeps; k++) {
            model.advance(dt);
            flow::FlowUBO ubo;
            std::memset(&ubo, 0, sizeof ubo);
            model.pack(ubo);
            block.upload(&ubo, sizeof ubo);
            solver.step(dt, jet, palette, block);
        }
        if (s * STEP_DAYS < DAYS - 30)   // the wind first
            continue;
        struct {
            int32_t wind_n;
            float days, units, time, cells;
            uint32_t seed;
            int32_t cyclones;
            float grown, ms, locked, spun, reach;
            float cyclone[4][4];
        } u{WIND_N, float(STEP_DAYS), float(STEP_DAYS / unit_days), float(s * STEP_DAYS), float(in.radius_km / 260), fp.seed,
            int32_t(std::min<std::size_t>(in.cyclones.size(), 4)), float(std::clamp((s * STEP_DAYS - (DAYS - CYCLONE_DAYS)) / 2, 0.0, 1.0)),
            float(unit_s / (in.radius_km * 1000)), float(in.locked ? 1 : 0), float(spun), float(0.157 * in.eddy), {}};
        for (int k = 0; k < u.cyclones; k++) {
            const auto &c = in.cyclones[std::size_t(k)];
            u.cyclone[k][0] = float(c.c.x), u.cyclone[k][1] = float(c.c.y), u.cyclone[k][2] = float(c.c.z), u.cyclone[k][3] = float(c.radius);
        }
        Bindings b;
        b.read_buffers = {&place, &solver.wind(), air[cur].get(), &steady};
        b.buffers = {air[1 - cur].get()};
        b.uniforms = {{&u, sizeof u}};
        kernel.run_all_faces(b, AIR_N);
        cur = 1 - cur;
    }

    // How each place stands against its latitude (on a locked world, its distance from noon): the climate says how cloudy
    // a belt is (rock_clouds.comp), the weather where in it the cloud lies.
    Weather w;
    w.n = AIR_N;
    const std::vector<float> a = air[cur]->read<float>(), p = place.read<float>();
    constexpr int BANDS = 45;
    double sum[2][BANDS] = {}, square[2][BANDS] = {}, area[BANDS] = {}, whole_mean[2] = {};
    std::vector<double> where(cells);
    w.cloud.resize(cells * 2), w.towers.resize(cells * 2);
    std::size_t t = 0;
    for (int f = 0; f < 6; f++)
        for (int j = 0; j < AIR_N; j++)
            for (int i = 0; i < AIR_N; i++, t++) {
                const Vec3 d = cube_texel_direction(f, i, j, AIR_N);
                const double most = std::exp(p[t * 4]), rh = a[t * 4] / most, cloud = a[t * 4 + 1] / most;
                w.towers[t * 2] = float(std::sqrt(cloud)), w.towers[t * 2 + 1] = a[t * 4 + 2];
                w.cloud[t * 2] = float(rh + 1.5 * std::sqrt(cloud)), w.cloud[t * 2 + 1] = float(rh);
                where[t] = std::clamp((std::asin(std::clamp(in.locked ? d.x : d.y, -1.0, 1.0)) / PI + 0.5) * BANDS - 0.5, 0.0, BANDS - 1.001);
                const double s = cube_texel_solid_angle(i, j, AIR_N);
                const int k = int(where[t] + 0.5);
                area[k] += s;
                for (int c = 0; c < 2; c++)
                    whole_mean[c] += s * w.cloud[t * 2 + std::size_t(c)] / (4 * PI), sum[c][k] += s * w.cloud[t * 2 + std::size_t(c)], square[c][k] += s * w.cloud[t * 2 + std::size_t(c)] * w.cloud[t * 2 + std::size_t(c)];
            }
    for (int c = 0; c < 2; c++) {
        double mean[BANDS], own_sd[BANDS], spread = 0, all = 0;
        for (int k = 0; k < BANDS; k++) {   // over a few bands, so no belt has a ruled edge
            double s = 0, q = 0, ar = 0;
            for (int o = -3; o <= 3; o++)
                if (k + o >= 0 && k + o < BANDS)
                    s += sum[c][k + o], q += square[c][k + o], ar += area[k + o];
            mean[k] = s / ar;
            own_sd[k] = q / ar - mean[k] * mean[k];
            spread += area[k] * own_sd[k], all += area[k];
        }
        // Each belt by its own spread, or nearly: the tropics' towers would else set
        // the scale and leave the storm belts' arms and fronts a flat grey.
        const double sd = std::sqrt(std::max(spread / all, 1e-9));
        for (double &v : own_sd)
            v = std::sqrt(std::max(v, 0.0) + 0.04 * sd * sd);
        for (t = 0; t < cells; t++) {
            const int k = int(where[t]);
            const double m = whole_mean[c] + 0.2 * (mean[k] + (mean[k + 1] - mean[k]) * (where[t] - k) - whole_mean[c]);
            w.cloud[t * 2 + std::size_t(c)] = float((w.cloud[t * 2 + std::size_t(c)] - m) / (own_sd[k] + (own_sd[k + 1] - own_sd[k]) * (where[t] - k)));
        }
    }
    // A storm shows against its own clear air: each place is judged mostly by
    // what lies about it, within a storm's reach. By the whole world's spread
    // alone, a few soaked regions set the scale and every other storm's arms
    // and fronts were a flat grey.
    const int reach = std::max(3, int(std::lround(STORM_REACH * in.eddy * AIR_N / (PI / 2)))) | 1;
    for (std::size_t c = 0; c < 2; c++) {
        std::vector<float> v(cells), v2(cells);
        for (t = 0; t < cells; t++)
            v[t] = std::clamp(w.cloud[t * 2 + c], -2.5f, 3.0f), v2[t] = v[t] * v[t];
        v = smooth(v, AIR_N, reach), v2 = smooth(v2, AIR_N, reach);
        for (t = 0; t < cells; t++) {
            float &x = w.cloud[t * 2 + c];
            const double sd = std::sqrt(std::max(double(v2[t]) - double(v[t]) * v[t], 0.0) + CALM * CALM);
            x = float(OWN * (x - v[t]) / sd + (1 - OWN) * x);
        }
    }
    const std::vector<float> total = solver.wind().read<float>(), eddies = solver.read_velocity();
    double whole = 0, own = 0;
    for (t = 0; t < total.size(); t++)
        if (t % 4 != 3)
            whole += total[t] * total[t], own += eddies[t] * eddies[t];
    const double to_ms = in.radius_km * 1000 / unit_s, count = double(total.size() / 4);
    w.wind_ms = std::sqrt(whole / count) * to_ms, w.eddy_ms = std::sqrt(own / count) * to_ms;
    w.wind_n = WIND_N, w.wind = eddies, w.whole_wind = total;
    for (std::vector<float> *u : {&w.wind, &w.whole_wind})
        for (float &v : *u)
            v *= float(to_ms);
    if (in.locked) {
        const LockedAir aloft = locked_air({in.radius_km, in.rotation_h, in.insolation, in.bar}, WIND_N);
        for (t = 0; t < aloft.aloft.size(); t++)
            w.whole_wind[t] = (t % 4 == 3 ? 0 : w.whole_wind[t]) + aloft.aloft[t];
    }
    return w;
}

}   // namespace ecumene::rock
