#include "core/presets.hpp"

namespace ecumene {

// Density, not gravity: a file that changes only the size keeps a sensible weight.
const std::vector<Preset> &presets()
{
    static const std::vector<Preset> all = {
        {"rocky.airless", "A small bare world of craters and old lava, like the Moon.",
         "[body]\nradius_km = 1740\ndensity = 3.34\n[star]\ninsolation = 1\n"},
        {"rocky.iron", "A dense, sun-baked grey world, poor in surface iron, like Mercury.",
         "[body]\nradius_km = 2440\ndensity = 5.43\n[star]\ninsolation = 6.7\n[composition]\ncrust_iron = 2\n"},
        {"rocky.dusty", "Thin air, rust-red dust and dry river valleys, like Mars.",
         "[body]\nradius_km = 3390\ndensity = 3.93\ntidally_locked = false\n[star]\ninsolation = 0.43\n"
         "[composition]\natmosphere = \"co2\"\natmosphere_bar = 0.006\nwater = 0.002\n"},
        {"rocky.desert", "Warm, breathable and nearly dry: sand, bare rock and a few salt lakes.",
         "[body]\nradius_km = 5900\ndensity = 5.2\ntidally_locked = false\n[star]\ninsolation = 1.1\n"
         "[composition]\natmosphere_bar = 0.7\nwater = 0.08\n"},
        {"rocky.temperate", "Seas, continents, weather and life, like Earth.",
         "[body]\nradius_km = 6371\ndensity = 5.51\ntidally_locked = false\n[star]\ninsolation = 1\n"
         "[composition]\natmosphere_bar = 1\nwater = 2.7\n"},
        {"rocky.ocean", "A world sea with a few islands or none.",
         "[body]\nradius_km = 7100\ndensity = 5.2\ntidally_locked = false\n[star]\ninsolation = 1.05\n"
         "[composition]\natmosphere_bar = 1.3\nwater = 7\n"},
        {"rocky.snowball", "Too little light: seas frozen from pole to pole.",
         "[body]\nradius_km = 6100\ndensity = 5.4\ntidally_locked = false\n[star]\ninsolation = 0.6\n"
         "[composition]\natmosphere_bar = 0.5\nwater = 2.5\n"},
        {"rocky.eyeball", "One face always to a red star: open sea by day, ice by night.",
         "[body]\nradius_km = 6500\ndensity = 5.5\ntidally_locked = true\n[star]\ninsolation = 0.8\n"
         "spectral_type = \"M3\"\n[composition]\natmosphere_bar = 0.9\nwater = 2.6\n"},
        {"rocky.lava", "So near its star that the day side is molten.",
         "[body]\nradius_km = 7200\ndensity = 6.2\ntidally_locked = true\n[star]\ninsolation = 1800\n"},
        {"rocky.volcanic", "A moon kneaded by tides, covered in sulfur and volcanoes, like Io.",
         "[body]\nradius_km = 1820\ndensity = 3.53\ntidal_heating = 1\n[star]\ninsolation = 0.037\n"},
        {"icy.cratered", "Old dark ice with bright craters, like Callisto.",
         "[body]\nradius_km = 2410\ndensity = 1.83\n[star]\ninsolation = 0.037\n"},
        {"icy.cracked", "A young ice shell over an ocean, cracked by tides, like Europa.",
         "[body]\nradius_km = 1560\ndensity = 3.01\ntidal_heating = 0.3\n[star]\ninsolation = 0.037\n"},
        {"icy.far", "Nitrogen ice and dark red patches far from the star, like Pluto.",
         "[body]\nradius_km = 1190\ndensity = 1.85\n[star]\ninsolation = 0.00066\n"
         "[composition]\natmosphere = \"n2\"\natmosphere_bar = 0.00001\n"},
        {"icy.methane", "Methane seas and rivers under an orange haze, like a wetter Titan (haze = 0 to see them).",
         "[body]\nradius_km = 2575\ndensity = 1.88\ntidally_locked = false\n[star]\ninsolation = 0.011\n"
         "[composition]\natmosphere = \"n2\"\natmosphere_bar = 1.5\nmethane = 0.3\n"},
        {"icy.ammonia", "Seas kept from freezing by ammonia, 40 K too cold for water, on a grey frosted world.",
         "[body]\nradius_km = 5200\ndensity = 4.2\nrotation_hours = 30\ntidally_locked = false\n[star]\ninsolation = 0.4\n"
         "[composition]\natmosphere = \"n2\"\natmosphere_bar = 1.5\nwater = 1.2\nammonia = 0.25\n"},
        {"veiled.acid", "A furnace under white acid cloud, like Venus.",
         "[body]\nradius_km = 6050\ndensity = 5.24\nrotation_hours = 2800\ntidally_locked = false\n[star]\ninsolation = 1.9\n"
         "[composition]\natmosphere = \"co2\"\natmosphere_bar = 92\n"},
        {"veiled.steam", "Seas boiled into a deep steam sky, white cloud with blue gaps.",
         "[body]\nradius_km = 6400\ndensity = 5.5\ntidally_locked = false\n[star]\ninsolation = 2.6\n"
         "[composition]\natmosphere_bar = 1\nwater = 2.7\n"},
        {"veiled.subneptune", "A rocky core under a deep hydrogen sky, between Earth and Neptune.",
         "[body]\nradius_km = 15000\ndensity = 2.6\ntidally_locked = false\n[star]\ninsolation = 1\n"
         "[composition]\natmosphere = \"h2\"\natmosphere_bar = 50\n"},
        {"giant.ammonia", "Cream and brown bands of ammonia cloud, like Jupiter.",
         "[body]\nradius_km = 71492\ndensity = 1.33\nrotation_hours = 9.9\n[star]\ninsolation = 0.037\n"},
        {"giant.hazy", "Soft pale bands and broad rings, like Saturn.",
         "[body]\nradius_km = 60268\ndensity = 0.69\nrotation_hours = 10.7\nring = 1\n[star]\ninsolation = 0.011\n"},
        {"giant.ice", "Small, cold and blue-green with methane, like Uranus and Neptune.",
         "[body]\nradius_km = 25000\ndensity = 1.45\nrotation_hours = 16.5\n[star]\ninsolation = 0.0015\n"},
        {"giant.water", "Temperate, white with water cloud.",
         "[body]\nradius_km = 72000\ndensity = 1.3\nrotation_hours = 12\ntidally_locked = false\n[star]\ninsolation = 1\n"},
        {"giant.clear", "Warm, with no deep cloud: pale blue gas under thin salt haze.",
         "[body]\nradius_km = 74000\ndensity = 1.1\nrotation_hours = 14\ntidally_locked = false\n[star]\ninsolation = 12\n"},
        {"giant.hot", "Close to its star, one face glowing, winds from day to night.",
         "[body]\nradius_km = 88000\ndensity = 0.7\ntidally_locked = true\n[star]\ninsolation = 1200\n"},
    };
    return all;
}

const Preset *find_preset(const std::string &name)
{
    for (const Preset &p : presets())
        if (name == p.name)
            return &p;
    return nullptr;
}

}   // namespace ecumene
