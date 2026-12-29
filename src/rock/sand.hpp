// Sand on the wind (docs/superpowers/specs/2026-12-27-sand-design.md): worn
// from dry, bare ground, carried by the winds of the climate cell by cell,
// and left where they drop it. On the CPU, on a cube of 6 x n x n.
#pragma once

#include <vector>

namespace ecumene::rock {

constexpr int SAND_N = 128;   // ~80 km a cell on Earth

struct SandInput {
    int n = SAND_N;
    double radius_km = 6371, gravity = 9.81;
    double air_kg_m3 = 1.2, wind_ms = 10;   // the air at the ground, and its typical wind (Conditions)
    double grain_kg_m3 = 2650;
    double hadley_deg = 30, contrast = 1, obliquity_deg = 23.44;
    bool locked = false;                    // the wind blows in toward noon, +x
    bool fallout = false;                   // it fell from the air as haze: sand, and dunes, only where the wind has worked it
    double myr = 1;                         // how long the ground has been as it is
    // Per cell. Empty: a flat, dry, bare world, wearing a metre.
    std::vector<float> height_km;
    std::vector<float> made_m;   // sand worn from the cell over that time, m
    std::vector<float> loose;    // how freely its sand moves: 1 dry and bare, 0 held by plants, water or ice
    std::vector<float> dark;     // how dark its rock's sand is, 0..1
    std::vector<float> sea;      // its share under water, which swallows sand
};

struct SandMap {
    int n = 0;
    std::vector<float> sand_m;   // how deep it lies, the cell's mean
    std::vector<float> cover;    // the cell's share under loose sand
    std::vector<float> swept;    // how bare the wind keeps the rest, 0..1
    std::vector<float> dark;     // the sand's own darkness, 0..1
    double flux_m2_yr = 0;       // what crosses a metre in a year over open ground all under sand, its median
    double made_km3 = 0, lying_km3 = 0, drowned_km3 = 0;
};

// The wind's shear speed that keeps sand moving, m/s: Shao and Lu (2000)'s to
// start it, times how much less keeps it going once grains splash more up
// (Kok et al. 2012: 0.8 on Earth, ~0.1 on Mars, 1 in air as thick as Titan's).
double sand_threshold_ms(double gravity, double air_kg_m3, double grain_kg_m3);

SandMap run_sand(const SandInput &in);

}   // namespace ecumene::rock
