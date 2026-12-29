# Ordinary controls on Metal

**QPainter used less CPU on all three forced-redraw tests.** The Metal path rendered all ordinary control shapes, text and paths in these scenes without reporting software fallback. It still needs CPU time to handle Qt paint events, build commands and present the window. A single changed slider is the biggest gap. QPainter can repaint a small dirty rectangle while the Metal control surface composites the window.

The Apple M3 Max test used a native 960×660 point window at 2× scale, Qt 6.12.0, a Release build and no Metal validation. Each backend completed 600 measured redraws per scene on 29 December 2026. Five paired trials alternated order. Each trial warmed up for 12 redraws and measured 120. A fully occluded attempt was discarded and rerun. The results below are medians of the five trial percentiles in milliseconds.

| Scene | UI p50 Qt | UI p50 Metal | UI p95 Qt | UI p95 Metal | GPU p50 Metal | Wall p50 Qt | Wall p50 Metal |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Form | 1.164 | 1.946 | 1.796 | 2.164 | 0.249 | 1.164 | 13.871 |
| Labels | 2.238 | 2.932 | 3.014 | 3.677 | 0.261 | 2.243 | 13.847 |
| Slider | 0.054 | 1.605 | 0.069 | 2.383 | 0.354 | 0.054 | 13.865 |

- **Form** repaints 12 rows containing an input, checkbox, slider, switch and button. This is a full redraw of 60 controls.
- **Labels** repaints 132 text labels arranged in 22 rows.
- **Slider** changes just one slider in the form, requests its repaint and waits for a draw.

The UI metric is CPU time on the GUI thread. GPU time is the latest completed control command duration and excludes Qt's presentation pass. On this display, Metal typically waited for a drawable at about 13.9 ms intervals. The Qt raster measurement can end once the backing store is painted. These timings do not measure end-to-end input latency or actual displayed frame rate.

No screenshot or readback runs in the timed loop. The benchmark checks Metal activity and both software fallback counters. Its animation and composer trials use separate specialized surfaces, described in the [effects benchmark](gpu-benchmarks.md).

```sh
.tmp/gpu/shadcn_gpu_benchmark --controls --frames 120 --trials 5 > controls.csv
```
