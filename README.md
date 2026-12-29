# Blockheads Vita

Play **your own copy** of The Blockheads on a PS Vita. Fully offline, single player, with buttons or with touch.

**[Download the newest version](https://github.com/Thousandsum4452/blockheads-vita/releases/latest/download/blockheads-vita.vpk)** (alpha) · [All versions](https://github.com/Thousandsum4452/blockheads-vita/releases) · [What's new](CHANGELOG.md) · [Support on Patreon](https://www.patreon.com/thousandsum4452)

The game itself is not in this app: you bring your own APK of the Android version, 1.7.6.

> **This is an early version.** Make a backup of your worlds before you install a new one (every world has a BACKUP button). 0.12.4 was tried on a real Vita by its maker. Most places run at 57 to 60 pictures a second; very busy places in a very large world can be slower. Opening a sign or a chest, or flying fast into new ground, can still stop the picture for a moment.

- Everything works **with buttons alone**, and everything works **with touch alone**. The bottom of the screen says what each button does.
- The camera on the right stick, a map, and L / R for your items.
- **Creative mode** for each world: every item, no hunger, no damage.
- Your Blockheads **go on working while the game is closed**, as on the phone.
- **Time and weather** as you like them, and **tools for filming**: no HUD, a slow camera, a time-lapse.
- **Backups** you can go back to, and a folder for adding and sharing worlds.

## What you need

1. **A PS Vita that runs homebrew.** If yours can't yet, follow [vita.hacks.guide](https://vita.hacks.guide/). PS TV: not tested.
2. **[VitaShell](https://github.com/TheOfficialFloW/VitaShell/releases)**, to install the app and copy files.
3. **[kubridge](https://github.com/bythos14/kubridge/releases) 0.3 or newer:** put `kubridge.skprx` in `ur0:tai/`, add the line `ur0:tai/kubridge.skprx` under `*KERNEL` in `ur0:tai/config.txt`, then restart the Vita. Is there also a `config.txt` in `ux0:tai/`? Then add the line there.
4. **libshacccg.suprx** in `ur0:data/`. The app [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D) puts it there for you.
5. **Your own APK of The Blockheads for Android: version 1.7.6, about 100 MB, with the folder `lib/armeabi-v7a` in it.** No other version works. [Check yours first](#is-my-apk-the-right-one). Please don't ask for the APK here: it can't be shared.
6. About 200 MB of free space on the memory card.

### Is my APK the right one?

| | The right APK |
| --- | --- |
| Version | **1.7.6** |
| Size | **99,722,349 bytes**: Windows shows about 95 MB or 97,000 KB, other programs 100 MB |
| Inside | a folder `lib/armeabi-v7a` with 25 files. That is the 32-bit code, the only kind a Vita can run |
| Name of the app | `com.noodlecake.blockheads` |

**How to check:** make a copy of the APK, change `.apk` at the end of the copy's name to `.zip` and open it. Go to `lib`. There has to be a folder `armeabi-v7a`, with `libApplication.so` in it.

**These don't work:**

- Any other version of the game.
- An APK that was changed to run on newer phones (with only `arm64-v8a` in `lib`), or changed in another way.
- The iPhone version (`.ipa`), or a bundle (`.xapk`, `.apkm` or `.apks`).

Does the app say **"This APK has no 32-bit ARM version of the game"** or **"This is another version of the game"**? Then it is the wrong APK. Your Vita is fine: only replace `game.apk`.

<details><summary>Exact checksum</summary>

`certutil -hashfile game.apk SHA256` in a Command Prompt shows the one of yours. The right one:

`cae0371354dfda125793ba974c1f7a55b2161ed6d9c458f962da9eb468f8ec54`

</details>

## Install

1. Download `blockheads-vita.vpk`, the link at the top.
2. Open VitaShell and press START. Set "SELECT button" to USB and press circle. Connect the Vita to your PC with a USB cable and press SELECT: the Vita is now a drive on your PC.
3. Copy `blockheads-vita.vpk` to that drive.
4. Open the folder `data` on the drive, make a folder called `blockheads` in it, and copy your APK into that. Rename the APK to `game.apk`.
5. Eject the drive on your PC and press circle on the Vita.
6. In VitaShell, open `ux0:`, go to `blockheads-vita.vpk`, press cross and confirm.
7. Start **Blockheads Vita**. The first start copies files and prepares the graphics, which can take a few minutes. Leave it on.

No cable? Set "SELECT button" to FTP instead and copy the files over Wi-Fi with a program such as WinSCP or FileZilla.

**A newer version** goes over the old one. Your worlds and settings stay.

## How to play

Everything can be done with buttons alone, and everything can be done with touch alone. The bottom of the screen always says what the
buttons do at that moment. Pause menu, **Controls** has two pages (L / R): **Buttons**, where every button can be changed, and
**Options** for everything else, such as **Button hints** on or off and the **Transparency** of those hints. **How to play** has eight short pages, the last one with the credits.

**In a world**

| Button | What it does |
| --- | --- |
| Left stick | Walk, jump and climb. Next to a ladder: up or down steps onto it |
| Right stick | Move the camera: look around without walking. The view comes back when he walks, or with Circle |
| D-pad | Move the square marker (yellow: there is something to do there; white: walk there) |
| Cross | Use the item you hold on the marked square; opens chests and benches. Hold it and move the marker to do several squares |
| L / R | Previous / next item. Of a basket they only take what is in its **gold slot** (see *Quick draw*) |
| L or R, held | Go to your previous / next Blockhead |
| L + R together | Empty hand. L or R after that brings the last item back |
| Triangle | Inventory |
| Triangle, held | The player menu: sleep, needs, name, get a workbench. A ring on the hint fills up while you hold. Triangle again or Circle closes it |
| Square | Eat or use the item you hold |
| Circle | Close a window; stop what your Blockhead is doing; bring the camera back to him; hide the marker |
| Start | Pause menu |
| Select | Zoom: normal, further away, map (sticks or D-pad move the map) |

With the **camera** item in his hand: Square, then the sticks move the picture, Select changes how close it is, and Cross takes the photo.
Photos are PNG files in `ux0:data/blockheads/photos`.

**In the inventory (Triangle) and in chests (Cross on the chest)**

| Button | What it does |
| --- | --- |
| D-pad | Go to a slot |
| Cross | Pick up a stack / put it down. Put into the bar on the right side, it is also in your hand |
| Square | Take half / put down one |
| Triangle | Quick move. With a chest: into it, or out of it (gold slots first, then blue ones). Without: clothes on and off, everything else between the gold and the blue slots. All full: it stays |
| L / R | To the other side: your things / the chest. Without a chest: to your Blockheads (Cross on one again: Sleep and needs) |
| Select | Without a chest: throw out the stack the picker is on, or what you carry. With a chest: store all that is in your baskets, or only what the chest already has some of (Controls, Options, **Store all**: *Same items*) (nothing in the baskets: the stacks of which the chest already has some; never tools) |
| Circle | Put back what you carry; again: close |

**Quick draw**

The slot right beside each basket is gold. Put there what you use most (pickaxe, spade, torches): L and R go through the row at the side of the
screen and, for each basket, stop only at its gold slot. An empty gold slot is skipped. The rest of the basket is one press further: Triangle,
go to it, Cross twice (or drag it), or tap it. Rather have L and R go through everything, as before? Pause menu, **Controls**, Options, **Baskets, L / R**:
*All*.

**Creative mode**

An option of each world, off until you switch it on: pause menu, **Options**, **Cheats**, **Creative mode**. A backup of the world is
made first, by itself. From then on in that world: every item of the game, no hunger, tiredness or damage, tools and
clothes stay whole, and digging takes no time. Switch it off in the same place; what you took stays.

Triangle opens a chest with every item, and your own slots and baskets open beside it.

| In the chest with every item | What it does |
| --- | --- |
| D-pad or left stick | Go to an item; its name is at the top. At the right edge you walk on into your own slots, and from there back |
| Cross | Take one |
| Triangle | Take a full stack (99), straight to your own bar |
| L / R | The next of the eight pages: blocks, workbenches, tools and weapons, crafted things, food and plants, clothes, metals and coins, machines |
| Right stick | Scroll, on the pages that are longer than the screen |
| Square | Jump to your own slots, and back |
| Select | Search: type a part of a name, such as BRICK. Circle goes back to all pages |
| Circle | Close both |

In your own slots everything works as always. Too much of something? Pick it up with Cross, go over to the chest with it and press Cross again: it is gone then.

By touch: tap the hand, and it opens together with your inventory; tap the hand again to close both. Tap one of the pictures at the top for its page, or **SEARCH**, tap an item, then **TAKE ONE** or **STACK** (tapping it
twice takes one); drag to scroll. Your own things can be dragged around meanwhile. Not in the chest, because the game makes them in
another way: animals in cages, mixed paint colours, and paintings.

**With touch only**

| What | How |
| --- | --- |
| Walk, dig, place, open | Tap the square. The big arrows walk too |
| Zoom, map | Two fingers together or apart |
| Player menu | Tap the picture of your Blockhead on the left |
| Other Blockhead | Tap his picture |
| Inventory | Tap the hand: all baskets and clothes open. Drag things to where they should go; dropped on another item, the two change places |
| Throw something away | Tap the hand, **THROW AWAY**, then each item, then **DONE**. Or drag it out of the inventory |
| Put your baskets into a chest | Open the chest, **STORE ALL** |
| Save and close | Pause menu, **SAVE & QUIT** (press twice). In the list of worlds: **CLOSE GAME** |

The words in capitals are buttons this port adds. **SAVE & QUIT** takes the place of "Links...", and **CLOSE GAME** that of
"More games!"; both only opened web pages. To have the menus as they were: Controls, Options, **Touch buttons**: off.

**In menus, windows and pop-ups**

| Button | What it does |
| --- | --- |
| D-pad | Go to another button (the glowing one is selected); left and right also change sliders and choices |
| Cross | Press it |
| Circle | Back |
| L / R | Main menu: other worlds, "Join world" and "Create world". Workbench: how many to make |

Names and signs are typed with the Vita's own keyboard. On a sign Enter begins a new line; **close the keyboard** when the text is done, then press **OK**.

**Change any button of the world:** pause menu, **Controls**. **Standard** brings the table above back. The same page has:

- **Right stick** (and the left one, and the D-pad): walk, move the marker, **move the camera**, or nothing.
- **Stick speed**: a slider from 1 to 10 for the camera, the map and a marker that is moved with a stick. Left and right move it, or a finger.
- **Camera back**: when he walks (standard), or at once, as soon as you let go of the stick.
- **Camera stays** (page Options, off at first): when you look away from him and send him to a bed, a workbench or any other work far away, the camera stays where you left it. A window that opens is still shown completely. Walk, and the camera follows him again.
- **Hold Triangle**: the player menu, or nothing.
- **Other character**: hold L or R (standard), L / R while the player menu is open, both, or off.

- The arrows on the screen go away while you use the stick and come back when you touch the screen (Controls, Options, **Screen D-pad**: auto, on or off). **D-pad side** puts them left or right.
- **Hold START + SELECT for two seconds** to save and close, or pause menu, **SAVE & QUIT**.
- **After the Vita has slept**, a stick is only believed once it has been seen at rest. One that pushes by itself is ignored.
- The world is saved by itself every 20 seconds, and when you leave it. If you close it from the home screen, at most the last 20 seconds are lost.
- After a minute without a touch or a button the game goes to its pause menu. Pause menu, Options, Video options, **Idle pause**: after 1 minute, after 5 minutes, or never.
- Too quiet or too loud? Pause menu, **Options**, Audio options, **Loudness**: Normal, Loud (standard) or Louder.

## Time, weather and custom rules

Pause menu, **Options**, **Cheats**, **Time & weather**, for the world you are in: morning, noon, evening or night; clear, rain or heavy rain.

- **Lock** off: it changes now, and then goes on as normal. Rain you asked for stays about three minutes.
- **Lock** on: it stays like that in this world, also after you close the game, until you switch the lock off.
- **Time-lapse**: a whole day in 20 seconds. Only the light changes; nothing grows or burns faster.

A world with the game's own custom rules has one button more in Options: **Custom rules...**. What you change there stays, also when creative mode is on.

## Filming

- **No HUD** (Video options): everything on the screen is hidden, also the marker, which only shows for a moment when you move it. Start pauses, and so does a tap in the top left corner, where the pause button is still there but invisible.
- **Hold SELECT and press START**: no HUD on or off, without a menu. (Both held for two seconds save and close the game.)
- **Film camera** (Video options, or **hold SELECT and press Triangle**): the camera stick moves the view slowly, always at the same speed, with a soft start and end, and the view stays where you leave it. *Stick speed* says how fast.

## Small helps

- **Info line** (Video options): the clock and the battery, where you are and the way to the portal, or the pictures a second.
- **Menu clock** (Video options, off at first): the time, the battery, or both, on a small tab on top of the player menu.
- **Button hints**, **Auto**: they go away after a moment and come back when something changes.
- When the battery is nearly empty (10 percent, and again at 5) the world is saved at once, and it says so.

## Your worlds

Everything about worlds is in one folder: `ux0:data/blockheads/worlds` (made at the first start).

- **Add a world:** put its folder, or a zip of it, in `worlds`. It is added at the next start and then moved to `worlds/added`.
  A world you already have comes in as a second one; nothing is ever written over.
- **Your own worlds:** `worlds/copies` has a copy of each under its real name, kept up to date while you are in the main menu.
  Copy a folder from there to your PC as a backup, or give it to a friend: he puts it in his `worlds` folder.

- **Backups:** in the main menu every world has a **BACKUP** button. **MAKE A BACKUP** keeps a copy with the date and time in
  `ux0:data/blockheads/backups`. Pick one from the list to **GO BACK TO THIS** (your world becomes as it was then; how it is now is saved as a backup first),
  to **OPEN AS NEW WORLD**, or to **DELETE** it. **OTHER WORLDS...** has the backups of worlds you deleted as well. A backup is also made by itself before
  creative mode and before a world gets custom rules. When the memory card is nearly full, nothing is done and it says so.

## While you are away

As in the phone game: Blockheads that sleep, get better or have work to do go on with it while the game is closed, for up to 24 hours. When you come back
a message says what they did. It also counts when the Vita sleeps, or shows its home screen, with the game open.
Somebody who only meditates does not count, as on the phone.

## Picture and speed

Pause menu, **Options**, **Video options**, or the wheel in the main menu.

- **Classic look**: the small pictures of the first version of the game. Switched off inside a world, the new pictures come when you are back in the main menu.
- **Save battery** slows the processor down when the game does not need all of it.
- **Film camera** and **No HUD**: see *Filming*.

**Graphics...** has a page of its own. The world beside it changes at once, so you can compare.

| Preset | What it does |
| --- | --- |
| **Auto** (standard) | Everything on. In a place that is too much for the graphics chip it goes down step by step, and up again when there is room |
| **High** | Everything on, always |
| **Medium** | Sharp, without the small bumps on the blocks and without the dark edges of the screen |
| **Low** | A smaller picture and no extras, for the heaviest worlds |
| **Battery** | A sharp picture without the extras, at 30 pictures a second |
| **My own** | Comes by itself when you change one of the things below it: Picture, FPS, Block detail, Lamp glow, Clouds, Dark edges |

## Settings

`ux0:data/blockheads/settings.txt` (made at the first start; it explains itself): pictures a second, power, log detail.

`ux0:data/blockheads/controls.txt` is your layout of the buttons. Delete it to start over.

## Something goes wrong?

[Open an issue](https://github.com/Thousandsum4452/blockheads-vita/issues/new/choose). **It works much better with the log and a screenshot:** they show what went wrong, without them it is mostly guessing.

- **The log:** `ux0:data/blockheads/log.txt` is this run, `log.old.txt` the run before, `log.old2.txt` the one before that, and so on: ten are kept.
- **A screenshot:** hold the PS button and press START. You find the picture in the Photos app. A photo or a short video made with your phone is fine too.
- **What you did just before**, and how big your world is.

Never attach the APK or other files of the game.

## Uninstall or start over

- **Remove everything:** delete the app's bubble, then the folder `ux0:data/blockheads`. **Your worlds are in that folder** (`app`).
- **Update to a newer build:** just install the new .vpk over it; worlds and settings stay.
- **Prepare again:** delete the folders `lib` and `shaders` in `ux0:data/blockheads`.

## Questions

- **Can I play online?** No. This is single player only, and it never goes on the internet.
- **Can I buy time crystals?** Nothing can be bought here. The packs in the shop of the game cost nothing, and Double-Time is a switch: pause menu, **Options**, **Cheats**.
- **Can I use a world from my phone?** If you have its files: put the folder of the world, or a zip of it, in `ux0:data/blockheads/worlds`.
- **Does it need internet?** No.

## Thank you

This only exists because of the work of many others.

- **David Frampton (Majic Jungle Software)** made The Blockheads, and **Noodlecake Studios** brought it to Android. Thank you for a wonderful game! It is still in the [App Store](https://apps.apple.com/app/the-blockheads/id519596406) for iPhone and iPad.
- **[Harkavya](https://github.com/Harkavya/reviveheads)** got the same Android version running on new phones with *reviveheads*, and wrote down how. That showed which fixes the game needs at the start, and saved a lot of searching.
- **[Rinnegatamante](https://github.com/Rinnegatamante)** makes vitaGL and vitaShaRK, which draw every picture here, and ShaRKBR33D.
- **[bythos14](https://github.com/bythos14)** makes kubridge and SceShaccCgExt. Without kubridge the game's code couldn't run at all.
- **[TheFloW](https://github.com/TheOfficialFloW)** makes VitaShell, and showed with his ports that Android games can run on a Vita.
- **yifanlu** and the taiHEN developers, **the VitaSDK team**, **Eric Biggers** (libdeflate), and the people behind **FFmpeg, FreeType, libpng and zlib**.
- **Clammy_VI**, as the artist who's liberating this game from AI generated art.
- Everybody who tests and sends a log.

The full list with licences is in [THIRD-PARTY.md](THIRD-PARTY.md). These people didn't make or check Blockheads Vita. Please don't take problems with it to them.

Blockheads Vita is made by **Thousandsum4452**, with a lot of help from AI.

## Support the project

Blockheads Vita is free and stays free. If you want to support the work on it, you can do that on **[Patreon](https://www.patreon.com/thousandsum4452)**. It is a gift: nothing in the app is locked, and nobody gets anything extra. It goes to the maker of this port, not to the makers of The Blockheads.

## For developers

`make VITASDK=/path/to/vitasdk`, after building two libraries once. [docs/DEVELOPING.md](docs/DEVELOPING.md) has the steps, how it works, and the test setup that runs the game on a PC.

## Licence

Our own code is under the [MIT licence](LICENSE). The finished app as a whole is under the GNU GPL 3, because one of the libraries in it is: see [THIRD-PARTY.md](THIRD-PARTY.md).

**This is an unofficial, free fan project.** The Blockheads belongs to Majic Jungle Software and Noodlecake Studios. They didn't make or support this project. PS Vita is a trademark of Sony Interactive Entertainment. The icon, the logo and the background of the app are pictures of The Blockheads by Majic Jungle Software. No other pictures, code, sounds or files of the game are in this project.
