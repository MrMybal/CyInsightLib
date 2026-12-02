---
id: instrumentation
title: Scopes and metrics
description: Time functions and track counters and numeric values.
section: Guides
order: 2
revision: 1
parent: welcome
---

## Place the macros {#macros}

Include `<CyInsightLib/Macros.hpp>` for instrumentation alone; it avoids the
string/vector session headers. `<CyInsightLib/CyInsight.hpp>` adds session control.

```cpp
#include <CyInsightLib/Macros.hpp>
CYI_COUNTER_DEFINE(Jobs, "Jobs completed", "items");
CYI_VALUE_DEFINE(Memory, "Memory used", "bytes", UInt64);
void Update() {
    CYI_FUNCTION();
    { CYI_SCOPE("Physics"); /* application work */ }
    CYI_COUNTER_ADD(Jobs, 1);
    CYI_VALUE_SET(Memory, std::uint64_t(1048576));
    CYI_EVENT("Simulation ready");
    CYI_LOG(Info, "Simulation", "Update completed");
}

```

Declare named metrics at namespace scope; they can be shared through a header.
Place `CYI_FUNCTION()` first in a function and `CYI_SCOPE("name")` inside a braced
block. RAII closes a scope on normal exit, early return and exception unwinding.
Durations are inclusive elapsed times, not active CPU time. Scopes must end on
the same thread and remain lexically nested. Suspended coroutines and migrating
tasks need a separate integration.

Scope/category/metric names are constant. Log messages and thread names can be
dynamic and are copied during emission. Arguments are evaluated once when used;
they must be free of side effects because disabled macros do not evaluate them.

`CYI_COUNTER_ADD` adds a signed 64-bit delta; `CYI_COUNTER_SET` sets an absolute
value. Arithmetic wraps modulo 2^64 without signed-overflow undefined behavior.
`CYI_VALUE_DEFINE` supports `Int64`, `UInt64` and `Double`; integer metrics need
integer expressions. `CYI_VALUE_SET` records a sample. Integer precision is retained.
Numeric observations are ordered by timestamp and a global tie-break sequence,
both in the recording and live collection. Synchronize producers yourself when
your application requires a particular ordering between concurrent operations.

`CYI_EVENT` records a point event. Use `CYI_THREAD_NAME` on the thread being named.
Only the application manages [frames](doc:gpu#frames) and the [session](doc:integration#session).
