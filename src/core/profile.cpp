#include "core/profile.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#define TOML_EXCEPTIONS 1
#include <toml.hpp>

#include "core/world.hpp"

namespace ecumene {

namespace {

const char *const KNOWN_MAPS[] = {"albedo", "normal", "height", "orm", "coat", "clouds", "emission", "detail_mask", "detail_mask2"};

}   // namespace

std::string ExportProfile::map_name(const std::string &map) const
{
    if (maps.empty())
        return map;
    for (const auto &[ours, theirs] : maps)
        if (ours == map)
            return theirs;
    return "";
}

ExportProfile parse_profile(const std::string &text, const std::string &default_name)
{
    toml::table t;
    try {
        t = toml::parse(text);
    } catch (const toml::parse_error &e) {
        std::ostringstream m;
        m << "line " << e.source().begin.line << ": " << e.description();
        throw WorldError(m.str());
    }
    ExportProfile p;
    p.name = default_name;
    auto text_of = [](const std::string &key, const toml::node &n) {
        if (!n.is_string())
            throw WorldError("profile: `" + key + "` should be text in quotes");
        return *n.value<std::string>();
    };
    auto flag_of = [](const std::string &key, const toml::node &n) {
        if (!n.is_boolean())
            throw WorldError("profile: `" + key + "` should be true or false");
        return *n.value<bool>();
    };
    for (auto &&[k, node] : t) {
        const std::string key(k.str());
        if (key == "name")
            p.name = text_of(key, node);
        else if (key == "files")
            p.files = text_of(key, node);
        else if (key == "layout")
            p.layout = text_of(key, node);
        else if (key == "normal_y") {
            const std::string y = text_of(key, node);
            if (y != "up" && y != "down")
                throw WorldError("profile: `normal_y` is \"up\" (OpenGL) or \"down\" (DirectX)");
            p.normal_y_down = y == "down";
        } else if (key == "exr")
            p.exr = flag_of(key, node);
        else if (key == "detail_tiles")
            p.detail_tiles = flag_of(key, node);
        else if (key == "faces") {
            const toml::array *a = node.as_array();
            if (!a || a->size() != 6)
                throw WorldError("profile: `faces` is six names, for +X -X +Y -Y +Z -Z");
            for (std::size_t i = 0; i < 6; i++)
                p.faces[i] = text_of(key, *a->get(i));
        } else if (key == "maps") {
            const toml::table *m = node.as_table();
            if (!m)
                throw WorldError("profile: `maps` is a table, Ecumene's name = the target's");
            for (auto &&[ours, theirs] : *m) {
                const std::string map(ours.str());
                if (std::find(std::begin(KNOWN_MAPS), std::end(KNOWN_MAPS), map) == std::end(KNOWN_MAPS))
                    throw WorldError("profile: no map `" + map + "`");
                p.maps.emplace_back(map, text_of("maps." + map, theirs));
            }
        } else
            throw WorldError("profile: unknown key `" + key + "`");
    }
    if (p.layout != "faces" && p.layout != "equirect" && p.layout != "cross" && p.layout != "all")
        throw WorldError("profile: `layout` is faces, equirect, cross or all");
    // Every file its own name, or one map would overwrite another.
    if (p.files.find("{map}") == std::string::npos || p.files.find("{face}") == std::string::npos)
        throw WorldError("profile: `files` needs {map} and {face} in it");
    if (p.map_name("albedo").empty())
        throw WorldError("profile: a target must take at least the albedo");
    std::vector<std::string> names(p.faces.begin(), p.faces.end());
    std::sort(names.begin(), names.end());
    if (std::adjacent_find(names.begin(), names.end()) != names.end())
        throw WorldError("profile: two faces share a name");
    names.clear();
    for (const auto &m : p.maps)
        names.push_back(m.second);
    std::sort(names.begin(), names.end());
    if (std::adjacent_find(names.begin(), names.end()) != names.end())
        throw WorldError("profile: two maps share a name");
    return p;
}

ExportProfile load_profile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw WorldError("cannot read " + path);
    std::ostringstream text;
    text << in.rdbuf();
    return parse_profile(text.str(), std::filesystem::path(path).stem().string());
}

BakedWorld fold(BakedWorld w, const ExportProfile &p, std::vector<std::string> &left_out)
{
    auto takes = [&](const char *map) { return !p.map_name(map).empty(); };
    if (!w.clouds.empty() && !takes("clouds")) {
        for (std::size_t i = 0; i + 3 < w.clouds.size(); i += 4) {
            const float a = std::clamp(w.clouds[i + 3], 0.0f, 1.0f);
            for (std::size_t c = 0; c < 3; c++) {
                w.albedo[i + c] += (w.clouds[i + c] - w.albedo[i + c]) * a;
                if (!w.emission.empty())
                    w.emission[i + c] *= 1 - a;
            }
            // The ground's shape and shine are hidden with it: cloud is flat and dull.
            w.normal[i] *= 1 - a, w.normal[i + 1] *= 1 - a;
            w.normal[i + 2] = std::sqrt(std::max(0.0f, 1 - w.normal[i] * w.normal[i] - w.normal[i + 1] * w.normal[i + 1]));
            w.orm[i] += (1 - w.orm[i]) * a, w.orm[i + 1] += (1 - w.orm[i + 1]) * a, w.orm[i + 2] *= 1 - a;
            if (!w.coat.empty())
                w.coat[i] *= 1 - a, w.coat[i + 2] *= 1 - a;
        }
        w.clouds.clear();
    }
    if (!takes("emission") && !w.emission.empty())
        w.emission.clear(), left_out.push_back("emission");
    if (!takes("height"))
        w.height.clear();
    if (!takes("normal"))
        w.normal.clear(), left_out.push_back("normal");
    if (!takes("coat") && !w.coat.empty()) {
        // No coat: its gloss goes into the ground's own roughness, by half its strength.
        for (std::size_t i = 0; i + 3 < w.orm.size(); i += 4)
            w.orm[i + 1] += (std::min(w.orm[i + 1], w.coat[i + 1]) - w.orm[i + 1]) * 0.5f * w.coat[i];
        w.coat.clear();
    }
    if (!takes("orm"))
        w.orm.clear(), left_out.push_back("orm");
    if (!takes("detail_mask"))
        w.detail.clear();
    if (!takes("detail_mask2"))
        w.detail2.clear();
    if (p.normal_y_down)
        for (std::size_t i = 0; i + 3 < w.normal.size(); i += 4)
            w.normal[i + 1] = -w.normal[i + 1];
    return w;
}

}   // namespace ecumene
