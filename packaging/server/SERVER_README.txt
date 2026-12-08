Team Fortress 2 + Steve - dedicated server
==========================================

(C:\tf2steve below is only an example: any folder works, as long as its sdk\ and tf2\ folders stay side by side.)

1. Install SteamCMD (https://developer.valvesoftware.com/wiki/SteamCMD) and, in it:

       login anonymous
       force_install_dir C:\tf2steve\sdk
       app_update 244310 validate
       force_install_dir C:\tf2steve\tf2
       app_update 232250 validate
       quit

   (244310 = Source SDK Base 2013 Dedicated Server, 232250 = Team Fortress 2 Dedicated Server.  The mod finds
   TF2 at ..\..\tf2\tf from its own folder, so keep the names sdk\ and tf2\.)

2. Extract this zip into C:\tf2steve\sdk (tf2_steve\, start_tf2_steve.bat and the .default files land next to
   srcds.exe).  The dedicated server download has only the 32-bit launcher (srcds.exe); the mod is 64-bit, so
   also copy srcds_win64.exe from your own Source SDK Base 2013 Multiplayer install (Steam\steamapps\common)
   into C:\tf2steve\sdk (its 64-bit engine, bin\x64, is already there).

3. Run start_tf2_steve.bat once.  The first start makes the files you edit from the zip's .default copies:
       start_tf2_steve_settings.bat     Game Server Login Token, first map, player count, port
       tf2_steve\cfg\server.cfg         name, password, rules
       tf2_steve\cfg\mapcycle.txt       the maps, in order
   Edit them, then restart the server.

4. Open UDP 27015 (game) in the server's firewall; TCP 27015 only if you use rcon.

Players connect from the game's console:  connect <server address>:27015   (with  password <password>  first if
you set one).  Everyone needs the same version of the mod as the server (tf2_steve\tf2_steve_server_version.txt).

Not included: Mojang's art and sounds, so the server has no game_sounds_steve.txt and plays none of the Crafter's
block, mob and weapon sounds; everything else is unaffected.

Updating: stop the server and extract the new zip over the old one (overwrite).  Your start_tf2_steve_settings.bat,
server.cfg and mapcycle.txt are kept: the zip has only their .default copies.

LINUX
=====

Use the -linux zip. Same layout and steps as above, with these differences (paths are examples; keep sdk/ and tf2/ side by side):

- SteamCMD: force_install_dir ~/tf2steve/sdk / ~/tf2steve/tf2 with the same app IDs, then unzip into ~/tf2steve/sdk.
- Step 2 (copying srcds_win64.exe) does not apply. If the dedicated server download has no 64-bit launcher
  (srcds_run_64 or srcds_linux64), copy it from your Source SDK Base 2013 Multiplayer install; this is untested.
- Start with ./start_tf2_steve.sh; the settings file is start_tf2_steve_settings.sh.
