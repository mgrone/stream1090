/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */
#pragma once

#include <atomic>
#include <csignal>

// visible to every translation unit that instantiates a sampler
#ifndef STREAM1090_VERSION
#define STREAM1090_VERSION "261218_dev_new_core"
#endif

struct GlobalOptions {
    #ifdef STATS_ENABLED
        static constexpr bool StatsEnabled = (STATS_ENABLED != 0);
    #else
        static constexpr bool StatsEnabled = false;
    #endif

    #ifdef STATS_END_ONLY
        static constexpr bool StatsAtTheEndOnly = StatsEnabled && (STATS_END_ONLY != 0);
    #else
        static constexpr bool StatsAtTheEndOnly = false;
    #endif

    #ifdef STREAM1090_RSSI
        static constexpr bool RSSIEnabled = (STREAM1090_RSSI != 0);
    #else
        static constexpr bool RSSIEnabled = false;
    #endif

    #ifdef STREAM1090_HAS_LIB_RTLSDR
        static constexpr bool NativeRtlSdrSupport = (STREAM1090_HAS_LIB_RTLSDR != 0);
    #else
        static constexpr bool NativeRtlSdrSupport = false;
    #endif

    #ifdef STREAM1090_HAS_LIB_RTLSDR_BLOG
        static constexpr bool NativeRtlSdrBlogSupport = (STREAM1090_HAS_LIB_RTLSDR_BLOG != 0);
    #else
        static constexpr bool NativeRtlSdrBlogSupport = false;
    #endif

    #ifdef STREAM1090_HAS_LIB_AIRSPY
        static constexpr bool NativeAirspySupport = (STREAM1090_HAS_LIB_AIRSPY != 0);
    #else
        static constexpr bool NativeAirspySupport = false;
    #endif
};

namespace ProcessSignals {

    inline std::atomic<bool> g_shutdownRequested{false};
    inline std::atomic<bool> g_reloadRequested{false};

    inline bool shutdownRequested() noexcept {
        return g_shutdownRequested.load(std::memory_order_relaxed);
    }

    inline bool reloadRequested() noexcept {
        return g_reloadRequested.load(std::memory_order_relaxed);
    }

    inline void clearReload() noexcept {
        g_reloadRequested.store(false, std::memory_order_relaxed);
    }

    inline void handle_sigint(int) noexcept {
        g_shutdownRequested.store(true, std::memory_order_relaxed);
    }

    inline void handle_sighup(int) noexcept {
        g_reloadRequested.store(true, std::memory_order_relaxed);
    }

    inline void install() noexcept {
        std::signal(SIGINT,  handle_sigint);
        std::signal(SIGTERM, handle_sigint);
        std::signal(SIGHUP,  handle_sighup);
    }
} // end of namespace ProcessSignals

