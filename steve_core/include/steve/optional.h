// Minimal C++14 stand-in for std::optional. The Source SDK projects compile as
// C++14, so steve_core cannot use <optional>. Only for small, default-
// constructible, trivially copyable types (AABB, Direction, BlockHitResult).
#pragma once

#include <cassert>
#include <type_traits>

namespace steve {

struct NoneType {
    constexpr NoneType() = default;
};
constexpr NoneType none{};

template <typename T>
class Optional {
    static_assert(std::is_trivially_copyable<T>::value, "steve::Optional is for trivially copyable types");

public:
    constexpr Optional() : value_(), has_(false) {}
    constexpr Optional(NoneType) : value_(), has_(false) {}
    constexpr Optional(const T& v) : value_(v), has_(true) {}  // implicit, like std::optional

    constexpr bool has_value() const { return has_; }
    constexpr explicit operator bool() const { return has_; }

    T& operator*() { assert(has_); return value_; }
    const T& operator*() const { assert(has_); return value_; }
    T* operator->() { assert(has_); return &value_; }
    const T* operator->() const { assert(has_); return &value_; }

private:
    T value_;
    bool has_;
};

}  // namespace steve
