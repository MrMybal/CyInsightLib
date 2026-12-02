---
id: gpu
title: Frames and GPU zones
description: Assign scopes to frames and provide calibrated GPU timestamps.
section: Guides
order: 4
revision: 1
parent: welcome
---

## Frames and calibration {#frames}

One thread owns frame marks. Frame IDs must be unique and increasing within a
session; `UINT64_MAX` means no frame. `CYI_FRAME_BEGIN(id)` implicitly closes
the previous frame, while `CYI_FRAME_END()` closes the last frame explicitly.
A scope belongs to the frame active at its entry, retaining its whole duration
even if it finishes later. Frames in the bounded history may be revised as late
scopes arrive. Older results stay in the trace and increment `history_misses`
for live statistics. Open frames remain marked incomplete. Stopping capture
mid-scope does not invent an end timestamp.

```cpp
const cyi::GpuQueue graphics{"Graphics", true, gpu_epoch_ns, cpu_epoch_ns};
CYI_GPU_ZONE("Lighting", graphics, original_frame_id, gpu_begin_ns, gpu_end_ns);
```

The caller converts GPU timestamps to nanoseconds and supplies a calibration:
`cpu_epoch_ns` is a `cyi::NowNs()` value corresponding to `gpu_epoch_ns`. Query
APIs, frequency conversion and calibration accuracy belong to the caller.
Do not mutate a queue calibration in place; create a new description if needed.

Without calibration, `cyi::GpuQueue graphics{"Graphics"};` retains raw GPU times
and durations with `UnalignedGpu`. CyInsights shows these in the journal and
does not invent CPU alignment. Delayed results retain the supplied frame ID.
The example's GPU timestamps are synthetic, not a hardware measurement.
