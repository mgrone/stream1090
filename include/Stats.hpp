/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <ostream>
#include <string_view>
#include "Global.hpp"

namespace Stats {

    enum class Event : uint8_t {
        NUM_ITERATIONS = 0,

        // Extended Squitter (DF 17, 18, 19)
        DF17_GOOD_MESSAGE,
        DF17_BAD_MESSAGE,
        DF17_REPAIR_SUCCESS,
        DF17_REPAIR_FAILED,

        // Comm-B / ACAS / Surveillance (DF 0, 4, 5, 16, 20, 21)
        COMM_B_GOOD_MESSAGE,
        ACAS_SURV_GOOD_MESSAGE,

        // All-Call (DF 11)
        DF11_GOOD_CRC,
        DF11_1_BIT_FIX,

        // ICAOTable lifecycle
        ICAO_INSERTED,
        ICAO_PROMOTED,
        ICAO_DEMOTED,
        ICAO_EXPIRED,
        ICAO_EVICTED,
        ICAO_POOL_FULL,

        NUM_EVENTS
    };

    class Collector {
    public:
        static constexpr std::size_t NumEvents        = static_cast<std::size_t>(Event::NUM_EVENTS);
        static constexpr std::size_t MaxDF            = 25;
        static constexpr uint64_t    PrintPeriodTicks = 5'000'000; // 5 seconds @ 1 MHz

        static Collector& instance() noexcept {
            static Collector inst;
            return inst;
        }

        constexpr Collector() noexcept { reset(); }

        constexpr void reset() noexcept {
            m_events.fill(0);
            m_sent.fill(0);
            m_dups.fill(0);
            m_ticksUntilPrint = PrintPeriodTicks;
        }

        constexpr void log(Event evt, uint64_t count = 1) noexcept {
            m_events[static_cast<std::size_t>(evt)] += count;
        }

        constexpr void logSent(uint8_t df) noexcept {
            if (df < MaxDF)
                m_sent[df]++;
        }

        constexpr void logDup(uint8_t df) noexcept {
            if (df < MaxDF)
                m_dups[df]++;
        }

        void tick(std::ostream& out = std::cerr) {
            m_events[static_cast<std::size_t>(Event::NUM_ITERATIONS)]++;
            if constexpr (!GlobalOptions::StatsAtTheEndOnly) {
                if (--m_ticksUntilPrint == 0) [[unlikely]] {
                    flushWindow(out);
                }
            }
        }

        void flushWindow(std::ostream& out = std::cerr) {
            updateGlobalStats();
            print(out);
            reset();
        }

        [[nodiscard]] constexpr uint64_t count(Event evt) const noexcept {
            return m_events[static_cast<std::size_t>(evt)];
        }

        [[nodiscard]] constexpr uint64_t sent(uint8_t df) const noexcept {
            return (df < MaxDF) ? m_sent[df] : 0;
        }

        [[nodiscard]] constexpr uint64_t dups(uint8_t df) const noexcept {
            return (df < MaxDF) ? m_dups[df] : 0;
        }

        [[nodiscard]] constexpr double maxMsgsPerSec() const noexcept {
            return m_maxMsgsPerSecond;
        }

        [[nodiscard]] constexpr uint64_t totalMessagesSent() const noexcept {
            return m_totalMsgsSent;
        }

        [[nodiscard]] constexpr uint64_t totalIterations() const noexcept {
            return m_totalIterations;
        }

        void print(std::ostream& out) const {
            const uint64_t iters      = count(Event::NUM_ITERATIONS);
            const double   elapsedSec = static_cast<double>(iters) / 1'000'000.0;

            const uint64_t df11Sent     = sent(11);
            const uint64_t df11Dups     = dups(11);
            const uint64_t df11Repaired = count(Event::DF11_1_BIT_FIX);

            const uint64_t survSent     = sent(4) + sent(5);
            const uint64_t survDups     = dups(4) + dups(5);

            const uint64_t acasSent     = sent(0) + sent(16);
            const uint64_t acasDups     = dups(0) + dups(16);

            const uint64_t commBSent    = sent(20) + sent(21);
            const uint64_t commBDups    = dups(20) + dups(21);

            const uint64_t esSent       = sent(17) + sent(18) + sent(19);
            const uint64_t esDups       = dups(17) + dups(18) + dups(19);
            const uint64_t esRepaired   = count(Event::DF17_REPAIR_SUCCESS);

            const uint64_t shortSent     = df11Sent + survSent + sent(0);
            const uint64_t shortDups     = df11Dups + survDups + dups(0);
            const uint64_t shortRepaired = df11Repaired;

            const uint64_t longSent     = sent(16) + commBSent + esSent;
            const uint64_t longDups     = dups(16) + commBDups + esDups;
            const uint64_t longRepaired = esRepaired;

            const uint64_t totalSent     = longSent + shortSent;
            const uint64_t totalDups     = longDups + shortDups;
            const uint64_t totalRepaired = longRepaired + shortRepaired;

            if constexpr (!GlobalOptions::StatsAtTheEndOnly) {
                out << "\x1B[2J\x1B[H";
            }

            printLine(out);
            printHeaderLine(out);
            printLine(out);
            printRow(out, "ADS-B",   esSent,    esDups,    esRepaired,    totalSent, elapsedSec, true);
            printRow(out, "Comm-B",  commBSent, commBDups, 0,             totalSent, elapsedSec, false);
            printRow(out, "ACAS",    acasSent,  acasDups,  0,             totalSent, elapsedSec, false);
            printRow(out, "Surv",    survSent,  survDups,  0,             totalSent, elapsedSec, false);
            printRow(out, "DF-11",   df11Sent,  df11Dups,  df11Repaired,  totalSent, elapsedSec, true);
            printLine(out);
            printRow(out, "112-bit", longSent,  longDups,  longRepaired,  totalSent, elapsedSec, true);
            printRow(out, "56-bit",  shortSent, shortDups, shortRepaired, totalSent, elapsedSec, true);
            printLine(out);
            printRow(out, "Total",   totalSent, totalDups, totalRepaired, totalSent, elapsedSec, true);
            printLine(out);

            out << "(Max. msgs/s " << std::setprecision(4) << m_maxMsgsPerSecond << ")\n"
                << "Messages Total " << m_totalMsgsSent << "\n";
            for (uint8_t df = 0; df < 24; ++df) {
                if (sent(df) > 0) {
                    out << "DF " << static_cast<int>(df) << " : " << sent(df) << "\n";
                }
            }
            
            const uint64_t insTotal     = totalCount(Event::ICAO_INSERTED);
            const uint64_t removedTotal = totalCount(Event::ICAO_EXPIRED) + totalCount(Event::ICAO_EVICTED);
            const uint64_t activePlanes = (insTotal > removedTotal) ? (insTotal - removedTotal) : 0;

            const uint64_t promTotal     = totalCount(Event::ICAO_PROMOTED);
            const uint64_t demTotal      = totalCount(Event::ICAO_DEMOTED);
            const uint64_t trustedPlanes = (promTotal > demTotal) ? (promTotal - demTotal) : 0;

            out << "ICAOTable: "
                << activePlanes << " active ("
                << trustedPlanes << " trusted, "
                << (activePlanes - trustedPlanes) << " tier-1) \n"
                << "Inserted: " << count(Event::ICAO_INSERTED)
                << ", promoted: " << count(Event::ICAO_PROMOTED)
                << ", demoted: " << count(Event::ICAO_DEMOTED)
                << ", expired: " << count(Event::ICAO_EXPIRED)
                << ", evicted: " << count(Event::ICAO_EVICTED)
                << ", full: " << count(Event::ICAO_POOL_FULL) << "\n";


            out << m_totalIterations << " iterations @1MHz\n";
        }

        [[nodiscard]] constexpr uint64_t totalCount(Event evt) const noexcept { 
            return m_totalEvents[static_cast<std::size_t>(evt)]; 
        }

    private:
        constexpr void updateGlobalStats() noexcept {
            for (std::size_t i = 0; i < NumEvents; ++i) {
                m_totalEvents[i] += m_events[i];
            }

            uint64_t windowSent = 0;
            for (std::size_t i = 0; i < MaxDF; ++i) {
                windowSent += m_sent[i];
            }
            const uint64_t windowIters = count(Event::NUM_ITERATIONS);
            if (windowIters > 0) {
                const double msgsPerSec = static_cast<double>(windowSent) * 1'000'000.0 / static_cast<double>(windowIters);
                if (msgsPerSec > m_maxMsgsPerSecond)
                    m_maxMsgsPerSecond = msgsPerSec;
            }
            m_totalMsgsSent   += windowSent;
            m_totalIterations += windowIters;
        }

        static void printLine(std::ostream& out) {
            out << "-------------------------------------------------------------\n";
        }

        static void printHeaderLine(std::ostream& out) {
            out << "|" << std::setfill(' ') << std::setw(9) << "Type"
                << " | " << std::setw(6) << "#Msgs"
                << " | " << std::setw(7) << "%Total"
                << " | " << std::setw(7) << "Dups"
                << " | " << std::setw(7) << "Fixed"
                << " | " << std::setw(7) << "Msg/s"
                << " |\n";
        }

        static void printPerc(std::ostream& out, double ratio, int width) {
            const double perc = std::round(ratio * 1000.0) / 10.0;
            out << std::setfill(' ') << std::setw(width) << std::setprecision(4) << perc << "%";
        }
        static void printRow(std::ostream& out,
                             std::string_view label,
                             uint64_t rowSent,
                             uint64_t rowDups,
                             uint64_t rowRepaired,
                             uint64_t totalSent,
                             double elapsedSec,
                             bool hasRepair) {
            const double   msgsPerSec  = (elapsedSec > 0.0) ? (static_cast<double>(rowSent) / elapsedSec) : 0.0;
            const double   percOfTotal = (totalSent > 0)    ? (static_cast<double>(rowSent) / static_cast<double>(totalSent)) : 0.0;
            const uint64_t seenTotal   = rowSent + rowDups;
            const double   percDups    = (seenTotal > 0)    ? (static_cast<double>(rowDups) / static_cast<double>(seenTotal)) : 0.0;

            out << "|" << std::setfill(' ') << std::setw(9) << label
                << " | " << std::setw(6) << rowSent
                << " | ";
            printPerc(out, percOfTotal, 6);
            out << " | ";
            printPerc(out, percDups, 6);
            out << " | ";
            if (hasRepair) {
                const double percFixed = (seenTotal > 0) ? (static_cast<double>(rowRepaired) / static_cast<double>(seenTotal)) : 0.0;
                printPerc(out, percFixed, 6);
            } else {
                out << std::setw(7) << "     ";
            }
            out << " | " << std::setfill(' ') << std::setw(7) << std::setprecision(4) << msgsPerSec
                << " |\n";
        }

        std::array<uint64_t, NumEvents> m_events{};
        std::array<uint64_t, NumEvents> m_totalEvents{};
        std::array<uint64_t, MaxDF>     m_sent{};
        std::array<uint64_t, MaxDF>     m_dups{};
        uint64_t m_ticksUntilPrint  = PrintPeriodTicks;
        uint64_t m_totalMsgsSent    = 0;
        uint64_t m_totalIterations  = 0;
        double   m_maxMsgsPerSecond = 0.0;
    };

    // Zero-cost free functions: compile to 0 instructions when GlobalOptions::StatsEnabled == false
    inline void log(Event evt, uint64_t count = 1) noexcept {
        if constexpr (GlobalOptions::StatsEnabled) {
            Collector::instance().log(evt, count);
        }
    }

    inline void logSent(uint8_t df) noexcept {
        if constexpr (GlobalOptions::StatsEnabled) {
            Collector::instance().logSent(df);
        }
    }

    inline void logDup(uint8_t df) noexcept {
        if constexpr (GlobalOptions::StatsEnabled) {
            Collector::instance().logDup(df);
        }
    }

    inline void tick(std::ostream& out = std::cerr) {
        if constexpr (GlobalOptions::StatsEnabled && !GlobalOptions::StatsAtTheEndOnly) {
            Collector::instance().tick(out);
        }
    }

    inline void printOnExit(std::ostream& out = std::cerr) {
        if constexpr (GlobalOptions::StatsEnabled) {
            Collector::instance().flushWindow(out);
        }
    }

} // namespace Stats
