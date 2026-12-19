# ThingsBoard setup

Exports for ThingsBoard CE 4.3 (tested on 4.3.1.9, Docker):

| File | What | Import in |
|---|---|---|
| `device-profile.json` | device profile `Thermal gateway` | Profiles > Device profiles |
| `alarm-rule.json` | alarm rule `Thermal hotspot` for that profile | Alarms > Alarm rules |
| `dashboard.json` | dashboard `Thermal Gateway` | Dashboards |
| `provision.sh` | sets all of this up through the REST API | – |
| `compose.yml` | ThingsBoard CE with PostgreSQL in Docker | – |

The JSON files hold no access tokens and no entity IDs. The dashboard finds
the device by name through the entity alias `Thermal gateway` (filter: entity
name `thermal-gw-01`), so it works on any ThingsBoard where that device exists.

The alarm rule is a separate file because ThingsBoard 4.3 stores alarm rules as
calculated fields, and device profile export/import leaves them out.

## Set up with the script

With ThingsBoard running and its demo tenant (`tenant@thingsboard.org` /
`tenant`):

```sh
thingsboard/provision.sh
```

It needs `curl` and `jq`, and can be run again: what exists is updated, not
duplicated. In this order, it:

1. creates or updates the device profile `Thermal gateway`,
2. creates or updates the alarm rule `Thermal hotspot` on that profile,
3. creates the customer `Demo Plant` if it does not exist,
4. creates the device `thermal-gw-01` if it does not exist, sets its profile
   to `Thermal gateway` and assigns it to `Demo Plant`,
5. creates or updates the dashboard `Thermal Gateway` and assigns it to
   `Demo Plant`,
6. writes the device's access token to `service/config/gateway.local.conf`,
   readable only by you, if that file does not exist yet. An existing file is
   not touched; it needs `[mqtt] token = <access token>`.

Login, address, device and customer come from environment variables, listed at
the top of the script. The script never prints the access token.

## What to click

Two things the script does not do:

- **Customer user.** Customers > `Demo Plant` > Manage customer users > **+**:
  e.g. `operator@demo-plant.local`. Then activate it (Display activation link,
  or send the activation mail if mail is configured) and set a password. The
  script leaves this out because the user needs a password that only a person
  should choose.
- **Default dashboard of the profile** (optional). Profiles > Device profiles >
  `Thermal gateway` > edit > Default dashboard > `Thermal Gateway`. The
  dashboard ID differs on every ThingsBoard, so the export cannot carry it.

## Import by hand

The same as the script, without it. Log in as the tenant administrator. Order
matters: the dashboard alias resolves on import only if the device already
exists.

1. **Device profile.** Profiles > Device profiles > **+** > Import device
   profile > `device-profile.json`.
2. **Alarm rule.** Open the device profile `Thermal gateway` > tab Alarm rules >
   **+** > Import alarm rule > `alarm-rule.json`, then Add.
3. **Customer.** Customers > **+** > title `Demo Plant`.
4. **Device.** Entities > Devices > **+** > Add new device: name
   `thermal-gw-01`, device profile `Thermal gateway`. Then on its row, Assign to
   customer > `Demo Plant`. Open the device and Copy access token: it goes into
   `service/config/gateway.local.conf` as `[mqtt] token = ...`.
5. **Dashboard.** Dashboards > **+** > Import dashboard > `dashboard.json`.
   No "missing aliases" dialog should appear; if it does, the device from
   step 4 is missing or named differently. Then on its row, Assign to
   customers > `Demo Plant`.

## Alarm rule

`Thermal hotspot` raises an alarm on the device from the telemetry `state`,
the worst state of all ROIs ([telemetry](../docs/telemetry.md)):

| `state` | Alarm |
|---|---|
| `ALARM` | CRITICAL |
| `WARN` | WARNING |
| `OK` | cleared |

The gateway already applies dwell time and hysteresis
([detection](../docs/detection.md)), so the rule has none of its own.

## Dashboard

![Dashboard Thermal Gateway in ALARM: L2 is the hotspot, the tower light is red and the alarm is active](../docs/img/dashboard.png)

- **Thermal image:** the `heatmap` telemetry as 8 × 6 cells, 20 to 90 °C. Each
  cell is the hottest of 4 × 4 pixels; the hottest cell has a frame.
  ThingsBoard CE has no heatmap widget, so this is a Markdown/HTML card with a
  render function.
- **Regions of interest:** max, ΔT, rate and state of each ROI.
- **State:** the overall `state`, green, yellow or red.
- **Tower light:** the client attributes `led` and `led_mode`, as three lamps.
- **Buttons** (RPC, see [remote control](../docs/rpc.md)): LED red / yellow /
  green / auto (`setLed`), Hotspot L2 (`setScenario`
  `cabinet_terminal_hotspot`) and Normal (`setScenario` `normal`). The
  scenario buttons fail with a real sensor.
- **Charts:** max temperature of each ROI; ΔT of the three terminals.
- **Alarms:** alarms of the device, active and cleared.

## Check

- Start the service (see the [quick start](../README.md#quick-start)) and open
  the dashboard: the image and the table update every 5 s.
- Press **LED red**: the tower light turns red within a second and shows
  `red (override)`. **LED auto** gives it back to the state.
- Press **Hotspot L2**: L2 heats up by 22.5 °C/min. After about 40 s the state
  is WARN, after about 70 s ALARM (ΔT of L2 above 20 °C), and a CRITICAL
  `Thermal hotspot` alarm appears; the light is red. **Normal** clears it a few
  seconds later.
- Log in as the customer user: Entities > Devices lists only `thermal-gw-01`,
  Dashboards only `Thermal Gateway`.

## Re-exporting

After changing something in ThingsBoard, export it again (row menu > Export),
then pretty-print the file and check it before committing:

```sh
jq . ~/Downloads/thermal_gateway.json > thingsboard/dashboard.json
grep -nE '"(deviceId|tenantId|customerId|entityId)"|[Tt]oken' thingsboard/*.json
```

The dashboard editor saves a device picked directly in a widget as
`"type": "device", "deviceId": "<uuid>"`. Use the `Thermal gateway` alias as
the widget's data source and RPC target instead; otherwise the import breaks on
every other ThingsBoard. CI checks both.
