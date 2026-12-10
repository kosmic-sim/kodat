#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace kodat::schema {

using MetadataValue =
    std::variant<bool, std::int64_t, double, std::string, std::vector<std::int64_t>,
                 std::vector<double>, std::vector<std::string>>;

namespace detail {

constexpr bool validKeyChar(char c) noexcept {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         c == '.' || c == '_' || c == '-';
}

inline void validateKey(std::string_view key) {
  if (key.empty()) throw std::invalid_argument("MetadataTree: empty key");
  std::size_t start = 0;
  for (;;) {
    const std::size_t slash = key.find('/', start);
    const std::string_view seg =
        key.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
    if (seg.empty()) {
      throw std::invalid_argument("MetadataTree: empty path segment in '" + std::string(key) + "'");
    }
    for (char c : seg) {
      if (!validKeyChar(c)) {
        throw std::invalid_argument("MetadataTree: invalid character in key '" + std::string(key) + "'");
      }
    }
    if (slash == std::string_view::npos) break;
    start = slash + 1;
  }
}

}  // namespace detail

/// Open namespaced metadata map: '/'-separated key paths -> scalar or 1D scalar array.
class MetadataTree {
public:
  using Entries = std::map<std::string, MetadataValue, std::less<>>;

  template <typename T>
  void set(std::string_view key, T&& value) {
    detail::validateKey(key);
    using D = std::decay_t<T>;
    MetadataValue v;
    if constexpr (std::is_same_v<D, bool>) {
      v.template emplace<bool>(value);
    } else if constexpr (std::is_integral_v<D>) {
      if (!std::in_range<std::int64_t>(value)) {
        throw std::overflow_error("MetadataTree: integer does not fit in int64");
      }
      v.template emplace<std::int64_t>(static_cast<std::int64_t>(value));
    } else if constexpr (std::is_floating_point_v<D>) {
      v.template emplace<double>(static_cast<double>(value));
    } else if constexpr (std::is_convertible_v<D, std::string_view>) {
      v.template emplace<std::string>(std::string_view(value));
    } else {
      v.template emplace<D>(std::forward<T>(value));
    }
    entries_.insert_or_assign(std::string(key), std::move(v));
  }

  bool contains(std::string_view key) const { return entries_.find(key) != entries_.end(); }

  const MetadataValue* find(std::string_view key) const {
    const auto it = entries_.find(key);
    return it == entries_.end() ? nullptr : &it->second;
  }

  template <typename T>
  std::optional<T> get(std::string_view key) const {
    const MetadataValue* v = find(key);
    if (v == nullptr) return std::nullopt;
    if constexpr (std::is_same_v<T, bool>) {
      if (const auto* p = std::get_if<bool>(v)) return *p;
    } else if constexpr (std::is_integral_v<T>) {
      if (const auto* p = std::get_if<std::int64_t>(v)) {
        if (std::in_range<T>(*p)) return static_cast<T>(*p);
      }
    } else if constexpr (std::is_floating_point_v<T>) {
      if (const auto* p = std::get_if<double>(v)) return static_cast<T>(*p);
      if (const auto* p = std::get_if<std::int64_t>(v)) return static_cast<T>(*p);
    } else {
      if (const auto* p = std::get_if<T>(v)) return *p;
    }
    return std::nullopt;
  }

  template <typename T>
  T require(std::string_view key) const {
    if (auto v = get<T>(key)) return std::move(*v);
    throw std::invalid_argument("MetadataTree: missing or mistyped key '" + std::string(key) + "'");
  }

  void merge(const MetadataTree& other, std::string_view prefix = {}) {
    if (!prefix.empty()) detail::validateKey(prefix);
    for (const auto& [key, value] : other.entries_) {
      entries_.insert_or_assign(prefix.empty() ? key : std::string(prefix) + "/" + key, value);
    }
  }

  MetadataTree subtree(std::string_view prefix) const {
    detail::validateKey(prefix);
    const std::string head = std::string(prefix) + "/";
    MetadataTree out;
    for (const auto& [key, value] : entries_) {
      if (key.compare(0, head.size(), head) == 0) {
        out.entries_.emplace(key.substr(head.size()), value);
      }
    }
    return out;
  }

  const Entries& entries() const noexcept { return entries_; }
  std::size_t size() const noexcept { return entries_.size(); }
  bool empty() const noexcept { return entries_.empty(); }
  bool operator==(const MetadataTree&) const = default;

private:
  Entries entries_;
};

}  // namespace kodat::schema
