#!/bin/bash
# Team Fortress 2 + Steve dedicated server.  Don't edit this file (an update replaces it): the token, map,
# player count and port are in start_tf2_steve_settings.sh, the server's settings in tf2_steve/cfg/server.cfg.
cd "$(dirname "$0")" || exit 1
# the 64-bit launcher; the name is checked in this order because the dedicated server depot's has changed over time
srcds=$(ls ./srcds_run_64 ./srcds_linux64 2>/dev/null | head -n1)
if [ -z "$srcds" ]; then
  echo "srcds_run_64 / srcds_linux64 is missing: see SERVER_README.txt, step 2."
  exit 1
fi
# the first start makes the files to edit from the zip's .default copies (an update never overwrites them)
[ -f start_tf2_steve_settings.sh ] || cp start_tf2_steve_settings.sh.default start_tf2_steve_settings.sh
[ -f tf2_steve/cfg/server.cfg ] || cp tf2_steve/cfg/server.cfg.default tf2_steve/cfg/server.cfg
[ -f tf2_steve/cfg/mapcycle.txt ] || cp tf2_steve/cfg/mapcycle.txt.default tf2_steve/cfg/mapcycle.txt
TOKEN=; MAP=cp_dustbowl; PLAYERS=24; PORT=27015
. ./start_tf2_steve_settings.sh
# -insecure: the players' game is an SDK mod, which always runs insecure, and a VAC-secure server turns insecure players away
args=(-console -insecure -game tf2_steve -port "$PORT" +maxplayers "$PLAYERS")
[ -n "$TOKEN" ] && args+=(+sv_setsteamaccount "$TOKEN")
exec "$srcds" "${args[@]}" +map "$MAP"
