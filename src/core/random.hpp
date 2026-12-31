// Random numbers that are the same on every system. The generator (std::mt19937) is fixed by the C++
// standard, but what std::uniform_real_distribution and std::normal_distribution make of it is each
// library's own affair, so a seed gave another giant on a Mac. These give, to the last bit, what GCC's
// library does (13 to 15), which every world so far was made with.
#pragma once

#include <cmath>
#include <random>

namespace ecumene {

struct UniformFloat {
    float a = 0, b = 1;
    float operator()(std::mt19937 &rng) const
    {
        float u = float(rng()) / 4294967296.0f;
        if (u >= 1.0f)
            u = std::nextafter(1.0f, 0.0f);
        return u * (b - a) + a;
    }
};

// Mean 0, spread 1, by Marsaglia's polar method, which makes them in pairs.
class NormalFloat {
public:
    float operator()(std::mt19937 &rng)
    {
        if (saved_) {
            saved_ = false;
            return next_;
        }
        const UniformFloat u;
        float x, y, r2;
        do {
            x = float(double(2.0f * u(rng)) - 1.0);
            y = float(double(2.0f * u(rng)) - 1.0);
            r2 = x * x + y * y;
        } while (r2 > 1.0f || r2 == 0.0f);
        const float k = std::sqrt(-2 * std::log(r2) / r2);
        next_ = x * k;
        saved_ = true;
        return y * k;
    }

private:
    float next_ = 0;
    bool saved_ = false;
};

}   // namespace ecumene
