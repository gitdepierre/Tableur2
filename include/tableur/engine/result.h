#pragma once

#include <optional>
#include <utility>
#include <variant>

#include "tableur/engine/error.h"

namespace tableur {

// Either a value of type T or an EngineError. The engine returns Result values instead of
// throwing across its public API. C++20 has no std::expected, so this is the local equivalent.
template <typename T>
class Result {
public:
    Result(T value) : data_(std::in_place_index<0>, std::move(value)) {}
    Result(EngineError error) : data_(std::in_place_index<1>, std::move(error)) {}

    bool ok() const noexcept { return data_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }

    // Precondition: ok(). Calling these on an error result is a programming error.
    const T& value() const& { return std::get<0>(data_); }
    T& value() & { return std::get<0>(data_); }
    T&& value() && { return std::get<0>(std::move(data_)); }

    // Precondition: !ok().
    const EngineError& error() const& { return std::get<1>(data_); }

private:
    std::variant<T, EngineError> data_;
};

// A result without a value: success or an EngineError.
template <>
class Result<void> {
public:
    Result() = default;
    Result(EngineError error) : error_(std::move(error)) {}

    bool ok() const noexcept { return !error_.has_value(); }
    explicit operator bool() const noexcept { return ok(); }

    // Precondition: !ok().
    const EngineError& error() const& { return *error_; }

private:
    std::optional<EngineError> error_;
};

}  // namespace tableur
