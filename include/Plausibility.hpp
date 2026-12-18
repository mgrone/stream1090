#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include "ModeS.hpp"

namespace Plausibility {

    namespace detail {
        // Exact ICAO Annex 10 / Doc 9871 allocations (0x400-aligned) from suspicious.py
        inline constexpr auto AssignedIcaoRanges = std::to_array<std::pair<uint32_t, uint32_t>>({
            {0x004000, 0x0043FF}, {0x006000, 0x006FFF}, {0x008000, 0x00FFFF},
            {0x010000, 0x017FFF}, {0x018000, 0x01FFFF}, {0x020000, 0x027FFF},
            {0x028000, 0x02FFFF}, {0x030000, 0x0303FF}, {0x032000, 0x032FFF},
            {0x034000, 0x034FFF}, {0x035000, 0x0353FF}, {0x036000, 0x036FFF},
            {0x038000, 0x038FFF}, {0x03E000, 0x03EFFF}, {0x040000, 0x040FFF},
            {0x042000, 0x042FFF}, {0x044000, 0x044FFF}, {0x046000, 0x046FFF},
            {0x048000, 0x0483FF}, {0x04A000, 0x04A3FF}, {0x04C000, 0x04CFFF},
            {0x050000, 0x050FFF}, {0x054000, 0x054FFF}, {0x058000, 0x058FFF},
            {0x05A000, 0x05A3FF}, {0x05C000, 0x05CFFF}, {0x05E000, 0x05E3FF},
            {0x060000, 0x0603FF}, {0x062000, 0x062FFF}, {0x064000, 0x064FFF},
            {0x068000, 0x068FFF}, {0x06A000, 0x06A3FF}, {0x06C000, 0x06CFFF},
            {0x06E000, 0x06EFFF}, {0x070000, 0x070FFF}, {0x074000, 0x0743FF},
            {0x076000, 0x0763FF}, {0x078000, 0x078FFF}, {0x07A000, 0x07A3FF},
            {0x07C000, 0x07CFFF}, {0x080000, 0x080FFF}, {0x084000, 0x084FFF},
            {0x088000, 0x088FFF}, {0x08A000, 0x08AFFF}, {0x08C000, 0x08CFFF},
            {0x090000, 0x090FFF}, {0x094000, 0x0943FF}, {0x096000, 0x0963FF},
            {0x098000, 0x0983FF}, {0x09A000, 0x09AFFF}, {0x09C000, 0x09CFFF},
            {0x09E000, 0x09E3FF}, {0x0A0000, 0x0A7FFF}, {0x0A8000, 0x0A8FFF},
            {0x0AA000, 0x0AA3FF}, {0x0AB000, 0x0AB3FF}, {0x0AC000, 0x0ACFFF},
            {0x0AE000, 0x0AEFFF}, {0x0B0000, 0x0B0FFF}, {0x0B2000, 0x0B2FFF},
            {0x0B4000, 0x0B4FFF}, {0x0B6000, 0x0B6FFF}, {0x0B8000, 0x0B8FFF},
            {0x0BA000, 0x0BAFFF}, {0x0BC000, 0x0BC3FF}, {0x0BE000, 0x0BEFFF},
            {0x0C0000, 0x0C0FFF}, {0x0C2000, 0x0C2FFF}, {0x0C4000, 0x0C4FFF},
            {0x0C6000, 0x0C6FFF}, {0x0C8000, 0x0C8FFF}, {0x0CA000, 0x0CA3FF},
            {0x0CC000, 0x0CC3FF}, {0x0D0000, 0x0D7FFF}, {0x0D8000, 0x0DFFFF},
            {0x100000, 0x1FFFFF}, {0x201000, 0x2013FF}, {0x202000, 0x2023FF},
            {0x300000, 0x33FFFF}, {0x340000, 0x37FFFF}, {0x380000, 0x3BFFFF},
            {0x3C0000, 0x3FFFFF}, {0x400000, 0x43FFFF}, {0x440000, 0x447FFF},
            {0x448000, 0x44FFFF}, {0x450000, 0x457FFF}, {0x458000, 0x45FFFF},
            {0x460000, 0x467FFF}, {0x468000, 0x46FFFF}, {0x470000, 0x477FFF},
            {0x478000, 0x47FFFF}, {0x480000, 0x487FFF}, {0x488000, 0x48FFFF},
            {0x490000, 0x497FFF}, {0x498000, 0x49FFFF}, {0x4A0000, 0x4A7FFF},
            {0x4A8000, 0x4AFFFF}, {0x4B0000, 0x4B7FFF}, {0x4B8000, 0x4BFFFF},
            {0x4C0000, 0x4C7FFF}, {0x4C8000, 0x4C83FF}, {0x4CA000, 0x4CAFFF},
            {0x4CC000, 0x4CCFFF}, {0x4D0000, 0x4D03FF}, {0x4D2000, 0x4D3FFF},
            {0x4D4000, 0x4D43FF}, {0x500000, 0x5005FF}, {0x501000, 0x5013FF},
            {0x501C00, 0x501FFF}, {0x502C00, 0x502FFF}, {0x503C00, 0x503FFF},
            {0x504C00, 0x504FFF}, {0x505C00, 0x505FFF}, {0x506C00, 0x506FFF},
            {0x507C00, 0x507FFF}, {0x508000, 0x50FFFF}, {0x510000, 0x5103FF},
            {0x511000, 0x5113FF}, {0x512000, 0x5123FF}, {0x513000, 0x5133FF},
            {0x514000, 0x5143FF}, {0x515000, 0x5153FF}, {0x600000, 0x6003FF},
            {0x600800, 0x600BFF}, {0x601000, 0x6013FF}, {0x601800, 0x601BFF},
            {0x680000, 0x6803FF}, {0x681000, 0x6813FF}, {0x682000, 0x6823FF},
            {0x683000, 0x6833FF}, {0x684000, 0x6843FF}, {0x700000, 0x700FFF},
            {0x702000, 0x702FFF}, {0x704000, 0x704FFF}, {0x706000, 0x706FFF},
            {0x708000, 0x708FFF}, {0x70A000, 0x70AFFF}, {0x70C000, 0x70C3FF},
            {0x70E000, 0x70EFFF}, {0x710000, 0x717FFF}, {0x718000, 0x71FFFF},
            {0x720000, 0x727FFF}, {0x728000, 0x72FFFF}, {0x730000, 0x737FFF},
            {0x738000, 0x73FFFF}, {0x740000, 0x747FFF}, {0x748000, 0x74FFFF},
            {0x750000, 0x757FFF}, {0x758000, 0x75FFFF}, {0x760000, 0x767FFF},
            {0x768000, 0x76FFFF}, {0x770000, 0x777FFF}, {0x778000, 0x77FFFF},
            {0x780000, 0x7BFFFF}, {0x7C0000, 0x7FFFFF}, {0x800000, 0x83FFFF},
            {0x840000, 0x87FFFF}, {0x880000, 0x887FFF}, {0x888000, 0x88FFFF},
            {0x890000, 0x890FFF}, {0x894000, 0x894FFF}, {0x895000, 0x8953FF},
            {0x896000, 0x896FFF}, {0x897000, 0x8973FF}, {0x898000, 0x898FFF},
            {0x899000, 0x8993FF}, {0x8A0000, 0x8A7FFF}, {0x900000, 0x9003FF},
            {0x901000, 0x9013FF}, {0x902000, 0x9023FF}, {0xA00000, 0xAFFFFF},
            {0xC00000, 0xC3FFFF}, {0xC80000, 0xC87FFF}, {0xC88000, 0xC88FFF},
            {0xC8A000, 0xC8A3FF}, {0xC8C000, 0xC8C3FF}, {0xC8D000, 0xC8D3FF},
            {0xC8E000, 0xC8E3FF}, {0xC90000, 0xC903FF}, {0xE00000, 0xE3FFFF},
            {0xE40000, 0xE7FFFF}, {0xE80000, 0xE80FFF}, {0xE84000, 0xE84FFF},
            {0xE88000, 0xE88FFF}, {0xE8C000, 0xE8CFFF}, {0xE90000, 0xE90FFF},
            {0xE94000, 0xE94FFF}
        });

        consteval std::array<uint64_t, 256> buildIcaoBitset() noexcept {
            std::array<uint64_t, 256> table{};
            for (const auto& [lo, hi] : AssignedIcaoRanges) {
                const uint32_t firstBlock = lo >> 10;
                const uint32_t lastBlock  = hi >> 10;
                for (uint32_t b = firstBlock; b <= lastBlock; ++b) {
                    table[b >> 6] |= (uint64_t{1} << (b & 63));
                }
            }
            return table;
        }

        inline constexpr auto IcaoBitset = buildIcaoBitset();
    } // namespace detail

    // Exact 0x400-granularity ICAO Annex 10 lookup (branchless, 2 KB L1 table)
    [[nodiscard]] constexpr bool checkICAO(uint32_t icao) noexcept {
        if (icao > 0xFFFFFFu)
            return false;
        const uint32_t block = icao >> 10;
        return ((detail::IcaoBitset[block >> 6] >> (block & 63)) & 1u) != 0;
    }

    // Checks basic properties of a DF-11 frame
    [[nodiscard]] constexpr bool checkDF11(uint64_t frame) noexcept {
        const uint8_t ca = ModeS::getField<ModeS::DF11::CA>(frame);
        return ca == 0 || ca >= 4;
    }

        // Checks basic properties of a DF-17 frame
    [[nodiscard]] constexpr bool checkDF17(const Bits128& frame) noexcept {
        const auto ca = ModeS::getField<ModeS::DF17::CA>(frame);
        if ((1 <= ca) && (ca <= 3))
            return false;

        const auto tc = ModeS::getField<ModeS::DF17::Typecode>(frame);
        if (tc == 0 || ((23 <= tc) && (tc <= 27)) || tc == 30)
            return false;

        // Aircraft Identification (TC 1..4): reject all-zero 48-bit callsign noise
        if (tc <= 4 && ((frame.low() >> 24) & 0x0000FFFFFFFFFFFFULL) == 0)
            return false;

        return true;
    }

    // Checks basic properties of a DF-18 frame (ADS-B non-transponder / TIS-B / ADS-R)
    [[nodiscard]] constexpr bool checkDF18(const Bits128& frame) noexcept {
        // Bits 5..7 are Control Field (CF): 4 and 7 are reserved in DO-260B/C
        const auto cf = ModeS::getField<ModeS::DF17::CA>(frame);
        if (cf == 4 || cf == 7)
            return false;

        const auto tc = ModeS::getField<ModeS::DF17::Typecode>(frame);
        if (tc == 0 || ((23 <= tc) && (tc <= 27)) || tc == 30)
            return false;

        return true;
    }

    // Checks basic properties of a DF-19 frame (Military Extended Squitter)
    [[nodiscard]] constexpr bool checkDF19(const Bits128& frame) noexcept {
        // Bits 5..7 are Application Field (AF): only AF == 0 is allocated
        const auto af = ModeS::getField<ModeS::DF17::CA>(frame);
        return af == 0;
    }

    // Checks Flight Status (FS) and Downlink Request (DR) on DF 4, 5, 20, 21
    [[nodiscard]] constexpr bool checkFS_DR(uint8_t fs, uint8_t dr) noexcept {
        // FS 6 and 7 are reserved in ICAO Annex 10
        if (fs > 5)
            return false;

        // Valid DR values: 0, 1, 4, 5 (Comm-B/alert) and 16..31 (ELM); 2, 3, 6..15 are reserved
        constexpr uint32_t validDrMask = 0xFFFF0033u;
        return ((validDrMask >> dr) & 1u) != 0;
    }

    // Checks basic properties of DF 4 / DF 5 (Surveillance Altitude / Identity)
    [[nodiscard]] constexpr bool checkSurv(uint64_t frameShort) noexcept {
        const auto fs = ModeS::getField<ModeS::Surv::FlightStatus>(frameShort);
        const auto dr = ModeS::getField<ModeS::Surv::DownlinkReq>(frameShort);
        return checkFS_DR(fs, dr);
    }

    // Checks basic properties of DF 20 / DF 21 (Comm-B Altitude / Identity)
    [[nodiscard]] constexpr bool checkCommB(const Bits128& frame) noexcept {
        const auto fs = ModeS::getField<ModeS::CommB::FlightStatus>(frame);
        const auto dr = ModeS::getField<ModeS::CommB::DownlinkReq>(frame);
        return checkFS_DR(fs, dr);
    }

    // Checks Reply Information (RI) on DF 0 and DF 16
    [[nodiscard]] constexpr bool checkRI(uint8_t ri) noexcept {
        // RI 1, 5, 6, 7 are reserved in ICAO Annex 10
        constexpr uint16_t validRiMask = 0xFF1Du;
        return ((validRiMask >> ri) & 1u) != 0;
    }

    // Checks basic properties of DF 0 (Short ACAS)
    [[nodiscard]] constexpr bool checkDF0(uint64_t frameShort) noexcept {
        return checkRI(ModeS::getField<ModeS::DF0::Reply>(frameShort));
    }

    // Checks basic properties of DF 16 (Long ACAS)
    [[nodiscard]] constexpr bool checkDF16(const Bits128& frame) noexcept {
        return checkRI(ModeS::getField<ModeS::DF16::Reply>(frame));
    }
}