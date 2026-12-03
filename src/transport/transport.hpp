#pragma once

#include "result.hpp"
#include <chrono>
#include <cstddef>
#include <span>
#include <utility>


using Clock = std::chrono::steady_clock;

class Transport {
public:
    virtual ~Transport() = default;

    // = 0 - EOF, > 0 - number of read bytes
    virtual Result<std::size_t> readSome(
        std::span<char> buffer, 
        Clock::time_point deadline) = 0;

    virtual Result<void> writeAll (
        std::span<const char> buffer,
        Clock::time_point deadline) = 0;
    
    virtual void shutdownWrite() noexcept = 0;
};
