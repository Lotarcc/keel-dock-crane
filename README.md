# Dock crane

**A working crane for the dock at Depot A in The Last Caretaker. Climb in, sit down, and move the shipping containers.**

![The dock crane](docs/images/crane.jpg)

Under each of the two big gantries at the dock hangs a crane with a glass cab. You walk in through the door, sit down and work the sticks. Lower the spreader onto a container, pick it up, and stack it where you like. Whatever is inside or on the roof comes along.

- Drive it from the seat, or from outside with a free camera.
- A screen in the cab shows the picture of the hook camera, also at night.
- The hook lines itself up when you are close, so you do not need steady hands.
- Lights, wiper, horn, cupboard and emergency stop all work.
- It runs on the power of the warehouse. If that fails, the brakes hold the load.
- Moved containers stay moved after you save and load, as long as the mod is on.

It is a mod for [Keel](https://github.com/Lotarcc/keel-tlc), tested with the Steam version of the game, build 0.12.0.656598 (Update 8).

## Install

1. Install [Keel](https://github.com/Lotarcc/keel-tlc#install) 0.9.2 or newer. When the main menu of the game has **MODS**, it works.
2. Download `DockCrane-<version>.zip` from the [Releases page](https://github.com/Lotarcc/keel-dock-crane/releases) and close the game.
3. In Steam, right-click the game, then **Manage**, then **Browse local files**. Unpack the zip there, so that its `Voyage` folder joins the one you see.

**The warehouse needs power first.** The cranes hang on its supply: connect its outlet with a cable, and they run.

Go to the dock at Depot A, climb the leg of a gantry, walk to the platform on top and take the ladder down to the landing beside the cab. Press **E** to open the door and **E** again to get in.

## Controls

| Key | In the cab | From outside |
|---|---|---|
| W / S | arm out / in | away / towards you |
| A / D | swing the arm left / right | left / right |
| Space / Ctrl | raise / lower the hook | the same |
| Q / R | turn the hook | the same |
| Left mouse | use what the dot points at; otherwise pick up or let go | pick up or let go |
| Shift | faster | the same |
| Mouse, wheel | look around | look around, zoom |
| V | go outside | back to the cab |
| E | get out | get out |

The [manual](docs/manual.md) explains the cab, picking up containers and all settings.

## Before you save

- Containers you moved stay moved **only while this mod is on**. If you save with it off, they go back to where the game put them. After switching it on again, load your save again before you save.
- Loose things you placed inside a container keep their new place. Furniture that belongs to the original map returns to its old spot after loading.
- A save made while a container hangs on the hook puts it back where you picked it up. So put it down first.

Keel copies your saves when the game starts. [How to go back to an older one](https://github.com/Lotarcc/keel-tlc/blob/main/docs/players/saves.md).

## Remove it

Close the game and delete the folder `Voyage\Binaries\Win64\keel\mods\DockCrane`. To switch it off for a while, use **MODS** in the main menu.

## Is it safe?

This mod contains a `.dll`, so it is an ordinary program with full access to your PC. That is true for every mod of this kind. You can read its source here, and the download is built from it by GitHub. [How to check a download](https://github.com/Lotarcc/keel-tlc/blob/main/docs/players/safety.md#check-your-download).

The developers of the game do not support modded games. Report problems with the crane [here](https://github.com/Lotarcc/keel-dock-crane/issues/new/choose), never to them.

## How it is made

Most of the code was written with AI tools. The project is directed, reviewed and tested in the game by its maintainer; the source, the tests and the build are open so that you can judge the result yourself.

The crane model is our own; a script in this repository makes it. The mod contains no file of the game: paint, sounds and the ladder are used from the game you have installed.

If you want to make a mod like this, [How it works](docs/how-it-works.md) walks through the ideas. [Contributing](CONTRIBUTING.md) says how to build it, and [the changelog](CHANGELOG.md) what changed.

## Licence

[MIT](LICENSE). This mod is unofficial. It is not affiliated with or endorsed by Channel37 Ltd or Epic Games. "The Last Caretaker" is a trademark of Channel37 Ltd. Unreal is a trademark of Epic Games.
