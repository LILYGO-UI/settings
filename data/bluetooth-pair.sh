#!/bin/sh
# Preserve the installed helper's argv for Settings processes running across
# a package upgrade. The current helper owns the agent and Pair on one bus.
set -eu
[ "$#" -eq 2 ] || exit 2
exec "${0%/*}/lilygo-ui-settings-bluetooth" --pair "$2"
