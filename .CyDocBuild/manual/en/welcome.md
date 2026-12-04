---
id: welcome
title: CyInsightLib
description: Instrument your C++ libraries and applications with one shared collector.
section: Guides
order: 0
revision: 2
---

CyInsightLib is an MIT C++17 instrumentation library. Add scopes, counters,
values, frame marks, thread names, caller-timed GPU zones and categorized logs.
One application session collects every linked module into a `.cytrace` file,
live statistics, or both.

Version **0.1.1** adds runtime sites, explicit scopes and logical tracks for
script functions, coroutines and fibers. Prepare sites with `cyi::MakeSite` and
tracks with `cyi::TrackCreate` outside the emission path: this setup can allocate
or lock. See the [version notes](https://github.com/MrMybal/CyInsightLib/blob/main/VERSION.md)
and [script VM example](https://github.com/MrMybal/CyInsightLib/blob/main/examples/ScriptVm.cpp).

## Start with your project {#start}

1. [Fetch CyInsightLib once from GitHub](doc:integration#github).
2. Link your application and libraries to the same policy target.
3. [Instrument work](doc:instrumentation) and let the application start a session.
4. [Read live times](doc:collector) or open the recording in [CyInsights](https://github.com/MrMybal/CyInsights).

The runtime uses only C++ and system thread/clock services. It does not import
Unreal sources, graphics SDKs or documentation tooling. The application chooses
when tracing starts; an instrumented library does not open files by itself.

## Read this manual {#reader}

Search or press Ctrl+K to find a task or API name. Expand the page tree and
use the page outline to navigate. English and French have matching pages.
The reader works directly from `Documentation.html` with its whole `DocData/`
directory; it needs no server, account or network at reading time. Theme,
bookmarks and notes are stored in the browser's local space.

[Repository](https://github.com/MrMybal/CyInsightLib) · [MIT license](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
