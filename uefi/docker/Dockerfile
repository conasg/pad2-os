# Build environment for Mu-Silicium / uefi-caihong (native arm64 Linux).
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential python3 python3-venv python3-pip git ca-certificates \
      clang llvm lld uuid-dev acpica-tools device-tree-compiler \
      mono-devel xxd file cpio gzip xz-utils curl \
    && rm -rf /var/lib/apt/lists/*
RUN git config --global --add safe.directory '*' && \
    git config --global user.email build@localhost && git config --global user.name build
WORKDIR /work
