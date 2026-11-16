#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
# Builds the Cardputer Zero binary (aarch64 Linux) with Docker/Colima. Output: out/acidzero_arm64
# No bind mount: the source is streamed to `docker build` as a tar, and the binary is copied out with `docker cp`,
# because Colima's VM here does not mount the external drive.
set -e
cd "$(dirname "$0")/.."
COPYFILE_DISABLE=1 tar --no-xattrs --no-mac-metadata -cf - src third_party packaging scripts LICENSE NOTICE tools/Dockerfile.arm64 | docker build --platform linux/arm64 -f tools/Dockerfile.arm64 -t acidzero-build:latest -
id=$(docker create acidzero-build:latest)
docker cp "$id":/out/acidzero_arm64 out/acidzero_arm64
docker cp "$id":/out/acidzero_0.2.0_arm64.deb out/
docker rm "$id" >/dev/null
file out/acidzero_arm64 2>/dev/null || true
