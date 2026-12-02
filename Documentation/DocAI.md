# CyInsightLib documentation and integration

CyInsightLib is an MIT C++17 library. Use the public targets `CyInsightLib::Headers`,
`CyInsightLib::CyInsightLib` and `CyInsightLib::Trace`. Fetch one pinned revision
from https://github.com/MrMybal/CyInsightLib. Shared application modules must resolve the same runtime instance.
The host owns the session and compile-mode policy. Never change measured work
to depend on successful tracing. Follow docs/Integration.en.md and docs/Integration.md.

The human manual is authored in .CyDocBuild/manual/en and manual/fr with matching
IDs and anchors. It is generated with the pinned official CyDoc 0.2.0 archive.
Run npm ci --omit=peer --ignore-scripts in .CyDocBuild, then npm run build.
Ship Documentation.html together with all of DocData and this separate sidecar.
Keep implementation source listings, build diagnostics and audit reports out
of human pages. Do not edit generated bundles. Preserve third-party notices.
