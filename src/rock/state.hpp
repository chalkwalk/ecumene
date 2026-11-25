#pragma once

// What the ground is made of, through a world's history: the kind of rock at
// the bedrock's surface over the kind beneath it, when it formed, and the
// weathered cover on it (docs/superpowers/specs/2026-11-23-three-passes-design.md,
// State fields).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ecumene::rock {

struct Plates;

enum class Rock : uint8_t { Basement, Highland, Basalt, Arc, Metamorphic, Sedimentary, Ice, Count };
constexpr float ALL_THE_WAY = 1e9f;   // a surface kind with nothing else beneath it

struct RockState {
    std::vector<uint8_t> rock, below;   // the kind at the bedrock's surface, and the kind beneath it
    std::vector<float> top_km;          // the surface kind's thickness over `below`
    std::vector<float> formed_myr;      // when the surface kind formed or was last reworked, on the history's
                                        // clock (History::state: its age before the present instead)
    std::vector<float> regolith_km;     // weathered bedrock in place (part of the bedrock's column, not sediment)
    std::vector<float> strain_km;       // belt uplift gathered since the kind last changed
    std::vector<float> arc_km;          // arc uplift gathered likewise
};

// Continental crust (land > 0.5) basement formed at -2000 Myr; the rest basalt
// at -100 Myr; ice >= 0.5: all ice at -4000 Myr. An empty Plates: all basalt.
// With `floor_age` (Myr before the history's end, OLD_FLOOR_MYR at most): the
// ocean's basalt formed at 200 - age on the history's clock.
RockState initial_rock(const Plates &p, std::size_t texels, double ice, const std::vector<float> *floor_age = nullptr);
// A new kind `km` thick on top: the surface kind goes beneath (a sedimentary
// cover over sedimentary rock thickens it instead).
void lay_down(RockState &s, std::size_t t, Rock r, double km, double now_myr);
// The surface kind remade where it stands (metamorphism, new ocean crust): no layer beneath.
void rework(RockState &s, std::size_t t, Rock r, double now_myr);
// The bedrock lowered by `km`: regolith goes first, then the surface kind; worn
// through, the kind beneath shows, all the way down.
void wear(RockState &s, std::size_t t, double km);
// Sediment past BURY_KM (0.3) becomes sedimentary rock (the height is unchanged).
constexpr double BURY_KM = 0.3;
void bury(RockState &s, std::vector<float> &sediment, double now_myr);
// Rain weathers bedrock on land to regolith: P0 rain_rel exp(-regolith / H0) per Myr,
// P0 = 0.1 km/Myr, H0 = 0.0005 km. rain_rel: rain over the world's mean rain (0 with none).
void weather(RockState &s, const std::vector<float> &rain_rel, const std::vector<float> &h, double sea_km, double dt_myr);
// The kind's erodibility, relative: Basement 0.5, Highland 0.8, Basalt 0.7,
// Arc 1.2, Metamorphic 0.6, Ice 1.5, Sedimentary 1.5 + 1.5 exp(-age / 30 Myr)
// (young beds are less compacted).
double rock_erodibility(Rock r, double age_myr);
// Each texel's erodibility: the noise (variation within a kind) times its
// kind's, times 1 + 0.5 s(regolith / 0.001 km) (weathered), times
// 1 + 3 s(sediment / 0.05 km) (loose cover), over `norm`.
std::vector<float> erodibility_from_state(const RockState &s, const std::vector<float> &sediment,
                                          const std::vector<float> &noise, double now_myr, double norm);
// The norm that makes the land's mean (above `sea_km`; the whole world if none
// is) equal the noise's mean there: the history takes it each step.
double erodibility_norm(const RockState &s, const std::vector<float> &sediment, const std::vector<float> &noise,
                        const std::vector<float> &h, double sea_km, double now_myr);
// The state as an RGBA picture, for review: each kind its colour (Basement
// 0.55 0.45 0.45, Highland 0.85 0.85 0.8, Basalt 0.2 0.2 0.25, Arc 0.8 0.35 0.15,
// Metamorphic 0.55 0.3 0.6, Sedimentary 0.85 0.7 0.4, Ice 0.7 0.85 1), times
// 0.6 + 0.4 exp(-age / 1000 Myr); alpha s(regolith / 0.002 km). `age_myr`
// per texel (History::state's formed_myr).
std::vector<float> state_colours(const RockState &s);
// To another face size: kinds and their ages by the nearest texel (never blended), the rest bilinear.
RockState resample_state(const RockState &s, int from_n, int to_n);

}   // namespace ecumene::rock
