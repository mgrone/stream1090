/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <array>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>

template <
    std::unsigned_integral Index = uint16_t,
    std::size_t MaxSize = 500,
    Index InvalidIndex = std::numeric_limits<Index>::max()
>
    requires (MaxSize > 0) && (MaxSize <= InvalidIndex)
class IndexPool {
public:
    using value_type = Index;

    static constexpr Index Invalid = InvalidIndex;

    constexpr IndexPool() noexcept = default;

    constexpr void clear() noexcept {
        m_next = 0;
        m_free_top = 0;
    }

    // Allocates an index in [0, MaxSize - 1], or returns Invalid if full
    [[nodiscard]] constexpr Index allocate() noexcept {
        if (m_free_top > 0) {
            return m_free[--m_free_top];
        }
        if (m_next < MaxSize) {
            return m_next++;
        }
        return Invalid;
    }

    // Returns an index to the pool for reuse
    constexpr void free(Index idx) noexcept {
        if (idx == Invalid) return;
        //assert(idx < MaxSize && "Index out of range");
        //assert(m_free_top < MaxSize && "Double free detected");
        m_free[m_free_top++] = idx;
    }

    [[nodiscard]] constexpr std::size_t active_count() const noexcept {
        return static_cast<std::size_t>(m_next - m_free_top);
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return active_count() == 0; }
    [[nodiscard]] constexpr bool full() const noexcept { return active_count() == MaxSize; }

private:
    std::array<Index, MaxSize> m_free{};
    Index m_next = 0;
    Index m_free_top = 0;
};
