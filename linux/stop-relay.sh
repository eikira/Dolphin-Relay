#!/bin/sh
# Closes the relay a user is running. The start script first, or it brings the relay straight back.
# Usage: stop-relay.sh <user>
pkill -u "$1" -f "^/bin/sh /opt/dolphin-relay/start.sh" 2> /dev/null || true
pkill -u "$1" -x dolphin-relay 2> /dev/null || true
