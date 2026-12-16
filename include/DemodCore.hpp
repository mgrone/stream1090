/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2025 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include "Bits128.hpp"
#include "CRC.hpp"
#include "ErasureRepair.hpp"
#include "CRCErrorTable.hpp"
#include "ModeS.hpp"
#include "ICAOCache.hpp"
#include "Stats.hpp"
#include <bit>
#include <cmath>
#include "ShiftRegisters.hpp"
#include "MessageHandler.hpp"
#include "Plausibility.hpp"
#include "Logger.hpp"

template<int NumStreams, MessageHandler Handler>
class DemodCore {
public:
	// default constructor
	explicit DemodCore(Handler& messageHandler) : m_messageHandler(messageHandler) {
		// nothing
	}

	~DemodCore() {
		#if defined(STATS_ENABLED) && STATS_ENABLED
		#if defined(STATS_END_ONLY) && STATS_END_ONLY
			Stats::printStatsOnExit(m_statsLog, std::cerr);
		#endif
		#endif
	}

	// This is the main entry function called by the SampleStream. 
	// NumStreams many new bits are shifted in. The crc's are updated
	// and the streams are being checked for new messages
	using ConfidenceFn = float(*)(const void*, uint8_t, size_t);

	/// Installed by SampleStream so a repair can ask for the demodulator's
	/// per-bit confidence without the demodulation loop having to store it.
	void setConfidenceSource(const void* ctx, ConfidenceFn fn) noexcept {
		m_confidenceCtx = ctx;
		m_confidenceFn = fn;
	}

	using PreambleFn = float(*)(const void*, size_t);
	void setPreambleSource(const void* ctx, PreambleFn fn) noexcept {
		m_preambleCtx = ctx;
		m_preambleFn = fn;
	}

	using SnrFn = float(*)(const void*, uint8_t);
	void setSnrSource(const void* ctx, SnrFn fn) noexcept {
		m_snrCtx = ctx;
		m_snrFn = fn;
	}

#ifndef STREAM1090_MIN_SNR
#define STREAM1090_MIN_SNR 0
#endif
	static constexpr float MinSnr = STREAM1090_MIN_SNR;

	/// True when the frame's signal is not clearly above its local noise floor.
	/// This is a ratio, so it transfers between receivers; 0 disables the test.
	bool signalAtNoiseFloor(int) noexcept {
		if constexpr (MinSnr <= 0.0f)
			return false;
		if (m_snrFn == nullptr)
			return false;
		return m_snrFn(m_snrCtx, 56) < MinSnr;
	}

	/// True when the preamble in front of this candidate is strong enough to be
	/// a real transmission. Disabled unless STREAM1090_PREAMBLE_GATE is defined.
	bool preambleConfirms([[maybe_unused]] int streamIndex) noexcept {
	#if defined(STREAM1090_PREAMBLE_GATE) && STREAM1090_PREAMBLE_GATE
		if (m_preambleFn == nullptr)
			return false;
		return m_preambleFn(m_preambleCtx, size_t(streamIndex))
			>= float(STREAM1090_PREAMBLE_THRESHOLD);
	#else
		return false;
	#endif
	}

	// returns the current time in us (1MHz)
	[[nodiscard]] uint64_t timeUs() const noexcept {
		return m_currTimeUs;
	}

	void shiftInNewBits(uint32_t* cmp) noexcept {
		// the shift registers tell us which streams ended up on a downlink
		// format we handle. That is a rare event, so most calls leave here
		// without touching the dispatcher at all.
		uint64_t handledStreams = m_shiftRegisters.shiftInNewBits(cmp);
		// the streams and crc's are ready
		m_cache.tick();
		// keep a copy of the current time before entering the loop
		const uint64_t baseTime = m_currTime;
		while (handledStreams) {
			const auto i = std::countr_zero(handledStreams);
			// dispatchStream() looks at m_currTime
			m_currTime = baseTime + i;
			// call the dispatcher
			dispatchStream(i);
			handledStreams &= handledStreams - 1;
		}
		// advance time
		m_currTime = baseTime + NumStreams;
		// advance the 1us counter
		m_currTimeUs++;
		// and log that we did one iteration at 1 MHz
		logStats(Stats::NUM_ITERATIONS);
	}

	// Dispatcher function for handling messages based on the downlink format
	bool dispatchStream(int streamIndex) noexcept {
		const auto df  = m_shiftRegisters.getDF(streamIndex);
		const auto crc = m_shiftRegisters.getCRC(streamIndex);

		// Phase duplicate suppression across oversampled streams (short: DF < 16, long: DF >= 16)
		if (df < 16) {
			if (phaseDupCheckShort(m_shiftRegisters.extractAlignedFrameShort(streamIndex)))
				return false;
		} else {
			if (phaseDupCheckLong(m_shiftRegisters.extractAlignedFrameLong(streamIndex)))
				return false;
		}

		// 1. Address-Parity formats: DF in {0, 4, 5, 16, 20, 21}
		if (ModeS::isAddressParityDF(df)) {
			if (crc != 0) {
				if (const auto it = m_cache.find(crc); it.isTrusted()) [[unlikely]] {
					if (isDuplicateInTime(df, it))
						return false;

					return (df < 16)
						? handleAcasSurvShortMessage(streamIndex, df, it)
						: handleAcasCommBLongMessage(streamIndex, df, it);
				}
			}
			return false;
		}

		// 2. Uncorrupted Explicit-ICAO formats:
		//    - DF 17, 18, 19 with crc == 0
		//    - DF 11 with crc < 80 (crc == 0 squitter or 0 < crc < 80 II/SI reply)
		if (crc == 0 || (df == 11 && crc < 80)) {
			const uint32_t icao = m_shiftRegisters.extractICAO(streamIndex);
			if (icao == 0)
				return false;

			const auto it = m_cache.find(icao);
			if (it.isValid() && isDuplicateInTime(df, it))
				return false;

			return handleCleanExplicitICAO(streamIndex, df, crc, icao, it);
		}

		// 3. Damaged Explicit-ICAO formats: DF 11 (crc >= 80) or DF 17/18/19 (crc != 0)
		if (df == 11) {
			return handleDamagedDF11(streamIndex, crc);
		}
		return handleDamagedExtSquitter(streamIndex, df, crc);
	}

	/// @brief Handler for long ACAS (16) and Comm-B messages (20, 21)
	/// @return returns true if a message has been sent to the output
	bool handleAcasCommBLongMessage(int streamIndex, uint8_t downlinkFormat, ICAOTable::Iterator it) noexcept {
		// at this point we can assume that icao is valid and trusted
		const auto frame = m_shiftRegisters.extractAlignedFrameLong(streamIndex);

		if ((downlinkFormat == 20) || (downlinkFormat == 16)) {
			const auto alt_bits = ModeS::extractSquawkAlt_Long(frame);
			const auto alt = ModeS::decodeAltitude(alt_bits);
			const bool altitudeAccepted = alt && m_cache.checkAltitude(it, *alt);
			if (!altitudeAccepted
					&& !m_cache.confirmRejectedLong(it, frame.high(), frame.low())) {
				return false;
			}
		} else {
			// downlinkFormat == 21
			const auto sqwk = ModeS::extractSquawkAlt_Long(frame);
			if (!m_cache.checkSquawk(it, sqwk)
					&& !m_cache.confirmRejectedLong(it, frame.high(), frame.low())) {
				return false;
			}
		}

		logStats(Stats::COMM_B_GOOD_MESSAGE);
		return sendFrameLongAligned(downlinkFormat, frame, it);
	}

	/// @brief Handler for downlink formats 0 (short ACAS), 4 (altitude), and 5 (identity)
	/// @return returns true if a message has been sent to the output
	bool handleAcasSurvShortMessage(int streamIndex, uint8_t downlinkFormat, ICAOTable::Iterator it) noexcept {
		// at this point we can assume that icao is valid and trusted
		const auto frameShort = m_shiftRegisters.extractAlignedFrameShort(streamIndex);

		if ((downlinkFormat == 4) || (downlinkFormat == 0)) {
			const auto alt_bits = ModeS::extractSquawkAlt_Short(frameShort);
			const auto alt = ModeS::decodeAltitude(alt_bits);
			const bool altitudeAccepted = alt && m_cache.checkAltitude(it, *alt);
			if (!altitudeAccepted
					&& !m_cache.confirmRejectedShort(it, frameShort)) {
				return false;
			}
		} else {
			// downlinkFormat == 5
			const auto sqwk = ModeS::extractSquawkAlt_Short(frameShort);
			if (!m_cache.checkSquawk(it, sqwk)
					&& !m_cache.confirmRejectedShort(it, frameShort)) {
				return false;
			}
		}

		logStats(Stats::ACAS_SURV_GOOD_MESSAGE);
		return sendFrameShortAligned(downlinkFormat, frameShort, it);
	}

	bool sendFrameLongAligned(uint8_t downlinkFormat, const Bits128& frame, ICAOTable::Iterator it) noexcept {
		// check if we already transmitting right now
		if (isDuplicateInTime(downlinkFormat, it)) {
			return false;
		}

		if (!m_cache.isTrusted(it))
			return false;

		// the frame passed every check, so its address stays trusted
		m_cache.markAsTrustedSeen(it);
		logStatsSent(downlinkFormat);
		m_cache.setBusyUntilUs(it, timeUs() + ModeS::LongFrameDurationUs);
		m_messageHandler.handleLong(m_currTime, frame);
		return true;
	}

	bool sendFrameShortAligned(uint8_t downlinkFormat, uint64_t frameShort, ICAOTable::Iterator it) noexcept {
		// check if we already transmitting right now
		if (isDuplicateInTime(downlinkFormat, it)) {
			return false;
		}

		if (!m_cache.isTrusted(it))
			return false;

		// the frame passed every check, so its address stays trusted
		m_cache.markAsTrustedSeen(it);
		logStatsSent(downlinkFormat);
		m_cache.setBusyUntilUs(it, timeUs() + ModeS::ShortFrameDurationUs);
		m_messageHandler.handleShort(m_currTime, frameShort);
		return true;
	}

	/// @brief Handles uncorrupted Explicit-ICAO frames (DF 17/18/19 with crc == 0,
	///        and DF 11 with crc < 80). `it` has already passed isDuplicateInTime().
	bool handleCleanExplicitICAO(int streamIndex, uint8_t df, CRC::crc_t crc, uint32_t icao, ICAOTable::Iterator it) noexcept {
		if (df == 11) {
			const uint64_t frameShort = m_shiftRegisters.extractAlignedFrameShort(streamIndex);
			const uint32_t icaoWithCA = ModeS::extractICAOWithCA_Short(frameShort);

			if (it.isValid()) {
				// Only refresh CA when CRC is strictly 0 (not overlaid with II/SI)
				if (crc == 0)
					m_cache.updateCA(it, icaoWithCA);

				if (!m_cache.isTrusted(it))
					it = m_cache.markAsTrustedSeen(it);

				logStats(Stats::DF11_ICAO_CA_FOUND_GOOD_CRC);
				return sendFrameShortAligned(11, frameShort, it);
			}

			if (!Plausibility::checkICAO(icao) || !Plausibility::checkDF11(frameShort)) {
				//Log::debug("DemodCore") << "Trying to insert invalid icao from DF-11 " << std::hex << icao;
				return false;
			}

			if (const auto created = m_cache.insertWithCA(icaoWithCA); created.isValid()) {
				const uint8_t initialTtl = (crc == 0) ? ICAOTable::TTL_not_trusted : 2;
				m_cache.markAsSeen(created, initialTtl);
				m_cache.setBusyUntilUs(created, timeUs() + ModeS::ShortFrameDurationUs);
			}

			return false;
		}


		// Extended Squitter: DF 17, 18, or 19 (crc == 0)
		const Bits128 frame       = m_shiftRegisters.extractAlignedFrameLong(streamIndex);
		const uint32_t icaoWithCA = ModeS::extractICAOWithCA_Long(frame);
		logStats(Stats::DF17_GOOD_MESSAGE);

		if (it.isValid()) {
			if (df == 17)
				m_cache.updateCA(it, icaoWithCA);

			if (!m_cache.isTrusted(it))
				it = m_cache.markAsTrustedSeen(it);

			return sendFrameLongAligned(df, frame, it);
		}

		if (!Plausibility::checkICAO(icao)) {
			//Log::debug("DemodCore") << "Trying to insert invalid icao from DF-17 " << std::hex << icao;
			return false;
		}
		if (df == 17 && !Plausibility::checkDF17(frame)) {
			//Log::debug("DemodCore") << "Trying to insert by wrong DF-17 message " << std::hex << icao;
			return false;
		}
		// For DF 18/19, bits 5..7 are CF/AF (not CA), so store 24-bit icao without those bits
		const uint32_t storedIcao = (df == 17) ? icaoWithCA : icao;
		if (const auto created = m_cache.insertWithCA(storedIcao); created.isValid()) {
			m_cache.markAsSeen(created);
			m_cache.setBusyUntilUs(created, timeUs() + ModeS::LongFrameDurationUs);
		}
		return false;
	}

	/// @brief Handles damaged All-Call replies (DF 11 with crc >= 80):
	///        strictly requires an already-trusted aircraft.
	bool handleDamagedDF11(int streamIndex, CRC::crc_t crc) noexcept {
		uint64_t frameShort = m_shiftRegisters.extractAlignedFrameShort(streamIndex);

		// 1. 1-bit error correction table (24-bit ICAO lookup)
		if (const auto fix_op = CRC::df11ErrorTable.lookup(crc); fix_op.valid()) {
			CRC::applyFixOp(fix_op, frameShort, 0);
			const uint32_t icao = ModeS::extractICAOWithCA_Short(frameShort) & ICAOTable::ICAOMask;
			if (const auto e = m_cache.find(icao); e.isValid() && m_cache.isTrusted(e)) {
				logStats(Stats::DF11_ICAO_CA_FOUND_1_BIT_FIX);
				return sendFrameShortAligned(11, frameShort, e);
			}
			return false;
		}

		// 2. Uncorrectable syndrome: requires full 32-bit DF + CA + ICAO match before stripping PI
		const uint32_t icaoWithCA = ModeS::extractICAOWithCA_Short(frameShort);
		if (const auto e = m_cache.findWithCA(icaoWithCA); e.isValid() && m_cache.isTrusted(e)) {
			return sendFrameShortAligned(11, frameShort ^ crc, e);
		}

		return false;
	}

	/// @brief Handles non-zero CRC Extended Squitter frames (DF 17, 18, 19)
	///        via table error correction or confidence-guided erasure repair.
	bool handleDamagedExtSquitter(int streamIndex, uint8_t df, CRC::crc_t crc) noexcept {
		const Bits128 frame = m_shiftRegisters.extractAlignedFrameLong(streamIndex);
		logStats(Stats::DF17_BAD_MESSAGE);

		// 1. Syndrome table repair (e.g., 1-bit error correction)
		if (const auto fix_op = CRC::df17ErrorTable.lookup(crc); fix_op.valid()) {
			Bits128 toRepair{ frame };
			CRC::applyFixOp(fix_op, toRepair, 0);

			const uint32_t icao = ModeS::extractICAOWithCA_Long(toRepair) & ICAOTable::ICAOMask;
			if (const auto e = m_cache.find(icao); e.isValid() && m_cache.isTrusted(e)) {
				logStats(Stats::DF17_REPAIR_SUCCESS);
				return sendFrameLongAligned(df, toRepair, e);
			}
		}

		// 2. Erasure repair over least-confident bits (only if pre-repair address is trusted)
		const uint32_t icaoBefore = ModeS::extractICAOWithCA_Long(frame) & ICAOTable::ICAOMask;
		if (tryErasureRepairLong(streamIndex, df, frame, crc, icaoBefore))
			return true;

		logStats(Stats::DF17_REPAIR_FAILED);
		return false;
	}

	/// @brief Repair a damaged extended squitter by solving for which of the
	/// least confident bits were flipped. Acceptance is the same as the error
	/// table path: the recovered address must be a trusted aircraft.
	bool tryErasureRepairLong(int streamIndex, uint8_t downlinkFormat,
							  const Bits128& frame, CRC::crc_t crc, uint32_t icaoBefore) noexcept {
		if (m_confidenceFn == nullptr)
			return false;

		const auto before = m_cache.find(icaoBefore);
		if (!before.isValid() || !m_cache.isTrusted(before))
			return false;

		// collect the least confident bits, excluding the DF field
		constexpr uint8_t SearchLimit = 112 - 5;
		constexpr int k = ErasureRepair::Candidates;
		uint8_t candidates[k];
		float confidences[k];
		int count = 0;

		for (uint8_t bit = 0; bit < SearchLimit; ++bit) {
			const float c = m_confidenceFn(m_confidenceCtx, bit, size_t(streamIndex));
			if (count == k && c >= confidences[k - 1])
				continue;
			int j = (count < k) ? count++ : k - 1;
			for (; j > 0 && confidences[j - 1] > c; --j) {
				confidences[j] = confidences[j - 1];
				candidates[j] = candidates[j - 1];
			}
			confidences[j] = c;
			candidates[j] = bit;
		}

		const auto solution = ErasureRepair::solve(crc, candidates, size_t(count));
		if (!solution.solved)
			return false;

		if (__builtin_popcount(solution.mask) > ErasureRepair::MaxWeight)
			return false;

		Bits128 repaired{ frame };
		for (int i = 0; i < count; ++i) {
			if (!((solution.mask >> i) & 1))
				continue;
			Bits128 flip(uint64_t(1));
			flip.shiftLeft(candidates[i]);
			repaired = repaired ^ flip;
		}

		// repairing may have moved the address; it must still be trusted
		const uint32_t icaoAfter = ModeS::extractICAOWithCA_Long(repaired) & ICAOTable::ICAOMask;
		const auto e = m_cache.find(icaoAfter);
		if (!e.isValid() || !m_cache.isTrusted(e))
			return false;

		logStats(Stats::DF17_REPAIR_SUCCESS);
		return sendFrameLongAligned(downlinkFormat, repaired, e);
	}

private:
	const void* m_confidenceCtx = nullptr;
	ConfidenceFn m_confidenceFn = nullptr;
	const void* m_preambleCtx = nullptr;
	PreambleFn m_preambleFn = nullptr;
	const void* m_snrCtx = nullptr;
	SnrFn m_snrFn = nullptr;


#if defined(STATS_ENABLED) && STATS_ENABLED
	Stats::StatsLog m_statsLog;
	void logStats(Stats::EventType evt) {
		m_statsLog.log(evt);
		#if !(defined(STATS_END_ONLY) && STATS_END_ONLY)
			if (evt == Stats::NUM_ITERATIONS)
				Stats::printTick(m_statsLog, std::cerr);
		#endif
	}

	void logStatsSent(int df) {
		m_statsLog.logSent(df);
	}

	void logStatsDup(int df) {
		m_statsLog.logDup(df);
	}
#else
	void logStats(Stats::EventType) {}
	void logStatsSent(int) {}
	void logStatsDup(int) {}
#endif	
	static constexpr uint64_t samplesPerSecond() {
		return NumStreams * 1000000;
	}

	static constexpr uint64_t secondsToNumSamples(float secs) {
		return (samplesPerSecond() * secs);
	}

	bool phaseDupCheckShort(const uint64_t& frameShort) noexcept {
		if (frameShort == m_prevShortFrame)
			return true;
		
		m_prevShortFrame = frameShort;
		return false;
	}

	bool phaseDupCheckLong(const Bits128& frameLong) noexcept {
		if (frameLong == m_prevLongFrame)
			return true;
		
		m_prevLongFrame = frameLong;
		return false;
	}

	// checks if a plane us currently transmitting
	[[nodiscard]] bool isDuplicateInTime(uint8_t downlinkFormat, ICAOTable::Iterator it) noexcept {
    	if (timeUs() < m_cache.busyUntilUs(it)) {
        	logStatsDup(downlinkFormat);
        	return true;
    	}
    	return false;
	}

	// while dealing with a single stream, this holds a copy of the frame
	// from the previous stream  
	alignas(16) Bits128 m_prevLongFrame;
	alignas(16) uint64_t m_prevShortFrame{ 0 };
	
	// plane lookup table
	ICAOTable m_cache; 
	
	// the current time measured in samples.
	uint64_t m_currTime{ 0 };

	// the current time measured in iterations (1MHz).
	uint64_t m_currTimeUs{ 0 };

	// the shift registers for the bits
	ShiftRegisters<NumStreams> m_shiftRegisters;

	// the message handler that deals with long and short frames
	Handler& m_messageHandler;
};
