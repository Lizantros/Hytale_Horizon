# Windows and Mac: where this stands (paused on 2026-12-22)

Done: the code for both systems, `build-windows.sh`, `build-macos.sh`, `tools/package.sh`, installers in
`installers/`, tests in `tests/windows.ps1` and `tests/macos.sh`, and the GitHub workflow that runs them.
Both builds succeed on GitHub. Nobody has run either in the real game.

Left:
1. Mac: `tests/macos.sh` fails in the first run (51130212406); the reason is not looked into yet.
2. Windows: read the result of `tests/windows.ps1` in the same run.
3. README in English for players: Windows, Mac and Linux steps, keys, what is only on Linux (frame
   generation and Reflex), why Hytale.app is signed again on a Mac.
4. Merge main, run the Linux build and tests again, delete this file. A release needs the owner's word.

Never test with Wine on the owner's PC.
