# meta-thermal-gateway

Yocto layer for the thermal hotspot edge gateway. Compatible with Yocto 6.0
"wrynose".

## Dependencies

| Layer | Used for |
| --- | --- |
| `openembedded-core` (`meta`) | Base system |
| `meta-openembedded` (`meta-oe`) | `paho-mqtt-cpp`, `nlohmann-json` |

The distro must use systemd.

## Recipes

| Recipe | Content |
| --- | --- |
| `thermal-gateway` | The service, its systemd unit and `/etc/thermal-gateway/gateway.conf` |
| `thermal-gateway-image` | `core-image-minimal` with the service and the SSH server Dropbear |

The recipe builds the service from `../service`, so the layer works only inside
this repository.

## Settings

| Variable | Default | Meaning |
| --- | --- | --- |
| `THERMAL_GATEWAY_BROKER` | `127.0.0.1` | MQTT broker in the installed `gateway.conf` |

The ThingsBoard access token is never part of the build. Copy it to the device as
described in the [README of the repository](../README.md#connect-it-to-thingsboard).

## Maintainer and patches

Maintainer: [@tutul032](https://github.com/tutul032). Please send patches as pull
requests to <https://github.com/tutul032/yocto-thermal-gateway>.
