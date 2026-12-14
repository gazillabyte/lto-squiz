#!/bin/sh
# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
# Run only in an isolated Rocky/RHEL 9 build container.
set -eu
dnf -y install dnf-plugins-core epel-release
dnf config-manager --set-enabled crb
dnf -y --allowerasing install gcc-c++ cmake ninja-build rpm-build \
    cli11-devel yaml-cpp-devel ncurses-devel json-devel spdlog-devel \
    libcurl-devel boost-devel sg3_utils-devel openssl python3 python3-pyte \
    git groff-base
dnf clean all
