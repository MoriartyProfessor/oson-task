# ---- Build stage -----------------------------------------------------------
FROM ubuntu:24.04 AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        libboost-dev \
        libpq-dev \
        libspdlog-dev \
        rapidjson-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt .
COPY src/ src/

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    && cmake --build build -j"$(nproc)" \
    && cmake --install build --prefix /opt/mini-wallet

# ---- Runtime stage ---------------------------------------------------------
FROM ubuntu:24.04

RUN apt-get update && apt-get install -y --no-install-recommends \
        libpq5 \
        libspdlog1.12 \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --no-create-home wallet

COPY --from=build /opt/mini-wallet/bin/mini_wallet /usr/local/bin/mini_wallet

USER wallet
EXPOSE 8080

ENTRYPOINT ["/usr/local/bin/mini_wallet"]
