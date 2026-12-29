# 3cpp Metal rendering in shadcn-cpp

On 29 December 2026, Metal reduced median process CPU time per live draw by **46–91%** across nine cases on an Apple M3 Max. The test recorded **12,960 draws** in the native Qt benchmark. These numbers compare the new 3cpp integration with the same widgets using QPainter. They do not measure Three.js or browser performance.

## What to enable

- **Animated backgrounds** benefited most. At 1280×720 points, both Ripple and Beams saved 88% of median process CPU time while maintaining approximately 31 draws per second. Both paths use the existing 33 ms animation clock.
- **Glass** used 2.72 ms of process CPU time per live draw, down from 30.96 ms. The shader uses a second pass for a 32-sample blur and refraction. The software fallback draws a tinted approximation, so the effects have different workloads.
- **Canvas** went from 8.30 to 2.76 ms of process CPU time and from 58.4 to 52.0 draws per second. **Agent Composer** went from 13.79 to 7.18 ms and from 65.1 to 60.4 draws per second. Both use less CPU even after accounting for cadence. Text, hit testing, selected or dashed edges, and cards that require foreground ordering still run through Qt. Measure drag and zoom responsiveness in the intended window configuration.
- **Persona** saved 46% on the small live animation and 65% on the larger one. The 160×160 forced redraw used 6% more process CPU time on Metal, an increase of 0.11 ms. For small static controls, the cost of setting up and compositing a separate surface can outweigh the drawing work. Applications can disable Persona acceleration with `gpu::install({.personas = false})`.

Use the live results to estimate CPU load during animation. Forced redraws expose the cost of invalidating the whole widget. On this desktop the forced Metal path took about 13.9 ms of wall time per redraw even when GPU execution took under 1 ms. The wait includes Qt and display scheduling. A software paint can finish before the compositor presents it. Neither counter measures the number of distinct frames reaching the display.

## Live animation and composer zoom

The benchmark recorded 6,480 draws across 54 trials. Pairs show QPainter first and Metal second, except for the last column, which shows two Metal percentiles. Times are in milliseconds.

| Scene in points | GUI CPU p50 | Process CPU p50 | CPU saved at p50 | Process CPU p95 | Wall p50 | Wall p95 | Metal GPU p50 / p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ripple 720×240 | 5.97 / 1.28 | 8.79 / 2.40 | 73% | 11.11 / 2.93 | 32.02 / 32.12 | 36.37 / 35.55 | 0.15 / 0.62 |
| Beams 720×240 | 2.98 / 1.20 | 12.76 / 2.18 | 83% | 14.73 / 2.78 | 32.29 / 31.97 | 35.60 / 35.30 | 0.35 / 0.78 |
| Ripple 1280×720 | 12.98 / 1.33 | 19.16 / 2.30 | 88% | 20.20 / 3.20 | 32.06 / 32.09 | 34.94 / 35.05 | 0.61 / 1.11 |
| Beams 1280×720 | 3.49 / 1.53 | 20.70 / 2.55 | 88% | 22.35 / 3.28 | 32.18 / 32.16 | 35.22 / 35.70 | 1.60 / 2.18 |
| Persona 160×160 | 2.63 / 1.54 | 4.60 / 2.50 | 46% | 6.65 / 3.56 | 14.53 / 14.46 | 28.84 / 28.43 | 0.06 / 0.35 |
| Persona 420×420 | 3.57 / 1.61 | 7.65 / 2.68 | 65% | 11.36 / 3.52 | 22.26 / 14.55 | 30.49 / 29.12 | 0.14 / 0.36 |
| Glass 720×240 | 19.03 / 1.70 | 30.96 / 2.72 | 91% | 33.93 / 3.47 | 32.03 / 32.25 | 35.23 / 35.69 | 0.59 / 0.92 |
| Canvas 980×600 | 6.99 / 1.77 | 8.30 / 2.76 | 67% | 9.40 / 3.72 | 14.89 / 15.53 | 27.94 / 28.82 | 0.53 / 1.01 |
| Composer 1100×760 | 7.38 / 6.03 | 13.79 / 7.18 | 48% | 16.00 / 7.97 | 13.56 / 15.94 | 27.96 / 28.18 | 0.67 / 1.19 |

### Work per second

The last two columns show total process CPU time per second. This accounts for differences in animation cadence. A value of 100% equals one logical CPU core. WindowServer runs in a separate process and is excluded.

| Scene in points | QPainter draws/s | Metal draws/s | QPainter CPU | Metal CPU |
| --- | ---: | ---: | ---: | ---: |
| Ripple 720×240 | 31.2 | 31.3 | 27.2% | 7.2% |
| Beams 720×240 | 31.2 | 31.3 | 37.2% | 7.0% |
| Ripple 1280×720 | 31.3 | 31.2 | 60.1% | 7.2% |
| Beams 1280×720 | 31.3 | 31.2 | 65.0% | 8.1% |
| Persona 160×160 | 56.5 | 56.5 | 25.8% | 14.2% |
| Persona 420×420 | 51.7 | 56.5 | 41.6% | 14.3% |
| Glass 720×240 | 31.3 | 31.2 | 95.7% | 8.4% |
| Canvas 980×600 | 58.4 | 52.0 | 50.0% | 14.4% |
| Composer 1100×760 | 65.1 | 60.4 | 92.3% | 43.8% |

## Forced full-widget redraws

The benchmark recorded 6,480 draws across 54 trials. Pairs show QPainter first and Metal second, except for the last column, which shows two Metal percentiles. Times are in milliseconds.

| Scene in points | GUI CPU p50 | Process CPU p50 | CPU saved at p50 | Process CPU p95 | Wall p50 | Wall p95 | Metal GPU p50 / p95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ripple 720×240 | 2.44 / 1.71 | 3.66 / 2.76 | 24% | 4.09 / 4.12 | 2.76 / 13.86 | 3.14 / 14.25 | 0.19 / 0.90 |
| Beams 720×240 | 0.98 / 1.90 | 4.61 / 3.21 | 30% | 5.35 / 4.20 | 2.06 / 13.86 | 2.42 / 14.36 | 0.36 / 1.06 |
| Ripple 1280×720 | 12.21 / 3.95 | 18.45 / 5.24 | 72% | 19.33 / 6.63 | 13.96 / 13.88 | 14.77 / 14.22 | 0.68 / 1.55 |
| Beams 1280×720 | 3.31 / 3.30 | 20.85 / 4.57 | 78% | 22.32 / 6.64 | 8.31 / 13.87 | 9.26 / 14.19 | 1.87 / 2.46 |
| Persona 160×160 | 0.75 / 1.01 | 1.81 / 1.92 | -6% | 2.30 / 2.66 | 1.01 / 13.85 | 1.32 / 14.28 | 0.07 / 0.75 |
| Persona 420×420 | 2.07 / 1.88 | 5.71 / 2.95 | 48% | 6.47 / 4.33 | 2.99 / 13.86 | 3.37 / 14.21 | 0.15 / 0.83 |
| Glass 720×240 | 17.17 / 1.94 | 28.74 / 3.11 | 89% | 29.69 / 4.25 | 20.05 / 13.86 | 20.54 / 14.28 | 0.66 / 1.75 |
| Canvas 980×600 | 6.69 / 4.09 | 8.05 / 4.79 | 41% | 8.89 / 7.58 | 7.08 / 13.87 | 7.77 / 14.15 | 0.58 / 1.30 |
| Composer 1100×760 | 6.55 / 5.04 | 12.99 / 6.20 | 52% | 14.55 / 6.87 | 8.20 / 13.87 | 9.30 / 14.09 | 0.69 / 1.48 |

## Measurement conditions

- Apple M3 Max on AC power, macOS 27.4 arm64, Qt 6.12.0, Apple Clang 21, Release build with Ninja, Metal validation off. An ordinary shared desktop was in use. The SDK compiler was paused during timing. Results can vary with display refresh, power settings and background load.
- One visible Qt widget at a time, using the Blue preset and a device pixel ratio of 2. Dimensions are logical points. A 1280×720 widget uses 2560×1440 physical pixels. Both backends run in the same executable.
- Each scene and mode gets three paired trials. QPainter starts the first and third pair. Metal starts the second. Each trial waits for exposure, settles for 75 ms, warms up for 12 draws and measures 120 intervals. The harness rejects obscured windows. No trials were discarded in this run.
- Live mode exercises the existing effect timelines, a speaking Persona, a Canvas with nine nodes and twelve animated gradient links, and a composer driven by a 16 ms zoom timer. The native Canvas and Persona can request their next frame after submission with a timer as backup. The CPU path uses a 16 ms timer. Animation advances using elapsed time. Canvas holds its 574 instances while the clock advances.
- Forced mode selects reduced motion and invokes `QWidget::repaint()` on the owner for each interval. The benchmark waits for a paint event with QPainter or a recorded frame with Metal. There were no grabs, screenshots or GPU readbacks in the measurement loop.
- Each table cell is the median of three trial statistics. Percentiles are nearest-rank within a trial. CPU savings use the unrounded process p50 values. GUI CPU measures the calling thread. Process CPU sums time across application threads. Wall time includes event delivery, timer waits and presentation pacing. Metal GPU time comes from the most recently completed command buffer's start and end timestamps and can include other Qt work. CPU and GPU work can overlap.
- Draws per second use the total draw count divided by elapsed time. CPU load is total process CPU time divided by elapsed time, expressed as a percentage of one core. It is calculated per trial before taking the median. Three trials describe this run and give no statistical guarantee on other machines.

## Reproduce

Build the GPU-enabled Release configuration from the [integration guide](gpu.md) and run the benchmark on an exposed macOS desktop.

```sh
unset QT_QPA_PLATFORM MTL_DEBUG_LAYER
.tmp/gpu/shadcn_gpu_benchmark --trials 3 --frames 120 > redraw.csv
.tmp/gpu/shadcn_gpu_benchmark --live --trials 3 --frames 120 > live.csv
```

Use `--scene canvas` to focus on a single case. The CSV includes trial index, requested and completed draws, pixel ratio, instance count, CPU, GPU, elapsed time and cadence. The benchmark source is in `tests/gpu_benchmark.cpp`.
