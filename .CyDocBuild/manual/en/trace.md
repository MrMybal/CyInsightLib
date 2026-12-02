---
id: trace
title: Open and read traces
description: Consume an extensible trace or inspect it in CyInsights.
section: Guides
order: 6
revision: 1
parent: welcome
---

## Use the recording {#read}

Set `Config.file` to a UTF-8 `.cytrace` path when starting the application session.
Open the completed file in [CyInsights](https://github.com/MrMybal/CyInsights),
which imports CPU/GPU scopes, frames and counters and displays a trace journal
with event categories, levels, custom type/version/encoding and payload bytes.
Unknown types preserve their data. No log payload is executed as code.

The [format specification](https://github.com/MrMybal/CyInsightLib/blob/main/FORMAT.md) documents the extensible
binary chunks, dictionaries and payloads. Versioned application types and
unknown chunks let readers retain/skip data they do not interpret. Preserve
completeness, loss and error information when displaying results.

For your own reader, link `CyInsightLib::Trace` and implement a `cyi::TraceVisitor`.
`cyi::ReadTrace` streams definitions and events; it does not require the emission
runtime or force the whole recording into memory. See the [public reader API](https://github.com/MrMybal/CyInsightLib/blob/main/include/CyInsightLib/Trace.hpp)
and [working example](https://github.com/MrMybal/CyInsightLib/blob/main/examples/Example.cpp).
