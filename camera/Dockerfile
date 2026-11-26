FROM debian:trixie
ENV DEBIAN_FRONTEND=noninteractive
RUN sed -i 's/^Types: deb$/Types: deb deb-src/; s/^Suites: trixie trixie-updates$/Suites: trixie trixie-updates trixie-backports/' /etc/apt/sources.list.d/debian.sources \
 && apt-get update \
 && apt-get build-dep -y -t trixie-backports libcamera \
 && apt-get install -y --no-install-recommends python3 python3-dev pybind11-dev meson ninja-build patch curl ca-certificates dpkg-dev \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
