#!/bin/zsh
set -eu
cd -- "${0:A:h}"
exec /usr/bin/python3 -B -u mac/launch.py "$@"
