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
