#include "connection.hpp"

#include "app_interface/server_config.hpp"
#include "http/http_request.hpp"
#include "http/request_parser.hpp"
#include "http_status.hpp"
#include "http/response_serializer.hpp"
#include "routing/router.hpp"
#include "result.hpp"
#include "transport/transport.hpp"

#include <cassert>
#include <chrono>
#include <cstddef>
#include <string>
#include <system_error>
#include <memory>


Connection::Connection(std::unique_ptr<Transport> transport, 
                       const Router& router, 
                       const ResponseSerializer& serializer, 
                       const ServerConfig& config)
    : transport_(std::move(transport)),
      router_(router),
      serializer_(serializer),
      config_(config),
      buffer_("")
    {
        assert(transport_ != nullptr);    
    }

void Connection::run() {
    const auto headerDeadline = Clock::now() + config_.headerTimeout; 
    auto headersResult = readHeaders(headerDeadline);
    
    switch(headersResult.status_) {
        case (ReadStatus::Ok):
            break;
        case (ReadStatus::Timeout):
            sendError(HttpStatus::RequestTimeout);
            return;
        case (ReadStatus::TooLarge):
            sendError(HttpStatus::RequestHeaderFieldsTooLarge);
            return;
        case (ReadStatus::Eof):
        case (ReadStatus::Error):
            return;
    }
    
    auto request = parseRequest(buffer_);
    if (!request) {
        sendError(HttpStatus::BadRequest);
        return;
    }

    if (request->contentLength > config_.maxBodyBytes) {
        sendError(HttpStatus::ContentTooLarge);
        return;
    }

    const auto bodyDeadline = Clock::now() + config_.bodyTimeout;
    auto bodyResult = readBody(bodyDeadline, *request);
    
    switch(bodyResult.status_) {
        case (ReadStatus::Ok):
            break;
        case (ReadStatus::Timeout):
            sendError(HttpStatus::RequestTimeout);
            return;
        case (ReadStatus::TooLarge):
            sendError(HttpStatus::ContentTooLarge);
            return;
        case (ReadStatus::Error):
            sendError(HttpStatus::BadRequest);
            return;
        case (ReadStatus::Eof):
            return;
    }

    auto response = router_.route(*request);
    if (!sendResponse(response)) {
        return;
    }

    shutdownWrite();
}

// read client's request and put it in target
ReadResult Connection::readSome(const Clock::time_point deadline, std::string& target) {
    char chunk[4096];
    auto result = transport_->readSome(chunk, deadline);
    if (!result) {
        if (result.error() == std::errc::timed_out) {
            return ReadResult(ReadStatus::Timeout);
        }
        return ReadResult(ReadStatus::Error, result.error());
    }
    std::size_t readBytes = result.value();
    if (readBytes == 0) return ReadResult(ReadStatus::Eof);

    target.append(chunk, readBytes);
    return ReadResult(ReadStatus::Ok);
}

ReadResult Connection::readHeaders(Clock::time_point deadline) {
    while (!hasCompleteHeaders()) {
        if (buffer_.size() > config_.maxHeaderBytes) {
            return ReadResult(ReadStatus::TooLarge);
        }
        auto result = readSome(deadline, buffer_); 
        if (result.status_ != ReadStatus::Ok) {
            return result;
        }
    }

    const auto pos = buffer_.find("\r\n\r\n");
    if (pos + 4 > config_.maxHeaderBytes) {
        return ReadResult(ReadStatus::TooLarge);
    }

    return ReadResult(ReadStatus::Ok);
}

bool Connection::hasCompleteHeaders() const {
    // looking for the end of headers: \r\n\r\n
    return buffer_.find("\r\n\r\n") != std::string::npos;
}

ReadResult Connection::readBody(const Clock::time_point deadline, HttpRequest& request) {
    while(request.contentLength > request.body.size()) {
        ReadResult result = readSome(deadline, request.body);
        if (result.status_ != ReadStatus::Ok) {
            return result; 
        }
        if (request.body.size() > request.contentLength) {
            return ReadResult(ReadStatus::Error);
        }
        if (request.body.size() > config_.maxBodyBytes) {
            return ReadResult(ReadStatus::TooLarge);
        }
    }
    return ReadResult(ReadStatus::Ok);
}

bool Connection::sendResponse(const HttpResponse& response) {
    const std::string serializedResponse = serializer_.serializeResponse(response);
    const auto sendDeadline = Clock::now() + config_.sendTimeout;
    auto result = transport_->writeAll(
        std::span<const char>(serializedResponse.data(), serializedResponse.size()), 
        sendDeadline);
    return result.hasValue(); 
}

HttpResponse Connection::makeError(const HttpStatus errorStatus) const {
    HttpResponse response;
    response.statusCode = errorStatus;
    response.headers = {};
    response.body = reasonPhrase(errorStatus);
    return response;
}

// send error to client
void Connection::sendError(const HttpStatus errorStatus) {
    (void) sendResponse(makeError(errorStatus));
}

void Connection::shutdownWrite() {
    transport_->shutdownWrite();
}
