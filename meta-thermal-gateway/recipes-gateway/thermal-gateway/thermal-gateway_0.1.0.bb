SUMMARY = "Thermal hotspot edge gateway"
DESCRIPTION = "Reads thermal frames, detects hotspots per region and reports them to ThingsBoard over MQTT."
HOMEPAGE = "https://github.com/tutul032/yocto-thermal-gateway"
SECTION = "console/network"
LICENSE = "Apache-2.0"
LIC_FILES_CHKSUM = "file://${UNPACKDIR}/LICENSE;md5=3b83ef96387f14655fc854ddc3c6bd57"

DEPENDS = "paho-mqtt-cpp nlohmann-json"

# CPE in the SBOM with a vendor: without one, the CVE check would match CVEs of
# any product of the same name.
CVE_PRODUCT = "tutul032:thermal-gateway"

# The service is in the same repository as this layer. Only what the build needs
# is listed: service/config can also hold gateway.local.conf with the access
# token, which must not get into the build.
FILESEXTRAPATHS:prepend := "${THISDIR}/../../..:"
SRC_URI = " \
    file://LICENSE \
    file://service/CMakeLists.txt \
    file://service/src \
    file://service/config/gateway.conf \
    file://thermal-gateway.service \
"
S = "${UNPACKDIR}/service"

inherit cmake systemd useradd

# The tests run on the host.
EXTRA_OECMAKE = "-DBUILD_TESTING=OFF"

# MQTT broker in the installed gateway.conf: by default the local mosquitto of
# thermal-gateway-broker. gateway.local.conf on the device can override it.
THERMAL_GATEWAY_BROKER ?= "127.0.0.1"
# Frame source in the installed gateway.conf: replay (simulated) or mlx90640.
THERMAL_GATEWAY_SOURCE ?= "replay"

SYSTEMD_SERVICE:${PN} = "thermal-gateway.service"

USERADD_PACKAGES = "${PN}"
# Group i2c: on the Raspberry Pi, udev gives it /dev/i2c-* (udev-rules-rpi).
GROUPADD_PARAM:${PN} = "--system i2c"
USERADD_PARAM:${PN} = "--system --no-create-home --home-dir /nonexistent --shell /sbin/nologin --user-group --groups i2c thermal-gateway"

do_install:append() {
    # Only root and the service can enter the folder: it holds the access token.
    install -d -m 0750 ${D}${sysconfdir}/thermal-gateway
    install -m 0644 ${S}/config/gateway.conf ${D}${sysconfdir}/thermal-gateway/
    sed -i 's/^host = .*/host = ${THERMAL_GATEWAY_BROKER}/' ${D}${sysconfdir}/thermal-gateway/gateway.conf
    grep -qx 'host = ${THERMAL_GATEWAY_BROKER}' ${D}${sysconfdir}/thermal-gateway/gateway.conf || \
        bbfatal "could not set the broker in gateway.conf"
    sed -i 's/^type = .*/type = ${THERMAL_GATEWAY_SOURCE}/' ${D}${sysconfdir}/thermal-gateway/gateway.conf
    grep -qx 'type = ${THERMAL_GATEWAY_SOURCE}' ${D}${sysconfdir}/thermal-gateway/gateway.conf || \
        bbfatal "could not set the frame source in gateway.conf"
    chown -R root:thermal-gateway ${D}${sysconfdir}/thermal-gateway

    install -D -m 0644 ${UNPACKDIR}/thermal-gateway.service ${D}${systemd_system_unitdir}/thermal-gateway.service
}

CONFFILES:${PN} = "${sysconfdir}/thermal-gateway/gateway.conf"
