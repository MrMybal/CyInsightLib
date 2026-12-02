// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#pragma once
#include "CyInsight.hpp"
#include <functional>
namespace cyi {
struct SiteInfo {
    std::uint64_t id = 0;
    std::string name, file, unit;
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
};
struct TraceSummary {
    bool complete = false;
    std::uint64_t origin_ns = 0, events = 0, dropped = 0, oversized = 0, end_ns = 0;
    std::string warning;
};
class TraceVisitor {
  public:
    virtual ~TraceVisitor() = default;
    virtual void Site(const SiteInfo &) {}
    virtual void Type(const TypeInfo &) {}
    virtual void Queue(const QueueInfo &) {}
    virtual void Event(const TraceEvent &) {}
};
// Streams records; unknown chunk kinds are skipped. Unknown application types
// are delivered intact. Recovery accepts only a missing/incomplete trailing chunk.
bool ReadTrace(const std::string &utf8_path, TraceVisitor &, TraceSummary &, std::string &error,
               bool recover = true, const std::function<bool()> &cancelled = {});
} // namespace cyi
