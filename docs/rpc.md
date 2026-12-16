# Remote control (RPC)

ThingsBoard can change the service while it runs. The service subscribes to
`v1/devices/me/rpc/request/+` and replies on `v1/devices/me/rpc/response/<id>`
with `{"ok":true,...}` or `{"ok":false,"error":"..."}`. A request with an error
changes nothing.

## Methods

| Method | Parameters | Effect |
| --- | --- | --- |
| `setRoi` | `roi`, and any of `col`, `row`, `width`, `height`, `reference` | Moves or resizes an ROI. An empty `reference` removes the reference. |
| `setThresholds` | `roi`, and any of `absolute_`, `delta_`, `rate_` + `warn`, `alarm`, `hysteresis` | Changes limits. `null` removes a WARN or ALARM limit. |
| `setScenario` | `scenario` | Starts a [simulated scenario](scenarios.md) from the beginning. Error with a real sensor. |
| `setLed` | `color`: `green`, `yellow`, `red`, `off` or `auto` | Overrides the tower light. `auto` ends the override. |
| `getStatus` | none | Returns `state`, `led`, `led_mode`, `scenario` and `roi_states`. |

- Parameters that are not given stay as they are.
- `roi` must be an ROI from the config file. ROIs cannot be added or removed.
- A moved or resized ROI starts with the state OK. New limits keep the state, see
  [detection.md](detection.md).
- **Changes are lost when the service stops.** It then starts with the config file
  again.

## Tower light

The tower light is virtual: it exists in the log and in the attributes. It shows
the overall state: green for OK, yellow for WARN and red for ALARM. An override
with `setLed` changes only the light, not the detection, and **also hides an
alarm** on the light until `auto` is set.

## Client attributes

Sent to `v1/devices/me/attributes` after each connect, after each successful
change and when the tower light changes:

| Key | Value |
| --- | --- |
| `led` | Colour shown |
| `led_mode` | `auto` or the override colour |
| `scenario` | Running scenario |
| `rois` | `{"L1":{"col":2,"row":3,"width":4,"height":4,"reference":"L3"},...}` |
| `thresholds` | `{"L1":{"absolute_warn":70.0,...},...}`, only metrics with a limit |

## From the command line

[`scripts/tb-rpc.sh`](../scripts/tb-rpc.sh) sends a request through the
ThingsBoard REST API and prints the reply. It needs `curl` and `jq`:

```sh
scripts/tb-rpc.sh getStatus
scripts/tb-rpc.sh setLed '{"color":"red"}'
scripts/tb-rpc.sh setLed '{"color":"auto"}'
scripts/tb-rpc.sh setScenario '{"scenario":"pump_dry_run"}'
scripts/tb-rpc.sh setRoi '{"roi":"L1","col":3,"width":2}'
scripts/tb-rpc.sh setThresholds '{"roi":"pump","absolute_warn":55,"rate_alarm":null}'
```

Login, address and device name come from environment variables with the defaults
of a local ThingsBoard CE; they are listed at the top of the script. It exits with
3 if the service replied with an error, and with 1 if there was no reply.

## Inside the service

The MQTT library receives requests in its own thread and only puts them into a
queue for 16 messages. The frame loop handles them between two frames, so a
request never interrupts an evaluation and takes effect within one frame. If the
queue is full, further requests are dropped and ThingsBoard reports a timeout.
