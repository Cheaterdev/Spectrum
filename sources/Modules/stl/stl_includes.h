#pragma once
// The whole standard library in one header unit: several units that each include parts of it do not merge.

// language support, utilities
#include <any>
#include <bitset>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <compare>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <variant>

// containers, ranges, algorithms
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <flat_map>
#include <list>
#include <map>
#include <mdspan>
#include <numeric>
#include <queue>
#include <ranges>
#include <set>
#include <span>
#include <stack>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// text, streams, files
#include <charconv>
#include <codecvt>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <string>

// threads
#include <atomic>
#include <condition_variable>
#include <future>
#include <mutex>
#include <shared_mutex>
#include <thread>

// libc++ (Android NDK) doesn't ship <stacktrace>; Core/Debug/Exceptions.ixx has a stub.
#if __has_include(<stacktrace>)
#include <stacktrace>
#endif
