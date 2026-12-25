# SPDX-License-Identifier: Apache-2.0
FROM ubuntu:18.04
ENV LC_ALL=C
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential clang-6.0 llvm-6.0 gcc-arm-linux-gnueabihf \
    bc bison flex libssl-dev libelf-dev libncurses5-dev liblz4-tool \
    patch pkg-config xz-utils python python3 perl ca-certificates openssl file kmod cpio \
    && if [ "$(dpkg --print-architecture)" != arm64 ]; then \
         apt-get install -y --no-install-recommends gcc-aarch64-linux-gnu; fi \
    && rm -rf /var/lib/apt/lists/*
COPY *.patch build_kernel.sh /port/
ENTRYPOINT ["/bin/sh", "/port/build_kernel.sh"]
