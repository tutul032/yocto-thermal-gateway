# CLAUDE.md — Yocto thermal hotspot edge gateway

## What this repo is
Edge gateway for thermal condition monitoring. Target: Raspberry Pi 3B (`raspberrypi3-64`) with an
MLX90640 thermal sensor (32×24 px, I2C). Runs today fully simulated: the Yocto image boots in QEMU
(`qemuarm64`) and the C++ service also runs on the host / in Docker for fast iteration. It detects
hotspots per ROI and talks MQTT to ThingsBoard (Docker, `~/dev/thingsboard`, port 1883). Only the
hardware target changes later; service code must not depend on QEMU or the host.

## Toolchain
- Yocto 6.0 "wrynose" (LTS), set up with kas 5.5 (`uv tool install kas`). Layers pinned in `kas/*.yml`.
- Image build: `kas build kas/qemuarm64.yml` · Boot: `kas shell kas/qemuarm64.yml -c "runqemu qemuarm64 nographic slirp snapshot"` (`snapshot` is required: the rootfs is `.ext4.zst`)
- Real board, build only: `kas build kas/raspberrypi3-64.yml`
- Shared caches outside the repo: `DL_DIR`, `SSTATE_DIR` in `~/dev/yocto-cache` (set in `~/.bashrc`).
- Service on host: `cmake -S service -B build-host -G Ninja && cmake --build build-host && ctest --test-dir build-host --output-on-failure`
- Tests: GoogleTest via ctest (must pass before any commit). Static analysis: `cppcheck`, `clang-tidy` (config in repo root; exact commands in README, same as in `.github/workflows/ci.yml`).
- Yocto builds are too big for CI; CI builds and tests the service on the host and checks the kas files.

## Layout
- `kas/` kas configs (`base.yml` + one per machine)
- `meta-thermal-gateway/` Yocto layer: `recipes-gateway/thermal-gateway/` (service recipe, systemd unit, config), `recipes-core/images/thermal-gateway-image.bb`
- `service/` C++17 service (CMake): `src/frames/` (`frame_source` interface; `replay_source` synthetic scenarios; later `mlx90640_source` over Linux i2c-dev), `src/detect/` (ROIs, thresholds, hysteresis), `src/transport/` (MQTT, paho-mqtt-cpp), `src/app/`; `tests/` GoogleTest
- `docker/` Dockerfile + compose for running the service next to ThingsBoard
- `thingsboard/` exported device profile + dashboard JSON
- `docs/` architecture, hardware bring-up checklist, `learning-log.md`

## Rules
- Hardware only behind interfaces (`frame_source`). No `#ifdef` for QEMU/host in service logic; differences go in config files and the source factory.
- No allocation in the per-frame path after start-up (fixed-size frame buffers).
- Config in `/etc/thermal-gateway/gateway.conf` (host: `--config <file>`). Never hard-code broker or token.
- Secrets never committed: ThingsBoard access token in `local.conf`/`gateway.local.conf` (gitignored).
- ThingsBoard MQTT API: telemetry `v1/devices/me/telemetry`, client attributes `v1/devices/me/attributes`, RPC requests `v1/devices/me/rpc/request/+`, replies `v1/devices/me/rpc/response/<id>`. Username = access token. From QEMU (slirp) the host is `10.0.2.2`.
- Yocto: never edit upstream layers; all changes in `meta-thermal-gateway` or the kas files. Use `bitbake-layers`, `devtool` where it fits.
- Every feature: GitHub issue with acceptance criteria → plan mode → branch → tests → one commit per task → PR → CI green → merge. Commit messages: imperative, reference the issue (`Fixes #N`).
- When something fails: read the exact log (`build/tmp/work/.../temp/log.do_*`) and find the cause before changing code.
