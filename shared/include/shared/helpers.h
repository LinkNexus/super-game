#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <optional>
#include <string_view>

namespace shared {
template <class... Ts>
struct overloaded : Ts... {
  using Ts::operator()...;
};
template <class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

struct TupleHash {
  template <typename... Ts>
  std::size_t operator()(const std::tuple<Ts...> &tuple) const {
    std::size_t seed = 0;

    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
      ((seed ^= std::hash<std::tuple_element_t<Is, std::tuple<Ts...>>>{}(std::get<Is>(tuple)) +
                0x9e3779b9 + (seed << 6) + (seed >> 2)),
       ...);
    }(std::index_sequence_for<Ts...>{});

    return seed;
  }
};

template <typename T = int>
  requires std::is_arithmetic_v<T>
inline std::optional<T> toNumber(std::string_view sv) {
  T value;
  auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);

  if (ec != std::errc{} || ptr != sv.data() + sv.size())
    return std::nullopt;

  return value;
}

template <typename T, std::size_t N>
static inline std::size_t count_optional(const std::array<std::optional<T>, N> &arr) {
  return static_cast<std::size_t>(std::count_if(arr.begin(), arr.end(), [](const auto &opt) {
    return opt.has_value();
  }));
}

template <typename T, std::size_t N, typename Fn>
  requires(std::is_invocable_v<Fn, T &, std::size_t>)
static inline void iterateOverOptionals(std::array<std::optional<T>, N> &arr, Fn callback) {
  for (std::size_t i = 0; i < arr.size(); ++i) {
    if (arr[i].has_value()) {
      callback(arr[i].value(), i);
    }
  }
}

template <typename T, std::size_t N, typename Fn>
  requires(std::is_invocable_v<Fn, const T &, std::size_t>)
static inline void iterateOverOptionals(const std::array<std::optional<T>, N> &arr, Fn callback) {
  for (std::size_t i = 0; i < arr.size(); ++i) {
    if (arr[i].has_value()) {
      callback(arr[i].value(), i);
    }
  }
}

} // namespace shared
