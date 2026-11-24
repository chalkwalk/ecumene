#include "core/star.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ecumene {

// The effective temperature, K, of a star of spectral type t ("M3", "G2",
// "DA2"); the subclass is 0 to 9, 5 if missing. Brown dwarfs (L, T, Y) are
// cooler than any M; a white dwarf's number is 50400 K over its temperature.
// The plants' range ends at 2400 K and 15000 K (rock.star_temp_k). A type it
// can't read is the Sun's, said so; so is no type.
double star_temperature_k(const std::string &t, const std::string &world_name)
{
    if (t.empty())
        return 5778.0;
    const char c = char(std::toupper(static_cast<unsigned char>(t[0])));
    std::size_t at = 1;
    if (c == 'D')   // DA, DB, DC, DO, DQ, DZ: the second letter, then the number
        while (at < t.size() && std::isalpha(static_cast<unsigned char>(t[at])))
            at++;
    double sub = -1;
    if (at < t.size() && std::isdigit(static_cast<unsigned char>(t[at])))
        sub = std::strtod(t.c_str() + at, nullptr);
    const double f = sub < 0 ? 5.0 / 9.0 : std::clamp(sub, 0.0, 9.5) / 9.0;
    switch (c) {
    case 'O': return 15000.0;   // past the plants' range: as hot as it goes
    case 'B': return 15000.0;
    case 'A': return 9500.0 - 2000.0 * f;
    case 'F': return 7300.0 - 1300.0 * f;
    case 'G': return 5950.0 - 650.0 * f;
    case 'K': return 5250.0 - 1350.0 * f;
    case 'M': return 3850.0 - 1450.0 * f;
    case 'L': case 'T': case 'Y': return 2400.0;   // brown dwarfs: the coolest the plants know
    case 'D': return std::clamp(sub > 0 ? 50400.0 / sub : 10000.0, 2400.0, 15000.0);
    default: break;
    }
    if (!world_name.empty())   // the mass and luminosity ask quietly: the bake has said it once
        std::fprintf(stderr, "%s: star.spectral_type \"%s\" not understood (O B A F G K M L T Y, or D for a white dwarf); the Sun's 5778 K\n",
                 world_name.c_str(), t.c_str());
    return 5778.0;
}

namespace {

char star_class(const std::string &type)
{
    return type.empty() ? 'G' : char(std::toupper(static_cast<unsigned char>(type[0])));
}

}   // namespace

double star_mass_suns(const std::string &type)
{
    const char c = star_class(type);
    if (c == 'L' || c == 'T' || c == 'Y')
        return 0.05;
    if (c == 'D')
        return 0.6;
    const double r = star_temperature_k(type, "") / 5778.0;
    return r * r;
}

double star_luminosity_suns(const std::string &type)
{
    const char c = star_class(type);
    if (c == 'L' || c == 'T' || c == 'Y')
        return 1e-4;
    const double r = star_temperature_k(type, "") / 5778.0;
    if (c == 'D')
        return 0.012 * 0.012 * std::pow(r, 4);   // an Earth-sized star at its temperature
    const double m = star_mass_suns(type);
    return m >= 0.43 ? std::pow(m, 4) : 0.23 * std::pow(m, 2.3);
}

double year_days(const World &world)
{
    if (auto it = world.numbers.find("body.year_days"); it != world.numbers.end())
        return it->second;
    std::string type;
    if (auto it = world.texts.find("star.spectral_type"); it != world.texts.end())
        type = it->second;
    double s = 1;
    if (auto it = world.numbers.find("star.insolation"); it != world.numbers.end())
        s = it->second;
    s = std::max(s, 1e-6);
    const double a_au = std::sqrt(star_luminosity_suns(type) / s);
    return std::sqrt(a_au * a_au * a_au / star_mass_suns(type)) * 365.25;
}

}   // namespace ecumene
