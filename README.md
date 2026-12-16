# Yocto thermal hotspot edge gateway

[![CI](https://github.com/tutul032/yocto-thermal-gateway/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/tutul032/yocto-thermal-gateway/actions/workflows/ci.yml)

Edge gateway for thermal condition monitoring: it reads a 32×24 px MLX90640
thermal sensor, detects hotspots per region and reports them to ThingsBoard over
MQTT. The target board is a Raspberry Pi 3B; until the hardware is here,
everything runs simulated in QEMU or on the host.

**Status:** the service detects hotspots in simulated frames and sends telemetry
to ThingsBoard, which can also control it. It runs on the host or in Docker and is not part of the image yet.

| Path | Content |
| --- | --- |
| `kas/` | Build configuration: `base.yml`, one file per machine, `base.lock.yml` |
| `meta-thermal-gateway/` | Yocto layer (no recipes yet) |
| `service/` | C++17 service and tests |
| `docs/` | [Simulated scenarios](docs/scenarios.md), [hotspot detection](docs/detection.md), [telemetry](docs/telemetry.md), [remote control](docs/rpc.md) |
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

1. In ThingsBoard, create the device `thermal-gw-01` and copy its access token.
2. Put the token in `service/config/gateway.local.conf`. Git ignores this file:

   ```ini
   [mqtt]
   token = <access token>
   ```

3. Start the service, and stop it with `Ctrl-C`:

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
kas build kas/qemuarm64.yml         # QEMU
kas build kas/raspberrypi3-64.yml   # Raspberry Pi 3B
```

kas clones the upstream layers into `layers/` (not committed). The hash
equivalence database is stored in `SSTATE_DIR` too, which must not be on NFS.

### Boot in QEMU

```sh
kas shell kas/qemuarm64.yml -c "runqemu qemuarm64 nographic slirp snapshot"
```

| Option | Meaning |
| --- | --- |
| `nographic` | Serial console in this terminal. Quit with `Ctrl-A X`. |
| `slirp` | User-mode network, no root needed. The guest reaches the host at `10.0.2.2`. |
| `snapshot` | Writes go to a temporary copy, so **all changes in the guest are lost when QEMU stops**. |

`snapshot` is required here. The root filesystem is built as `.ext4.zst`, and
without the option `runqemu` stops with ".zst images are only supported with
snapshot mode". To keep changes between boots, decompress the image and boot
that copy instead (`-f` is needed because the file is a symlink):

```sh
zstd -df build/tmp/deploy/images/qemuarm64/core-image-minimal-qemuarm64.rootfs.ext4.zst
kas shell kas/qemuarm64.yml -c "runqemu qemuarm64 ext4 nographic slirp"
```

Decompress again after rebuilding the image; this discards the kept changes.

The QEMU image logs in as root without a password. It is for development only;
this setting is not in the Raspberry Pi configuration.

### Update the upstream layers

`kas/base.lock.yml` pins the exact layer commits for both machines. To move to
the latest commits of the branches, rebuild, test and commit the changed file:

```sh
kas lock --update kas/base.yml
```

## License

[Apache-2.0](LICENSE)
