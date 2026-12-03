# Environnement Linux de test pour hotswap.
#   docker build -t hotswap-dev hotpatch/docker
#   docker build --platform linux/amd64 -t hotswap-dev:amd64 hotpatch/docker
FROM debian:bookworm-slim
RUN apt-get update \
 && apt-get install -y --no-install-recommends gcc g++ cmake make binutils perl ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
