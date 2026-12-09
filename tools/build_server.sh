#!/bin/bash
# Builds server.so on Linux (the bash port of build_server.ps1). Runs build_linux.sh, which needs podman or CONTAINER=docker.
exec "$(dirname "$0")/build_linux.sh" server
