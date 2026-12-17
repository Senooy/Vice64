#pragma once
#include <cstddef>
#include <cstdint>

namespace v64::audio {

// Instance-owned Fisher-Yates xorshift32 shuffle-bag.
// Plays every entry in random order before reshuffling, and never repeats the last item across reshuffles.
template <size_t N>
class ShuffleBag {
    static_assert(N > 0, "ShuffleBag requires at least one element");

public:
    explicit ShuffleBag(uint32_t initRng = 0x9E3779B9u) noexcept
        : pos_(N),
          lastIdx_(-1),
          rng_(initRng != 0u ? initRng : 0x9E3779B9u),
          initRng_(initRng != 0u ? initRng : 0x9E3779B9u) {}

    void reset() noexcept {
        pos_ = N;
        lastIdx_ = -1;
        rng_ = initRng_;
    }

    uint32_t next(const uint32_t (&table)[N], uint32_t seed) noexcept {
        rng_ ^= seed + 0x9E3779B9u + (rng_ << 6u) + (rng_ >> 2u);
        if (rng_ == 0u) {
            rng_ = initRng_;
        }

        if (pos_ >= N) {
            for (size_t i = 0; i < N; ++i) {
                bag_[i] = i;
            }
            for (size_t i = N - 1; i > 0; --i) {
                const size_t j = static_cast<size_t>(nextRng() % static_cast<uint32_t>(i + 1));
                const size_t tmp = bag_[i];
                bag_[i] = bag_[j];
                bag_[j] = tmp;
            }
            if constexpr (N > 1) {
                if (lastIdx_ >= 0 && static_cast<int>(bag_[0]) == lastIdx_) {
                    const size_t tmp = bag_[0];
                    bag_[0] = bag_[N - 1];
                    bag_[N - 1] = tmp;
                }
            }
            pos_ = 0;
        }

        const size_t idx = bag_[pos_++];
        lastIdx_ = static_cast<int>(idx);
        return table[idx];
    }

private:
    uint32_t nextRng() noexcept {
        rng_ ^= rng_ << 13u;
        rng_ ^= rng_ >> 17u;
        rng_ ^= rng_ << 5u;
        return rng_;
    }

    size_t bag_[N]{};
    size_t pos_ = N;
    int lastIdx_ = -1;
    uint32_t rng_ = 0x9E3779B9u;
    uint32_t initRng_ = 0x9E3779B9u;
};

} // namespace v64::audio
