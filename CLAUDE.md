Check `README.md` for what this project is.

The Visual Studio solution has no Release x64 configuration, so you're going to have to build `client` and `server` directly using `tools/build_<client|server>.ps1`, or the `.sh` versions on Linux.

Do not assume anything about Minecraft's implementation. The decompiled source code is in `decompiled-26.3`.

During testing you may notice TF2 segfaults on exit. This is normal.

Commit after every change you make. Don't mention any unrelated files that aren't committed; they're the result of in-progress Claude sessions and I already know about them.