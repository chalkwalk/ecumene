// ecumene: the command line (DESIGN.md §2).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <optional>
#include <string>
#include <vector>

#include "core/air.hpp"
#include "core/bake.hpp"
#include "core/outputs.hpp"
#include "core/params.hpp"
#include "core/presets.hpp"
#include "core/gltf.hpp"
#include "core/profile.hpp"
#include "core/snis.hpp"
#include "core/sweep.hpp"
#include "core/derive.hpp"
#include "core/draw.hpp"
#include "core/world.hpp"

namespace {

const char *USAGE =
    "usage:\n"
    "  ecumene bake WORLD.toml [-o DIR] [--size N] [--particles N|auto] [--no-exr] [--no-equirect] [--warped]\n"
    "               [--solver-res N] [--bake-down] [--profile FILE] [--glb] [--snis] [--state] [--driver NAME]\n"
    "      Bake a world's maps into DIR (default: out/NAME). N texels a face (default 256).\n"
    "      The air over a rocky surface is its own layer (NAME_air_*); --bake-down composes it into\n"
    "      the surface maps instead, for a renderer without layers.\n"
    "      --profile FILE.toml writes the maps as one target wants them (names, layout, which maps),\n"
    "      folding in what it can't use; profiles/ has examples. Implies --bake-down.\n"
    "      --state writes NAME_state: a rocky world's rock kinds (colour), their age (darker, older) and\n"
    "      regolith (alpha), from its history; for review.\n"
    "      --glb also writes DIR/NAME.glb: the planet as one file (glTF 2.0), its maps, clouds, air and\n"
    "      ring in it, which game engines and viewers open as it is.\n"
    "      --snis also writes DIR/snis/NAME-*N.png and NAME-planet.txt for SNIS's pbr_lab (--planet-maps).\n"
    "      --particles: a gas giant's particle count; auto keeps one density at every size.\n"
    "      --solver-res: the giant flow's storm solver, cells a face edge (default 256); 128 bakes a\n"
    "      giant in about half the time, with a coarser storm field.\n"
    "      --warped writes faces in Ecumene's own equi-angular layout, not as cube maps.\n"
    "  ecumene sweep WORLD.toml KEY FROM TO [--steps N] [--log] [--size N] [-o STRIP.png] [--solver-res N]\n"
    "                [--frames DIR] [--hold-history] [--driver NAME]\n"
    "      Bake the world at N values of KEY (default 8, size 128) and report how much its look\n"
    "      changes between neighbours; a step that changes far more than the rest is baked again at its\n"
    "      midpoint, and flagged as a seam if one half still holds nearly all of the change.\n"
    "      --frames writes each step's equirect maps to DIR/000, 001, ... (for tools/globe.py), and\n"
    "      bakes no midpoints. --hold-history gives every step the world file's own terrain (its\n"
    "      history baked once): for sweeping the climate, much faster.\n"
    "  ecumene check WORLD.toml\n"
    "      Read a world file and report what is wrong or doubtful in it.\n"
    "  ecumene derive WORLD.toml\n"
    "      Print what the world's keys imply before any layer runs: its kind, how much surface shows,\n"
    "      temperatures, climate, craters, glow, and a giant's cloud family and jets.\n"
    "  ecumene draw SEED [-o FILE]\n"
    "      Draw a whole world from a seed (0 to 4294967295): a world file of physical keys only\n"
    "      (star, body, composition), drawn in formation order from a population of airless, icy,\n"
    "      dusty, wet, volcanic, veiled, mid-size and giant worlds. To stdout, or FILE.\n"
    "  ecumene presets [NAME]\n"
    "      The starting descriptions a world file can name (preset = \"NAME\"); with NAME, a whole world\n"
    "      file written out from it, to edit.\n"
    "  ecumene params [--markdown]\n"
    "      Every world file key, with its unit, range and effect.\n"
    "  ecumene --version\n";

int usage_error(const std::string &what)
{
    std::fprintf(stderr, "ecumene: %s\n\n%s", what.c_str(), USAGE);
    return 2;
}

void report_warnings(const ecumene::World &w)
{
    for (const std::string &m : w.warnings)
        std::fprintf(stderr, "warning: %s\n", m.c_str());
    for (const std::string &m : ecumene::doubts(w))
        std::fprintf(stderr, "doubtful: %s\n", m.c_str());
}

int cmd_bake(int argc, char **argv)
{
    std::string world_path, dir, driver;
    int size = 256;
    ecumene::BakeOptions bake;
    ecumene::OutputOptions opt;
    bool snis = false, glb = false;
    std::optional<ecumene::ExportProfile> profile;
    for (int i = 0; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                throw std::invalid_argument(a + " needs a value");
            return argv[++i];
        };
        if (a == "-o")
            dir = next();
        else if (a == "--size")
            size = std::stoi(next());
        else if (a == "--particles") {
            std::string v = next();
            bake.particles = v == "auto" ? 0 : std::stoi(v);
        } else if (a == "--solver-res")
            bake.solver_res = std::stoi(next());
        else if (a == "--bake-down")
            bake.bake_down = true;
        else if (a == "--profile")
            profile = ecumene::load_profile(next()), bake.bake_down = true;
        else if (a == "--state")
            bake.state = true;
        else if (a == "--glb")
            glb = true;
        else if (a == "--snis")
            snis = true;
        else if (a == "--no-exr")
            opt.exr = false;
        else if (a == "--no-equirect")
            opt.equirect = false;
        else if (a == "--warped")
            opt.warped = true;
        else if (a == "--driver")
            driver = next();
        else if (!a.empty() && a[0] == '-')
            return usage_error("unknown option " + a);
        else if (world_path.empty())
            world_path = a;
        else
            return usage_error("one world file at a time");
    }
    if (world_path.empty())
        return usage_error("bake needs a world file");

    ecumene::World world = ecumene::load_world(world_path);
    report_warnings(world);
    opt.dir = dir.empty() ? "out/" + world.name : dir;
    if (profile)
        opt.profile = &*profile;

    auto device = ecumene::Device::create_headless(driver);
    std::fprintf(stderr, "gpu: %s (%s)\n", device->name().c_str(), device->driver().c_str());
    ecumene::BakedWorld baked = ecumene::bake_world(*device, world, size, bake);
    auto files = ecumene::write_world(world, baked, opt);
    std::fprintf(stderr, "%s: %zu files in %s\n", world.name.c_str(), files.size(), opt.dir.c_str());
    if (glb) {
        const std::string path = opt.dir + "/" + world.name + ".glb";
        const std::vector<uint8_t> file = ecumene::make_glb(world, baked);
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(file.data()), static_cast<std::streamsize>(file.size()));
        out.close();
        if (!out)
            throw std::runtime_error("cannot write " + path);
        std::fprintf(stderr, "%s: %s, %.1f MB\n", world.name.c_str(), path.c_str(), double(file.size()) / 1e6);
    }
    if (snis) {
        auto lab = ecumene::write_snis(world, baked, opt.dir + "/snis", size);
        std::fprintf(stderr, "%s: %zu files for SNIS's pbr_lab in %s/snis\n", world.name.c_str(), lab.size(),
                     opt.dir.c_str());
    }
    return 0;
}

int cmd_check(int argc, char **argv)
{
    if (argc != 1)
        return usage_error("check takes one world file");
    ecumene::World world = ecumene::load_world(argv[0]);
    report_warnings(world);
    std::printf("%s: look %d, seed %u, %s\n", world.name.c_str(), world.look, world.seed,
                world.warnings.empty() && ecumene::doubts(world).empty() ? "no problems" : "see above");
    return 0;
}

int cmd_derive(int argc, char **argv)
{
    if (argc != 1)
        return usage_error("derive takes one world file");
    ecumene::World world = ecumene::load_world(argv[0]);
    report_warnings(world);
    std::fputs(ecumene::derive_report(world).c_str(), stdout);
    return 0;
}

int cmd_draw(int argc, char **argv)
{
    std::string out;
    std::vector<std::string> pos;
    for (int i = 0; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-o" && i + 1 < argc)
            out = argv[++i];
        else
            pos.push_back(a);
    }
    if (pos.size() != 1)
        return usage_error("draw takes one seed");
    char *end = nullptr;
    const unsigned long long seed = std::strtoull(pos[0].c_str(), &end, 10);
    if (pos[0].empty() || *end != 0 || pos[0][0] == '-' || seed > 4294967295ULL)
        return usage_error("the seed is a whole number, 0 to 4294967295: " + pos[0]);
    const ecumene::Drawn d = ecumene::draw_world(uint32_t(seed));
    if (out.empty()) {
        std::fputs(d.text.c_str(), stdout);
        return 0;
    }
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!(f << d.text) || !f.flush()) {
        std::fprintf(stderr, "ecumene: cannot write %s\n", out.c_str());
        return 1;
    }
    std::fprintf(stderr, "%s: %s world\n", out.c_str(), ecumene::class_name(d.cls));
    return 0;
}

void sweep_progress(const ecumene::SweepStep &s, int i, int n)
{
    if (i < 0)   // a large step, looked at closer
        std::fprintf(stderr, "  to %-12g midpoint baked: the larger half holds %.0f%% of the change: %s\n", s.value,
                     100 * s.split, s.seam ? "a jump" : "smooth");
    else
        std::fprintf(stderr, "step %2d/%d  %-14g change %6.2f/255  %s\n", i + 1, n, s.value, s.change, s.note.c_str());
}

int cmd_sweep(int argc, char **argv)
{
    std::vector<std::string> pos;
    std::string driver;
    ecumene::SweepOptions o;
    for (int i = 0; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                throw std::invalid_argument(a + " needs a value");
            return argv[++i];
        };
        if (a == "--steps")
            o.steps = std::stoi(next());
        else if (a == "--log")
            o.log = true;
        else if (a == "--size")
            o.size = std::stoi(next());
        else if (a == "-o")
            o.strip = next();
        else if (a == "--frames")
            o.frames = next();
        else if (a == "--hold-history")
            o.hold_history = true;
        else if (a == "--solver-res")
            o.bake.solver_res = std::stoi(next());
        else if (a == "--driver")
            driver = next();
        else if (a.size() > 1 && a[0] == '-' && !(a[1] >= '0' && a[1] <= '9') && a[1] != '.')
            return usage_error("unknown option " + a);
        else
            pos.push_back(a);
    }
    if (pos.size() != 4)
        return usage_error("sweep needs a world file, a key and two values");
    o.key = pos[1];
    o.from = std::stod(pos[2]);
    o.to = std::stod(pos[3]);
    ecumene::World world = ecumene::load_world(pos[0]);
    report_warnings(world);
    auto device = ecumene::Device::create_headless(driver);
    auto steps = ecumene::sweep(*device, world, o, sweep_progress);
    auto seams = ecumene::sweep_seams(steps);
    if (seams.empty())
        std::fprintf(stderr, "no seams: no step jumps (large steps spread out when looked at closer)\n");
    for (int k : seams)
        std::fprintf(stderr, "seam between %g and %g: change %.2f/255\n", steps[std::size_t(k - 1)].value,
                     steps[std::size_t(k)].value, steps[std::size_t(k)].change);
    if (!o.strip.empty())
        std::fprintf(stderr, "strip: %s\n", o.strip.c_str());
    return 0;
}

int cmd_params(int argc, char **argv)
{
    if (argc == 1 && std::strcmp(argv[0], "--markdown") == 0) {
        std::fputs(ecumene::params_markdown().c_str(), stdout);
        return 0;
    }
    if (argc != 0)
        return usage_error("params takes only --markdown");
    for (const ecumene::Param &p : ecumene::world_params())
        std::printf("%-28s %-10s %s%s\n", p.key, p.unit, p.effect, p.in_use ? "" : " (not yet used)");
    return 0;
}

int cmd_presets(int argc, char **argv)
{
    if (argc == 0) {
        for (const ecumene::Preset &p : ecumene::presets())
            std::printf("%-20s %s\n", p.name, p.what);
        return 0;
    }
    const ecumene::Preset *p = argc == 1 ? ecumene::find_preset(argv[0]) : nullptr;
    if (!p)
        return usage_error("presets takes one name from its own list, or nothing");
    std::printf("# %s\nlook = %d\nseed = 1\nname = \"%s\"\n%s", p->what, ecumene::LOOK_VERSION, p->name, p->text);
    return 0;
}

}   // namespace

int main(int argc, char **argv)
{
    if (argc < 2)
        return usage_error("no command");
    std::string cmd = argv[1];
    try {
        if (cmd == "bake")
            return cmd_bake(argc - 2, argv + 2);
        if (cmd == "sweep")
            return cmd_sweep(argc - 2, argv + 2);
        if (cmd == "check")
            return cmd_check(argc - 2, argv + 2);
        if (cmd == "derive")
            return cmd_derive(argc - 2, argv + 2);
        if (cmd == "draw")
            return cmd_draw(argc - 2, argv + 2);
        if (cmd == "presets")
            return cmd_presets(argc - 2, argv + 2);
        if (cmd == "params")
            return cmd_params(argc - 2, argv + 2);
        if (cmd == "--version") {
            std::printf("ecumene %s, look %d\n", ECUMENE_VERSION, ecumene::LOOK_VERSION);
            return 0;
        }
        if (cmd == "--help" || cmd == "-h") {
            std::fputs(USAGE, stdout);
            return 0;
        }
        return usage_error("unknown command " + cmd);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "ecumene: %s\n", e.what());
        return 1;
    }
}
