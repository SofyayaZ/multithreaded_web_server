#include "connection/connection.hpp"

#include "app_interface/server_config.hpp"
#include "http/http_request.hpp"
#include "http/response_serializer.hpp"
#include "routing/router.hpp"
#include "transport/transport.hpp"
#include "transport/tcp_transport.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <gtest/gtest.h>
#include <memory>
#include <string>


namespace {
class MemoryTransport : public Transport {
private:
    std::string input_;
    std::size_t offset_ = 0;
    std::string output_;
    bool timeoutOnEOF_;
    bool shutdownCalled_ = false;

public:
    explicit MemoryTransport(std::string input, bool timeoutOnEOF = false)
        : input_(std::move(input)),
          timeoutOnEOF_(timeoutOnEOF) {}

    Result<std::size_t> readSome(
        std::span<char> buffer, 
        Clock::time_point) override 
    {
        if (offset_ >= input_.size()) {
            if (timeoutOnEOF_) {
                return std::make_error_code(std::errc::timed_out);
            }
            return std::size_t{0}; // EOF
        }
        const std::size_t count = std::min(buffer.size(), input_.size() - offset_);
        memcpy(buffer.data(), input_.data() + offset_, count);
        offset_ += count;
        return count;
    }

    Result<void> writeAll(
        std::span<const char> data,
        Clock::time_point) override
    {
        output_.append(data.data(), data.size());
        return {};
    }

    void shutdownWrite() noexcept override {
        shutdownCalled_ = true;
    }

    const std::string& output() const noexcept {
        return output_;
    }

    bool shutdownCalled() const noexcept {
        return shutdownCalled_;
    }
};
} // namespace


class ConnectionTest: public ::testing::Test {
protected:
    Router router_;
    ResponseSerializer serializer_;
    ServerConfig config_;


    void SetUp() override {
        config_.headerTimeout = std::chrono::milliseconds(50);
        config_.bodyTimeout = std::chrono::milliseconds(50);
        config_.sendTimeout = std::chrono::milliseconds(50);
    }

    std::string run(const std::string& request, bool* shutdownCalled = nullptr) {
        auto transport = std::make_unique<MemoryTransport>(request);
        MemoryTransport* rawTransport = transport.get();
        Connection connection(std::move(transport), router_, serializer_, config_);
        connection.run();
        if (shutdownCalled != nullptr) {
            *shutdownCalled = rawTransport->shutdownCalled();
        }
        return rawTransport->output();
    }
};

TEST_F(ConnectionTest, GETReturnsOk) {
    router_.addRoute(HttpMethod::GET, "/hi", [](const HttpRequest& request) -> HttpResponse {
        return HttpResponse{HttpStatus::OK, "Hello", {}}; 
    });
    std::string request{};
    request += "GET /hi HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "\r\n";

    bool shutdownCalled = false;
    const std::string response = run(request, &shutdownCalled);

    EXPECT_NE(response.find("HTTP/1.1 200 OK"), std::string::npos);
    EXPECT_NE(response.find("Hello"), std::string::npos);
    EXPECT_NE(response.find("Connection: close"), std::string::npos);
    EXPECT_TRUE(shutdownCalled);
}

TEST_F(ConnectionTest, POSTReturnsOk) {
    router_.addRoute(HttpMethod::POST, "/hi", [](const HttpRequest& request) -> HttpResponse {
        return HttpResponse{HttpStatus::OK, "Posted", {}}; 
    });
    std::string request{};
    request += "POST /hi HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "Content-Length: 4\r\n";
    request += "\r\n";
    request += "Body";
    
    bool shutdownCalled = false;
    const std::string response = run(request, &shutdownCalled);

    EXPECT_NE(response.find("HTTP/1.1 200 OK"), std::string::npos);
    EXPECT_NE(response.find("Posted"), std::string::npos);
    EXPECT_NE(response.find("Connection: close"), std::string::npos);
    EXPECT_TRUE(shutdownCalled);
}

TEST_F(ConnectionTest, TooLargeHeaderReturnsRequestHeaderFieldsTooLarge) {
    config_.maxHeaderBytes = 64;

    std::string request{};
    request += "GET /i HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "Agent-User: MozillaFirefox/133.0\r\n";
    request += "OneMoreHeader: hey\r\n";
    request += "\r\n";

    const std::string response = run(request);

    EXPECT_NE(response.find("HTTP/1.1 431 Request Header Fields Too Large"), std::string::npos);
}

TEST_F(ConnectionTest, InvalidHeaderReturnsBadRequest) {
    std::string request{};
    request += "GET / HTTP/1.1\r\n";
    request += "Host : local\r\n";
    request += "\r\n";

    const std::string response = run(request);

    EXPECT_NE(response.find("HTTP/1.1 400 Bad Request"), std::string::npos);
}

TEST_F(ConnectionTest, HeaderTimeoutReturnsRequestTimeout) {
    auto transport = std::make_unique<MemoryTransport>("", true);
    MemoryTransport* rawTransport = transport.get();
    Connection connection(std::move(transport), router_, serializer_, config_);

    connection.run();

    EXPECT_NE(rawTransport->output().find("HTTP/1.1 408 Request Timeout"),
              std::string::npos);
}

TEST_F(ConnectionTest, TooLargeContentLengthReturnsContentTooLarge) {
    config_.maxBodyBytes = 64;

    std::string request{};
    request += "GET / HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "Content-Length: 65\r\n";  
    request += "\r\n";

    const std::string response = run(request);

    EXPECT_NE(response.find("HTTP/1.1 413 Content Too Large"), std::string::npos);
}

TEST_F(ConnectionTest, BodySizeBiggerThanContentLengthReturnsBadRequest) {
    std::string request{};
    request += "GET / HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "Content-Length: 3\r\n";  
    request += "\r\n";
    request += "Four";

    const std::string response = run(request);

    EXPECT_NE(response.find("HTTP/1.1 400 Bad Request"), std::string::npos);
}

TEST_F(ConnectionTest, BodyTimeoutReturnsRequestTimeout) {
    std::string request{};
    request += "GET / HTTP/1.1\r\n";
    request += "Host: localhost\r\n";
    request += "Content-Length: 4\r\n";
    request += "\r\n";

    auto transport = std::make_unique<MemoryTransport>(request, true);
    MemoryTransport* rawTransport = transport.get();
    Connection connection(std::move(transport), router_, serializer_, config_);
    
    connection.run();

    EXPECT_NE(rawTransport->output().find("HTTP/1.1 408 Request Timeout"), 
              std::string::npos);
}
