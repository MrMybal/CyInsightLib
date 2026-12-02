---
id: collector
title: Collection and live data
description: Configure bounded buffers and read the latest collected timings.
section: Guides
order: 5
revision: 1
parent: welcome
---

## Control collection {#control}

`Start` preallocates producer rings. A thread's first emission claims a slot
using atomics without allocation or a software lock. Each ring has one producer
and the collector is its only consumer. Metadata, file writes and statistics
are handled on the collector side. Emission is `noexcept` and calls no user code.
The implementation uses QPC on Windows and `clock_gettime(CLOCK_MONOTONIC)` on
POSIX systems, preserving `errno`, Windows last-error state and integer time
conversion. Pointer and 64-bit atomics must be hardware lock-free. Signal
handlers and asynchronous reentrancy on the same thread are not supported.

| Field | Default | Meaning |
|---|---|---|
| `max_threads` | `32` | Total threads observed during the session. |
| `events_per_thread` | `512` | Event slots per producer ring. |
| `payload_bytes_per_thread` | `0` | Per-thread byte-ring size; zero selects automatic sizing. |
| `history_frames` | `120` | Bounded live frame history. |
| `live_event_capacity` | `65536` | Collector-side numeric reordering capacity. |
| `background_thread` | `true` | Run the collector in its own thread. |
| `collect_interval_ms` | `2` | Collection interval; effective minimum 1 ms. |
| `live` | `true` | Compute and publish live statistics. |
| `file` | `empty` | UTF-8 trace path; empty selects live-only collection. |

The default emission storage is approximately 3 MiB, depending on ABI, plus
collector/live bookkeeping. The payload byte rings are sized automatically
unless explicitly configured. Thread slots are not recycled until Stop; plan
for the total number of threads observed, not just concurrent threads.

Ring/byte-ring exhaustion and thread-slot exhaustion declare loss instead of
blocking the producer. Poll snapshot diagnostics and increase capacities when
needed. `dropped`, `oversized`, `history_misses`, `pending_metrics` and
`live_dropped` report distinct conditions; do not treat them as equivalent.

`Session::Read()` returns the latest collected snapshot. `latest_scopes` contains
scope/thread statistics, `frame_scopes` includes bounded frame results, `frames`
records completeness, and `values` contains tracked numeric samples. Collection
has latency: these are collected observations, not an immediate producer query.
The returned copy can allocate and is outside the emission guarantee.

By default a background thread pumps the rings. With `background_thread=false`,
serialize explicit `Pump()` calls on the control side. Start, Stop, Pump and
destruction are control operations; serialize them. Producers and Read can run
concurrently with Start/Stop/Pump, but not with session destruction. The runtime
supports one active session; each independent process has its own instance.

`Stop()` drains completed events and finalizes the file. Check snapshot errors
and file completeness: storage failures cannot turn missing events into valid
measurements. Keep sites and module strings alive until draining has finished.

Read uses a reader/collector-side lock, never taken by producers, and returns a
coherent copy. `revision`, `origin_ns` and `collected_at_ns` describe freshness;
recording and snapshot timestamps are relative to `origin_ns`, which uses the
absolute NowNs clock domain. Numeric samples may be briefly deferred to avoid
applying an old reset after a newer addition. Atomic per-producer watermarks
establish progress without waiting on emission; Stop completes ordering of
retained samples. Scope totals are inclusive, so they are not frame CPU
utilization. Loss means statistics can be partial. A storage failure is reported
in snapshot.error while live calculation continues. Instrumentation adds time
and can affect scheduling. Stop waits for in-flight emissions and drains rings,
but does not wait for open scopes; producers may still call macros afterwards
and those calls are ignored. A stopped session can be started again.
