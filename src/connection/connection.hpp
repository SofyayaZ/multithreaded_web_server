#pragma once

#include "app_interface/server_config.hpp"
#include "http/http_request.hpp"
#include "http/http_response.hpp"
#include "http/response_serializer.hpp"
#include "result.hpp"
#include "routing/router.hpp"
#include "transport/transport.hpp"

#include <string>
#include <system_error>
#include <memory>


enum class ReadStatus { Eof, Error, Ok, Timeout, TooLarge };

struct ReadResult {
    ReadStatus status_;
    std::error_code error_;
    ReadResult(ReadStatus status)
        : status_(status) {}
    ReadResult(ReadStatus status, std::error_code error)
    : status_(status), error_(error) {}
};

class Connection {
    std::unique_ptr<Transport> transport_;
    const Router& router_;
    const ResponseSerializer& serializer_;
    const ServerConfig& config_;
    std::string buffer_;

    ReadResult readSome(const Clock::time_point deadline, std::string& target);
    ReadResult readHeaders(const Clock::time_point deadline);
    bool hasCompleteHeaders() const;
    ReadResult readBody(const Clock::time_point deadline, HttpRequest& request);
    bool sendResponse(const HttpResponse& response);
    HttpResponse makeError(const HttpStatus errorStatus) const;
    void sendError(const HttpStatus errorStatus);
    void shutdownWrite();

public:
    Connection(std::unique_ptr<Transport> transport, 
               const Router& router, 
               const ResponseSerializer& serializer, 
               const ServerConfig& config);

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) noexcept = default;
    Connection& operator=(Connection&&) noexcept = default;

    void run();
    ~Connection() noexcept = default;
};
