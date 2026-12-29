#!/bin/bash
# menu.sh [ENV]: starts the live game and stays in the main menu
pkill -f "/tmp/w1/run_game"; sleep 1; rm -f /tmp/b/log.txt; (setsid nohup /tmp/b/start.sh /tmp/w1 1500 "$@" >/dev/null 2>&1 &)
for i in $(seq 1 90); do sleep 1; grep -aqE "error:|undefined" /tmp/b/log.txt && break; grep -aq "pictures shown" /tmp/b/log.txt && break; done; grep -aE " error: |undefined ref|warning: [^c]" /tmp/b/log.txt | grep -v count_cpu | head; sleep 8
