// The weather over a world with seas: the wind as an equivalent-barotropic
// flow (the giants' solver, src/flow/solver.*) with the trades and westerlies
// of its climate and eddies of its own size, and the vapour it carries
// (shaders/weather_step.comp). What comes out is one moment's cloud (DESIGN.md §6.2).
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "core/cube.hpp"
#include "core/gpu.hpp"

namespace ecumene::rock {

struct WeatherInput {
    uint64_t seed = 1;
    int n = 0;                 // the maps' cells a face edge
    double radius_km = 6371, rotation_h = 24;
    double hadley_deg = 30, shift_deg = 0, monsoon = 0, season_step = -1;
    double eddy = 1;           // its weather systems' size over its radius, Earth's 1
    double contrast = 1;       // equator to pole, over Earth's: what drives the westerlies
    double sea_km = 0;
    bool locked = false;       // one face to its star, which stands over +x: its big wind is the one noon's heat drives (locked_air.hpp)
    double insolation = 1, bar = 1;
    struct Cyclone {
        Vec3 c;
        double radius = 0;     // of its cloud, radians; + north of the equator, - south
    };
    std::vector<Cyclone> cyclones;   // four at most
    const Buffer *height = nullptr, *flood = nullptr, *climate = nullptr, *table = nullptr;
};

struct Weather {
    int n = 0;                 // cells a face edge
    // Two a cell: how cloudy and how moist each place is against its latitude's
    // mean, in standard deviations.
    std::vector<float> cloud;
    // Two a cell: cloud water over what the air holds, its square root (0: none),
    // and the ice cloud aloft that the wind has carried from it, 0 to 1.
    std::vector<float> towers;
    int wind_n = 0;
    std::vector<float> wind;   // four a cell of wind_n: xyz the eddies' wind, m/s
    std::vector<float> whole_wind;   // the same, the steering wind with it, as it blows aloft; w, on a locked world, the air rising or sinking (LockedAir::aloft)
    double wind_ms = 0, eddy_ms = 0;   // rms of the whole wind and of the eddies'
};

// The mean westward (-) or eastward wind that steers the weather, m/s, at a latitude.
double steering_wind(double lat_deg, double hadley_deg, double contrast);
Weather run_weather(Device &device, const WeatherInput &in);

}   // namespace ecumene::rock
