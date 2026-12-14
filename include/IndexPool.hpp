#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

template <std::size_t MaxSize = 500>
class IndexPool {
    static_assert(MaxSize > 0 && MaxSize < 0xFFFFu, "MaxSize must fit in uint16_t without colliding with kInvalidIndex");

public:
    static constexpr uint16_t kInvalidIndex = 0xFFFFu;

    constexpr IndexPool() noexcept = default;

    constexpr void clear() noexcept {
        m_next = 0;
        m_free_top = 0;
    }

    // Allocates an index in [0, MaxSize - 1], or returns kInvalidIndex if full
    [[nodiscard]] constexpr uint16_t allocate() noexcept {
        if (m_free_top > 0) {
            return m_free[--m_free_top];
        }
        if (m_next < MaxSize) {
            return m_next++;
        }
        return kInvalidIndex;
    }

    // Returns an index to the pool for reuse
    constexpr void free(uint16_t idx) noexcept {
        if (idx == kInvalidIndex) return;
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
    std::array<uint16_t, MaxSize> m_free{};
    uint16_t m_next = 0;
    uint16_t m_free_top = 0;
};
