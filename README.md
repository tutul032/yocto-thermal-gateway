# Yocto thermal hotspot edge gateway

[![CI](https://github.com/tutul032/yocto-thermal-gateway/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/tutul032/yocto-thermal-gateway/actions/workflows/ci.yml)

Edge gateway for thermal condition monitoring: it reads a 32×24 px MLX90640
thermal sensor, detects hotspots per region and reports them to ThingsBoard over
MQTT. The target board is a Raspberry Pi 3B. Until the hardware is here, it runs
on simulated frames in QEMU or on the host; the image for the Pi is built but
not yet tried on a board ([hardware bring-up](docs/hardware-bringup.md)).

**Status:** the service detects hotspots in simulated frames and sends telemetry
to ThingsBoard, which shows it on a dashboard, raises alarms and can control the
service. It runs on the host, in Docker and in the Yocto image for QEMU, where a
local Mosquitto keeps the telemetry while ThingsBoard cannot be reached.

![Demo: the cabinet_terminal_hotspot scenario heats terminal L2 until ThingsBoard raises a CRITICAL alarm and the tower light turns red](docs/img/demo.gif)

*The dashboard in real time (frames 3 s apart, played faster). LED red overrides
the virtual tower light by RPC, LED auto gives it back. Hotspot L2 starts
`cabinet_terminal_hotspot`: L2 heats up, the state goes WARN (yellow) and then
ALARM, and ThingsBoard raises a CRITICAL `Thermal hotspot` alarm. Normal clears
it.*

## Architecture

```mermaid
flowchart LR
  subgraph gw["Gateway: Raspberry Pi 3B, QEMU, host or Docker"]
    src["Frame source<br/>replay scenarios (simulated)<br/>MLX90640 on I2C (Pi)"]
    det["Hotspot detection per ROI<br/>max, mean, ΔT, rate<br/>OK / WARN / ALARM"]
    led["Virtual tower light"]
    pub["MQTT client<br/>telemetry, 8×6 heatmap,<br/>attributes, RPC"]
    mosq["Mosquitto on 127.0.0.1<br/>bridge with queue<br/>(Yocto image only)"]
    src -- "32×24 px frames" --> det
    det --> led
    det --> pub
    pub --> mosq
  end
  subgraph tb["ThingsBoard CE"]
    dev["Device thermal-gw-01<br/>profile Thermal gateway"]
    rule["Alarm rule Thermal hotspot<br/>state == ALARM: CRITICAL"]
    dash["Dashboard Thermal Gateway<br/>customer Demo Plant"]
    dev --> rule
    dev --> dash
  end
  mosq -- "MQTT bridge" --> dev
  pub -. "MQTT direct (host, Docker)" .-> dev
  dash -- "RPC: setLed, setScenario,<br/>setRoi, setThresholds" --> pub
```

The service is one C++17 program. On the gateway image it publishes to the
local Mosquitto, whose bridge forwards to ThingsBoard and queues while it cannot;
on the host and in Docker it connects to ThingsBoard directly. RPC requests come
back the same way. See [detection](docs/detection.md),
[telemetry](docs/telemetry.md), [remote control](docs/rpc.md) and
[offline operation](#offline-operation).

## Quick start

From a fresh clone to the dashboard with Docker only, no Yocto build. Needs
Docker with Compose, `curl` and `jq`; pulling the images and building the
service takes 10 to 15 minutes the first time.

1. **Start ThingsBoard** (skip this if one already runs on port 8080 and 1883).
   The first command creates the database with the demo tenant, once:

   ```sh
   docker compose -f thingsboard/compose.yml run --rm -e INSTALL_TB=true -e LOAD_DEMO=true thingsboard-ce
   docker compose -f thingsboard/compose.yml up -d
   ```

   After about a minute, <http://localhost:8080> shows the login.

2. **Set up ThingsBoard:** device profile, alarm rule, customer, device and
   dashboard, and the access token into `service/config/gateway.local.conf`
   (see [thingsboard/](thingsboard/README.md)):

   ```sh
   thingsboard/provision.sh
   ```

3. **Start the gateway service** on simulated frames:

   ```sh
   docker compose -f docker/compose.yml up -d --build
   ```

4. **Open the dashboard:** log in as `tenant@thingsboard.org` / `tenant`,
   Dashboards > `Thermal Gateway`. The image and the values update every 5 s.
   Press **Hotspot L2**: after about 70 s the state is ALARM and the alarm
   appears, as in the demo above.

## Simulated and real

| | Simulated: host, Docker, QEMU | Real: Raspberry Pi 3B with MLX90640 |
| --- | --- | --- |
| Frames | [Replay scenarios](docs/scenarios.md), 2 to 8 Hz, the same frames for each run | MLX90640 on `/dev/i2c-1`, 1 to 8 Hz, emissivity from the config |
| Detection, telemetry, alarm | Same code | Same code |
| `setScenario` RPC | Starts a scenario (dashboard buttons Hotspot L2, Normal) | Error: there is no scenario with a real sensor |
| Tower light | Virtual: log and attributes, shown on the dashboard | Virtual as well; no GPIO yet |
| Path to ThingsBoard | Host, Docker: direct MQTT. QEMU: local Mosquitto and bridge | Local Mosquitto and bridge |
| Clock for the timestamps | Host clock | NTP (`systemd-timesyncd`), the Pi 3 has no RTC |
| Tested | Unit tests in CI; this demo against ThingsBoard 4.3.1.9 | Image built; not yet run on a board, see [hardware bring-up](docs/hardware-bringup.md) |

## Repository

| Path | Content |
| --- | --- |
| `kas/` | Build configuration: `base.yml`, one file per machine (`qemuarm64`, `raspberrypi3-64`, `raspberrypi5`), `base.lock.yml`, `cve.yml` for the CVE check |
| `meta-thermal-gateway/` | [Yocto layer](meta-thermal-gateway/README.md): service recipe and image |
| `service/` | C++17 service and tests |
| `docs/` | [Simulated scenarios](docs/scenarios.md), [hotspot detection](docs/detection.md), [telemetry](docs/telemetry.md), [remote control](docs/rpc.md), [CVE report](docs/cve-report-2026-12-17.md), [hardware bring-up](docs/hardware-bringup.md) |
| `thingsboard/` | [ThingsBoard setup](thingsboard/README.md): device profile, alarm rule, dashboard, `provision.sh`, compose file for ThingsBoard |
| `scripts/` | `tb-rpc.sh`: control the service through ThingsBoard |
| `docker/` | Dockerfile and compose file to run the service in a container |

## Service on the host

Needs CMake 3.22+, Ninja, a C++17 compiler and Paho MQTT. If GoogleTest or
nlohmann/json is not installed, CMake downloads it. On Ubuntu:

```sh
sudo apt install libpaho-mqttpp-dev libpaho-mqtt-dev libssl-dev
```

All three are needed: `libpaho-mqttpp-dev` does not install the other two.

```sh
cmake -S service -B build-host -G Ninja && cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

### Run it with ThingsBoard

1. Run `thingsboard/provision.sh` (see [Quick start](#quick-start)). It creates
   the device `thermal-gw-01` and the dashboard, and writes the access token to
   `service/config/gateway.local.conf`. Git ignores this file. To set it up by
   hand instead, see [thingsboard/](thingsboard/README.md#import-by-hand); the
   file then needs:

   ```ini
   [mqtt]
   token = <access token>
   ```

2. Start the service, and stop it with `Ctrl-C`:

   ```sh
   ./build-host/thermal-gateway --config service/config/gateway.conf
   ```

The values appear in ThingsBoard under *Latest telemetry* of the device.
`gateway.local.conf` can override any setting of `gateway.conf`, for example to
simulate a hotspot:

```ini
[source]
scenario = cabinet_terminal_hotspot
```

While the service runs, ThingsBoard can change ROIs, limits and the scenario, for
example with the script (see [remote control](docs/rpc.md)):

```sh
scripts/tb-rpc.sh setScenario '{"scenario":"pump_dry_run"}'
```

Without `--config`, the service reads `/etc/thermal-gateway/gateway.conf`.

### Static analysis

Needs cppcheck and clang-tidy 21. Run it after the CMake configure step above:

```sh
cppcheck --project=cppcheck.cppcheck --enable=warning,style,performance,portability --std=c++17 --error-exitcode=1
find service/src service/tests -name '*.cpp' -print0 | xargs -0 clang-tidy-21 -p build-host
```

The settings are in `cppcheck.cppcheck` and `.clang-tidy`.

## Service in Docker

The quickest way to run the service next to ThingsBoard, without installing the
libraries. It needs the same `service/config/gateway.local.conf` with the access
token as above; the compose file mounts it read-only into the container.

```sh
docker compose -f docker/compose.yml up -d --build
docker compose -f docker/compose.yml logs -f      # Ctrl-C stops following
docker compose -f docker/compose.yml down
```

The log shows `mqtt: connected to tcp://host.docker.internal:1883`, and the
values appear in ThingsBoard as with the host build.

- **Image:** multi-stage build on Ubuntu 26.04, about 160 MB. The runtime stage
  has only the binary, the Paho MQTT libraries and the default config.
- **Non-root:** the service runs as the system user `gateway`, with a read-only
  root file system, no capabilities and `no-new-privileges`.
- **Network:** inside the image the broker is `host.docker.internal`, which the
  compose file maps to the Docker host. ThingsBoard publishes port 1883 there, so
  this works whatever its own compose project is called. To use another broker,
  set `[mqtt] host` in `gateway.local.conf`.
- **Restart:** `restart: unless-stopped`, and the service reconnects by itself
  when ThingsBoard restarts.

## CI

GitHub Actions runs on every pull request and on pushes to `main`: service build
and tests, static analysis, `kas dump` for both machine files, and the Docker
image build.

CI does not build the Yocto images. A full build is too big for the hosted
runners, so build and boot the image locally before merging changes to `kas/` or
`meta-thermal-gateway/`.

## Yocto image

Needs the [Yocto host packages](https://docs.yoctoproject.org/ref-manual/system-requirements.html)
and kas 5.5 (`uv tool install kas`). Keep the caches outside the repository so
that they survive deleting `build/`:

```sh
export DL_DIR=~/dev/yocto-cache/downloads SSTATE_DIR=~/dev/yocto-cache/sstate
kas build kas/qemuarm64.yml         # QEMU, simulated frames
kas build kas/raspberrypi3-64.yml   # Raspberry Pi 3B with the MLX90640 on I2C
kas build kas/raspberrypi5.yml      # Raspberry Pi 5, the same; build-only
```

All three build `thermal-gateway-image`. On the Raspberry Pi, the service reads
the MLX90640 on `/dev/i2c-1` instead of simulated frames; the image turns on I2C
and `systemd-timesyncd` sets the clock by NTP, as the Pi 3 has no RTC. What is
not verified without the board is listed in
[hardware bring-up](docs/hardware-bringup.md). The Pi images have no login yet;
that page shows how to add one for the bring-up.

`thermal-gateway-image` starts the service with systemd as the user
`thermal-gateway`. Its config is in `/etc/thermal-gateway/`. The service publishes
to Mosquitto on the gateway, and a bridge of Mosquitto forwards the messages to
ThingsBoard: in QEMU to the host, `10.0.2.2:1883`. See
[Offline operation](#offline-operation).

kas clones the upstream layers into `layers/` (not committed). The hash
equivalence database is stored in `SSTATE_DIR` too, which must not be on NFS.

### Boot in QEMU

```sh
kas shell kas/qemuarm64.yml -c "runqemu qemuarm64 thermal-gateway-image nographic slirp snapshot"
```

| Option | Meaning |
| --- | --- |
| `nographic` | Serial console in this terminal. Quit with `Ctrl-A X`. |
| `slirp` | User-mode network, no root needed. The guest reaches the host at `10.0.2.2`, the host reaches SSH in the guest at port 2222. |
| `snapshot` | Writes go to a temporary copy, so **all changes in the guest are lost when QEMU stops**. |

`snapshot` is required here. The root filesystem is built as `.ext4.zst`, and
without the option `runqemu` stops with ".zst images are only supported with
snapshot mode". To keep changes between boots, decompress the image and boot
that copy instead (`-f` is needed because the file is a symlink):

```sh
zstd -df build/tmp/deploy/images/qemuarm64/thermal-gateway-image-qemuarm64.rootfs.ext4.zst
kas shell kas/qemuarm64.yml -c "runqemu qemuarm64 thermal-gateway-image ext4 nographic slirp"
```

Decompress again after rebuilding the image; this discards the kept changes.

The QEMU image logs in as root without a password. It is for development only;
this setting is not in the Raspberry Pi configuration.

### Connect it to ThingsBoard

The image does not contain the access token, so that it cannot leak through the
image or the shared build cache. Without the token, the service runs and publishes
to the local broker, but nothing reaches ThingsBoard. The token belongs to the
bridge: copy it to the running system once, from the same file as
[on the host](#run-it-with-thingsboard), into a file only root can read:

```sh
gw() { ssh -p 2222 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@localhost "$@"; }
sed -n 's/^token *= *//p' service/config/gateway.local.conf |
  gw 'umask 077 && cat > /etc/mosquitto/thingsboard-token'
gw systemctl restart mosquitto
gw journalctl -u mosquitto -b --no-pager
```

The log shows `bridge-config: bridge to ThingsBoard set up` and then
`Connecting bridge thingsboard`. The service needs no token on the gateway;
`/etc/thermal-gateway/gateway.local.conf` can still override its other settings.

After a crash or `kill -9`, systemd restarts the service in about 2 s. A plain
`kill` is a normal stop and does not restart it.

With `snapshot`, the token is lost when QEMU stops. In the decompressed image it
stays, and the bridge connects with each boot. Stop the service on the host first:
two gateways with the same token send their values to the same device.

### Offline operation

The service on the gateway always has a broker: Mosquitto on `127.0.0.1:1883`,
reachable only from the gateway itself and without login. The bridge sends
telemetry, attributes and RPC replies to ThingsBoard and RPC requests back, all
with QoS 1.

- **ThingsBoard unreachable:** the service and local subscribers carry on. The
  bridge queues the messages for ThingsBoard, up to 24 h of telemetry or 32 MiB,
  and tries again after 1 to 15 s.
- **ThingsBoard back:** the bridge reconnects and sends the queue in order. Each
  telemetry message has the time of its measurement, so ThingsBoard fills the gap
  in the history instead of showing it all at the time of arrival.
- **Restart of Mosquitto or of the gateway:** the queue is kept in
  `/var/lib/mosquitto/`. It is saved at each stop and every 5 minutes.
- **RPC:** requests made while ThingsBoard cannot reach the gateway fail with a
  timeout, as before.

Watch it on the gateway:

```sh
gw "mosquitto_sub -v -t 'v1/devices/me/#'"                     # what the service sends
gw "mosquitto_sub -v -t '\$SYS/broker/connection/+/state' -C 1"  # bridge: 1 connected, 0 not
```

The settings are in `/etc/mosquitto/thermal-gateway.conf` and
`/etc/mosquitto/thingsboard-bridge.conf`; restart Mosquitto after a change. The
service on the host and in Docker still connects to ThingsBoard directly and
drops telemetry while it cannot.

### SBOM and CVE check

Each build of an image also writes its software bill of materials (SBOM) in
SPDX 3.0 next to the image:

```text
build/tmp/deploy/images/qemuarm64/thermal-gateway-image-qemuarm64.rootfs.spdx.json
```

It lists every package in the image with its version, license, package URL and
CPE, the recipes and sources it was built from, and the CVEs that Yocto already
knows to be fixed or not applicable. The SBOM of each recipe is in
`build/tmp/deploy/spdx/`. Neither is committed.

The CVE check compares the SBOM with the current CVE List and NVD databases,
using `sbom-cve-check` from Yocto 6.0:

```sh
kas build kas/qemuarm64.yml:kas/cve.yml
```

It fetches the latest revision of both databases (about 850 MB, shallow clones),
so it needs the network and gives a different answer on different days. That is
why it is not part of the normal build. Its reports are in
`build/tmp/deploy/images/qemuarm64/`:

| File | Content |
| --- | --- |
| `thermal-gateway-image-qemuarm64.rootfs.cve.txt` | Summary for people |
| `thermal-gateway-image-qemuarm64.rootfs.sbom-cve-check.yocto.json` | Each package with its CVEs and their status, in the format of the old `cve-check` |
| `thermal-gateway-image-qemuarm64.rootfs.sbom-cve-check.spdx.json` | The SBOM with the result as VEX data |

With `kas/cve.yml`, the image files are named `…rootfs-cve-check.*` instead of
carrying the build time, and the names above are links to them. The results are
summarised with their date in `docs/`, see
[CVE report 2026-12-17](docs/cve-report-2026-12-17.md).

### Check the layer

`yocto-check-layer` needs a build folder of its own, because it adds the layers
itself. Run `kas build` first, which downloads them. The check takes about half
an hour; delete `build-check/` afterwards.

```sh
(
  export BITBAKEDIR=$PWD/layers/bitbake
  . layers/openembedded-core/oe-init-build-env build-check
  yocto-check-layer ../meta-thermal-gateway --no-auto-dependency \
    --dependency ../layers/meta-openembedded/meta-oe \
      ../layers/meta-openembedded/meta-python \
      ../layers/meta-openembedded/meta-networking
)
```

### Update the upstream layers

`kas/base.lock.yml` pins the exact layer commits for both machines. To move to
the latest commits of the branches, rebuild, test and commit the changed file:

```sh
kas lock --update kas/base.yml
```

## Cyber Resilience Act

The EU Cyber Resilience Act (Regulation (EU) 2024/2847) sets security
requirements for products with digital elements sold in the EU. Manufacturers
have had to report actively exploited vulnerabilities since 11 September 2026;
all other obligations apply from 11 December 2027. This gateway is a
development project and is not on the market, but it is built so that the
following requirements can be met:

| Requirement | Here |
| --- | --- |
| SBOM in a machine-readable format | SPDX 3.0 for each image build, see [SBOM and CVE check](#sbom-and-cve-check) |
| Identify and document vulnerabilities | `sbom-cve-check` against CVE List and NVD; dated summaries in `docs/` |
| Policy for coordinated disclosure | [SECURITY.md](SECURITY.md) |
| Secure by default | Service as a user without rights; no token in the image; broker only on `127.0.0.1` |

Still missing for a product on the market: a defined support period, signed
and verified updates in the field, a vulnerability check at regular intervals,
and an image for the real board without the development login of the QEMU image.

## License

[Apache-2.0](LICENSE)
