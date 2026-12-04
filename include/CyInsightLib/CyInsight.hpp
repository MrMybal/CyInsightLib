// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#pragma once
#include "Macros.hpp"
#include <string>
#include <vector>

namespace cyi {
struct Config {
    std::string file;             // UTF-8; empty enables live-only collection
    std::size_t max_threads = 32; // total observed threads during this session
    std::size_t events_per_thread = 512;
    std::size_t payload_bytes_per_thread = 0; // 0 = automatic per-thread byte ring capacity
    std::size_t history_frames = 120;
    std::size_t live_event_capacity = 65536; // bounded reordering of numeric events
    bool background_thread = true;           // otherwise call Pump() explicitly
    bool live = true;
    std::uint32_t collect_interval_ms = 2;
};
struct ScopeStats {
    std::uint64_t site = 0, frame = NoFrame;
    std::uint32_t thread = 0;
    std::string name, file;
    std::uint32_t line = 0;
    std::uint64_t count = 0, last_ns = 0, total_ns = 0, min_ns = UINT64_MAX, max_ns = 0;
    // Logical track scopes: file-local track ID (0 = system thread, RetiredTracks =
    // merged scopes of destroyed tracks); `thread` is then the last ending thread.
    // Durations above are wall time; active time = total_ns - suspended_total_ns.
    std::uint64_t track = 0, suspended_last_ns = 0, suspended_total_ns = 0;
    std::string category;
};
inline constexpr std::uint64_t RetiredTracks = UINT64_MAX;
struct TrackStats {
    std::uint64_t track = 0; // file-local ID, the TraceEvent::track value
    std::string name;
    std::uint32_t thread = 0; // thread of the last completed run
    std::uint64_t runs = 0, run_total_ns = 0, suspended_total_ns = 0, last_run_end_ns = 0;
};
struct ScopeErrorInfo {
    ScopeErrorCode code{};
    std::uint64_t count = 0, site = 0, track = 0, timestamp_ns = 0;
    std::uint32_t thread = 0;
    std::string message;
};
struct FrameStats {
    std::uint64_t frame = NoFrame, begin_ns = 0, end_ns = 0;
    bool complete = false;
};
struct ValueStats {
    std::uint64_t site = 0, timestamp_ns = 0;
    std::string name, unit;
    Number value;
};
struct Snapshot {
    std::uint64_t origin_ns = 0, revision = 0, collected_at_ns = 0, events = 0, dropped = 0, oversized = 0,
                  history_misses = 0, pending_metrics = 0, live_dropped = 0;
    std::vector<ScopeStats> latest_scopes, frame_scopes;
    std::vector<FrameStats> frames;
    std::vector<ValueStats> values;
    std::vector<TrackStats> tracks; // live tracks; destroyed tracks are counted in retired_tracks
    std::vector<ScopeErrorInfo> recent_scope_errors; // most recent first, bounded
    std::uint64_t scope_errors = 0, retired_tracks = 0;
    // Process-wide dynamic site registry (MakeSite), independent of sessions.
    std::uint64_t dynamic_sites = 0, dynamic_site_bytes = 0, rejected_sites = 0;
    std::string error;
};
// One active session per linked runtime. Construction/destruction, Start/Stop and
// Pump are control operations; serialize them. Producers and Read may run concurrently
// with Start, Stop, and Pump (not with destruction). Never start, stop, or destroy a
// Session from DllMain or a DLL static destructor on Windows.
class CYINSIGHTLIB_API Session {
  public:
    Session();
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    bool Start(const Config &, std::string &error) noexcept;
    void Stop() noexcept;
    void Pump() noexcept;
    Snapshot Read() const;

  private:
    struct Impl;
    Impl *impl_ = nullptr;
};
} // namespace cyi
