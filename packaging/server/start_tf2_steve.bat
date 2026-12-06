@echo off
rem Team Fortress 2 + Steve dedicated server.  Don't edit this file (an update replaces it): the token, map,
rem player count and port are in start_tf2_steve_settings.bat, the server's settings in tf2_steve\cfg\server.cfg.
cd /d "%~dp0"
if not exist srcds_win64.exe (
  echo srcds_win64.exe is missing: see SERVER_README.txt, step 2.
  pause
  exit /b 1
)
rem the first start makes the files to edit from the zip's .default copies (an update never overwrites them)
if not exist start_tf2_steve_settings.bat copy start_tf2_steve_settings.bat.default start_tf2_steve_settings.bat >nul
if not exist tf2_steve\cfg\server.cfg copy tf2_steve\cfg\server.cfg.default tf2_steve\cfg\server.cfg >nul
if not exist tf2_steve\cfg\mapcycle.txt copy tf2_steve\cfg\mapcycle.txt.default tf2_steve\cfg\mapcycle.txt >nul
set TOKEN=
set MAP=cp_dustbowl
set PLAYERS=24
set PORT=27015
if exist start_tf2_steve_settings.bat call "%~dp0start_tf2_steve_settings.bat"
rem -insecure: the players' game is an SDK mod, which always runs insecure, and a VAC-secure server turns insecure players away
if "%TOKEN%"=="" (
  srcds_win64.exe -console -insecure -game tf2_steve -port %PORT% +maxplayers %PLAYERS% +map %MAP%
) else (
  srcds_win64.exe -console -insecure -game tf2_steve -port %PORT% +maxplayers %PLAYERS% +sv_setsteamaccount %TOKEN% +map %MAP%
)
rem (the server stopped: keep its last words on screen)
pause
