#pragma once

#include <array>
#include <cstdint>
#include <utility>

template <std::size_t TableSize = 1024>
class CuckooMap {
    static_assert((TableSize & (TableSize - 1)) == 0, "TableSize must be a power of 2");
    static_assert(TableSize >= 4, "TableSize must be at least 4");

public:
    static constexpr uint32_t kMask = static_cast<uint32_t>(TableSize - 1);
    static constexpr uint32_t kEmptyKey = 0xFFFFFFFFu;
    static constexpr uint16_t kInvalidValue = 0xFFFFu;

    constexpr CuckooMap() noexcept { clear(); }

    constexpr void clear() noexcept { m_keys.fill(kEmptyKey); }

    // Hot path: reads ONLY from the 4 KB m_keys array on misses
   [[nodiscard]] constexpr uint16_t find(uint32_t icao) const noexcept {
        const uint32_t i1 = h1(icao);
        const uint32_t i2 = h2(icao);

        const bool hit1 = (m_keys[i1] == icao);
        const bool hit2 = (m_keys[i2] == icao);

        // Branchless selection (compiles to CMOV instructions)
        uint16_t res = hit1 ? m_values[i1] : kInvalidValue;
        res = hit2 ? m_values[i2] : res;
        return res;
    }


    // Inserts or updates (icao -> idx).
    // Returns kInvalidValue if nothing was displaced, or the displaced value on a kick cycle.
    [[nodiscard]] constexpr uint16_t insert(uint32_t icao, uint16_t idx) noexcept {
        const uint32_t i1 = h1(icao);
        if (m_keys[i1] == icao) { m_values[i1] = idx; return kInvalidValue; }

        const uint32_t i2 = h2(icao);
        if (m_keys[i2] == icao) { m_values[i2] = idx; return kInvalidValue; }

        uint32_t curr_key = icao;
        uint16_t curr_val = idx;
        uint32_t pos = i1;

        for (int kicks = 0; kicks < 64; ++kicks) {
            if (m_keys[pos] == kEmptyKey) {
                m_keys[pos] = curr_key;
                m_values[pos] = curr_val;
                return kInvalidValue;
            }
            std::swap(m_keys[pos], curr_key);
            std::swap(m_values[pos], curr_val);

            const uint32_t p1 = h1(curr_key);
            const uint32_t p2 = h2(curr_key);
            pos = (pos == p1) ? p2 : p1;
        }
        return curr_val;
    }

    // Removes key and returns its associated value (or kInvalidValue if absent)
    constexpr uint16_t erase(uint32_t icao) noexcept {
        const uint32_t i1 = h1(icao);
        if (m_keys[i1] == icao) {
            m_keys[i1] = kEmptyKey;
            return m_values[i1];
        }
        const uint32_t i2 = h2(icao);
        if (m_keys[i2] == icao) {
            m_keys[i2] = kEmptyKey;
            return m_values[i2];
        }
        return kInvalidValue;
    }

private:
    alignas(64) std::array<uint32_t, TableSize> m_keys{};
    alignas(64) std::array<uint16_t, TableSize> m_values{};

   /* [[nodiscard]] static constexpr uint32_t h1(uint32_t key) noexcept {
        return ((key * 0x9E3779B1u) ^ (key >> 16)) & kMask;
    }

    [[nodiscard]] static constexpr uint32_t h2(uint32_t key) noexcept {
        return ((key * 0x85EBCA6Bu) ^ (key >> 13)) & kMask;
    }*/
    [[nodiscard]] static constexpr uint16_t h1(uint32_t key) noexcept {
        return static_cast<uint16_t>((key * 0x9E3779B1u) >> 22);
    }

    [[nodiscard]] static constexpr uint16_t h2(uint32_t key) noexcept {
        return static_cast<uint16_t>((key * 0x85EBCA6Bu) >> 22);
    }

};

