#pragma once

#include <cassert>
#include <optional>
#include <system_error>
#include <utility>
#include <variant>


template <typename T>
class [[nodiscard]] Result {
    std::variant<T, std::error_code> value_;
public:
    Result(T value): value_(std::move(value)) {}
    Result(std::error_code ec): value_(ec) {}

    bool hasValue() const noexcept { return std::holds_alternative<T>(value_); }
    explicit operator bool() const noexcept { return hasValue(); }

    T& value() { 
        assert(hasValue());
        return std::get<T>(value_); 
    }

    const T& value() const { 
        assert(hasValue());
        return std::get<T>(value_); 
    }

    std::error_code error() const { 
        assert(!hasValue());
        return std::get<std::error_code>(value_); 
    }
};

template <>
class [[nodiscard]] Result<void> {
    std::optional<std::error_code> error_;
public:
    Result() = default;
    Result(std::error_code ec): error_(ec) {}

    bool hasValue() const noexcept { return !error_.has_value(); }
    explicit operator bool() const noexcept { return hasValue(); }
    std::error_code error() const { 
        assert(error_.has_value());
        return *error_; 
    }
};
