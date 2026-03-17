#pragma once

#include <variant>
#include <type_traits>

namespace netprobe::core {

// Forward declaration
template<typename E>
class unexpected;

// Simple expected implementation for C++20 compatibility
template<typename T, typename E>
class expected {
private:
    std::variant<T, E> value_;
    
public:
    // Constructors
    expected(const T& value) : value_(value) {}
    expected(T&& value) : value_(std::move(value)) {}
    expected(const E& error) : value_(error) {}
    expected(E&& error) : value_(std::move(error)) {}
    expected(const unexpected<E>& unexp) : value_(unexp.value()) {}
    expected(unexpected<E>&& unexp) : value_(std::move(unexp).value()) {}
    
    // Check if contains value
    bool has_value() const noexcept {
        return std::holds_alternative<T>(value_);
    }
    
    explicit operator bool() const noexcept {
        return has_value();
    }
    
    // Access value
    const T& value() const & {
        return std::get<T>(value_);
    }
    
    T& value() & {
        return std::get<T>(value_);
    }
    
    T&& value() && {
        return std::get<T>(std::move(value_));
    }
    
    const T& operator*() const & {
        return value();
    }
    
    T& operator*() & {
        return value();
    }
    
    T&& operator*() && {
        return std::move(*this).value();
    }
    
    // Access error
    const E& error() const & {
        return std::get<E>(value_);
    }
    
    E& error() & {
        return std::get<E>(value_);
    }
    
    E&& error() && {
        return std::get<E>(std::move(value_));
    }
};

// Helper for creating unexpected values
template<typename E>
class unexpected {
private:
    E error_;
    
public:
    explicit unexpected(const E& error) : error_(error) {}
    explicit unexpected(E&& error) : error_(std::move(error)) {}
    
    const E& value() const & { return error_; }
    E& value() & { return error_; }
    E&& value() && { return std::move(error_); }
};

// Specialization for void
template<typename E>
class expected<void, E> {
private:
    std::variant<std::monostate, E> value_;
    
public:
    // Constructors
    expected() : value_(std::monostate{}) {}
    expected(const E& error) : value_(error) {}
    expected(E&& error) : value_(std::move(error)) {}
    expected(const unexpected<E>& unexp) : value_(unexp.value()) {}
    expected(unexpected<E>&& unexp) : value_(std::move(unexp).value()) {}
    
    // Check if contains value
    bool has_value() const noexcept {
        return std::holds_alternative<std::monostate>(value_);
    }
    
    explicit operator bool() const noexcept {
        return has_value();
    }
    
    // Access error
    const E& error() const & {
        return std::get<E>(value_);
    }
    
    E& error() & {
        return std::get<E>(value_);
    }
    
    E&& error() && {
        return std::get<E>(std::move(value_));
    }
};

} // namespace netprobe::core