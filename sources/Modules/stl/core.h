#include <typeinfo>
#include <cmath>
#include <limits>
#include <ranges>
#include <algorithm>
#include <numeric>
#include <vector>
#include <array>
#include <bitset>


#include <string>
#include <array>
#include <vector>
#include <typeinfo>
#include <functional>

#include <map>
#include <flat_map>
#include <mdspan>
#include <unordered_map>
#include <set>
#include <unordered_set>
#include <sstream>
#include <utility>
#include <atomic>
#include <type_traits>
#include <queue>
#include <functional>
#include <stdexcept>
#include <charconv>   // std::from_chars (libc++ does not pull it in transitively)
#include <queue>
#include <optional>
#include <compare>
#include <span>
#include <stack>
#include <ranges>
#include <numeric>
#include <locale>
#include <codecvt>
#include <cmath>
#include <ranges>
#include <any>
#include <typeindex>
#include <chrono>
#include<variant>
#include<system_error>

#include <cstdint>
#include <cerrno>
#include <cstring>
#include <fstream>  // linking issues
#include <iostream>
#include <iomanip>
#include <sstream>


//#include <comdef.h>
#include <cassert>

// threading (formerly stl/threading.h — merged to keep a single header unit)
#include <condition_variable>
#include <future>
#include <mutex>
#include <shared_mutex>
#include <thread>

// filesystem (formerly stl/filesystem.h)
#include <filesystem>

// memory (formerly stl/memory.h)
#include <memory>

// libc++ (Android NDK) doesn't ship <stacktrace>; Core/Debug/Exceptions.ixx has a stub.
#if __has_include(<stacktrace>)
 #include <stacktrace>
#endif