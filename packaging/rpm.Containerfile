# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
FROM docker.io/library/rockylinux:9 AS toolchain
COPY scripts/install-rpm-build-deps.sh /tmp/install-rpm-build-deps.sh
RUN sh /tmp/install-rpm-build-deps.sh

FROM toolchain AS package
WORKDIR /src
COPY CMakeLists.txt LICENSE vcpkg.json ./
COPY src/ src/
COPY include/ include/
COPY libsquiz/ libsquiz/
COPY tests/ tests/
COPY templates/ templates/
COPY third_party/ third_party/
COPY scripts/ scripts/
COPY packaging/ packaging/
RUN cmake -S . -B build -G Ninja -DLTO_SQUIZ_BUILD_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel 2 \
    && ctest --test-dir build --output-on-failure \
    && cpack --config build/CPackConfig.cmake -G RPM -B /out \
    && rpm -U --test /out/*.rpm \
    && rpm -qpl /out/*.rpm | grep -E '^/usr/share/man/man1/lto-squiz.1(\.gz)?$'
