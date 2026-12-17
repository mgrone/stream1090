/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2025 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include "CuckooMap.hpp"
#include "IndexPool.hpp"
#include "Stats.hpp"

class ICAOTable {
public:
	// Maximum number of plane entries stored simultaneously
	static constexpr std::size_t MaxPlanes = 512;
	// Hash map size (power of two >= 2 * MaxPlanes)
	static constexpr std::size_t MapSize   = 1024;
	// 24-bit ICAO address mask (strips capability / control bits)
	static constexpr uint32_t ICAOMask = 0x00FFFFFFu;

	// Time-to-live in seconds
	static constexpr uint8_t TTL_not_trusted = 10;
	static constexpr uint8_t TTL_trusted     = 30;

	// 1 MHz tick windows when corroborating rejected AP frames
	static constexpr uint32_t RejectedCandidateMinTicks = 100;
	static constexpr uint32_t RejectedCandidateMaxTicks = 2'000'000;

	// Altitude & squawk validation constants
	static constexpr uint16_t SquawkUnset   = 0xFFFFu;
	static constexpr int32_t  AltitudeUnset = std::numeric_limits<int32_t>::min();
	static constexpr int32_t  ALT_min_ft    = -1000;
	static constexpr int32_t  ALT_max_ft    = 65000;


	class Iterator {
	public:
		static constexpr uint16_t InvalidRaw = 0xFFFFu;
		static constexpr uint16_t TrustedBit = 0x8000u; // Bit 15
		static constexpr uint16_t IndexMask  = static_cast<uint16_t>(MaxPlanes - 1); // 0x01FFu for 512

		static_assert(MaxPlanes > 0 && MaxPlanes <= 1024 && ((MaxPlanes & (MaxPlanes - 1)) == 0),
			"MaxPlanes must be a power of two in [1, 1024]");

		constexpr Iterator() noexcept = default;

		// Construct from a raw packed map entry (e.g., from Map::find)
		constexpr explicit Iterator(uint16_t raw) noexcept : m_raw(raw) {
			assert(raw == InvalidRaw || (raw & IndexMask) < MaxPlanes);
		}

		// Construct from a pool index + trust state
		constexpr Iterator(uint16_t idx, bool trusted) noexcept
			: m_raw(idx == InvalidRaw ? InvalidRaw : static_cast<uint16_t>(idx | (trusted ? TrustedBit : 0u))) {
			assert(idx == InvalidRaw || idx < MaxPlanes);
		}

		[[nodiscard]] constexpr bool isValid() const noexcept {
			return m_raw != InvalidRaw;
		}

		[[nodiscard]] constexpr explicit operator bool() const noexcept {
			return isValid();
		}

		[[nodiscard]] constexpr bool isTrusted() const noexcept {
			return isValid() && ((m_raw & TrustedBit) != 0);
		}

		// Masked slot index in [0, MaxPlanes - 1]
		[[nodiscard]] constexpr uint16_t index() const noexcept {
			return m_raw & IndexMask;
		}

		// Copy with TrustedBit set
		[[nodiscard]] constexpr Iterator verified() const noexcept {
			return Iterator(static_cast<uint16_t>(m_raw | TrustedBit));
		}

		// Raw packed value for storing in Map
		[[nodiscard]] constexpr uint16_t raw() const noexcept {
			return m_raw;
		}

		constexpr bool operator==(const Iterator&) const noexcept = default;

	private:
		uint16_t m_raw = InvalidRaw;
	};

	// Maps 24-bit ICAO hex -> packed Iterator::raw() (EmptyKey = FFFFFFFF, InvalidValue = Iterator::InvalidRaw)
	using Map  = CuckooMap<uint32_t, uint16_t, MapSize, std::numeric_limits<uint32_t>::max(), Iterator::InvalidRaw>;
	
	// Administers free slot indices in [0, MaxPlanes - 1]
	using Pool = IndexPool<uint16_t, MaxPlanes, Iterator::InvalidRaw>;

	ICAOTable() noexcept {
		m_table.fill(Entry{0});
		m_TTL.fill(TTLEntry{0, 0});
		m_msgStatTable.fill(MsgStatEntry{0});
		m_squawkAlt.fill(SquawkAltState{});
	}

	// Simple lookup by ICAO hex
	[[nodiscard]] Iterator find(uint32_t icao) const noexcept {
		return Iterator(m_map.find(icao & ICAOMask));
	}

	// Simple check for containment by ICAO hex
	[[nodiscard]] bool contains(uint32_t icao) const noexcept {
		return m_map.contains(icao & ICAOMask);
	}

	// Checks if an already-resolved entry matches the full icaoWithCA (including CA/CF bits)
	[[nodiscard]] bool matchesWithCA(Iterator it, uint32_t icaoWithCA) const noexcept {
		return it.isValid() && (m_table[it.index()].icao == icaoWithCA);
	}

	// Refreshes the stored icaoWithCA bits when a verified (crc == 0) frame arrives
	void updateCA(Iterator it, uint32_t icaoWithCA) noexcept {
		assert(it.isValid());
		assert((m_table[it.index()].icao & ICAOMask) == (icaoWithCA & ICAOMask));
		m_table[it.index()].icao = icaoWithCA;
	}

	// Looks up an ICAO together with the transponder capabilities
	[[nodiscard]] Iterator findWithCA(uint32_t icaoWithCA) const noexcept {
		const Iterator it(m_map.find(icaoWithCA & ICAOMask));
		if (!it) [[likely]]
			return Iterator();

		return (m_table[it.index()].icao == icaoWithCA) ? it : Iterator();
	}

	Iterator insertWithCA(uint32_t icaoWithCA) noexcept {
		const uint32_t icao = icaoWithCA & ICAOMask;
		if (icao == 0)
			return Iterator();

		// Existing aircraft: refresh CA bits in m_table while preserving trust state
		if (const Iterator existing(m_map.find(icao)); existing) {
			m_table[existing.index()].icao = icaoWithCA;
			return existing;
		}

		const uint16_t idx = m_pool.allocate();
		if (idx == Pool::Invalid) {
			Stats::log(Stats::Event::ICAO_POOL_FULL);
			return Iterator();
		}

		Stats::log(Stats::Event::ICAO_INSERTED);
		doResetEntry(idx);
		m_table[idx].icao = icaoWithCA;


		doResetEntry(idx);
		m_table[idx].icao = icaoWithCA;

		const Iterator created(idx, false);
		const uint16_t evictedRaw = m_map.insert(icao, created.raw());
		if (evictedRaw != Map::Invalid) [[unlikely]] {
			const uint16_t evictedIdx = Iterator(evictedRaw).index();
			if (m_TTL[evictedIdx].ttl_trusted > 0)
				Stats::log(Stats::Event::ICAO_DEMOTED);
			Stats::log(Stats::Event::ICAO_EVICTED);
			doResetEntry(evictedIdx);
			m_pool.free(evictedIdx);
		}
		return created;
	}

	bool confirmRejectedShort(Iterator it, uint64_t frame) noexcept {
		return confirmRejectedFrame(it.index(), 0, frame, 56);
	}

	bool confirmRejectedLong(Iterator it, uint64_t high, uint64_t low) noexcept {
		return confirmRejectedFrame(it.index(), high, low, 112);
	}

	void tick() noexcept {
		m_clockUs++;

		if (++m_time1Mhz == 1'000'000)
			m_time1Mhz = 0;

		if (m_time1Mhz >= MaxPlanes)
			return;

		doTickForEntry(static_cast<uint16_t>(m_time1Mhz));
	}

	// Promotes entry to trusted in both m_TTL and m_map, and refreshes both TTLs
	Iterator markAsTrustedSeen(Iterator entry) noexcept {
		const uint16_t idx = entry.index();
		m_TTL[idx].ttl_trusted = TTL_trusted;
		m_TTL[idx].ttl         = TTL_not_trusted;

		if (!entry.isTrusted()) {
			Stats::log(Stats::Event::ICAO_PROMOTED);
			const uint32_t icao = m_table[idx].icao & ICAOMask;
			const Iterator verified = entry.verified();
			[[maybe_unused]] const auto evicted = m_map.insert(icao, verified.raw());
			assert(evicted == Map::Invalid && "Updating an existing key cannot evict");
			return verified;
		}
		return entry;
	}

	void markAsSeen(Iterator entry, uint8_t ttl = TTL_not_trusted) noexcept {
		m_TTL[entry.index()].ttl = ttl;
	}

	[[nodiscard]] bool isTrusted(Iterator entry) const noexcept {
		return isAlive(entry) && (m_TTL[entry.index()].ttl_trusted > 0);
	}

	[[nodiscard]] bool isAlive(Iterator entry) const noexcept {
		return entry.isValid() && (m_TTL[entry.index()].ttl > 0);
	}

	bool checkSquawk(Iterator entry, uint16_t newSqwk, uint64_t nowUs) noexcept {
		auto& state = m_squawkAlt[entry.index()];

		if (state.confirmed_sqwk == newSqwk) {
			state.candidate_sqwk = SquawkUnset;
			return true;
		}

		if (state.candidate_sqwk == newSqwk) {
			const uint64_t dtUs = nowUs - state.candidate_sqwk_us;
			if (dtUs >= 64 && dtUs <= 15'000'000) {
				state.confirmed_sqwk = newSqwk;
				state.candidate_sqwk = SquawkUnset;
				return true;
			}
		}

		state.candidate_sqwk    = newSqwk;
		state.candidate_sqwk_us = nowUs;
		return false;
	}


	[[nodiscard]] static constexpr int32_t maxAllowedAltDeltaFt(uint64_t dtUs) noexcept {
		// 250 ft quantization/jitter margin + 150 ft/s (9,000 fpm) max vertical rate, capped at 2,500 ft
		const int64_t rateMargin = (static_cast<int64_t>(dtUs) * 150) / 1'000'000;
		const int64_t allowed    = 250 + rateMargin;
		return static_cast<int32_t>(allowed > 2500 ? 2500 : allowed);
	}

	bool checkAltitude(Iterator entry, int32_t newAltFt, uint64_t nowUs) noexcept {
		if (newAltFt < ALT_min_ft || newAltFt > ALT_max_ft)
			return false;

		auto& state = m_squawkAlt[entry.index()];

		if (state.confirmed_alt_ft != AltitudeUnset) {
			const uint64_t dtUs = nowUs - state.confirmed_alt_us;
			if (dtUs <= 20'000'000 && std::abs(newAltFt - state.confirmed_alt_ft) <= maxAllowedAltDeltaFt(dtUs)) {
				state.confirmed_alt_ft = newAltFt;
				state.confirmed_alt_us = nowUs;
				state.candidate_alt_ft = AltitudeUnset;
				return true;
			}
		}

		if (state.candidate_alt_ft != AltitudeUnset) {
			const uint64_t dtUs = nowUs - state.candidate_alt_us;
			if (dtUs >= 64 && dtUs <= 15'000'000 && std::abs(newAltFt - state.candidate_alt_ft) <= maxAllowedAltDeltaFt(dtUs)) {
				state.confirmed_alt_ft = newAltFt;
				state.confirmed_alt_us = nowUs;
				state.candidate_alt_ft = AltitudeUnset;
				return true;
			}
		}

		state.candidate_alt_ft = newAltFt;
		state.candidate_alt_us = nowUs;
		return false;
	}

	[[nodiscard]] uint64_t busyUntilUs(Iterator it) const noexcept {
		return m_msgStatTable[it.index()].busy_until_us;
	}

	void setBusyUntilUs(Iterator it, uint64_t endTimeUs) noexcept {
		m_msgStatTable[it.index()].busy_until_us = endTimeUs;
	}

private:
	struct Entry {
		uint32_t icao;
	};

	struct TTLEntry {
		uint8_t ttl;
		uint8_t ttl_trusted;
	};

	struct MsgStatEntry {
		uint64_t busy_until_us;
	};

	struct SquawkAltState {
		// Altitude state (stored directly in feet as int32_t — no / 25 quantization)
		uint64_t confirmed_alt_us = 0;
		uint64_t candidate_alt_us = 0;
		int32_t  confirmed_alt_ft = AltitudeUnset;
		int32_t  candidate_alt_ft = AltitudeUnset;

		// Squawk state (13-bit ID field)
		uint64_t candidate_sqwk_us = 0;
		uint16_t confirmed_sqwk    = SquawkUnset;
		uint16_t candidate_sqwk    = SquawkUnset;
	};

	struct RejectedFrameEntry {
		uint64_t high       { 0 };
		uint64_t low        { 0 };
		uint64_t firstSeen  { 0 };
		uint8_t  bits       { 0 };
	};

	bool confirmRejectedFrame(uint16_t index, uint64_t high, uint64_t low, uint8_t bits) noexcept {
		auto& candidate = m_rejectedFrames[index];
		const auto age  = m_clockUs - candidate.firstSeen;

		if (candidate.bits == bits && candidate.high == high && candidate.low == low) {
			if (age >= RejectedCandidateMinTicks && age <= RejectedCandidateMaxTicks) {
				candidate.firstSeen = m_clockUs;
				return true;
			}
			if (age < RejectedCandidateMinTicks)
				return false;
		}

		candidate = RejectedFrameEntry{high, low, m_clockUs, bits};
		return false;
	}

	void doTickForEntry(uint16_t index) noexcept {
		auto& entry = m_table[index];
		if (entry.icao == 0)
			return;

		const uint32_t icao = entry.icao & ICAOMask;

		if (m_TTL[index].ttl_trusted > 0) {
			if (--m_TTL[index].ttl_trusted == 0) {
				Stats::log(Stats::Event::ICAO_DEMOTED);
				[[maybe_unused]] const auto evicted = m_map.insert(icao, Iterator(index, false).raw());
				assert(evicted == Map::Invalid && "Updating an existing key cannot evict");
			}
		}

		if (m_TTL[index].ttl > 0) {
			if (--m_TTL[index].ttl == 0) {
				if (m_TTL[index].ttl_trusted > 0)
					Stats::log(Stats::Event::ICAO_DEMOTED);
				Stats::log(Stats::Event::ICAO_EXPIRED);
				doResetEntry(index);
				m_map.erase(icao);
				m_pool.free(index);
			}
		}
	}

	void doResetEntry(uint16_t index) noexcept {
		m_table[index].icao = 0;
		m_TTL[index] = TTLEntry{0, 0};
		m_msgStatTable[index].busy_until_us = 0;
		m_squawkAlt[index] = SquawkAltState{};
		m_rejectedFrames[index] = RejectedFrameEntry{};
	}

	// Runs from 0 to 999,999
	uint32_t m_time1Mhz { 0 };
	uint64_t m_clockUs  { 0 };
	
	std::array<Entry, MaxPlanes>        		m_table{};
	std::array<TTLEntry, MaxPlanes>     		m_TTL{};
	std::array<SquawkAltState, MaxPlanes>    	m_squawkAlt{};
	std::array<MsgStatEntry, MaxPlanes> 		m_msgStatTable{};
	std::array<RejectedFrameEntry, MaxPlanes> 	m_rejectedFrames{};

	Pool m_pool;
	Map  m_map;
};
