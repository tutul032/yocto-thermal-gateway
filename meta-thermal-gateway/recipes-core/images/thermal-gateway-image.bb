require recipes-core/images/core-image-minimal.bb

SUMMARY = "Small image with the thermal gateway service, its MQTT broker and an SSH server"

# mosquitto-clients: mosquitto_sub and mosquitto_pub, to watch the local broker.
IMAGE_INSTALL += "thermal-gateway thermal-gateway-broker mosquitto-clients"
IMAGE_FEATURES += "ssh-server-dropbear"
