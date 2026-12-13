#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
python3 -m phisave gui "$@" || python -m phisave gui "$@"
