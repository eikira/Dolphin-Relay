#!/bin/sh
# Starts Dolphin-Relay and brings it back after a crash or "Restart Relay".
export DOLPHIN_RELAY_WRAPPER=1
quick=0
while :; do
  began=$(date +%s)
  /opt/dolphin-relay/dolphin-relay "$@"
  code=$?
  [ "$code" = 0 ] && exit 0
  if [ "$code" != 42 ] && [ $(( $(date +%s) - began )) -lt 20 ]; then
    quick=$((quick + 1))
  else
    quick=0
  fi
  [ "$quick" -ge 5 ] && exit 1
  sleep 2
done
