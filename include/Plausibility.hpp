#pragma once

#include "ModeS.hpp"

namespace Plausibility {
    
    // Rough range check on a 24-bit ICAO hex
    [[nodiscard]] constexpr bool checkICAO(uint32_t icao) noexcept {
        /* Coarse ranges. May produce false positives, but that is fine.
           These have been obtain from suspicious.py
                004000 - 0DFFFF
                100000 - 20FFFF
                300000 - 4DFFFF
                500000 - 51FFFF
                600000 - 60FFFF
                680000 - 68FFFF
                700000 - 8AFFFF
                900000 - 90FFFF
                A00000 - AFFFFF
                C00000 - C3FFFF
                C80000 - C9FFFF
                E00000 - E9FFFF */
        uint32_t first_4_bit = icao >> 20;

        switch (first_4_bit) {
            case 0x0 : return (0x004000 <= icao) && (icao <= 0x0DFFFF);
            case 0x1 : return true;
            case 0x2 : return (icao <= 0x20FFFF);
            case 0x3 : return true;
            case 0x4 : return (icao <= 0x4DFFFF);
            case 0x5 : return (icao <= 0x51FFFF);
            case 0x6 : return (icao <= 0x60FFFF) || ((0x680000 <= icao) && (icao <= 0x68FFFF));
            case 0x7 : return true;
            case 0x8 : return (icao <= 0x8AFFFF);
            case 0x9 : return (icao <= 0x90FFFF);
            case 0xA : return true;
            case 0xC : return (icao <= 0xC3FFFF) || ((0xC80000 <= icao) && (icao <= 0xC9FFFF));
            case 0xE : return (icao <= 0xE9FFFF);
            default:
                return false; 
        }
    }
    
    // Checks basic properties of a DF-11 frame
    [[nodiscard]] constexpr bool checkDF11(uint64_t frame) noexcept {
        // Bits 5..7 (from MSB of 56-bit frame) are the 3-bit Capability (CA) field:
        // CA 1..3 are reserved in ICAO Annex 10.
        const uint8_t ca = ModeS::getField<ModeS::DF11::CA>(frame);
        return ca == 0 || ca >= 4;
    }

    // Checks basic properties of a DF-17 frame
    [[nodiscard]] constexpr bool checkDF17(const Bits128& frame) noexcept {
        // Transponder capability check: 1, 2, 3 are reserved and do not have ADS-B.
        const auto ca = ModeS::getField<ModeS::DF17::CA>(frame);
        if ((1 <= ca) && (ca <= 3))
            return false;

        // Message typecodes 0 (invalid), 23..27 (reserved), and 30 (reserved) are not allowed
        const auto tc = ModeS::getField<ModeS::DF17::Typecode>(frame);
        if (tc == 0 || ((23 <= tc) && (tc <= 27)) || tc == 30)
            return false;

        return true;
    }
}