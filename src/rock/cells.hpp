// The cube grid's cells and their edges, for what flows from cell to cell: the
// climate's heat and vapour (climate.cpp) and the wind's sand (sand.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "core/cube.hpp"

namespace ecumene::rock {

constexpr double NEAR_GROUND = 0.5;   // the prevailing wind down there over the steering wind aloft

// A cell's four edges, going round anticlockwise: the cell beyond, the ends'
// latitudes and which corners of the grid they are. Cells are skewed: the line
// between two centres meets their edge at an angle, up to 30 degrees off
// square, so what flows across it is `conduct` times the step between the
// cells less `skew` times the step along the edge (without that, heat spreads
// a tenth too slowly).
struct Edge {
    uint32_t to, a, b;
    double conduct, skew, lat_a, lat_b, run;   // run: how far east b lies of a, radians on the ground
    Vec3 out;   // straight out across it, as long as it is, radians
};

// `corners`: how many corners the grid has.
std::vector<std::array<Edge, 4>> cell_edges(int n, std::size_t &corners);

}   // namespace ecumene::rock
