FROM debian:trixie
ENV DEBIAN_FRONTEND=noninteractive
RUN printf 'deb-src http://deb.debian.org/debian trixie main\n' > /etc/apt/sources.list.d/caihong-source.list \
 && apt-get update \
 && apt-get build-dep -y --no-install-recommends gnome-settings-daemon \
 && apt-get install -y --no-install-recommends python3 meson ninja-build patch curl ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
