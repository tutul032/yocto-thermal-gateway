require recipes-core/images/core-image-minimal.bb

SUMMARY = "Small image with the thermal gateway service and an SSH server"

IMAGE_INSTALL += "thermal-gateway"
IMAGE_FEATURES += "ssh-server-dropbear"
