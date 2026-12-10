#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace kodat::schema {

enum class ScalarKind : std::uint8_t {
  INT = 0,
  UINT = 1,
  FLOAT = 2,
  BOOL = 3,
  OPAQUE = 4,
};

/// Canonical value-type descriptor shared between C++ producers and HDF5/Python readers.
struct TypeDescriptor {
  ScalarKind kind = ScalarKind::FLOAT;
  std::uint16_t bits = 64;
  std::uint16_t components = 1;
  std::string_view name{};

  constexpr std::size_t byteSize() const noexcept {
    return (static_cast<std::size_t>(bits) / 8u) * static_cast<std::size_t>(components);
  }

  constexpr bool operator==(const TypeDescriptor& other) const noexcept {
    return kind == other.kind && bits == other.bits && components == other.components && name == other.name;
  }
};

template <typename T>
struct Serializable;

namespace detail {

template <typename T>
inline constexpr bool charLike =
    std::is_same_v<T, char> || std::is_same_v<T, signed char> || std::is_same_v<T, unsigned char> ||
    std::is_same_v<T, wchar_t> || std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> ||
    std::is_same_v<T, char32_t>;

template <typename T>
consteval ScalarKind arithmeticKind() {
  if constexpr (std::is_same_v<T, bool>) {
    return ScalarKind::BOOL;
  } else if constexpr (std::is_floating_point_v<T>) {
    return ScalarKind::FLOAT;
  } else if constexpr (std::is_signed_v<T>) {
    return ScalarKind::INT;
  } else {
    return ScalarKind::UINT;
  }
}

template <typename T>
using RealPartOf = std::remove_cvref_t<decltype(std::declval<const T&>().real())>;

}  // namespace detail

template <typename T>
  requires(std::is_arithmetic_v<T> && !detail::charLike<T> && !std::is_same_v<T, long double>)
struct Serializable<T> {
  static constexpr TypeDescriptor descriptor{
      detail::arithmeticKind<T>(), static_cast<std::uint16_t>(8u * sizeof(T)), 1u, {}};
};

template <typename T>
concept ComplexLike =
    !std::is_arithmetic_v<T> && std::is_trivially_copyable_v<T> &&
    requires(const T& v) {
      v.real();
      v.imag();
    } && std::is_floating_point_v<detail::RealPartOf<T>>;

template <typename T>
  requires ComplexLike<T>
struct Serializable<T> {
  static_assert(sizeof(T) == 2u * sizeof(detail::RealPartOf<T>),
                "Serializable: complex type must be laid out as [real, imag]");
  static constexpr TypeDescriptor descriptor{
      ScalarKind::FLOAT, static_cast<std::uint16_t>(8u * sizeof(detail::RealPartOf<T>)), 2u, "complex"};
};

template <typename T>
concept SerializableValue =
    std::is_trivially_copyable_v<T> &&
    requires {
      { Serializable<T>::descriptor } -> std::convertible_to<TypeDescriptor>;
    } &&
    (sizeof(T) == Serializable<T>::descriptor.byteSize());

}  // namespace kodat::schema
