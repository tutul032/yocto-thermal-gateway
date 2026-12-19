# Hardware bring-up: Raspberry Pi and MLX90640

`kas/raspberrypi3-64.yml` builds the gateway image for a Raspberry Pi 3B with a
Melexis MLX90640 thermal camera on I2C. `kas/raspberrypi5.yml` builds the same
image for a Raspberry Pi 5. The Pi 3 image is built; for the Pi 5 only the
build plan is checked. Neither has run on a board, and no sensor has been
connected to them. This page lists what is
checked without hardware, what is not, and how to check the rest on the first
board.

## Wiring

| MLX90640 | Raspberry Pi header |
|----------|---------------------|
| VIN      | pin 1, 3.3 V        |
| GND      | pin 6               |
| SDA      | pin 3, GPIO 2       |
| SCL      | pin 5, GPIO 3       |

The sensor answers at address `0x33`. The I2C bus on these pins is
`/dev/i2c-1` on both boards.

## What the image sets up

| Setting | Where | Checked in the built image |
|---------|-------|----------------------------|
| I2C bus 1 on, at 400 kHz | `ENABLE_I2C` and `RPI_EXTRA_CONFIG` in the kas file write `dtparam=i2c_arm=on`, `dtparam=i2c1=on` and `dtparam=i2c_arm_baudrate=400000` to `config.txt` | yes, `config.txt` in the boot partition |
| `/dev/i2c-1` | the `i2c-dev` module, loaded at boot by `/usr/lib/modules-load.d/i2c-dev.conf` | yes, module and file are in the rootfs |
| Access without root | the udev rule `99-com.rules` (package `udev-rules-rpi`, installed by the kas file) gives `/dev/i2c-*` to group `i2c`; the `thermal-gateway` user is in that group | yes, rule and group membership in the rootfs |
| Frame source | `THERMAL_GATEWAY_SOURCE = "mlx90640"` writes `type = mlx90640` into `/etc/thermal-gateway/gateway.conf` | yes |
| Tools for bring-up | `i2c-tools`: `i2cdetect`, `i2ctransfer` | yes |
| Clock | `systemd-timesyncd` sets the clock from NTP once the network is up; there is no RTC on the Pi 3. No NTP server is set, so it uses systemd's fallback, `time1.google.com` to `time4.google.com`; set `NTP=` in `/etc/systemd/timesyncd.conf` for a local server | service is enabled |

The settings of the sensor are in the `[source]` section of
`/etc/thermal-gateway/gateway.conf`: `i2c_device`, `i2c_address`, `rate_hz`
(1, 2, 4 or 8 frames per second) and `emissivity`.

## What is verified without hardware

- The temperature calculation, against the calculation example of the
  MLX90640 datasheet (revision 13, section 11.2): the calibration parameters
  of table 12, the supply voltage, the sensor temperature, the gain, the
  compensated pixel signal and the object temperature of pixel (12, 16). The
  register dump in `service/tests/data/mlx90640_datasheet_example.txt` holds
  the example's registers (see the next section).
- The reading sequence of `Mlx90640Source` on a simulated sensor: chess
  pattern and refresh rate in the control register, two subpages per frame,
  a timeout when no data comes, a new start (EEPROM read again) after an I2C
  error, and no memory allocation per frame.
- The image: built with `kas build kas/raspberrypi3-64.yml`, its contents as
  in the table above.
- The Pi 5 build plan: `kas build kas/raspberrypi5.yml -- -n` (bitbake dry
  run) resolves all tasks of `thermal-gateway-image` without errors.

## What is not verified without hardware

1. **I2C transfers on a real bus.** `LinuxI2cBus` sends one `I2C_RDWR` ioctl
   with a write of the register address and a read of up to 1664 bytes. That
   the Raspberry Pi's I2C controller (and the Pi 5's RP1) does such long reads
   at 400 kHz without errors is not tested.
2. **The bus at 400 kHz.** Long wires or missing pull-ups may need 100 kHz.
   At 100 kHz one subpage takes about 150 ms to read, too slow for
   `rate_hz = 4` (8 subpages per second); use `rate_hz = 2` or less then.
3. **Timing of the sensor.** The service polls the status register from 80 %
   of the subpage period on, and gives up after two periods. Whether this
   matches the sensor's own clock, and whether the check for a subpage that
   was overwritten during the read ever triggers, is not seen yet.
4. **Clearing "new data".** The service writes back the status register as
   read, with bit 3 cleared, as the datasheet's reading flow describes. Not
   tried on a sensor.
5. **The control register.** The service sets chess pattern mode and the
   refresh rate, and reads the register back. That the sensor accepts it, and
   that the setting is lost at power-off (it is not written to the EEPROM), is
   expected from the datasheet only.
6. **Accuracy with a real sensor.** The test data is the datasheet's example,
   recorded by Melexis, not a dump of our sensor. The example gives values for
   one pixel only; every pixel of the test dump uses them. Two points in the
   datasheet's example do not add up, and this code follows the formulas:
   - Its compensation pixel of subpage 1 is printed as 21.63, while its own
     inputs give 25.80.
   - It subtracts that value for pixel (12, 16), although the formula takes
     subpage 0 for this pixel in chess pattern mode.

   So the code gives 80.22 °C for this pixel where the datasheet gives
   80.36 °C. The test checks the object temperature step with the datasheet's
   own numbers (80.36 °C) as well.
7. **Warm-up.** The datasheet gives up to 4 minutes after power-up until the
   specified accuracy, and advises to throw away the first frame. The service
   throws away the first frame after each start of the sensor, but sends the
   frames of the first minutes like all others.
8. **Reflected temperature.** The service takes 8 °C below the sensor
   temperature, the datasheet's estimate. Housing and mounting may need
   another value.
9. **Clock without RTC.** Until `systemd-timesyncd` has reached an NTP server,
   the clock of a Pi 3 starts from the time of the last shutdown (the file
   `/var/lib/systemd/timesync/clock`) or, at the first boot, from the build
   time. Telemetry sent before that has timestamps in the past; it is
   queued by the local broker and still arrives. The service does not wait for
   the clock, so that it runs offline too. Not tried: boot without network,
   then the jump of the clock when NTP is reached. The Pi 5 has an RTC that
   keeps time with a battery; the image does not set it up.
10. **Boot and login on the board.** Serial console, network and SSH are
    assumed to work as on QEMU, not seen. The image has no login (see
    [Login](#login)).
11. **The Pi 5 image.** Not compiled yet, only the dry run above. Building
    it compiles everything for the Cortex-A76 and takes hours. Nothing on it
    is tested.

## First start on a board

1. Write the image to an SD card:
   `build/tmp/deploy/images/raspberrypi3-64/thermal-gateway-image-raspberrypi3-64.rootfs.wic.bz2`
   (with `bmaptool copy` and the `.wic.bmap` file next to it).
2. Log in on the serial console or by SSH (see [Login](#login)), then check
   the bus and the sensor:

   ```sh
   ls -l /dev/i2c-1            # group i2c
   i2cdetect -y 1              # 33 in the table
   systemctl status thermal-gateway
   journalctl -u thermal-gateway -b
   ```

   The service logs `mlx90640: ready, <n> broken pixels, <n> outliers` when it
   has read the calibration, and the reason once when it cannot read the
   sensor. It keeps trying.
3. Check the clock: `timedatectl` shows `System clock synchronized: yes` once
   NTP has answered.

## Login

The Raspberry Pi images have no password for root and allow no login: the
passwordless root of the QEMU image is for development only. For the bring-up,
build with a local kas file, `kas/local-login.yml` (git ignores `kas/local-*.yml`),
with the hash of a password of your own (`openssl passwd -6`):

```yaml
header:
  version: 19
local_conf_header:
  login: |
    IMAGE_CLASSES += "extrausers"
    EXTRA_USERS_PARAMS = "usermod -p '<hash, with each $ written as \$>' root;"
```

```sh
kas build kas/raspberrypi3-64.yml:kas/local-login.yml
```

A real device needs a proper way to log in, e.g. SSH keys only; that is not
part of this image yet.

## Recording a register dump

A dump of our own sensor would replace the datasheet example as test data.
Stop the service first, so that it does not read at the same time. The script
slows the sensor down to one subpage every 2 s and turns off the overwrite of
unread data, so that `i2ctransfer` reads whole subpages. The service sets its
own values again when it starts.

```sh
systemctl stop thermal-gateway
bus=1 dev=0x33
# EEPROM: 832 words from 0x2400
i2ctransfer -y $bus w2@$dev 0x24 0x00 r1664 > eeprom.txt
# Control 0x1801: chess pattern, 18 bit, 0.5 Hz, subpage mode.
# Status 0x0000: clear "new data", do not overwrite unread data.
i2ctransfer -y $bus w4@$dev 0x80 0x0D 0x18 0x01
i2ctransfer -y $bus w4@$dev 0x80 0x00 0x00 0x00
for n in 1 2; do
  # wait for "new data" (bit 3); bit 0 is the number of the subpage
  until i2ctransfer -y $bus w2@$dev 0x80 0x00 r2 | grep -q ' 0x0[89]$'; do sleep 1; done
  i2ctransfer -y $bus w2@$dev 0x80 0x00 r2 > status-$n.txt
  i2ctransfer -y $bus w2@$dev 0x04 0x00 r1664 > ram-$n.txt
  i2ctransfer -y $bus w2@$dev 0x80 0x0D r2 > control-$n.txt
  i2ctransfer -y $bus w4@$dev 0x80 0x00 0x00 0x00
done
systemctl start thermal-gateway
```

`i2ctransfer` prints bytes, most significant byte first. On the PC, turn them
into words, 16 per line, for the format of
`service/tests/data/mlx90640_datasheet_example.txt`:

```sh
tr -s ' \n' '\n' < eeprom.txt | sed 's/^0x//' | paste -d '' - - | paste -d ' ' - - - - - - - - - - - - - - - -
```

Write the room temperature and the scene into the header of the file.
