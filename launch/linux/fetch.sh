#!/bin/sh
# For a file manager that runs scripts: `scfa fetch`, documented in cmake/launch/commands/fetch.cmake.
file=$(readlink -f "$0") || exit
exec sh "${file%/*}/../double-click.sh" fetch "$@"
