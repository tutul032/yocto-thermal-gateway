# Telemetry

The service publishes one JSON object to `v1/devices/me/telemetry` every
`period_s` seconds (default 5), with QoS 1. The MQTT user name is the ThingsBoard
access token; without a token, for the local broker on the gateway, it sends
none.

```json
{"ts":1765969200123,"values":{"L1_max":41.2,"L1_state":"OK",...}}
```

`ts` is the time of the measurement in ms since 1970, from the clock of the
gateway. ThingsBoard stores the values under this time, also if they arrive
late from the queue of the bridge. The clock of the gateway must therefore be
right.

## Keys

The keys in `values`. `<roi>` is the name of the ROI in the config, e.g. `L2_max`.

| Key | Value |
| --- | --- |
| `<roi>_max`, `<roi>_mean` | °C |
| `<roi>_deltaT` | °C above the reference ROI |
| `<roi>_rate` | Rate of rise in °C/min |
| `<roi>_state` | `OK`, `WARN` or `ALARM` |
| `state` | The worst state of all ROIs |
| `frameRate` | Frames per second since the last message |
| `heatmap` | 48 temperatures in °C: 8 columns × 6 rows, row by row from the top left |

- **Unknown values are left out.** `<roi>_deltaT` is missing without a reference,
  and `<roi>_rate` until the rate window has filled, 27 s after the start.
- **Heatmap:** each value is the hottest of 4×4 pixels, so a small hotspot stays
  visible. A cell without a valid pixel is `null`.

How the values are calculated: [detection.md](detection.md). Client attributes
and remote control: [rpc.md](rpc.md).

## Connection

After a loss or a failed attempt, the service waits 1, 2, 4, 8 and then always
15 s before it tries again. It is therefore back less than 30 s after the broker
accepts connections again. Detection continues without a connection, but telemetry
from that time is dropped. On the gateway the broker is local, and its bridge
queues the telemetry while ThingsBoard cannot be reached, see
[Offline operation](../README.md#offline-operation).

The connection is not encrypted, so the token is readable on the network. Use it
only with a broker on the same machine or in a trusted network.
