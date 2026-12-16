# syntax=docker/dockerfile:1
# Thermal gateway service in a container, for fast iteration next to ThingsBoard.
# Build from the repository root:  docker build -f docker/Dockerfile -t thermal-gateway .

ARG UBUNTU=ubuntu:26.04

# --- build -------------------------------------------------------------------
FROM ${UBUNTU} AS build
RUN apt-get update -q \
 && apt-get install -yq --no-install-recommends \
      cmake ninja-build g++ \
      libpaho-mqttpp-dev libpaho-mqtt-dev libssl-dev nlohmann-json3-dev \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY service/ service/
# Tests run in CI on the host build; the image only needs the binary.
RUN cmake -S service -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
 && cmake --build build \
 && cmake --install build --prefix /out --strip

# --- runtime -----------------------------------------------------------------
FROM ${UBUNTU} AS runtime
RUN apt-get update -q \
 && apt-get install -yq --no-install-recommends libpaho-mqttpp3-1 libpaho-mqtt1.3 \
 && rm -rf /var/lib/apt/lists/* \
 && useradd --system --no-create-home --shell /usr/sbin/nologin gateway
COPY --from=build /out/bin/thermal-gateway /usr/bin/thermal-gateway
COPY service/config/gateway.conf /etc/thermal-gateway/gateway.conf
# Inside the container ThingsBoard is reached through the Docker host, where it
# publishes port 1883 (see docker/compose.yml). gateway.local.conf can override it.
RUN sed -i 's/^host = 127\.0\.0\.1$/host = host.docker.internal/' /etc/thermal-gateway/gateway.conf \
 && grep -q '^host = host.docker.internal$' /etc/thermal-gateway/gateway.conf
USER gateway
ENTRYPOINT ["/usr/bin/thermal-gateway"]
CMD ["--config", "/etc/thermal-gateway/gateway.conf"]
