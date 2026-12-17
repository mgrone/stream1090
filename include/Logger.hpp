/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Martin Gronemann
 *
 * This file is part of stream1090 and is licensed under the GNU General
 * Public License v3.0. See the top-level LICENSE file for details.
 */

#pragma once

#include <atomic>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string_view>

namespace Log {

    enum class Level : uint8_t {
        ERROR = 0,
        WARN  = 1,
        MSG   = 2,
        INFO  = 3,
        DEBUG = 4
    };

    inline std::string short_timestamp() {
        using namespace std::chrono;

        const auto now = system_clock::now();
        const auto t   = system_clock::to_time_t(now);
        const auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

        std::tm local_tm{};
        localtime_r(&t, &local_tm);

        std::ostringstream oss;
        oss << std::put_time(&local_tm, "%H:%M:%S")
            << "." << std::setw(3) << std::setfill('0') << ms.count();
        return oss.str();
    }

    class Logger {
    public:
        static Logger& instance() noexcept {
            static Logger inst;
            return inst;
        }

        void setLevel(Level lvl) noexcept {
            max_level_.store(lvl, std::memory_order_relaxed);
        }

        [[nodiscard]] Level level() const noexcept {
            return max_level_.load(std::memory_order_relaxed);
        }

        [[nodiscard]] bool shouldLog(Level lvl) const noexcept {
            return lvl <= max_level_.load(std::memory_order_relaxed);
        }

        void write(Level lvl, std::string_view src, std::string_view msg) {
            if (!shouldLog(lvl)) [[likely]]
                return;

            std::lock_guard<std::mutex> lock(mutex_);
            if (!shouldLog(lvl))
                return;

            std::cerr << short_timestamp()
                      << " [" << src << "] "
                      << msg << "\n";
        }

    private:
        Logger() = default;
        mutable std::mutex mutex_;
        std::atomic<Level> max_level_{Level::WARN}; // default: WARN + ERROR
    };

    class Stream {
    public:
        Stream(Level lvl, std::string_view src) noexcept
            : level_(lvl), enabled_(Logger::instance().shouldLog(lvl)), source_(src) {}

        ~Stream() {
            if (enabled_) [[unlikely]] {
                Logger::instance().write(level_, source_, buffer_.str());
            }
        }

        template <typename T>
        Stream& operator<<(const T& value) {
            if (enabled_) [[unlikely]] {
                buffer_ << value;
            }
            return *this;
        }

    private:
        Level level_;
        bool enabled_;
        std::string_view source_;
        std::ostringstream buffer_;
    };

    inline Stream error(std::string_view src) noexcept { return Stream(Level::ERROR, src); }
    inline Stream warn (std::string_view src) noexcept { return Stream(Level::WARN,  src); }
    inline Stream msg  (std::string_view src) noexcept { return Stream(Level::MSG,   src); }
    inline Stream info (std::string_view src) noexcept { return Stream(Level::INFO,  src); }
    inline Stream debug(std::string_view src) noexcept { return Stream(Level::DEBUG, src); }

    inline void error(std::string_view src, std::string_view msg) { Logger::instance().write(Level::ERROR, src, msg); }
    inline void warn (std::string_view src, std::string_view msg) { Logger::instance().write(Level::WARN,  src, msg); }
    inline void msg  (std::string_view src, std::string_view msg) { Logger::instance().write(Level::MSG,   src, msg); }
    inline void info (std::string_view src, std::string_view msg) { Logger::instance().write(Level::INFO,  src, msg); }
    inline void debug(std::string_view src, std::string_view msg) { Logger::instance().write(Level::DEBUG, src, msg); }

    inline void setLevel(Level lvl) noexcept { Logger::instance().setLevel(lvl); }
    inline Level getLevel() noexcept         { return Logger::instance().level(); }

} // namespace Log
