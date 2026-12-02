// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#ifndef CYINSIGHTLIB_ENABLED
#define CYINSIGHTLIB_ENABLED 0
#endif
#if defined(_WIN32) && defined(CYINSIGHTLIB_SHARED)
#if defined(CYINSIGHTLIB_BUILDING)
#define CYINSIGHTLIB_API __declspec(dllexport)
#else
#define CYINSIGHTLIB_API __declspec(dllimport)
#endif
#elif defined(__GNUC__) && defined(CYINSIGHTLIB_SHARED)
#define CYINSIGHTLIB_API __attribute__((visibility("default")))
#else
#define CYINSIGHTLIB_API
#endif

namespace cyi {
static_assert(sizeof(double) == 8, "CyInsightLib requires 64-bit double values");
inline constexpr std::uint64_t NoFrame = UINT64_MAX;
inline constexpr std::size_t MaxEventBytes = 1024;
enum class Kind : std::uint16_t {
    Scope = 1,
    CounterAdd,
    CounterSet,
    Value,
    FrameBegin,
    FrameEnd,
    Marker,
    ThreadName,
    GpuZone,
    Log,
    Custom
};
enum class NumericType : std::uint8_t { Int64, UInt64, Double };
enum class Level : std::uint8_t { Trace, Debug, Info, Warning, Error };
enum EventFlags : std::uint16_t { TextTruncated = 1, UnalignedGpu = 2 };

struct Number {
    NumericType type = NumericType::Int64;
    std::uint64_t bits = 0;
    static Number Signed(std::int64_t v) noexcept {
        Number n;
        std::memcpy(&n.bits, &v, 8);
        return n;
    }
    static Number Unsigned(std::uint64_t v) noexcept { return {NumericType::UInt64, v}; }
    static Number Real(double v) noexcept {
        Number n{NumericType::Double, 0};
        std::memcpy(&n.bits, &v, 8);
        return n;
    }
    std::int64_t AsSigned() const noexcept {
        std::int64_t v;
        std::memcpy(&v, &bits, 8);
        return v;
    }
    std::uint64_t AsUnsigned() const noexcept { return bits; }
    double AsReal() const noexcept {
        double v;
        std::memcpy(&v, &bits, 8);
        return v;
    }
};
template <NumericType T, class V> Number MakeNumber(V v) noexcept {
    static_assert(std::is_arithmetic<V>::value, "A metric value must be arithmetic");
    if constexpr (T == NumericType::Double)
        return Number::Real(static_cast<double>(v));
    else if constexpr (T == NumericType::UInt64) {
        static_assert(std::is_integral<V>::value, "An integer metric requires an integer expression");
        return Number::Unsigned(static_cast<std::uint64_t>(v));
    } else {
        static_assert(std::is_integral<V>::value, "An integer metric requires an integer expression");
        return Number::Signed(static_cast<std::int64_t>(v));
    }
}
// Metadata and its strings must remain immutable and alive until Session::Stop.
struct Site {
    const char *name;
    const char *file;
    std::uint32_t line;
    const char *unit = "";
    NumericType numeric = NumericType::Int64;
};
template <NumericType T> struct Metric : Site {
    static constexpr NumericType Type = T;
};
struct EventType {
    const char *id; // e.g. "com.myapp.asset-error"
    std::uint32_t version;
    const char *encoding; // media type; application/json, application/octet-stream, ...
    const char *schema;   // opaque UTF-8 description, not executed or interpreted
};
struct GpuQueue {
    const char *name;
    bool calibrated = false;
    std::uint64_t gpu_origin_ns = 0;
    std::uint64_t cpu_origin_ns = 0; // NowNs() value corresponding to gpu_origin_ns
};
struct Bytes {
    const void *data = nullptr;
    std::size_t size = 0;
};

CYINSIGHTLIB_API std::uint64_t NowNs() noexcept;
class CYINSIGHTLIB_API Scope {
  public:
    explicit Scope(const Site *) noexcept;
    ~Scope() noexcept;
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

  private:
    const Site *site_;
    std::uint64_t generation_ = 0, start_ = 0, frame_ = NoFrame, identity_ = 0, parent_ = 0;
    std::uint32_t depth_ = 0;
};
CYINSIGHTLIB_API void MetricValue(const Site *, Kind, Number) noexcept;
CYINSIGHTLIB_API void FrameBegin(std::uint64_t) noexcept;
CYINSIGHTLIB_API void FrameEnd() noexcept;
CYINSIGHTLIB_API void ThreadName(const char *) noexcept;
CYINSIGHTLIB_API void Mark(const Site *) noexcept;
CYINSIGHTLIB_API void GpuZone(const Site *, const GpuQueue *, std::uint64_t frame, std::uint64_t begin,
                              std::uint64_t end) noexcept;
CYINSIGHTLIB_API void Log(const Site *, Level, const char *message, const EventType * = nullptr,
                          Bytes = {}) noexcept;
CYINSIGHTLIB_API void Custom(const Site *, const EventType *, Bytes) noexcept;

namespace detail {
template <Kind K, NumericType T, class V> inline void CounterMetric(const Metric<T> &metric, V value) noexcept {
    static_assert(T == NumericType::Int64,
                  "CYI_COUNTER_ADD/SET requires a counter defined with CYI_COUNTER_DEFINE (Int64)");
    MetricValue(&metric, K, MakeNumber<NumericType::Int64>(value));
}
template <NumericType T, class V> inline void ValueMetric(const Metric<T> &metric, V value) noexcept {
    MetricValue(&metric, Kind::Value, MakeNumber<T>(value));
}
} // namespace detail
} // namespace cyi

#define CYI_DETAIL_JOIN_INNER(a, b) a##b
#define CYI_DETAIL_JOIN(a, b) CYI_DETAIL_JOIN_INNER(a, b)
#if CYINSIGHTLIB_ENABLED
#define CYI_DETAIL_SCOPE(name, n)                                                                            \
    static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){name, __FILE__, __LINE__};             \
    ::cyi::Scope CYI_DETAIL_JOIN(cyi_detail_scope_, n) { &CYI_DETAIL_JOIN(cyi_detail_site_, n) }
#define CYI_SCOPE(name) CYI_DETAIL_SCOPE(name, __COUNTER__)
#define CYI_FUNCTION() CYI_SCOPE(__func__)
#define CYI_COUNTER_DEFINE(id, name, unit)                                                                   \
    inline constexpr ::cyi::Metric<::cyi::NumericType::Int64> id {                                           \
        { name, __FILE__, __LINE__, unit, ::cyi::NumericType::Int64 }                                        \
    }
#define CYI_VALUE_DEFINE(id, name, unit, type)                                                               \
    inline constexpr ::cyi::Metric<::cyi::NumericType::type> id {                                            \
        { name, __FILE__, __LINE__, unit, ::cyi::NumericType::type }                                         \
    }
#define CYI_COUNTER_ADD(id, value) ::cyi::detail::CounterMetric<::cyi::Kind::CounterAdd>((id), (value))
#define CYI_COUNTER_SET(id, value) ::cyi::detail::CounterMetric<::cyi::Kind::CounterSet>((id), (value))
#define CYI_VALUE_SET(id, value) ::cyi::detail::ValueMetric((id), (value))
#define CYI_FRAME_BEGIN(id) ::cyi::FrameBegin(id)
#define CYI_FRAME_END() ::cyi::FrameEnd()
#define CYI_THREAD_NAME(name) ::cyi::ThreadName(name)
#define CYI_DETAIL_MARK(name, n)                                                                             \
    do {                                                                                                     \
        static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){name, __FILE__, __LINE__};         \
        ::cyi::Mark(&CYI_DETAIL_JOIN(cyi_detail_site_, n));                                                  \
    } while (false)
#define CYI_DETAIL_GPU_ZONE(name, n, queue, frame, begin, end)                                               \
    do {                                                                                                     \
        static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){name, __FILE__, __LINE__};         \
        ::cyi::GpuZone(&CYI_DETAIL_JOIN(cyi_detail_site_, n), &(queue), (frame), (begin), (end));            \
    } while (false)
#define CYI_DETAIL_LOG(level, category, n, message)                                                          \
    do {                                                                                                     \
        static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){category, __FILE__, __LINE__};     \
        ::cyi::Log(&CYI_DETAIL_JOIN(cyi_detail_site_, n), ::cyi::Level::level, (message));                   \
    } while (false)
#define CYI_DETAIL_EVENT_DATA(name, n, type, ...)                                                            \
    do {                                                                                                     \
        static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){name, __FILE__, __LINE__};         \
        ::cyi::Custom(&CYI_DETAIL_JOIN(cyi_detail_site_, n), &(type), __VA_ARGS__);                          \
    } while (false)
#define CYI_DETAIL_LOG_DATA(level, category, n, message, type, ...)                                          \
    do {                                                                                                     \
        static constexpr ::cyi::Site CYI_DETAIL_JOIN(cyi_detail_site_, n){category, __FILE__, __LINE__};     \
        ::cyi::Log(&CYI_DETAIL_JOIN(cyi_detail_site_, n), ::cyi::Level::level, (message), &(type),           \
                   __VA_ARGS__);                                                                             \
    } while (false)
#define CYI_EVENT(name) CYI_DETAIL_MARK(name, __COUNTER__)
#define CYI_GPU_ZONE(name, queue, frame, begin, end)                                                         \
    CYI_DETAIL_GPU_ZONE(name, __COUNTER__, queue, frame, begin, end)
#define CYI_LOG(level, category, message) CYI_DETAIL_LOG(level, category, __COUNTER__, message)
#define CYI_TYPE_DEFINE(id, stable_id, version, encoding, schema)                                            \
    inline constexpr ::cyi::EventType id { stable_id, version, encoding, schema }
#define CYI_EVENT_DATA(name, type, ...) CYI_DETAIL_EVENT_DATA(name, __COUNTER__, type, __VA_ARGS__)
#define CYI_LOG_DATA(level, category, message, type, ...)                                                    \
    CYI_DETAIL_LOG_DATA(level, category, __COUNTER__, message, type, __VA_ARGS__)
#else
#define CYI_SCOPE(...) ((void)0)
#define CYI_FUNCTION(...) ((void)0)
#define CYI_COUNTER_DEFINE(...) static_assert(true, "")
#define CYI_VALUE_DEFINE(...) static_assert(true, "")
#define CYI_COUNTER_ADD(...) ((void)0)
#define CYI_COUNTER_SET(...) ((void)0)
#define CYI_VALUE_SET(...) ((void)0)
#define CYI_FRAME_BEGIN(...) ((void)0)
#define CYI_FRAME_END(...) ((void)0)
#define CYI_THREAD_NAME(...) ((void)0)
#define CYI_EVENT(...) ((void)0)
#define CYI_GPU_ZONE(...) ((void)0)
#define CYI_LOG(...) ((void)0)
#define CYI_TYPE_DEFINE(...) static_assert(true, "")
#define CYI_EVENT_DATA(...) ((void)0)
#define CYI_LOG_DATA(...) ((void)0)
#endif
