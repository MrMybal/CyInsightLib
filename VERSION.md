# CyInsightLib 0.1.0

Source distribution. The library version is 0.1.0; build the C++ targets from source.

## Contents

- C++17 instrumentation, extensible traces and live statistics.
- One runtime across the application and libraries; a headers-only target for disabled tracing.
- GitHub integration guide, two-module example and bilingual manual generated with CyDoc 0.2.0.

## Limitations

- macOS has not been built or run. Android executables have not been validated on a device.
- GPU queries and calibration belong to the caller; the example uses synthetic timestamps.
- One session per runtime/process; compatible module ABIs required. No hot-reload protocol.
- Reported problems are tracked in the GitHub issue list.

[Issues](https://github.com/MrMybal/CyInsightLib/issues) · [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
