# Reproducible build without installing anything on the host:
#   podman build -t jellyps3-build .
#   podman run --rm -v "$PWD:/src:Z" jellyps3-build make pkg
# The published toolchain needs glibc 2.43 or later and OpenSSL 3: Ubuntu 26.04 has both.
FROM docker.io/library/ubuntu:26.04
RUN apt-get update && apt-get install -y --no-install-recommends \
      g++ make curl ca-certificates bzip2 xz-utils python3 openssl libelf1t64 libgmp10 libmpc3 libmpfr6 libzstd1 zlib1g libssl3t64 \
    && rm -rf /var/lib/apt/lists/*
COPY scripts/versions.env scripts/fetch-toolchain.sh /setup/
RUN /setup/fetch-toolchain.sh /usr/local/ps3dev
ENV PS3DEV=/usr/local/ps3dev PSL1GHT=/usr/local/ps3dev
WORKDIR /src
CMD ["make", "pkg"]
