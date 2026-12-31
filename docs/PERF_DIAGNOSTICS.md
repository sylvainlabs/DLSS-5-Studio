# Performance diagnostics

Open Settings > About > Performance diagnostics, pick 3, 5 or 10 minutes, then play or capture as usual. Press Ctrl+Alt+M when you notice a stutter. You can stop early: the analyzer handles whatever was recorded. The report folder and its ZIP end up in the diagnostics folder inside your recordings folder.

The report holds input and present frame times, setting changes, system load, your marks and the log of that session. What the screen really shows and the end-to-end delay have to be measured separately. The package is saved on your PC and analyzed on your PC.

- `report.html` shows when it stuttered, the frame intervals and the causes the software can confirm.
- `SUMMARY.md` and `report.json` hold a readable summary and structured figures.
- `frames.csv` and `raw/` keep the per-frame data and the raw diagnostics.

`studio_frame_analyzer.exe`, shipped with the app, can analyze a diagnostics folder, a ZIP, an older per-frame CSV or a playback log again. These examples use files in the current folder.

```powershell
.\studio_frame_analyzer.exe analyze .\diagnostics.zip --out .\analysis
.\studio_frame_analyzer.exe compare .\baseline.zip .\candidate.zip --out .\comparison
```

To compare two versions, keep the same picture, capture format, frame generation level and display sync. Look at the start-up phase and the steady phase separately.

## Files in the package

| File | Content |
|---|---|
| `raw/trace.csv` | Per-frame records in the same format as the [private frame trace](PRIVATE_FRAME_TRACE.md) (`studio-frame-trace/1`), written to disk while recording, plus the user's `Mark` rows. The header also has `writer=studio-diagnostic-stream/2`, `started_utc_ms` (aligned with the log clock) and `finalized`. |
| `raw/telemetry.csv` | One row per second: CPU of the system and of DLSS 5 Studio, its memory, use of each GPU engine (Windows "GPU Engine" counters, split between DLSS 5 Studio and other processes, with the name of the busiest other process), dedicated GPU memory, NVIDIA clocks, power, temperature and throttle reasons (from the driver's own `nvml.dll`, empty when absent), the longest gap of the interface thread, and the engine's per-second statistics (submitted rate, 1% low, capture rate, P95 and so on). |
| `raw/snapshot.json` | The environment at the start: Windows version, CPU, memory, graphics cards and drivers, HAGS (actual state reported by the kernel driver), displays (resolution, refresh rate, connector, HDR), Game Mode and optimizations for windowed games, power plan and mode, battery use, known modules injected into DLSS 5 Studio, known overlay and recording programs running, number of other DLSS 5 Studio instances; the DLSS 5 Studio version, the settings in the interface and some playback preferences. |
| `raw/events.json` | Marks, settings changed while recording (name, before, after, time), how the recording ended, number of records kept and dropped. |
| `raw/studio-log.txt`, `raw/studio-log-head.txt` | The log written while recording, and the first part of this launch's log. |

## Method

- **Timeline**: every event uses one monotonic clock (100 ns); log lines are converted to it with `started_utc_ms`.
- **Steady part**: the 2 seconds after each playback start or rebuild are left out of the statistics, but still appear in the per-frame table and the charts.
- **Expected interval**: the median present interval, taken per settings version. If the multiplier or level changes mid-recording, each part uses its own expected value and the report adds a table per settings version.
- **Stutter**: a present interval more than 1.5 times the expected one and more than 4 ms longer. Neighbouring stutters within 1 second are merged into one event; long ones are cut every 2 seconds.
- **Cause**: the extra time of the frame is compared with normal for each stage (arrival, start of processing, GPU ready, present call). The stage with the most extra time is the cause if it explains over 30% of it. A nearby rebuild is reported as a rebuild; generated frames skipped before evaluation (budget refusal or lower multiplier) are reported as skipped or dropped. For a GPU cause, the GPU stage that strayed most at that moment is named. Waits of the engine loop (`controlAndSchedule`, `ReadyWait`, `DeadlineWait`) do not count as CPU cost.
- **1% low**: both the 99th percentile interval (as the interface and RTSS read it) and the mean of the slowest 1% of frames, computed every second over a 10-second window.
- **Display side**: only DXGI frame statistics (`display-latency` and `display-stats` in the log), which are approximate. The real refresh of the screen needs an external tool.
- **GPU timeline**: each second the recorder writes one `GpuClock` for the processing queue and one for the present queue (a GPU timestamp from `GetClockCalibration` and the recorder clock at the same moment). The analyzer uses them to place GPU timestamps on the timeline and gives the time from present call to ready for display (when the present scaling of that frame finishes on the GPU, real and generated frames apart), from start of processing to GPU start, and the GPU idle time between two processed frames (which needs no calibration). Old recordings without `GpuClock` only get the idle time.
- **Video window and priority**: from the log, how many seconds the video window had no region, a rectangle or a hole, plus GPU priority changes and overload guard triggers.

Automated recording (`--diagnostic-trace`) is quiet: no timer pill and no messages, so nothing covers the picture and changes the present path. In a manual recording the pill also stays off the picture in fullscreen when the controls are hidden.

## Rules

| ID | Finding | Main evidence |
|---|---|---|
| R1 | NVIDIA Smooth Motion is acting on DLSS 5 Studio | `NvPresent64.dll` is loaded in the process (the evidence gives Present calls per second and the DXGI count, about double when it is on) |
| R2 | RTSS or GamePP is injected | `RTSSHooks64.dll`, `GPP64.dll` or similar is loaded; raised to serious when the extra time is mostly in the present call |
| R3 | The driver may be forcing V-Sync off | At a fixed refresh rate, the median time from present to screen is under 1 ms |
| R4 | The display's variable refresh follows DLSS 5 Studio | Variable refresh is active for more than half of the seconds while the switch in DLSS 5 Studio is off |
| R5 | Stutters come at a fixed period (beat) | Steady spacing between stutter starts (spread under 25%), mostly from pacing, present or no known cause |
| R6 | The capture card delivers frames unevenly | Standard deviation of arrival intervals above 1 ms and P99 above 1.3 times the median |
| R7 | Capture card clock drift | Arrival minus timestamp changes by more than 300 ppm between the first and last tenth (only with continuous timestamps) |
| R8 | Duplicate detection is unstable | Between 5% and 42% of the input is dropped as duplicates |
| R9 | Frame generation exceeds the GPU budget | More than 5% of generated frames dropped or skipped before evaluation, or more than 5% of pairs refused, or generation GPU P95 close to the source interval; periodic retries are listed in the evidence |
| R10 | Another program uses a lot of GPU | P90 of the GPU use of other processes above 30% |
| R11 | The GPU clock is limited | On battery or power saving, or NVIDIA reports power or temperature throttling for a large share of the seconds |
| R12 | Not enough CPU, or the engine thread is held up | System CPU P90 above 90%, many engine stall records, or stutters mostly in the engine queue |
| R13 | Settings changed or playback seeked many times | More than one rebuild per minute, and at least 3 |
| R14 | The picture is composed by Windows (windowed mode) | Composition mode is composed for more than 80% of the seconds |
| R15 | Long compilation at start or first use of an effect | Creation or compilation took over 5 seconds at the start of the log |
| R16 | Graphics memory is tight | DLSS 5 Studio uses more than 90% of its memory budget |
| R17 | The 1% low reading jumps in steps | The 10-second P99 reading varies a lot while the mean of the slowest 1% changes less than half as much |
| R18 | Stutters mostly come from GPU processing | Within the generation budget, but more than half of the extra time is in the GPU stage |
| R19 | Long intervals come from the source's own timestamps (variable frame rate file) | The file's timestamps jump by at least 1.5 times the median at the long intervals; these stutters are not used by R5 |
| R20 | Interface elements stay over the picture, so Windows composes it | The log shows holes cut in the video window (regionType=3) for more than half of the time |
| G0/G1/G2 | Smooth overall / incomplete recording / main stage when no rule matches | |

The interface only shows the first three. Titles and advice follow the interface language; `id`, `evidence` and `params` in `report.json` are for troubleshooting.

## Privacy

- The user name in paths is replaced with `%USERNAME%`. No pictures, screenshots or recordings are included.
- Only switches, numbers and short texts are taken from the settings. Anything whose name contains account, host address, PIN, token or password is left out. Only a few playback and rendering preferences are kept, without playback history, download addresses or paths.
- For other processes, only the name of the one using the most GPU is recorded, and whether known overlay and recording programs are running.

## Automation

`--diagnostic-trace <folder> --diagnostic-seconds <30-1800>` starts a recording at launch, then analyzes and packs it the same way. It is meant for automated tests and version comparisons.
