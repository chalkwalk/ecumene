#include "rock/state.hpp"

#include <algorithm>
#include <cmath>

#include "core/cube.hpp"
#include "rock/plates.hpp"

namespace ecumene::rock {

namespace {

constexpr double SOIL_P0_KM_MYR = 0.1;   // bare rock weathers about 0.1 mm a year where it rains
constexpr double SOIL_H0_KM = 0.0005;    // and slower under its own cover, e-folding over half a metre

uint8_t kind(Rock r) { return uint8_t(r); }

}   // namespace

RockState initial_rock(const Plates &p, std::size_t texels, double ice, const std::vector<float> *floor_age)
{
    RockState s;
    s.rock.assign(texels, kind(Rock::Basalt));
    s.formed_myr.assign(texels, -100.0f);
    if (ice >= 0.5) {
        std::fill(s.rock.begin(), s.rock.end(), kind(Rock::Ice));
        std::fill(s.formed_myr.begin(), s.formed_myr.end(), -4000.0f);
    } else if (p.land.size() == texels) {
        constexpr float HISTORY_END_MYR = 200;   // the history's span: its clock's present
        for (std::size_t t = 0; t < texels; t++)
            if (p.land[t] > 0.5f) {
                s.rock[t] = kind(Rock::Basement);
                s.formed_myr[t] = -2000.0f;
            } else if (floor_age && floor_age->size() == texels)
                s.formed_myr[t] = HISTORY_END_MYR - (*floor_age)[t];
    }
    s.below = s.rock;
    s.top_km.assign(texels, ALL_THE_WAY);
    s.regolith_km.assign(texels, 0.0f);
    s.strain_km.assign(texels, 0.0f);
    s.arc_km.assign(texels, 0.0f);
    return s;
}

void lay_down(RockState &s, std::size_t t, Rock r, double km, double now_myr)
{
    if (km <= 0)
        return;
    if (s.rock[t] == kind(r) && s.top_km[t] < ALL_THE_WAY) {
        s.top_km[t] = float(double(s.top_km[t]) + km);   // more of the same: thicker, and as young as its top
    } else {
        s.below[t] = s.rock[t];   // a kind all the way down, or the top of a layered one, goes beneath
        s.rock[t] = kind(r);
        s.top_km[t] = float(km);
    }
    s.formed_myr[t] = float(now_myr);
    s.regolith_km[t] = 0;   // fresh rock, not yet weathered
}

void rework(RockState &s, std::size_t t, Rock r, double now_myr)
{
    s.rock[t] = s.below[t] = kind(r);
    s.top_km[t] = ALL_THE_WAY;
    s.formed_myr[t] = float(now_myr);
    s.regolith_km[t] = 0;
}

void wear(RockState &s, std::size_t t, double km)
{
    if (km <= 0)
        return;
    s.regolith_km[t] = float(std::max(0.0, double(s.regolith_km[t]) - km));
    if (s.top_km[t] >= ALL_THE_WAY)
        return;
    const double left = double(s.top_km[t]) - km;
    if (left > 0) {
        s.top_km[t] = float(left);
    } else {
        s.rock[t] = s.below[t];   // worn through: what lies beneath, all the way down
        s.top_km[t] = ALL_THE_WAY;
    }
}

void bury(RockState &s, std::vector<float> &sediment, double now_myr)
{
    for (std::size_t t = 0; t < sediment.size(); t++) {
        const double excess = double(sediment[t]) - BURY_KM;
        if (excess > 0) {
            sediment[t] = float(BURY_KM);
            lay_down(s, t, Rock::Sedimentary, excess, now_myr);
        }
    }
}

void weather(RockState &s, const std::vector<float> &rain_rel, const std::vector<float> &h, double sea_km, double dt_myr)
{
    for (std::size_t t = 0; t < h.size(); t++) {
        if (double(h[t]) <= sea_km || rain_rel[t] <= 0)
            continue;
        // dr/dt = a exp(-r / H), solved exactly over the step (a step is far
        // longer than the cover takes to reach its depth): r = H ln(exp(r / H) + a dt / H),
        // written so no exponent overflows.
        const double r = s.regolith_km[t], a = SOIL_P0_KM_MYR * rain_rel[t];
        s.regolith_km[t] = float(r + SOIL_H0_KM * std::log1p(std::exp(-r / SOIL_H0_KM) * a * dt_myr / SOIL_H0_KM));
    }
}

namespace {

double smooth01(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

double cover_factor(const RockState &s, const std::vector<float> &sediment, std::size_t t, double now_myr)
{
    return rock_erodibility(Rock(s.rock[t]), now_myr - double(s.formed_myr[t])) *
           (1 + 0.5 * smooth01(double(s.regolith_km[t]) / 0.001)) * (1 + 3 * smooth01(double(sediment[t]) / 0.05));
}

}   // namespace

double rock_erodibility(Rock r, double age_myr)
{
    switch (r) {
    case Rock::Basement: return 0.5;
    case Rock::Highland: return 0.8;
    case Rock::Basalt: return 0.7;
    case Rock::Arc: return 1.2;
    case Rock::Metamorphic: return 0.6;
    case Rock::Sedimentary: return 1.5 + 1.5 * std::exp(-std::max(age_myr, 0.0) / 30);
    case Rock::Ice: return 1.5;
    case Rock::Count: break;
    }
    return 1.0;
}

std::vector<float> erodibility_from_state(const RockState &s, const std::vector<float> &sediment,
                                          const std::vector<float> &noise, double now_myr, double norm)
{
    std::vector<float> e(noise.size());
    for (std::size_t t = 0; t < e.size(); t++)
        e[t] = float(double(noise[t]) * cover_factor(s, sediment, t, now_myr) / norm);
    return e;
}

double erodibility_norm(const RockState &s, const std::vector<float> &sediment, const std::vector<float> &noise,
                        const std::vector<float> &h, double sea_km, double now_myr)
{
    double with = 0, without = 0;
    for (int pass = 0; pass < 2 && without <= 0; pass++)   // the land, else the whole world
        for (std::size_t t = 0; t < noise.size(); t++)
            if (pass == 1 || double(h[t]) > sea_km) {
                with += double(noise[t]) * cover_factor(s, sediment, t, now_myr);
                without += noise[t];
            }
    return without > 0 && with > 0 ? with / without : 1.0;
}

std::vector<float> state_colours(const RockState &s)
{
    static const float colour[int(Rock::Count)][3] = {
        {0.55f, 0.45f, 0.45f}, {0.85f, 0.85f, 0.8f}, {0.2f, 0.2f, 0.25f}, {0.8f, 0.35f, 0.15f},
        {0.55f, 0.3f, 0.6f},   {0.85f, 0.7f, 0.4f},  {0.7f, 0.85f, 1.0f}};
    std::vector<float> out(s.rock.size() * 4);
    for (std::size_t t = 0; t < s.rock.size(); t++) {
        const int k = std::min<int>(s.rock[t], int(Rock::Count) - 1);
        const double dim = 0.6 + 0.4 * std::exp(-std::max(0.0, double(s.formed_myr[t])) / 1000);
        for (int c = 0; c < 3; c++)
            out[t * 4 + std::size_t(c)] = float(colour[k][c] * dim);
        out[t * 4 + 3] = float(smooth01(double(s.regolith_km[t]) / 0.002));
    }
    return out;
}

RockState resample_state(const RockState &s, int from_n, int to_n)
{
    auto floats = [&](const std::vector<float> &v) {
        return to_n > from_n ? upsample_faces(v, from_n, to_n) : to_n < from_n ? downsample_faces(v, from_n, to_n) : v;
    };
    RockState o;
    // Thickness over ALL_THE_WAY must not be blended with a finite one: carry
    // the finite part only, and take "all the way" from the nearest texel.
    const std::size_t T = std::size_t(6) * std::size_t(to_n) * std::size_t(to_n);
    o.rock.resize(T);
    o.below.resize(T);
    o.formed_myr.resize(T);
    std::vector<uint8_t> whole(T);
    std::vector<float> finite(s.top_km.size());
    for (std::size_t t = 0; t < finite.size(); t++)
        finite[t] = s.top_km[t] >= ALL_THE_WAY ? 0.0f : s.top_km[t];
    for (int f = 0, t = 0; f < 6; f++)
        for (int j = 0; j < to_n; j++)
            for (int i = 0; i < to_n; i++, t++) {
                const FacePoint p = cube_face_point(cube_texel_direction(f, i, j, to_n));
                const int si = std::clamp(int((p.a * 0.5 + 0.5) * from_n), 0, from_n - 1);
                const int sj = std::clamp(int((p.b * 0.5 + 0.5) * from_n), 0, from_n - 1);
                const std::size_t src = (std::size_t(p.face) * std::size_t(from_n) + std::size_t(sj)) * std::size_t(from_n) +
                                        std::size_t(si);
                o.rock[std::size_t(t)] = s.rock[src];
                o.formed_myr[std::size_t(t)] = s.formed_myr[src];   // an age belongs to its kind: never blended
                o.below[std::size_t(t)] = s.below[src];
                whole[std::size_t(t)] = s.top_km[src] >= ALL_THE_WAY;
            }
    o.top_km = floats(finite);
    for (std::size_t t = 0; t < T; t++)
        if (whole[t])
            o.top_km[t] = ALL_THE_WAY;
        else
            o.top_km[t] = std::max(o.top_km[t], 1e-6f);
    o.regolith_km = floats(s.regolith_km);
    o.strain_km = floats(s.strain_km);
    o.arc_km = floats(s.arc_km);
    return o;
}

}   // namespace ecumene::rock
