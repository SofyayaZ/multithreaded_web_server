#include "tcp_transport.hpp"

#include "result.hpp"
#include <algorithm>
#include <chrono>
#include <errno.h>
#include <fcntl.h>
#include <limits>
#include <span>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
    Result<void> waitFor(int fd, short events, Clock::time_point deadline) {
        for (;;) {
            const auto now = Clock::now();
            if (now >= deadline) {
                return std::make_error_code(std::errc::timed_out);
            }

            const auto remainingTime = static_cast<long>(
                std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count());

            // timeoutMs - max time to wait while the event is completed
            const int timeoutMs = static_cast<int>(
                std::min<long long>(remainingTime, std::numeric_limits<int>::max()));

            pollfd pfd{fd, events, 0};
            // number of descriptors with events
            const int rc = ::poll(&pfd, 1, timeoutMs); 

            if (rc > 0) return {};
            if (rc == 0) return std::make_error_code(std::errc::timed_out);

            if (errno == EINTR) continue;

            return std::error_code(errno, std::system_category());
        }
    };
} // namespace


TcpTransport::TcpTransport(Socket socket): socket_(std::move(socket)) {};

Result<TcpTransport> TcpTransport::create(Socket socket) {
    const int flags = fcntl(socket.get(), F_GETFL, 0);
    if (flags < 0) {
        return std::error_code(errno, std::system_category());
    }
    if (fcntl(socket.get(), F_SETFL, flags | O_NONBLOCK) < 0) {
        return std::error_code(errno, std::system_category());
    }
    return TcpTransport(std::move(socket));
}

Result<std::size_t> TcpTransport::readSome(
    std::span<char> buffer, 
    Clock::time_point deadline) 
{
    if (buffer.empty()) {
        return 0;
    }

    for (;;) {
        auto wait = waitFor(socket_.get(), POLLIN, deadline);

        if (!wait) return wait.error();

        const ssize_t n = ::recv(socket_.get(), buffer.data(), buffer.size(), 0);
        if (n > 0) return static_cast<std::size_t>(n);
        if (n == 0) return 0; // EOF

        // n < 0 -> error
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) continue;

        return std::error_code(errno, std::system_category());
    }
}

Result<void> TcpTransport::writeAll(
    std::span<const char> data, 
    Clock::time_point deadline) 
{
    std::size_t sent{0};
    while (sent < data.size()) {
        const ssize_t n = ::send(socket_.get(), 
                                 data.data() + sent, // start point of left data to send
                                 data.size() - sent, // end point of data to send
                                 MSG_NOSIGNAL);      // if client closes connection -> n = -1, errno = EPIPE
        if (n > 0) {
            sent += static_cast<std::size_t>(n);
            continue;
        }
        if (n == 0) return std::make_error_code(std::errc::broken_pipe);

        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // check left time
            auto wait = waitFor(socket_.get(), POLLOUT, deadline);
            if (!wait) return wait.error();
            continue;
        }
        return std::error_code(errno, std::system_category());
    }

    return {};
}

void TcpTransport::shutdownWrite() noexcept {
    ::shutdown(socket_.get(), SHUT_WR);
}
