FROM debian:trixie
RUN sed -i 's/^Types: deb$/Types: deb deb-src/' /etc/apt/sources.list.d/debian.sources \
    && apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends build-dep gnome-control-center \
    && apt-get -y --no-install-recommends install ca-certificates curl \
    && rm -rf /var/lib/apt/lists/*
