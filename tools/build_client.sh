#!/bin/bash
# Builds client.so on Linux (the bash port of build_client.ps1). Runs build_linux.sh, which needs podman or CONTAINER=docker.
exec "$(dirname "$0")/build_linux.sh" client
