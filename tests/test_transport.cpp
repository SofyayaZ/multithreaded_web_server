#include "transport/tcp_transport.hpp"

#include "server/socket.hpp"
#include <chrono>
#include <cstddef>
#include <gtest/gtest.h>
#include <span>
#include <string>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>


namespace {
    struct SocketPair {
        Socket first;
        Socket second;
    };

    SocketPair makeSocketPair() {
        int fds[2];
        EXPECT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);
        return {Socket(fds[0]), Socket(fds[1])};
    }
}

TEST(TcpTransportTest, ReadSomeReturnsData) {
    auto pair = makeSocketPair();
    auto transport = TcpTransport::create(std::move(pair.first));
    ASSERT_TRUE(transport);

    const char message[]{"hello"};
    ASSERT_EQ(::send(pair.second.get(), message, 5, 0), 5);
    char buffer[16];
    auto result = transport.value().readSome(
        std::span(buffer), 
        Clock::now() + std::chrono::seconds(1));

    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), 5u);
}

TEST(TcpTransportTest, ReadSomeReturnsZeroOnEOF) {
    auto pair = makeSocketPair();
    auto transport = TcpTransport::create(std::move(pair.first));
    ASSERT_TRUE(transport);

    pair.second = Socket(-1);

    char buffer[16];
    auto result = transport.value().readSome(
        std::span(buffer),
        Clock::now() + std::chrono::seconds(1));
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), 0);
}

TEST(TcpTransportTest, ReadSomeTimesOut) {
    auto pair = makeSocketPair();
    auto transport = TcpTransport::create(std::move(pair.first));
    ASSERT_TRUE(transport);

    char buffer[16];
    auto result = transport.value().readSome(
        std::span(buffer),
        Clock::now() + std::chrono::milliseconds(20));

    ASSERT_FALSE(result);
    EXPECT_EQ(result.error(), std::errc::timed_out);
}

TEST(TcpTransportTest, WriteAllWritesData) {
    auto pair = makeSocketPair();
    auto transport = TcpTransport::create(std::move(pair.first));
    ASSERT_TRUE(transport);

    const char data[]{"data to write"};
    auto result = transport.value().writeAll(
        std::span<const char>(data, 13),
        Clock::now() + std::chrono::seconds(1));

    ASSERT_TRUE(result);

    char buffer[16];
    const ssize_t n = ::recv(pair.second.get(), buffer, sizeof(buffer),0);
    EXPECT_EQ(n, 13);
    EXPECT_EQ(std::string(buffer, static_cast<std::size_t>(n)), "data to write");
}

TEST(TcpTransportTest, WriteAllToClosedPeerFails) {
    auto pair = makeSocketPair();
    auto transport = TcpTransport::create(std::move(pair.first));
    ASSERT_TRUE(transport);

    pair.second = Socket(-1); // close peer

    const char data[]{"data to write"};
    auto result = transport.value().writeAll(
        std::span<const char>(data, 13),
        Clock::now() + std::chrono::seconds(1));

    ASSERT_FALSE(result);
}
