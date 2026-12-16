# Hotspot detection

`Detector` (`service/src/detect/`) evaluates each thermal frame per region of
interest (ROI) and gives every ROI a state: OK, WARN or ALARM.

## Metrics

An ROI is a named rectangle of the image. It can name another ROI as its
reference.

| Metric | Calculation | Unit | Finds |
| --- | --- | --- | --- |
| Absolute | Hottest pixel of the ROI | °C | Equipment above its permitted temperature |
| Delta T | Hottest pixel minus the **mean** of the reference ROI | °C | One terminal hotter than its neighbour under the same load |
| Rate of rise | Slope of the hottest pixel over the rate window | °C/min | Fast heating, long before an absolute limit |

- **Delta T** uses the mean of the reference, so a single hot pixel there cannot
  hide a hotspot.
- **Rate of rise** is the slope of a line fitted to all samples in the window,
  which averages out pixel noise. It is unknown until the samples cover 90 % of
  the window.
- Broken pixels (not a number) are ignored. If an ROI has no valid pixel, its
  values are unknown and it keeps its state.

## States

Each metric has its own WARN and ALARM limit. The state of the ROI is the worst
of its three metrics, and the state per metric shows which one caused it.

- **Dwell time:** the value must be at or above the limit for this long without a
  break before the state rises.
- **Hysteresis:** the state falls only when the value is below *limit −
  hysteresis*, again for the dwell time.

The dwell time does not filter short events out of the **rate of rise**: they
stay in the rate window for its whole length. Use a rate limit only where nobody
walks through the ROI, or choose it high enough.

## Settings

| Setting | Scope | Default |
| --- | --- | --- |
| Limits for WARN and ALARM | ROI and metric | none |
| Hysteresis | ROI and metric | 2 °C or 2 °C/min |
| Dwell time | all ROIs | 5 s |
| Rate window | all ROIs | 30 s |

`configure()` changes everything at runtime. Invalid settings are rejected and
the old ones stay active. An ROI with the same name and rectangle keeps its
state, so changing a limit does not end an alarm by itself. A new reference
resets the delta T state.

## Example

These settings work for all [simulated scenarios](scenarios.md), and the tests
use them. They are chosen for the simulation, not for real equipment.

| ROI | Columns | Rows | Absolute WARN / ALARM | Delta T WARN / ALARM | Rate WARN / ALARM |
| --- | --- | --- | --- | --- | --- |
| L1 (reference L3) | 2–5 | 3–6 | 70 / 80 °C | 10 / 20 °C | – |
| L2 (reference L1) | 8–11 | 3–6 | 70 / 80 °C | 10 / 20 °C | – |
| L3 (reference L1) | 14–17 | 3–6 | 70 / 80 °C | 10 / 20 °C | – |
| Bearing | 22–27 | 3–8 | 70 / 85 °C | – | – |
| Pump | 4–11 | 14–20 | 60 / 70 °C | – | 8 / 15 °C/min |
| Floor | 14–17 | 15–18 | 29 / 32 °C, hysteresis 1 °C | – | – |

| Scenario | Result |
| --- | --- |
| `normal` | All OK |
| `cabinet_terminal_hotspot` | L2 ALARM on delta T after about 68 s, at 62 °C |
| `bearing_overheat` | Bearing WARN after about 10.5 min, ALARM after about 16.5 min |
| `pump_dry_run` | Pump ALARM on rate of rise after about 32 s, at 46 °C |
| `person_walkthrough` | All OK; without the dwell time, the floor ROI would alarm |
