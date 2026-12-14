/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <array>
#include <bit>
#include <concepts>
#include <cstdint>

template <uint32_t NumBits, std::unsigned_integral KeyType = uint32_t>
class BitsetFixed {
    static_assert(NumBits > 0 && (NumBits % 32u) == 0,
                  "NumBits must be a positive multiple of 32");

public:
    static constexpr uint32_t Size = NumBits;
    static constexpr uint32_t NumWords = NumBits / 32u;

    constexpr BitsetFixed() noexcept = default;

    constexpr bool test(KeyType idx) const noexcept {
        return (m_words[idx >> 5] >> (idx & 31u)) & 1u;
    }

    constexpr bool operator[](KeyType idx) const noexcept {
        return test(idx);
    }

    constexpr void set(KeyType idx) noexcept {
        m_words[idx >> 5] |= (1u << (idx & 31u));
    }

    constexpr void clear(KeyType idx) noexcept {
        m_words[idx >> 5] &= ~(1u << (idx & 31u));
    }

    constexpr void assign(KeyType idx, bool value) noexcept {
        const uint32_t mask = 1u << (idx & 31u);
        uint32_t& word = m_words[idx >> 5];
        word = value ? (word | mask) : (word & ~mask);
    }

    constexpr void resetAll() noexcept {
        m_words.fill(0u);
    }

    constexpr uint32_t count() const noexcept {
        uint32_t total = 0;
        for (uint32_t w : m_words) {
            total += static_cast<uint32_t>(std::popcount(w));
        }
        return total;
    }

private:
    alignas(64) std::array<uint32_t, NumWords> m_words{};
};


