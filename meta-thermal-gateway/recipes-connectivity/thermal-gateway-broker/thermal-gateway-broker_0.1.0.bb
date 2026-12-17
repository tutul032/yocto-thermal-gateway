SUMMARY = "Local MQTT broker of the thermal gateway, bridged to ThingsBoard"
DESCRIPTION = "Mosquitto configuration for the thermal gateway: the service publishes to \
the broker on the gateway, and a bridge forwards to ThingsBoard with QoS 1. While \
ThingsBoard cannot be reached, the broker queues the messages."
HOMEPAGE = "https://github.com/tutul032/yocto-thermal-gateway"
SECTION = "console/network"
LICENSE = "Apache-2.0"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/Apache-2.0;md5=89aea4e17d99a7cacdbeed46a0096b10"

# CPE in the SBOM with a vendor: without one, the CVE check would match CVEs of
# any product of the same name.
CVE_PRODUCT = "tutul032:thermal-gateway-broker"

SRC_URI = " \
    file://thermal-gateway.conf \
    file://thingsboard-bridge.conf \
    file://bridge-config \
    file://mosquitto-service.conf \
"
S = "${UNPACKDIR}"

inherit allarch

# MQTT address of ThingsBoard, host:port. The access token is not part of the
# build: it is read on the device from /etc/mosquitto/thingsboard-token.
THERMAL_GATEWAY_THINGSBOARD ??= ""

do_install() {
    [ -n "${THERMAL_GATEWAY_THINGSBOARD}" ] || \
        bbfatal "Set THERMAL_GATEWAY_THINGSBOARD to the MQTT address of ThingsBoard, e.g. \"thingsboard.example:1883\""

    install -d ${D}${sysconfdir}/mosquitto
    install -m 0644 ${S}/thermal-gateway.conf ${D}${sysconfdir}/mosquitto/
    install -m 0644 ${S}/thingsboard-bridge.conf ${D}${sysconfdir}/mosquitto/
    sed -i 's|@THINGSBOARD@|${THERMAL_GATEWAY_THINGSBOARD}|' ${D}${sysconfdir}/mosquitto/thingsboard-bridge.conf
    grep -qx 'address ${THERMAL_GATEWAY_THINGSBOARD}' ${D}${sysconfdir}/mosquitto/thingsboard-bridge.conf || \
        bbfatal "could not set the address in thingsboard-bridge.conf"

    install -D -m 0755 ${S}/bridge-config ${D}${libexecdir}/${BPN}/bridge-config
    install -D -m 0644 ${S}/mosquitto-service.conf \
        ${D}${systemd_system_unitdir}/mosquitto.service.d/thermal-gateway.conf
}

FILES:${PN} += "${systemd_system_unitdir}/mosquitto.service.d"
CONFFILES:${PN} = " \
    ${sysconfdir}/mosquitto/thermal-gateway.conf \
    ${sysconfdir}/mosquitto/thingsboard-bridge.conf \
"
RDEPENDS:${PN} = "mosquitto"
