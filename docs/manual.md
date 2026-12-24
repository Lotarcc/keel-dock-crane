# Manual

## Getting in and out

Climb the leg of the gantry, walk to the platform on top and take the ladder down to the landing beside the cab. The railing of the game is opened where the steps go through it, and closed again when the mod is off.

Press **E** at the door to open it, and **E** again to get in. The open door is the only way in. Your character walks in and sits down, and the seat turns to the controls.

**E** in the cab gets you out. If the crane is in the way, it folds first. It will not do that while a container hangs on the hook: put it down before you leave.
While somebody drives, the ladder is up.

## Power

The cranes get their electricity from the warehouse. While the warehouse is not connected, you can climb in and sit down, but nothing moves, and the lights, the horn and the monitor stay dark. To connect it, bring a cable with electricity to the outlet of the warehouse and pull its lever. Then the rooms wake up, and the cranes with them.

If the power fails while you work, the brakes hold everything where it is. The emergency drive is slow and can do two things: **lower** a hanging container, so that you can let it go once it stands, and **fold** the crane when you get out.

Would you rather have cranes that always run? Switch off **Needs power** in the settings.

## In the cab

Point the dot in the middle of the screen at something and click:

- the door and the cupboard
- the monitor, to see the hook camera on the whole screen
- the wiper and three light switches
- the buttons for pick up, folding the crane, horn, speed and emergency stop

The hook camera also shows a small picture in the corner of the screen, in the cab and outside. At night, with the work light off, it switches to a dim night picture.

## Moving a container

1. Drive the hook over the container and lower it.
2. When you are close, the spreader lines itself up and settles between the four corners.
3. Click. A pin slides into each corner, and the container is yours.
4. Raise it, drive, turn it with **Q** and **R**, lower it, and click again to let go.

By default the crane lets go only when the container stands on something.

Out of reach are the few containers between the legs of the gantry, and everything inside the warehouse.

## Settings

Change them in the game under **MODS**, **Settings**, or in Keel Manager, or write your own values into `keel\config\DockCrane.ini`. They work at once.
The names of all settings and what they do are in the mod's own `settings.ini`. Do not change that file itself, because the next version replaces it.

For example:

```ini
[speed]
# how fast the arm swings, in degrees per second
slew = 45

[options]
# no picture in the corner of the screen
monitor_on_screen = false
```

Key names are those of Unreal: `E`, `SpaceBar`, `LeftShift`, `LeftMouseButton`, `F5`.

The mod's `config.ini` says where the two cranes hang. You can add more in your own file, wherever two beams run next to each other: copy a `[crane1]` section, call it `[crane3]`, and change the numbers. `power` is the name of the switch that feeds it; leave that line out, and it always runs. The new crane hangs there after the next start of the game.

If the game is slower while you drive, set `monitor = false`. The picture of the hook camera is the most expensive part: the scene is drawn a second time for it, about 1.5 ms per frame on the PC it was measured on.

## Switching the mod off and on

Moved containers stay in their new places only while the mod is on.

- **Off:** if you save now, the containers go back to where the game put them.
- **On again:** if a world is already loaded, **load your save again before you save**. The game has put the containers to their old places meanwhile, and the next save would keep them there. Keel shows a message about this.

The safe way is to switch the mod in the main menu, before you load a save.

## If something is stuck

- **The crane stops for no visible reason.** Something is in its way. Raise the hook and try again.
- **A container is somewhere it should not be.** Switch the mod off in **MODS** and load your save: it is back where the game put it. But do not save then, or the places of all other containers are lost too. If you switch the mod on again, [load the save again first](#switching-the-mod-off-and-on).
- **You are standing in the air or cannot move.** Load your last save. If you saved in the cab or on the ladder, you start on the walkway of the gantry above it, because the cab is not part of the game's own map.

If it happens again, please [tell us](https://github.com/Lotarcc/keel-dock-crane/issues/new/choose), with `keel.log`.
