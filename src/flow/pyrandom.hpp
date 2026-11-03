// Python's random.Random (CPython 3.12+): MT19937 seeded by init_by_array,
// random(), getrandbits-based randbelow, uniform, randint, gauss and sample,
// draw for draw, so a port of a fluid_advect tool gives its exact output.
#pragma once

#include <cmath>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <vector>

namespace ecumene::flow {

class PyRandom {
  public:
    // random.Random(seed) for a non-negative integer seed below 2^64.
    explicit PyRandom(uint64_t seed)
    {
        std::vector<uint32_t> key{uint32_t(seed)};
        if (seed >> 32)
            key.push_back(uint32_t(seed >> 32));
        init_by_array(key);
    }

    double random()
    {
        uint32_t a = genrand() >> 5, b = genrand() >> 6;
        return (a * 67108864.0 + b) * (1.0 / 9007199254740992.0);
    }

    // _randbelow_with_getrandbits, for n >= 1.
    uint32_t below(uint32_t n)
    {
        int k = 0;
        while (k < 32 && (n >> k))
            k++;
        auto bits = [&]() { return k == 0 ? 0U : genrand() >> (32 - k); };
        uint32_t r = bits();
        while (r >= n)
            r = bits();
        return r;
    }

    double uniform(double a, double b) { return a + (b - a) * random(); }
    long randint(long a, long b) { return a + long(below(uint32_t(b - a + 1))); }

    double gauss(double mu, double sigma)
    {
        double z;
        if (have_next_) {
            z = next_;
            have_next_ = false;
        } else {
            const double x2pi = random() * 2 * M_PI;
            const double g2rad = std::sqrt(-2.0 * std::log(1.0 - random()));
            z = std::cos(x2pi) * g2rad;
            next_ = std::sin(x2pi) * g2rad;
            have_next_ = true;
        }
        return mu + z * sigma;
    }

    // random.sample(range(n), k): the indices chosen, in order.
    std::vector<std::size_t> sample(std::size_t n, std::size_t k)
    {
        if (k > n)
            throw std::invalid_argument("sample larger than population");
        std::vector<std::size_t> result(k);
        std::size_t setsize = 21;
        if (k > 5)
            setsize += std::size_t(std::pow(4.0, std::ceil(std::log(double(k) * 3) / std::log(4.0))));
        if (n <= setsize) {
            std::vector<std::size_t> pool(n);
            for (std::size_t i = 0; i < n; i++)
                pool[i] = i;
            for (std::size_t i = 0; i < k; i++) {
                std::size_t j = below(uint32_t(n - i));
                result[i] = pool[j];
                pool[j] = pool[n - i - 1];
            }
        } else {
            std::set<std::size_t> selected;
            for (std::size_t i = 0; i < k; i++) {
                std::size_t j = below(uint32_t(n));
                while (selected.count(j))
                    j = below(uint32_t(n));
                selected.insert(j);
                result[i] = j;
            }
        }
        return result;
    }

  private:
    static constexpr uint32_t N = 624, M = 397;

    void init_genrand(uint32_t s)
    {
        mt_[0] = s;
        for (uint32_t i = 1; i < N; i++)
            mt_[i] = 1812433253U * (mt_[i - 1] ^ (mt_[i - 1] >> 30)) + i;
    }

    void init_by_array(const std::vector<uint32_t> &key)
    {
        init_genrand(19650218U);
        const uint32_t len = uint32_t(key.size());
        uint32_t i = 1, j = 0;
        for (uint32_t k = N > len ? N : len; k; k--) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1664525U)) + key[j] + j;
            i++;
            j++;
            if (i >= N) {
                mt_[0] = mt_[N - 1];
                i = 1;
            }
            if (j >= len)
                j = 0;
        }
        for (uint32_t k = N - 1; k; k--) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1566083941U)) - i;
            i++;
            if (i >= N) {
                mt_[0] = mt_[N - 1];
                i = 1;
            }
        }
        mt_[0] = 0x80000000U;
        mti_ = N;
    }

    uint32_t genrand()
    {
        if (mti_ >= N) {
            for (uint32_t k = 0; k < N; k++) {
                uint32_t y = (mt_[k] & 0x80000000U) | (mt_[(k + 1) % N] & 0x7fffffffU);
                mt_[k] = mt_[(k + M) % N] ^ (y >> 1) ^ ((y & 1U) ? 0x9908b0dfU : 0U);
            }
            mti_ = 0;
        }
        uint32_t y = mt_[mti_++];
        y ^= y >> 11;
        y ^= (y << 7) & 0x9d2c5680U;
        y ^= (y << 15) & 0xefc60000U;
        y ^= y >> 18;
        return y;
    }

    uint32_t mt_[N];
    uint32_t mti_ = N + 1;
    double next_ = 0;
    bool have_next_ = false;
};

}   // namespace ecumene::flow
