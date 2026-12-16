/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

template <
    std::unsigned_integral Key = uint32_t,
    typename Value = uint16_t,
    std::size_t TableSize = 1024,
    Key EmptyKey = std::numeric_limits<Key>::max(),
    Value InvalidValue = std::unsigned_integral<Value> ? std::numeric_limits<Value>::max() : Value{}
>
    requires ((TableSize & (TableSize - 1)) == 0) && (TableSize >= 4) && (TableSize <= (1ULL << 31))
class CuckooMap {
public:
    using key_type = Key;
    using mapped_type = Value;

    static constexpr uint32_t Shift = 32 - static_cast<uint32_t>(std::countr_zero(TableSize));
    static constexpr Key Empty = EmptyKey;
    static constexpr Value Invalid = InvalidValue;

    constexpr CuckooMap() noexcept { clear(); }

    constexpr void clear() noexcept { m_keys.fill(Empty); }

    // Hot path: reads ONLY from the m_keys array
    [[nodiscard]] constexpr bool contains(Key key) const noexcept {
        return (m_keys[h1(key)] == key) | (m_keys[h2(key)] == key);
    }

    // Hot path: reads ONLY from the m_keys array on misses
    [[nodiscard]] constexpr Value find(Key key) const noexcept {
        const uint32_t i1 = h1(key);
        const uint32_t i2 = h2(key);

        const bool hit1 = (m_keys[i1] == key);
        const bool hit2 = (m_keys[i2] == key);

        if (hit1 | hit2) [[unlikely]] {
            return hit1 ? m_values[i1] : m_values[i2];
        }
        return Invalid;
    }

    // Inserts or updates (key -> val).
    // Returns Invalid if nothing was displaced, or the displaced value on a kick cycle.
    [[nodiscard]] constexpr Value insert(Key key, Value val) noexcept {
        const uint32_t i1 = h1(key);
        if (m_keys[i1] == key) { m_values[i1] = std::move(val); return Invalid; }

        const uint32_t i2 = h2(key);
        if (m_keys[i2] == key) { m_values[i2] = std::move(val); return Invalid; }

        Key curr_key = key;
        Value curr_val = std::move(val);
        uint32_t pos = i1;

        for (int kicks = 0; kicks < 64; ++kicks) {
            if (m_keys[pos] == Empty) {
                m_keys[pos] = curr_key;
                m_values[pos] = std::move(curr_val);
                return Invalid;
            }
            std::swap(m_keys[pos], curr_key);
            std::swap(m_values[pos], curr_val);

            const uint32_t p1 = h1(curr_key);
            const uint32_t p2 = h2(curr_key);
            pos = (pos == p1) ? p2 : p1;
        }
        return curr_val;
    }

    // Removes key and returns its associated value (or Invalid if absent)
    constexpr Value erase(Key key) noexcept {
        const uint32_t i1 = h1(key);
        if (m_keys[i1] == key) {
            m_keys[i1] = Empty;
            return std::move(m_values[i1]);
        }
        const uint32_t i2 = h2(key);
        if (m_keys[i2] == key) {
            m_keys[i2] = Empty;
            return std::move(m_values[i2]);
        }
        return Invalid;
    }

private:
    alignas(64) std::array<Key, TableSize> m_keys{};
    alignas(64) std::array<Value, TableSize> m_values{};

    [[nodiscard]] static constexpr uint32_t h1(Key key) noexcept {
        if constexpr (sizeof(Key) > 4) {
            key ^= key >> 32;
        }
        return (static_cast<uint32_t>(key) * 0x9E3779B1u) >> Shift;
    }

    [[nodiscard]] static constexpr uint32_t h2(Key key) noexcept {
        if constexpr (sizeof(Key) > 4) {
            key ^= key >> 32;
        }
        return (static_cast<uint32_t>(key) * 0x85EBCA6Bu) >> Shift;
    }
};
