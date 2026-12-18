# meta-thermal-gateway

Yocto layer for the thermal hotspot edge gateway. Compatible with Yocto 6.0
"wrynose".

## Dependencies

| Layer | Used for |
| --- | --- |
| `openembedded-core` (`meta`) | Base system |
| `meta-openembedded` (`meta-oe`) | `paho-mqtt-cpp`, `nlohmann-json` |
| `meta-openembedded` (`meta-networking`, and `meta-python` for it) | `mosquitto` |

The distro must use systemd.

## Recipes

| Recipe | Content |
| --- | --- |
| `thermal-gateway` | The service, its systemd unit and `/etc/thermal-gateway/gateway.conf` |
| `thermal-gateway-broker` | Config of Mosquitto as the local broker, with a bridge to ThingsBoard |
| `thermal-gateway-image` | `core-image-minimal` with the service, Mosquitto with its clients, and the SSH server Dropbear |

The recipe builds the service from `../service`, so the layer works only inside
this repository.

## Settings

| Variable | Default | Meaning |
| --- | --- | --- |
| `THERMAL_GATEWAY_BROKER` | `127.0.0.1` | MQTT broker in the installed `gateway.conf`: the local Mosquitto |
| `THERMAL_GATEWAY_THINGSBOARD` | none, required | MQTT address of ThingsBoard for the bridge, `host:port` |
| `THERMAL_GATEWAY_SOURCE` | `replay` | Frame source in the installed `gateway.conf`: `replay` (simulated) or `mlx90640` (the sensor on I2C) |

The service user `thermal-gateway` is in the group `i2c`, which owns
`/dev/i2c-*` with the udev rules of meta-raspberrypi.

The ThingsBoard access token is never part of the build. The bridge reads it on
the device from `/etc/mosquitto/thingsboard-token`, see the
[README of the repository](../README.md#connect-it-to-thingsboard).

`thermal-gateway-broker` does not change the `mosquitto` recipe. A systemd drop-in
starts Mosquitto with `/etc/mosquitto/thermal-gateway.conf` and first writes the
bridge with the token to `/run/mosquitto/conf.d/`.

## Maintainer and patches

Maintainer: [@tutul032](https://github.com/tutul032). Please send patches as pull
requests to <https://github.com/tutul032/yocto-thermal-gateway>.
