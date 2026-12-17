#!/bin/zsh
set -e
cd "$(dirname "$0")"

make studio
exec ./build/studio
