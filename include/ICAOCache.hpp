/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2025 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <array>
#include <cstdlib>
#include <limits>
#include <memory>
#include "CuckooMap.hpp"
#include "IndexPool.hpp"


class ICAOTable {
public:
	// maximum number of plane information to be stored
	static constexpr std::size_t MaxPlanes = 512;
	// the size of the hash map should be a power of two at least twice the size of the max plane count
    static constexpr std::size_t MapSize   = 1024;

	static constexpr auto TTL_not_trusted { 10 };
	static constexpr auto TTL_trusted { 30 };
	// tick() runs at 1 MHz. A DF11 frame lasts 56 us, so 100 us excludes
	// detections of the same transmission while two seconds keeps the pair local.
	static constexpr uint32_t DF11CandidateMinTicks { 100 };
	static constexpr uint32_t DF11CandidateMaxTicks { 2'000'000 };
	// Apply the same separation limits when corroborating rejected AP frames.
	static constexpr uint32_t RejectedCandidateMinTicks { 100 };
	static constexpr uint32_t RejectedCandidateMaxTicks { 2'000'000 };
	//static constexpr auto ALT_delta_25ft { 80 };
	static constexpr auto ALT_delta_ft { 2000 };
	static constexpr auto AltitudeUnset { std::numeric_limits<int16_t>::min() };
    // number if bits used for the look up table 
	static constexpr auto NumBits { 16 };

    // Length of the table
	static constexpr auto Size{ 0x1 << NumBits };

    // lookup mask
    static constexpr uint32_t HashMask{(0x1 << NumBits) - 1};
  
	class Iterator {
	public:
		static constexpr uint16_t InvalidRaw  = 0xFFFFu;
		static constexpr uint16_t TrustedBit  = 0x8000u;
		static constexpr uint16_t IndexMask   = 0x7FFFu; // Bits 0..14 (supports up to 32,767 planes)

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

		// Masked slot index in [0, MaxPlanes - 1] for indexing m_table / m_squawkAlt / m_msgStatTable
		[[nodiscard]] constexpr uint16_t index() const noexcept {
			return m_raw & IndexMask;
		}

		// Raw packed value for storing in Map
		[[nodiscard]] constexpr uint16_t raw() const noexcept {
			return m_raw;
		}

		constexpr bool operator==(const Iterator&) const noexcept = default;

	private:
		uint16_t m_raw = InvalidRaw;
	};

	// CuckooMap that maps from icao hexs (uint32) to unique index 0...MaxPlanes-1 (uint16) 
	// using twice the amount of MaxPlanes (MapSize). An empty icao entry is 0.  
	// An invalid index is the one from the iterator.
	using Map = CuckooMap<uint32_t, uint16_t, MapSize, 0, Iterator::InvalidRaw>;

	// The indices in 0...MaxPlanes-1 are being administered with a free list. 
	// This is what Pool is used for. 
	using Pool = IndexPool<uint16_t, MaxPlanes, Iterator::InvalidRaw>;


    // icao address entry
    struct Entry {
        // icao address together with the transponder capabilities
        uint32_t icao;
    };

	struct TTLEntry {
		// time to live for an untrusted entry
		uint8_t ttl;

		// time to live for the trusted version
		uint8_t ttl_trusted;
	};

	struct MsgStatEntry {
		// timestamp of the last message that was either emitted or was a dupe
		uint64_t last_time;
	};

	struct SquawkAlt {
		// the last sqauwk code received
		uint16_t squawk_cnt : 3;
		uint16_t squawk : 13;

		// the last altitude in feet received
		uint8_t altitude_cnt;
		int16_t altitude_25ft;
	};

	ICAOTable() noexcept {
		m_table.fill(Entry{0});
		m_TTL.fill(TTLEntry{0,0});
		m_msgStatTable.fill(MsgStatEntry{0});
		m_squawkAlt.fill(SquawkAlt{0, 0, 0, AltitudeUnset});
	}

	[[nodiscard]] Iterator find(uint32_t icao) const noexcept {
		return Iterator(m_map.find(icao & 0xFFFFFFu));
	}

	[[nodiscard]] bool contains(uint32_t icao) const noexcept {
		return m_map.contains(icao);
	}

	[[nodiscard]] Iterator findWithCA(uint32_t icaoWithCA) const noexcept {
		const uint16_t idx = m_map.find(icaoWithCA & 0xFFFFFFu);
		if (idx == Map::Invalid) [[likely]]
			return Iterator();

		return (m_table[idx].icao == icaoWithCA) ? Iterator(idx) : Iterator();
	}

	Iterator insertWithCA(uint32_t icaoWithCA) noexcept {
		const uint32_t icao = icaoWithCA & 0xFFFFFFu;
		if (icao == 0)
			return Iterator();

		// Existing aircraft: refresh CA bits in m_table without resetting state
		if (const uint16_t existing = m_map.find(icao); existing != Map::Invalid) {
			m_table[existing].icao = icaoWithCA;
			return Iterator(existing);
		}

		const uint16_t idx = m_pool.allocate();
		if (idx == Pool::Invalid)
			return Iterator();

		doResetEntry(idx);
		m_table[idx].icao = icaoWithCA;

		const uint16_t evicted = m_map.insert(icao, idx);
		if (evicted != Map::Invalid) [[unlikely]] {
			doResetEntry(evicted);
			m_pool.free(evicted);
		}

		return Iterator(idx);
	}


	bool confirmDF11Candidate(uint32_t icaoWithCA) noexcept {
		auto& candidate = m_df11Candidates[df11CandidateIndex(icaoWithCA)];
		const auto age = m_df11Clock - candidate.firstSeen;

		if (candidate.icaoWithCA != 0 && candidate.icaoWithCA == icaoWithCA) {
			if (age >= DF11CandidateMinTicks && age <= DF11CandidateMaxTicks) {
				candidate = DF11Candidate{};
				return true;
			}
			if (age < DF11CandidateMinTicks)
				return false;
		}

		candidate = DF11Candidate{icaoWithCA, m_df11Clock};
		return false;
	}

	// The trust door asks a new address for a second sighting instead of
	// noise-floor evidence. A transponder squitters at 2 Hz, so two sightings
	// of the same address within thirty seconds are routine; noise clearing
	// 24 parity bits twice on the same random address is not. The window
	// matches the trust TTL, and sparse emitters (TIS-B at a fraction of a
	// hertz) still make the pair. A persistently weak aircraft opens the
	// door on its second squitter, and stays in.
	static constexpr uint32_t TrustCandidateMinTicks { 100 };
	static constexpr uint32_t TrustCandidateMaxTicks { 30'000'000 };

	bool confirmTrustCandidate(uint32_t icaoWithCA) noexcept {
		auto& candidate = m_trustCandidates[trustCandidateIndex(icaoWithCA)];
		const auto age = m_df11Clock - candidate.firstSeen;

		if (candidate.icaoWithCA != 0 && candidate.icaoWithCA == icaoWithCA) {
			if (age >= TrustCandidateMinTicks && age <= TrustCandidateMaxTicks) {
				candidate = TrustCandidate{};
				return true;
			}
			if (age < TrustCandidateMinTicks)
				return false;
		}

		candidate = TrustCandidate{icaoWithCA, m_df11Clock};
		return false;
	}

	bool confirmRejectedShort(uint32_t icao, uint64_t frame) noexcept {
		return confirmRejectedFrame(icao, 0, frame, 56);
	}

	bool confirmRejectedLong(uint32_t icao, uint64_t high, uint64_t low) noexcept {
		return confirmRejectedFrame(icao, high, low, 112);
	}

	void tick() noexcept {
		m_df11Clock++;

		if (++m_time1Mhz == 1'000'000)
			m_time1Mhz = 0;

		if (m_time1Mhz >= MaxPlanes)
			return;

		doTickForEntry(static_cast<uint16_t>(m_time1Mhz));
	}


	/// Membership test against an 8 KB bitmap mirroring "this slot currently
	/// holds a trusted entry". The table itself is 65536 entries of 8 bytes, so
	/// a probe is an L2/DRAM access; callers that test addresses at demodulation
	/// rate need a filter that stays in L1.
	///
	/// Conservative by construction: markAsTrustedSeen() sets the bit
	/// immediately, so it is never clear for a trusted entry. A stale set bit is
	/// harmless because callers still confirm with findWithCA(), and the tick
	/// sweep clears it within one pass over the table.
	[[nodiscard]] bool maybeTrusted(uint32_t icaoWithCA) const noexcept {
		const auto it = findWithCA(icaoWithCA);
		return it.isValid() && isTrusted(it);
	}

	void markAsTrustedSeen(const Iterator& entry) noexcept {
		m_TTL[entry.index()].ttl_trusted = TTL_trusted;
		m_TTL[entry.index()].ttl = TTL_not_trusted;
	}

	void markAsSeen(const Iterator& entry, uint16_t ttl = TTL_not_trusted) noexcept {
		m_TTL[entry.index()].ttl = ttl;
	}

	bool isTrusted(const Iterator& entry) const noexcept {
		return isAlive(entry) && (m_TTL[entry.index()].ttl_trusted > 0);
	}

	bool isAlive(const Iterator& entry) const noexcept {
		return m_TTL[entry.index()].ttl > 0;
	}

	bool checkSquawk(const Iterator& entry, uint16_t newSquawk) noexcept {
		if (newSquawk == 0) {
			return false;
		}

		if (m_squawkAlt[entry.index()].squawk == newSquawk) {
			m_squawkAlt[entry.index()].squawk_cnt = 1;
			return true;
		}

		if (m_squawkAlt[entry.index()].squawk_cnt == 0) {
			m_squawkAlt[entry.index()].squawk = newSquawk;
		} else {
			m_squawkAlt[entry.index()].squawk_cnt = 0;
		}
		return false;
	}

	bool checkAltitude(const Iterator& entry, int32_t newAlt, bool updateState = true) noexcept {
		auto& state = m_squawkAlt[entry.index()];
		if (state.altitude_25ft == AltitudeUnset) {
			if (updateState)
				state.altitude_25ft = newAlt / 25;
			return false;
		}
		if (!updateState && state.altitude_cnt == 0)
			return false;

		const auto delta = std::abs((int32_t)state.altitude_25ft * 25 - newAlt);
		if ((delta <= ALT_delta_ft)) {
			if (updateState) {
				state.altitude_25ft = newAlt / 25;
				state.altitude_cnt = 1;
			}
			return true;
		};

		if (!updateState)
			return false;

		if (state.altitude_cnt == 0) {
			state.altitude_25ft = newAlt / 25;
		} else {
			state.altitude_cnt = 0;
		}
		return false;
	}

	MsgStatEntry& getMsgStatEntry(const Iterator& it) noexcept {
		return m_msgStatTable[it.index()];
	}
private:
	struct RejectedFrameCandidate {
		uint64_t high { 0 };
		uint64_t low { 0 };
		uint64_t firstSeen { 0 };
		uint32_t icao { 0 };
		uint8_t bits { 0 };
	};

	static constexpr size_t RejectedCandidateCount { 2048 };

	// Full-frame identity makes confirmation exact. This is direct-mapped so a
	// collision can replace a candidate, but can never confirm a different one.
	bool confirmRejectedFrame(uint32_t icao, uint64_t high, uint64_t low,
			uint8_t bits) noexcept {
		const uint64_t mixed = low ^ (high * 0x9e3779b97f4a7c15ull)
			^ (uint64_t(icao) * 0xbf58476d1ce4e5b9ull);
		auto& candidate = m_rejectedCandidates[mixed & (RejectedCandidateCount - 1)];
		const auto age = m_df11Clock - candidate.firstSeen;

		if (candidate.bits == bits && candidate.icao == icao
				&& candidate.high == high && candidate.low == low) {
			if (age >= RejectedCandidateMinTicks && age <= RejectedCandidateMaxTicks) {
				candidate.firstSeen = m_df11Clock;
				return true;
			}
			if (age < RejectedCandidateMinTicks)
				return false;
		}

		candidate = RejectedFrameCandidate{high, low, m_df11Clock, icao, bits};
		return false;
	}

	struct DF11Candidate {
		uint32_t icaoWithCA { 0 };
		uint64_t firstSeen { 0 };
	};

	struct TrustCandidate {
		uint32_t icaoWithCA { 0 };
		uint64_t firstSeen { 0 };
	};

	static constexpr size_t df11CandidateIndex(uint32_t icaoWithCA) noexcept {
		return (icaoWithCA * 0x9e3779b1u) >> 24;
	}

	static constexpr size_t trustCandidateIndex(uint32_t icaoWithCA) noexcept {
		return (icaoWithCA * 0x9e3779b1u) >> 23;
	}

	void doTickForEntry(uint16_t index) noexcept {
		auto& entry = m_table[index];
		if (entry.icao == 0x0)
			return;

		if (m_TTL[index].ttl_trusted > 0) {
			m_TTL[index].ttl_trusted--;
		}

		if (m_TTL[index].ttl > 0) {
			m_TTL[index].ttl--;
		}

		if (m_TTL[index].ttl == 0) {
			const uint32_t icao = entry.icao & 0xFFFFFFu;
			doResetEntry(index);
			m_map.erase(icao);
			m_pool.free(index);
		}
	}

	void doResetEntry(uint16_t index) noexcept {
		auto& entry = m_table[index];
		entry.icao = 0x0;
		m_TTL[index] = TTLEntry{0,0};
		m_msgStatTable[index].last_time = 0;
		m_squawkAlt[index] = SquawkAlt{0, 0, 0, AltitudeUnset};
	}

	
	// runs from 0 to 999 999
	uint32_t m_time1Mhz { 0 };
	uint64_t m_df11Clock { 0 };
	std::array<DF11Candidate, 256> m_df11Candidates{};
	std::array<TrustCandidate, 512> m_trustCandidates{};
	std::array<RejectedFrameCandidate, RejectedCandidateCount> m_rejectedCandidates{};

    std::array<Entry, MaxPlanes> m_table{};
	std::array<TTLEntry, MaxPlanes> m_TTL{};
    std::array<SquawkAlt, MaxPlanes> m_squawkAlt{};
    std::array<MsgStatEntry, MaxPlanes> m_msgStatTable{};

	Pool m_pool;
	Map  m_map;
};
