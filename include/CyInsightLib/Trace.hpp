// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#pragma once
#include "CyInsight.hpp"
#include <functional>
namespace cyi {
struct SiteInfo {
    std::uint64_t id = 0;
    std::string name, file, unit, category;
    std::uint32_t line = 0;
    NumericType numeric{};
};
struct TypeInfo {
    std::uint64_t id = 0;
    std::string stable_id, encoding, schema;
    std::uint32_t version = 0;
};
struct QueueInfo {
    std::uint64_t id = 0;
    std::string name;
    bool calibrated = false;
    std::uint64_t gpu_origin_ns = 0, cpu_origin_ns = 0;
};
struct TrackInfo {
    std::uint64_t id = 0; // file-local; referenced by TraceEvent::track
    std::string name;
};
struct TraceEvent {
    Kind kind{};
    std::uint16_t flags = 0;
    std::uint32_t thread = 0, depth = 0;
    std::uint64_t sequence = 0, site = 0, type = 0, queue = 0;
    std::uint64_t timestamp_ns = 0, end_ns = 0, frame = NoFrame, scope = 0, parent = 0;
    // The wire identity field is shared by disjoint event kinds: CPU scope ID
    // for durations, numeric observation order for counters and gauges.
    std::uint64_t MetricOrder() const noexcept {
        return kind == Kind::CounterAdd || kind == Kind::CounterSet || kind == Kind::Value ? scope : 0;
    }
    Level level{};
    Number value;
    std::string text;
    std::vector<std::uint8_t> payload;
    // Format 1.1 extended events. Scope: logical track and time suspended while
    // open. TrackRun: track and the suspension that preceded this run.
    std::uint64_t track = 0, suspended_ns = 0;
    ScopeErrorCode ErrorCode() const noexcept {
        return kind == Kind::ScopeError ? static_cast<ScopeErrorCode>(value.bits & 0xffffu) : ScopeErrorCode{};
    }
    std::uint64_t ErrorCount() const noexcept { return kind == Kind::ScopeError ? value.bits >> 16 : 0; }
};
struct TraceSummary {
    bool complete = false;
    std::uint64_t origin_ns = 0, events = 0, dropped = 0, oversized = 0, end_ns = 0;
    std::string warning;
    std::uint16_t version_minor = 0;
    std::uint64_t extended_events = 0, scope_errors = 0; // included in `events`
};
class TraceVisitor {
  public:
    virtual ~TraceVisitor() = default;
    virtual void Site(const SiteInfo &) {}
    virtual void Type(const TypeInfo &) {}
    virtual void Queue(const QueueInfo &) {}
    virtual void Track(const TrackInfo &) {}
    virtual void Event(const TraceEvent &) {}
};
// Streams records; unknown chunk kinds are skipped. Unknown application types
// are delivered intact. Recovery accepts only a missing/incomplete trailing chunk.
bool ReadTrace(const std::string &utf8_path, TraceVisitor &, TraceSummary &, std::string &error,
               bool recover = true, const std::function<bool()> &cancelled = {});
} // namespace cyi
