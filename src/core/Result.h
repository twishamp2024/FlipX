#pragma once

#include <QString>

#include <optional>
#include <utility>
#include <variant>

namespace flipx {

// Broad error categories shared by every module. Modules attach a
// human-readable message; UI code may switch on the code to offer
// recovery (e.g. a password prompt for PasswordRequired).
enum class ErrorCode {
    None = 0,
    FileNotFound,
    FileUnreadable,
    InvalidFormat,       // not a PDF / corrupted beyond repair
    PasswordRequired,    // encrypted, no password supplied
    IncorrectPassword,   // encrypted, wrong password supplied
    UnsupportedSecurity, // unsupported security handler
    OutOfRange,
    RenderFailed,
    Cancelled,
    DatabaseError,
    IoError,
    InvalidArgument,
    Unknown,
};

struct Error {
    ErrorCode code = ErrorCode::Unknown;
    QString message;

    Error() = default;
    Error(ErrorCode c, QString msg) : code(c), message(std::move(msg)) {}
};

// Minimal expected-like result type (std::expected is C++23).
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : m_data(std::move(value)) {}            // NOLINT(google-explicit-constructor)
    Result(Error error) : m_data(std::move(error)) {}        // NOLINT(google-explicit-constructor)

    bool ok() const noexcept { return std::holds_alternative<T>(m_data); }
    explicit operator bool() const noexcept { return ok(); }

    T& value() & { return std::get<T>(m_data); }
    const T& value() const& { return std::get<T>(m_data); }
    T&& value() && { return std::get<T>(std::move(m_data)); }

    const Error& error() const { return std::get<Error>(m_data); }
    ErrorCode code() const { return ok() ? ErrorCode::None : error().code; }

    T valueOr(T fallback) const& { return ok() ? value() : std::move(fallback); }

private:
    std::variant<T, Error> m_data;
};

template <>
class [[nodiscard]] Result<void> {
public:
    Result() = default;
    Result(Error error) : m_error(std::move(error)) {}       // NOLINT(google-explicit-constructor)

    static Result success() { return {}; }

    bool ok() const noexcept { return !m_error.has_value(); }
    explicit operator bool() const noexcept { return ok(); }
    const Error& error() const { return *m_error; }
    ErrorCode code() const { return ok() ? ErrorCode::None : m_error->code; }

private:
    std::optional<Error> m_error;
};

// Short user-facing description for an error code (translated where possible).
QString describe(ErrorCode code);

} // namespace flipx
