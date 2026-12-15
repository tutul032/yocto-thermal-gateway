# Yocto thermal hotspot edge gateway

Edge gateway for thermal condition monitoring: it reads a 32×24 px MLX90640
thermal sensor, detects hotspots per region and reports them to ThingsBoard over
MQTT. The target board is a Raspberry Pi 3B; until the hardware is here,
everything runs simulated in QEMU or on the host.

**Status:** skeleton. The image boots, and the service only prints its version.
It is not part of the image yet.

| Path | Content |
| --- | --- |
| `kas/` | Build configuration: `base.yml`, one file per machine, `base.lock.yml` |
| `meta-thermal-gateway/` | Yocto layer (no recipes yet) |
| `service/` | C++17 service and tests |

## Service on the host

Needs CMake 3.22+, Ninja and a C++17 compiler. If GoogleTest is not installed,
CMake downloads it.

```sh
cmake -S service -B build-host -G Ninja && cmake --build build-host
ctest --test-dir build-host --output-on-failure
./build-host/thermal-gateway
```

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
