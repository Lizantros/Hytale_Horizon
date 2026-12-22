#!/bin/bash
exec bash "$(cd -- "$(dirname -- "$0")" && pwd)/install.sh" --uninstall "$@"
