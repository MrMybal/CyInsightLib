// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#pragma once
#include <CyInsightLib/Trace.hpp>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

#if defined(__cpp_exceptions) || defined(_CPPUNWIND) || defined(__EXCEPTIONS)
#define CYI_HAS_EXCEPTIONS 1
#else
#define CYI_HAS_EXCEPTIONS 0
#endif

namespace cyi::detail {
inline constexpr char Magic[8] = {'C', 'Y', 'I', 'T', 'R', '0', '0', '1'};
inline constexpr std::uint32_t MaxChunk = 16 * 1024 * 1024;
inline constexpr std::uint16_t VersionMajor = 1, VersionMinor = 1;
enum class Chunk : std::uint16_t {
    Site = 1,
    Type = 2,
    Queue = 3,
    Event = 4,
    End = 5,
    SiteAttributes = 6, // 1.1: u64 site, string category
    Track = 7,          // 1.1: u64 id, string name
    ExtendedEvent = 8,  // 1.1: event fields, u64 track, u64 suspended_ns
    ExtensionTotals = 9 // 1.1: u64 extended events, u64 scope errors; precedes End
};
// In-memory only kinds, never written as events.
inline constexpr Kind TrackDefineKind = static_cast<Kind>(0xff01);
inline constexpr Kind TrackDestroyedKind = static_cast<Kind>(0xff02);
// Category of a site returned by MakeSite; "" for static sites (runtime only).
const char *DynamicSiteCategory(const Site *) noexcept;
using Buffer = std::vector<std::uint8_t>;

inline std::uint64_t RelativeNs(std::uint64_t t, std::uint64_t origin) noexcept {
    return t >= origin ? t - origin : 0;
}
inline std::filesystem::path Utf8Path(const std::string &utf8) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t *>(utf8.data()), utf8.size()));
#else
    return std::filesystem::u8path(utf8);
#endif
}
inline void U8(Buffer &b, std::uint8_t n) { b.push_back(n); }
inline void U16(Buffer &b, std::uint16_t n) {
    for (unsigned i = 0; i < 2; ++i)
        b.push_back(static_cast<std::uint8_t>(n >> (i * 8)));
}
inline void U32(Buffer &b, std::uint32_t n) {
    for (unsigned i = 0; i < 4; ++i)
        b.push_back(static_cast<std::uint8_t>(n >> (i * 8)));
}
inline void U64(Buffer &b, std::uint64_t n) {
    for (unsigned i = 0; i < 8; ++i)
        b.push_back(static_cast<std::uint8_t>(n >> (i * 8)));
}
inline bool String(Buffer &b, const std::string &s, std::string &error) {
    if (s.size() > MaxChunk) {
        error = "Trace metadata too large";
        return false;
    }
    U32(b, static_cast<std::uint32_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
    return true;
}
inline constexpr std::array<std::uint32_t, 256> MakeCrcTable() noexcept {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int j = 0; j < 8; ++j)
            c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        table[i] = c;
    }
    return table;
}
inline constexpr auto CrcTable = MakeCrcTable();
inline std::uint32_t Crc(const std::uint8_t *p, std::size_t n) noexcept {
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < n; ++i)
        crc = (crc >> 8) ^ CrcTable[(crc ^ p[i]) & 0xffu];
    return ~crc;
}
class Cursor {
  public:
    Cursor(const std::uint8_t *data, std::size_t size) noexcept : data_(data), size_(size) {}
    explicit Cursor(const Buffer &b) noexcept : data_(b.data()), size_(b.size()) {}
    bool Ok() const noexcept { return error_ == nullptr; }
    const char *Error() const noexcept { return error_ ? error_ : ""; }
    std::uint64_t Get(unsigned n) noexcept {
        if (!Require(n))
            return 0;
        std::uint64_t v = 0;
        for (unsigned i = 0; i < n; ++i)
            v |= std::uint64_t(data_[at_++]) << (8 * i);
        return v;
    }
    std::string Text() {
        const auto n = static_cast<std::size_t>(Get(4));
        if (!Require(n))
            return {};
        std::string s(reinterpret_cast<const char *>(data_ + at_), n);
        at_ += n;
        return s;
    }
    Buffer Bytes(std::size_t n) {
        if (!Require(n))
            return {};
        Buffer b(data_ + at_, data_ + at_ + n);
        at_ += n;
        return b;
    }
    bool End() noexcept {
        if (!Ok())
            return false;
        if (at_ != size_) {
            error_ = "Unexpected bytes in trace record";
            return false;
        }
        return true;
    }

  private:
    bool Require(std::size_t n) noexcept {
        if (!Ok())
            return false;
        if (n > size_ - at_) {
            error_ = "Truncated trace record";
            return false;
        }
        return true;
    }
    const std::uint8_t *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t at_ = 0;
    const char *error_ = nullptr;
};
struct Header {
    const Site *site = nullptr;
    const EventType *type = nullptr;
    const GpuQueue *queue = nullptr;
    std::uint64_t sequence = 0, timestamp = 0, end = 0, frame = NoFrame, scope = 0, parent = 0,
                  payload_offset = 0;
    std::uint64_t track = 0; // logical track serial; suspension travels in `value`
    std::uint32_t depth = 0;
    Kind kind{};
    std::uint16_t flags = 0;
    Level level{};
    Number value;
    std::uint16_t text_size = 0, payload_size = 0;
};
class Writer {
  public:
    bool Open(const std::string &, std::uint64_t origin, std::string &error);
    bool Convert(const Header &, const std::uint8_t *, std::uint32_t thread, TraceEvent &out,
                 std::string &error);
    bool Event(const TraceEvent &, std::string &error);
    void Finish(std::uint64_t dropped, std::uint64_t oversized, std::uint64_t end);
    void Flush();
    const std::string &Error() const noexcept { return error_; }
    const std::map<std::uint64_t, SiteInfo> &Sites() const noexcept { return sites_; }
    // Logical tracks are keyed by their process-wide serial in memory.
    bool DefineTrack(std::uint64_t serial, const std::string &name, std::string &error);
    std::uint64_t TrackId(std::uint64_t serial) const noexcept;
    const TrackInfo *FindTrack(std::uint64_t id) const noexcept;
    void ForgetTrack(std::uint64_t id);

  private:
    bool Write(Chunk, const Buffer &, std::string &error);
    bool SiteId(const Site *, std::uint64_t &out_id, std::string &error);
    bool TypeId(const EventType *, std::uint64_t &out_id, std::string &error);
    bool QueueId(const GpuQueue *, std::uint64_t &out_id, std::string &error);
    using SiteKey = std::tuple<std::string, std::string, std::uint32_t, std::string, std::uint8_t, std::string>;
    std::ofstream out_;
    bool enabled_ = false;
    bool dirty_ = false;
    std::string error_;
    std::uint64_t origin_ = 0;
    Buffer chunk_buf_, record_buf_, meta_buf_;
    std::unordered_map<const Site *, std::uint64_t> site_ids_;
    std::map<SiteKey, std::uint64_t> site_keys_;
    std::unordered_map<const EventType *, std::uint64_t> type_ids_;
    std::unordered_map<const GpuQueue *, std::uint64_t> queue_ids_;
    std::map<std::uint64_t, SiteInfo> sites_;
    std::map<std::pair<std::string, std::uint32_t>, TypeInfo> types_;
    std::unordered_map<std::uint64_t, std::uint64_t> track_ids_; // serial -> file ID
    std::unordered_map<std::uint64_t, std::pair<std::uint64_t, TrackInfo>> tracks_; // ID -> serial, info
    std::uint64_t next_track_ = 0, basic_events_ = 0, extended_events_ = 0, scope_errors_ = 0;
};
} // namespace cyi::detail
