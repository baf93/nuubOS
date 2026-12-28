# The Rust programs built for the PC: the build image and the libraries they link.
FROM nuubos-dev:0.5
USER root
RUN apt-get update && apt-get install -y --no-install-recommends libwayland-dev libxkbcommon-dev libdrm-dev libfontconfig-dev libgles-dev libegl-dev pkg-config && rm -rf /var/lib/apt/lists/*
