#include "core/world.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>

#define TOML_EXCEPTIONS 1
#include <toml.hpp>

#include "core/params.hpp"
#include "core/presets.hpp"

namespace ecumene {

namespace {

void read_value(World &w, const std::string &key, const toml::node &node)
{
    const Param *p = find_param(key);
    if (!p) {
        w.warnings.push_back("unknown key `" + key + "` ignored");
        return;
    }
    if (!p->in_use)
        w.warnings.push_back("`" + key + "` has no effect yet: nothing reads it");
    auto bad_type = [&](const char *want) {
        throw WorldError("`" + key + "` should be " + want);
    };
    switch (p->kind) {
    case ParamKind::Number:
    case ParamKind::Integer: {
        std::optional<double> v = node.value<double>();
        if (!v || node.is_boolean() || node.is_string())
            bad_type("a number");
        if (p->kind == ParamKind::Integer && !node.is_integer())
            bad_type("a whole number");
        if (*v < p->min || *v > p->max) {
            std::ostringstream m;
            m << "`" << key << "` = " << *v << " is outside " << p->min << " to " << p->max;
            w.warnings.push_back(m.str());
        }
        w.numbers[key] = *v;
        break;
    }
    case ParamKind::Boolean:
        if (!node.is_boolean())
            bad_type("true or false");
        w.flags[key] = *node.value<bool>();
        break;
    case ParamKind::Text:
        if (!node.is_string())
            bad_type("text in quotes");
        w.texts[key] = *node.value<std::string>();
        break;
    }
}

void walk(World &w, const toml::table &table, const std::string &prefix)
{
    for (auto &&[k, node] : table) {
        std::string key = prefix.empty() ? std::string(k.str()) : prefix + "." + std::string(k.str());
        if (const toml::table *sub = node.as_table())
            walk(w, *sub, key);
        else
            read_value(w, key, node);
    }
}

}   // namespace

uint32_t part_seed(const World &world, const char *part)
{
    const auto it = world.numbers.find(std::string("seeds.") + part);
    return it != world.numbers.end() ? static_cast<uint32_t>(it->second) : world.seed;
}

World parse_world(const std::string &text, const std::string &default_name)
{
    toml::table table;
    try {
        table = toml::parse(text);
    } catch (const toml::parse_error &e) {
        std::ostringstream m;
        m << "line " << e.source().begin.line << ": " << e.description();
        throw WorldError(m.str());
    }

    World w;
    w.numbers.clear();
    if (const auto name = table["preset"].value<std::string>()) {
        const Preset *p = find_preset(*name);
        if (!p) {
            std::string known;
            for (const Preset &each : presets())
                known += std::string(known.empty() ? "" : ", ") + each.name;
            throw WorldError("no preset `" + *name + "`; there are " + known);
        }
        walk(w, toml::parse(p->text), "");
    }
    walk(w, table, "");

    auto look = w.numbers.find("look");
    if (look == w.numbers.end())
        throw WorldError("no `look`: a world file must say which look made it (look = " +
                         std::to_string(LOOK_VERSION) + ")");
    w.look = static_cast<int>(look->second);
    if (w.look != LOOK_VERSION)
        throw WorldError("this Ecumene renders look " + std::to_string(LOOK_VERSION) + ", not look " +
                         std::to_string(w.look));
    if (auto s = w.numbers.find("seed"); s != w.numbers.end())
        w.seed = static_cast<uint32_t>(s->second);
    w.name = w.texts.count("name") ? w.texts["name"] : default_name;
    if (w.texts.count("preset"))
        w.preset = w.texts["preset"];
    if (w.name.empty() || w.name.find_first_of("/\\ ") != std::string::npos)
        throw WorldError("`name` must be non-empty, without spaces or slashes: it names the output files");
    return w;
}

World load_world(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw WorldError("cannot read " + path);
    std::ostringstream text;
    text << in.rdbuf();
    return parse_world(text.str(), std::filesystem::path(path).stem().string());
}

}   // namespace ecumene
