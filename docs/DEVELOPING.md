# For developers

## How it works

The Blockheads is an iPhone game in Objective-C. Its Android version was made with Apportable, so its 25 libraries carry their own CoreFoundation, UIKit and so on. They are 32-bit ARM, like the Vita. This app loads those libraries out of the player's own APK and stands in for Android underneath them.

| Folder | What it does |
| --- | --- |
| `src/loader` | loads and links the libraries, and puts our functions in place of some of the game's |
| `src/android` | what they expect of Android: files, threads, memory, time, sockets (always offline) |
| `src/jni` | the Java side, answered without Java |
| `src/gfx` | OpenGL ES through vitaGL, and geometry that is kept instead of sent again |
| `src/audio` | the music, and mixing |
| `src/game` | everything that knows this game: starting it, controls, camera, inventory, saving, quicker versions of slow functions |
| `src/ui` | pop-ups, the Controls screen, hints, the keyboard |
| `src/setup` | the first start, and the folder with worlds |
| `src/platform/vita`, `src/platform/bench` | the Vita, and a PC that pretends to be one |

Functions of the game are found by its exported names and by addresses in version 1.7.6. Before anything is changed, the original instructions are compared. If they are not the ones expected, that change is left out and the log says so.

## Building

You need [VitaSDK](https://vitasdk.org/) with FreeType, libpng, zlib, vitaShaRK, SceShaccCgExt, math-neon, taiHEN and the kubridge stubs. The versions are in [THIRD-PARTY.md](../THIRD-PARTY.md).

```
export VITASDK=/path/to/vitasdk
sh tools/build_vitagl.sh /path/to/vitaGL        # once; vitaGL at the commit in THIRD-PARTY.md
sh tools/build_ffmpeg.sh /path/to/ffmpeg-7.1.1  # once
make VITASDK=$VITASDK                           # makes blockheads-vita.vpk
```

## The bench: the game on a PC

`tests/run_bench.sh SECONDS` builds everything for 32-bit ARM Linux and runs the game under `qemu-arm`, as a Cortex-A9. It needs `gcc-arm-linux-gnueabihf` and `qemu-user`. Most mistakes were found there.

The scripts look in the folder `BH_HOME` (standard: `~/blockheads-dev`) for:

| In `BH_HOME` | What it is |
| --- | --- |
| `game.apk` | your APK (or say where it is with `BH_APK`) |
| `blockheads/apk/` | the same APK, unpacked |
| `blockheads/objc.json` | names and addresses of the game's methods, made by `tools/study/sels.py`; only for the study and profile tools |
| `benchlibs/inst`, `benchlibs/ffmpeg` | zlib and FFmpeg for ARM Linux (`tools/build_ffmpeg.sh SOURCE bench`) |
| `armhf/root` | ARM packages of Ubuntu, unpacked: FreeType, libpng, and Mesa for real pictures |

Useful settings:

| Setting | What it does |
| --- | --- |
| `BH_TOUCH="150:b1,2"` | presses buttons (`b`), moves sticks (`l`, `r`) or touches (`t`) at a picture number; this one opens the first world |
| `BH_GL=1 BH_SHOT=60,200` | draws for real, and keeps those pictures in `/tmp/bh-gl` |
| `BH_GUARD=40` | finds writing past the end of memory |
| `BH_SHAKE=20` | pauses at locks, to make threads collide |
| `BH_FUZZ=PICTURE,SECONDS` | random buttons, and a count of all items |
| `BH_CHECK`, `BH_LIGHT=1`, `BH_ASIDE=1` | compare our quicker functions with the game's own |
| `BH_LOG=1` | details in the log |

`tests/a9.sh` works out what a picture costs on the Vita's processor, with its caches. It needs qemu 8.2 built with plugins, and `tools/a9/a9.c`.

## Rules for changes

- Nothing of the game goes into this project, apart from the icon, the start picture and the background in `own-look`: no code, other pictures, sounds, text or worlds with somebody's things in them.
- Single player only. No advertising, no tracking, and nothing that gets around what the maker of the game sells.
- A change in how the game saves needs proof that a hard stop at any moment leaves a whole world.
