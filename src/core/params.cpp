#include "core/params.hpp"

#include <deque>
#include <sstream>

#include "flow/giant.hpp"
#include "rock/rocky.hpp"

namespace ecumene {

namespace {

// A gas giant's description (src/flow/giant.hpp): new_planet.py's parameters,
// as `giant.NAME`, but for the body's size, day and gravity, which are
// `body.*`. A world with any `giant.*` key is a gas giant.
void add_giant_params(std::vector<Param> &params)
{
    static std::deque<std::string> keys;
    params.push_back({"giant.family", ParamKind::Text, "", 0, 0,
                      "The cloud family: methane, ammonia, water, clear, alkali, silicate, sulfuric or hydrocarbon. "
                      "Default: from the temperature.",
                      true});
    for (const flow::GiantParam &g : flow::giant_params()) {
        std::string k = g.key;
        if (k == "radius_km" || k == "rotation_h" || k == "gravity")
            continue;
        keys.push_back("giant." + k);
        double lo = g.wild_low, hi = g.wild_high;
        if (k == "jets")
            lo = 0, hi = 10;
        else if (k == "wave_number")
            lo = 0, hi = 2;
        else if (k == "equator_width")
            hi = 60;   // veiled worlds (Venus, Titan) draw up to 60
        else if (k == "ring_ice")
            lo = -1, hi = 1;   // -1: from the temperature
        const char *unit = k == "temperature" ? "K" : k == "jet_speed" ? "m/s" : k == "equator_width" ? "deg"
                           : k == "hue" ? "deg" : k == "haze_scale" || k == "storm_max" ? "rad" : "";
        params.push_back({keys.back().c_str(), g.integer ? ParamKind::Integer : ParamKind::Number, unit, lo, hi,
                          g.effect, true});
    }
}

// A rocky world's description (src/rock/rocky.hpp): rocky_planet.py's
// parameters, as `rock.NAME`, but for the body's size and gravity. A world
// with any `rock.*` key is a rocky world.
void add_rock_params(std::vector<Param> &params)
{
    static std::deque<std::string> keys;
    for (const rock::RockParam &r : rock::rock_params()) {
        std::string k = r.key;
        if (k == "radius_km" || k == "gravity" || k == "water_km" || k == "insolation" || k == "rotation_h" ||
            k == "atmosphere_bar" || k == "obliquity_deg" || k == "season" || k == "tidally_locked" ||
            k == "star_temp_k" || k == "basement_plates" || k == "basement_continents" || k == "heat" || k == "daily_swing_k" || k == "life" || k == "eddy" || k == "mean_k" || k == "lapse" || k == "year_days" ||
            k == "boiling_k" || k == "wind_ms" || k == "air_kg_m3" || k == "methane" || k == "ammonia")
            continue;
        keys.push_back("rock." + k);
        params.push_back({keys.back().c_str(), r.integer ? ParamKind::Integer : ParamKind::Number,
                          k == "largest_basin" || k == "roughness" ? "km" : k == "caps" ? "deg" : "", r.wild_low,
                          r.wild_high, r.effect, r.lifted});
    }
}

}   // namespace

const std::vector<Param> &world_params()
{
    using K = ParamKind;
    static std::vector<Param> params = {
        {"look", K::Integer, "", 1, 1,
         "The look version the world was made with. A newer Ecumene renders that look, or says it cannot.", true},
        {"seed", K::Integer, "", 0, 4294967295.0,
         "Chooses one world among all those the description allows.", true},
        {"name", K::Text, "", 0, 0, "The world's name, used for output files. Defaults to the file's name.", true},
        {"preset", K::Text, "", 0, 0, "A starting description that every other key overrides: `ecumene presets` lists them.", true},
        {"seeds.terrain", K::Integer, "", 0, 4294967295.0, "Its own seed for the ground: plates, lava, valleys. Unset: `seed`.", true},
        {"seeds.craters", K::Integer, "", 0, 4294967295.0, "Its own seed for the impacts. Unset: `seed`. On a world with a long history they shape the ground too.", true},
        {"seeds.weather", K::Integer, "", 0, 4294967295.0, "Its own seed for clouds, dust storms and a giant's winds, bands and storms. Unset: `seed`.", true},

        {"body.radius_km", K::Number, "km", 200, 120000,
         "Size. Sets the scale of every feature: jet count and storm size on giants, crater sizes on rocky worlds.",
         true},
        {"body.gravity", K::Number, "m/s^2", 0.05, 250,
         "Surface gravity. Lower gravity gives taller mountains, wider craters and deeper atmospheres.", true},
        {"body.density", K::Number, "g/cm^3", 0.1, 30,
         "Mean density: another way to give the gravity, which wins if both are set. Neither: a world of its "
         "size, ice and envelope. Earth 5.5, Mars 3.9, the ice moons 1.5 to 2, Jupiter 1.3.",
         true},
        {"body.rotation_hours", K::Number, "h", 2, 6000,
         "Length of a day. Faster rotation gives more, narrower bands and smaller storms.", true},
        {"body.obliquity_deg", K::Number, "deg", 0, 180,
         "Axial tilt (Earth 23.4). Sets how the year's sunlight falls by latitude: little tilt, cold poles; "
         "past about 55 degrees, poles warmer than the equator. And how strong the seasons are.",
         true},
        {"body.season", K::Number, "year", 0, 1,
         "The time of year shown: 0 (and 1) the height of the northern summer, 0.5 of the southern. Snow, sea "
         "ice, plants, the rain belts and the monsoons follow the season. Unset: the year's mean.",
         true},
        {"body.ring", K::Number, "", 0, 5,
         "A ring: its typical optical depth, 0 none, 0.05 a faint one, 1 half hides what is behind it. Its width, "
         "gaps and moons are drawn from the seed, its ice from the temperature; the `giant.ring_*` keys set them.",
         true},
        {"body.year_days", K::Number, "d", 0.1, 1e6,
         "The year, in Earth days. Unset: from the star (its spectral type) and the light received, by "
         "Kepler's law. Sets how deep the seasons go and, with the day, the solar day.",
         true},
        {"body.tidally_locked", K::Boolean, "", 0, 0,
         "One face always toward the star: a day side and a night side instead of bands.", true},
        {"body.age_gyr", K::Number, "Gyr", 0.01, 13,
         "Age (default 4.5). Older: more craters, softer ones, fewer rays, and a cooler interior, so less "
         "lava, fewer shields and rifts; a younger giant is more active.",
         true},
        {"body.tidal_heating", K::Number, "Io = 1", 0, 3,
         "Heat from tides (default 0). Resurfaces the world with lava, erases craters, and drives the ices "
         "out of the crust.",
         true},

        {"star.insolation", K::Number, "Earth = 1", 0.0001, 5000,
         "Light received. Sets temperature, and through it clouds, ice and seas.", true},
        {"star.spectral_type", K::Text, "", 0, 0,
         "The star's type (\"M3\", \"K5\", \"G2\", \"F2\"; L, T, Y; D for a white dwarf). On a rocky world, the plants' pigments: dark red under M dwarfs, russet under K, green under G, pale gold to cyan under F. Nothing else yet.",
         true},

        {"composition.crust_iron", K::Number, "FeO wt%", 0, 25,
         "The crust's iron: Mercury ~2, Earth ~8, Mars ~18. Unset: from where the world formed (the light it "
         "gets). Sets basalt against pale highland rock, and with oxidising air, rust.",
         true},
        {"composition.water", K::Number, "km", 0, 500,
         "Water as a global layer. From dry, through lakes and seas, to an ocean world.", true},
        {"composition.methane", K::Number, "km", 0, 20,
         "Liquid methane as a global layer: seas, rivers, rain and frost as water makes, on a world of about 90 to 115 K "
         "under more than 0.12 bar of air (Titan). Elsewhere it freezes or boils and leaves no sea. Any water is then rock-hard ice.", true},
        {"composition.ammonia", K::Number, "", 0, 0.33,
         "Ammonia in the water, its share by weight. It keeps seas liquid in the cold: to 259 K with a tenth, 236 K with a "
         "fifth, 176 K with a third, and lowers boiling as much. For worlds that formed far out, under nitrogen, hydrogen, "
         "methane or ammonia; oxygen and CO2 destroy it. No plants grow.", true},
        {"composition.atmosphere_bar", K::Number, "bar", 0, 1000,
         "Surface pressure. The air veils a rocky surface by its optical depth: Earth's a little, above about "
         "10 bar entirely, so the cloud tops (the `giant.*` deck, or a plain veil) are what is seen. It also warms the "
         "surface by a greenhouse: airless 255 K at Earth's sunlight, Earth 288 K at 1 bar, Venus ~745 K.",
         true},
        {"composition.envelope", K::Number, "", 0, 1,
         "The share of a deep hydrogen envelope: 0 bare ground, 1 a giant. Unset: from how much larger the "
         "world is than bare rock of its mass; without a mass, from its size and light.",
         true},
        {"composition.haze", K::Number, "per bar", 0, 20,
         "Haze, as optical depth per bar beyond the clear gas's 0.1: photochemical smog such as Titan's "
         "(about 4). It veils the surface and turns a plain veil from blue to orange.",
         true},
        {"composition.atmosphere", K::Text, "", 0, 0,
         "The main gas: \"n2\", \"o2\", \"co2\", \"h2o\", \"ch4\", \"nh3\", \"so2\" or \"h2\". Sets how well the air "
         "holds heat (CO2 and steam far better than nitrogen; hydrogen when thick), the colour and depth of its "
         "veil, how fast it cools with height, and whether it rusts the dust (co2, o2, h2o, so2 do; h2, ch4, nh3 "
         "don't). `check` warns of a gas that would freeze out, rain out or escape. Unset: Earth's mix.",
         true},
        {"composition.ice", K::Number, "", 0, 1,
         "Ice in the crust, 0 rock to 1 ice. Default: from how cold the world is without air (the ice line), "
         "less with tidal heating, and none where the world weighs too much to hold any (rock and iron). Brightens the crust and softens its relief and craters.",
         true},

        {"history.life", K::Number, "", 0, 1,
         "How far life covers a world that could bear it: 0 bare ground and clear seas, 1 as green (or as its "
         "star colours it) as its climate allows. Unset: from its age, none before 0.5 Gyr, full by 2.",
         true},
        {"history.water_lost", K::Number, "km", 0, 500,
         "Water lost since the world's early epochs, as a global layer. Unset: from size, gravity, light and "
         "age. The early passes run with it: an early wet Mars.",
         true},
        {"history.air_lost", K::Number, "bar", 0, 100,
         "Air lost since the world's early epochs. Unset: from size, gravity, light and age. The early passes "
         "run with it: a thicker early air on a small world.",
         true},
        {"history.crater_density", K::Number, "", 0, 3,
         "The crater count over what the impact flux gives (1). Default: 1.", true},
        {"history.impact_rate", K::Number, "", 0, 10,
         "The impact flux over the Moon's (the lunar chronology's shape, Neukum et al. 2001). Default: 1.", true},
        {"history.volcanism", K::Number, "", 0, 1,
         "How much the interior has erupted over the world's life. Default: from its size and tidal heating.",
         true},
        {"history.tectonics", K::Number, "", 0, 1,
         "Plate tectonics: continents, and craters recycled. Default: a hot interior with water.", true},
    };
    static const bool giants = (add_giant_params(params), add_rock_params(params), true);
    (void)giants;
    return params;
}

const Param *find_param(const std::string &key)
{
    for (const Param &p : world_params())
        if (key == p.key)
            return &p;
    return nullptr;
}

std::string params_markdown()
{
    std::ostringstream o;
    o << "# World file parameters\n\n"
         "> Generated by `ecumene params --markdown` from `src/core/params.cpp`; edit that, not this.\n"
         "> A value outside its range is accepted with a warning (`DESIGN.md §4`).\n"
         "> *Not yet used*: accepted and checked, but no layer reads it yet.\n\n"
         "| Key | Kind | Unit | Range | Effect |\n|---|---|---|---|---|\n";
    for (const Param &p : world_params()) {
        const char *kind = p.kind == ParamKind::Number    ? "number"
                           : p.kind == ParamKind::Integer ? "integer"
                           : p.kind == ParamKind::Boolean ? "true/false"
                                                          : "text";
        o << "| `" << p.key << "` | " << kind << " | " << p.unit << " | ";
        if (p.kind == ParamKind::Number || p.kind == ParamKind::Integer)
            o << p.min << " to " << p.max;
        o << " | " << p.effect << (p.in_use ? "" : " *Not yet used.*") << " |\n";
    }
    return o.str();
}

}   // namespace ecumene
