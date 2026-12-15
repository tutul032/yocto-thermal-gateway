# Simulated scenarios

`replay_source` generates thermal frames (32×24 px, °C) without hardware. The
same scenario, frame rate and seed always give the same frames from the same
build.

## Scene

All equipment is visible in every scenario, and each scenario changes one thing.
One set of ROIs therefore works for all of them. Columns and rows count from 0 at
the top left.

| Object | Columns | Rows | Normal |
| --- | --- | --- | --- |
| Terminal L1 | 2–5 | 3–6 | 40 °C |
| Terminal L2 | 8–11 | 3–6 | 40 °C |
| Terminal L3 | 14–17 | 3–6 | 40 °C |
| Bearing | 22–27 | 3–8 | 45 °C |
| Pump | 4–11 | 14–20 | 35 °C |
| Background | rest | rest | 25 °C |

## Scenarios

Times count from the first frame. Ramps are linear, and the peak is then held.

| Name | What happens | Peak | Ramp | Rate |
| --- | --- | --- | --- | --- |
| `normal` | Nothing | 45 °C (bearing) | – | – |
| `cabinet_terminal_hotspot` | L2 heats up, L1 and L3 stay at 40 °C | 85 °C | 10–130 s | 22.5 °C/min |
| `bearing_overheat` | Bearing heats up slowly | 95 °C | 30–1230 s | 2.5 °C/min |
| `pump_dry_run` | Pump heats up fast | 80 °C | 10–100 s | 30 °C/min |
| `person_walkthrough` | A person crosses the lower half of the image | 34 °C (person) | – | – |

In `person_walkthrough` a warm blob enters on the left at 5 s, is in the middle at
10 s and has left on the right at 15 s. This repeats every 60 s. The blob never
hides warmer equipment. This scenario must not raise an alarm.

## Noise and drift

- Gaussian noise per pixel, σ = 0.2 °C.
- Ambient drift of the whole image: a sine of ±0.5 °C with a period of 10 min.

With both, temperatures stay within ±2 °C of the tables. The tests check this.

## Timing

The frame rate can be 2 to 8 Hz, as with the MLX90640. The source does not wait
between frames; it only sets their timestamps. Tests can therefore run through
10 minutes at once, and the service has to wait for each timestamp itself.
