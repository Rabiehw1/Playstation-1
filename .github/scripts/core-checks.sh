#!/bin/bash
# Run from the checkout root. Pass true/false for BIOS and CHD respectively.
set -euo pipefail
docker run --rm -i --platform linux/amd64 \
  -v "$PWD:/src:ro" -v /etc/ssl/certs/ca-certificates.crt:/etc/ssl/certs/ca-certificates.crt:ro \
  debian:trixie-slim@sha256:ab3b3c8c5159eebfca4376430132d53c4d425f869c765ecbe47177a030da575d \
  bash -seu -- "$1" "$2" <<'SCRIPT'
export DEBIAN_FRONTEND=noninteractive
# Freeze dependencies as well as the base image. apt still checks signatures.
echo 'deb [check-valid-until=no] https://snapshot.debian.org/archive/debian/20261123T000000Z/ trixie main' >/etc/apt/sources.list
apt_opts=(-o Dir::Etc::sourceparts=- -o Acquire::Retries=3 -o Acquire::https::CaInfo=/etc/ssl/certs/ca-certificates.crt -o APT::Update::Error-Mode=any)
apt-get "${apt_opts[@]}" update
packages=(build-essential)
if [[ $1 == true ]]; then
  packages+=(gcc-14-mipsel-linux-gnu=14.2.0-13cross1 g++-14-mipsel-linux-gnu=14.2.0-13cross1
             gcc-mipsel-linux-gnu g++-mipsel-linux-gnu binutils-mipsel-linux-gnu=2.44-3cross1+nmu1+b1)
fi
if [[ $2 == true ]]; then
  packages+=(mame-tools python3)
fi
apt-get "${apt_opts[@]}" install -y --no-install-recommends "${packages[@]}"
mkdir /build
cd /build
cp -R /src/external /src/tests .
# This source copy has no .git directory. Keep the core's normal fallback.
export GIT_VERSION='" unknown"'
export JOBS=4
# Run both suites even if the first fails, preserving both exit statuses.
status=0
if [[ $1 == true ]]; then
  sh external/scarab-bios/verify.sh &&
    make -B -s -C external/beetle-psx -j4 SCARAB=1 &&
    sh external/beetle-psx/tools/openbios/run.sh || status=1
fi
if [[ $2 == true ]]; then
  SCARAB=1 sh external/beetle-psx/tools/chd/run.sh || status=1
fi
exit "$status"
SCRIPT
