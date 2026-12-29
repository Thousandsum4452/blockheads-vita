# What's new

Every version up to 0.9.0 was made in three days, 22 to 24 December 2026.

## 0.12.4

Graphics (0.12.4)
- A page of its own in Video options, with presets: Auto, High, Medium, Low, Battery (sharp, no extras, 30 pictures a second) and My own. Picture size, FPS, block detail, lamp glow, clouds and dark edges can each be set.

Camera (0.12.4)
- **Camera stays**, a switch in Controls, Options: send him to bed, to a workbench or to other work far away, and the camera stays where you left it.

Smoother
- New ground is made ready before it comes into view, on another processor. (0.12.4)
- The dark of places you have not explored is drawn with a few large shapes instead of thousands of small ones. (0.12.4)
- Digging near the edge of what you have explored no longer stops the picture for each square. (0.12.0)
- The world behind an open menu is no longer drawn where nobody sees it. (0.12.3)
- The big map opens without a stop: its pictures are read a few at a time. (0.12.2)
- A world that was opened once opens quicker the next time, above all a wide one. (0.12.3)
- The sky is only painted where you can see it: that was switched off on real Vitas by a wrong test. (0.12.0)

Small helps
- Pressing the PS button saves at once. (0.12.3)
- **Menu clock**: the time and the battery on top of the player menu, off at first. (0.12.0)
- The info line has moved from Controls to Video options. (0.12.0)
- The worlds folder also finds worlds in folders inside folders, and zips in a folder. (0.12.3)

The first start after this update takes longer: three new effects are prepared, once. If something behind a menu looks wrong, add the line `behindmenu=draw` to `ux0:data/blockheads/settings.txt` and tell us.

## 0.11.4

Smoother in large bases
- The buttons around the world (the portraits and your slots) are only drawn anew when something on them changes.
- The sky is only painted where you can see it. A wall that breaks has the background behind it in the same moment.

Repaired
- "Classic look" can be switched off everywhere: inside a world and in the main menu, as often as you like. (0.11.3)
- FPS 30 / 60 works at once while you play. Before, it only counted after a restart. (0.11.3)
- The short stop after closing a menu is gone, and the first sign opens quicker. (0.11.3)
- Menus opened from the main menu no longer say "PAUSED". (0.11.3)

If something looks wrong, add a line to `ux0:data/blockheads/settings.txt` and start again: `sky=first` paints the sky as before, `hud=each` draws the buttons as before. Please tell us too.

## 0.11.2

Menus
- The new menus answer at once. They are drawn by the graphics chip now, as the game's own menus are.
- They have the sounds and the movement of the game's own buttons.
- New pictures of the Vita's buttons, and a softer edge around the hints at the bottom.

Repaired
- Switching "Classic look" off inside a world no longer closes the game. The new look comes when you are back in the main menu.
- A locked time of day stays what it is everywhere in the world. It could be night at a locked morning in some parts of it.

## 0.11.1

Repaired
- Stick speed can be changed with the buttons.
- "Standard" on the Controls screen brings the arrows on the screen back.
- With food in his hand, the first press of X already counts.
- A tap just above the arrows on the screen works. Their touch area was much larger than what you see.
- A world can no longer be opened while a backup of it is being put back.
- "Noon" when it is noon already no longer skips a day.

Smoother
- Work in the background lets the game go first, which should shorten the small stop at every save.
- Small sounds are read while a world loads, not the first time they are heard.
- Pictures of windows take up to 30 MB less video memory, and are drawn quicker.

## 0.11.0

Menus
- Options in the look of the game: audio, video, cheats, time and weather, and custom rules in worlds that have them. The Controls screen has the same look, and the pop-ups and the help too. The wheel in the main menu opens them as well.
- A new backup menu, step by step. You can go back to a backup now: your world becomes as it was then, and how it is now is saved first. A backup is made by itself before a world gets custom rules.
- Search in the chest with every item.

For films, or just for a nice view
- Time of day and weather for each world, with a lock. A time-lapse of a day in 20 seconds.
- No HUD: nothing on the screen but the world. Hold SELECT and press START.
- A film camera: slow, even, and it stays where you leave it. Hold SELECT and press Triangle.

Small helps
- An info line at the top: clock, battery, place, the way to the portal, pictures a second.
- Button hints that go away by themselves.
- STORE ALL can put in only what the chest already has some of.
- The world is saved when the battery is nearly empty.

Repaired
- The game could stop with a crash after Classic look was switched, because the large pictures were in memory twice.
- A custom rule you changed while creative mode was on was lost when you switched creative mode off.
- The glow of a selected row no longer lies over the title of a list.

## 0.10.4

By touch and with buttons
- Drop an item on another one with your finger: they change places, also between you and a chest.
- Tap the hand and use the buttons: they are for the inventory now, and Circle closes it. In creative mode the chest with every item opens with it.
- "Blockhead D-pad" switched off in the game's options stays off. It came back after walking with a stick.
- A chest you opened with a button stays open when you touch the screen.
- An item dragged between you and a chest onto a full slot no longer falls on the ground.

New look
- Button hints with new signs, on a blue bar, with a choice how transparent they are.
- The icon, logo and background of the game.
- A page with credits. Artist: Clammy_VI.
- The whole number of crystals on the character page.

## 0.10.3

- Every world you opened took 2 MB of memory that never came back. Repaired.
- Triangle in the inventory: chest first, then clothes, then between gold and blue slots.
- Round touch buttons beside the inventory. THROW AWAY stays on for several items until you press DONE.
- A Blockhead no longer stands still after a chest was open.
- Signs: 3 lines of 12 letters, so that all of it fits on the sign.
- Rails show in the white box while your Blockhead is on his way.
- Settings and logs are written in the background, and ten logs are kept.

## 0.10.2

- Faster drawing: it runs on a second processor of the Vita, and the effects that fill the screen cost less.

## 0.10.0 and 0.10.1

- Busy places are faster. Saving and loading are spread out, so that they stop the game less.
- Effects are prepared on the first start. A workbench you place is there at once.
- With buttons: portals, Blockheads on the map, the jet pack, trains, and painting the sides of blocks.
- The whole tutorial was played by touch alone, and everything that got in the way was repaired.

## 0.9.1

- Long messages of the tutorial no longer open the keyboard, as if they were signs. New players got stuck at "Sweet! Now you're going to need tools." Your world is fine: install this version over the old one and go on.

## 0.9.0

The first version online. Played on a real Vita without a crash; text on signs was checked there too.

- Creative mode: the chest with every item has eight pages, and your own slots and baskets are open beside it.
- What you explored is kept when you close the app from the home screen.
- Text you type on signs is kept.
- *Pause when idle*: after 1 minute, after 5 minutes, or never.
- A stack of blocks you carry shows the block, not only its number.

## 0.8.0

- Creative mode for each world.
- A BACKUP button for every world.
- Blockheads go on working while the Vita sleeps, as they already did when the game was closed.
- Doors no longer leave a dark patch on the wall beside them.
- Played on a real Vita without a crash: 50 to 60 pictures a second in a normal world.

## 0.7.0

- Quick draw: L and R only stop at the gold slot of each basket.
- Workbench windows are always whole on the screen, at every camera distance.
- Saving and rebuilding the ground happen on the Vita's other processor cores.
- Help and Credits work.

## 0.6.0 and 0.6.1

- The right stick moves the camera, with a speed slider.
- No more lines between blocks.
- Worlds open in about half the time, and the game starts 7 seconds sooner.

## 0.5.0

- Everything can be done with touch alone or with buttons alone.
- The big map works.
- The marker no longer flies away after the Vita has slept.

## 0.4.0

- A folder for adding and sharing worlds.
- A less sharp picture when a world is too heavy, and sharp again when it is not.
- Ladders, and no more stop when a wall block breaks.

## 0.3.0

- Inventory, chests, workbenches and menus with buttons, and a line that says what each button does.
- Saving goes on in the background.

## 0.2.0

- Playing with the sticks and buttons.

## 0.1.0 to 0.1.2

- The game starts, with touch and sound.
