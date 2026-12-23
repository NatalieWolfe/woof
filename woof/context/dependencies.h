#pragma once

#include <concepts>
#include <cstddef>
#include <type_traits>

namespace woof {

/**
 * @brief Compile-time list of context dependency types.
 *
 * @tparam Ts Context types required by a server_context or request_context.
 */
template <typename... Ts>
struct dependencies {
  static constexpr std::size_t SIZE = sizeof...(Ts);
};

/**
 * @brief Generic compile-time type list trait wrapper.
 *
 * @tparam Ts Arbitrary types in the list.
 */
template <typename... Ts>
struct type_list {
  static constexpr std::size_t SIZE = sizeof...(Ts);
};

/**
 * @brief Trait detecting whether T is a specialization of woof::dependencies.
 */
template <typename T>
struct is_dependencies : std::false_type {};

template <typename... Ts>
struct is_dependencies<dependencies<Ts...>> : std::true_type {};

/**
 * @brief Boolean helper for is_dependencies<T>::value.
 */
template <typename T>
inline constexpr bool is_dependencies_v = is_dependencies<T>::value;

/**
 * @brief Trait checking whether T appears in a dependencies or type_list pack.
 */
template <typename T, typename List>
struct contains_type : std::false_type {};

template <typename T, typename... Ts>
struct contains_type<T, dependencies<Ts...>> :
    std::bool_constant<(std::same_as<T, Ts> || ...)> {};

template <typename T, typename... Ts>
struct contains_type<T, type_list<Ts...>> :
    std::bool_constant<(std::same_as<T, Ts> || ...)> {};

/**
 * @brief Boolean helper for contains_type<T, List>::value.
 */
template <typename T, typename List>
inline constexpr bool contains_type_v = contains_type<T, List>::value;

} // namespace woof
