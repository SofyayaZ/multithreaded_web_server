#pragma once

#include "server/socket.hpp"
#include "transport.hpp"
#include <chrono>
#include <span>
#include <utility>


class TcpTransport final : public Transport {
    explicit TcpTransport(Socket socket);
    Socket socket_;

public:
    static Result<TcpTransport> create(Socket socket);

    TcpTransport(const TcpTransport&) = delete;
    TcpTransport& operator=(const TcpTransport&) = delete;
    TcpTransport(TcpTransport&&) noexcept = default;
    TcpTransport& operator=(TcpTransport&&) noexcept = default;

    Result<std::size_t> readSome(std::span<char> buffer, Clock::time_point deadline) override;

    Result<void> writeAll(std::span<const char> data,Clock::time_point deadline) override;

    void shutdownWrite() noexcept override;
};
