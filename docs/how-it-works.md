# How it works

This mod is also meant as an example of what is possible with [Keel](https://github.com/Lotarcc/keel-tlc). These are the ideas in it, and the places to look.

## The files

| File | What is in it |
|---|---|
| `src/DockCrane.cpp` | containers, moving, driving, saving, and the start of the mod |
| `src/rig.h` | what you see and hear: the model, its materials, lights, monitor and sounds |
| `src/reach.h` | where trolley and arm must be so that the hook is at a point |
| `src/body.h` | your character: walking in, sitting down, hands on the sticks |
| `src/fence.h` | the opening in the railing |
| `model/crane.obj` | the model, written by `source/crane.py` in Blender |
| `settings.ini` | everything a player can change |
| `config.ini` | where the cranes hang |

## Moving a container

Containers are scenery: the engine expects that they never move. The mod makes one movable when it is picked up. Before that it looks for everything loose inside and on the roof, and remembers where each thing is, seen from the container. When the container moves, they are put to the same place in it.

Before each step the mod asks the engine whether a box of the size of the load would hit something on the way (`blocked`). The crane does not use the physics simulation, so it cannot throw things around, and it stops exactly where it touches.

## The arm

`reach.h` is plain mathematics without a single engine type. That is why `tests/test_reach.cpp` can check it for thousands of points without the game: does the arm really end at the hook, and does it stay clear of the legs of the gantry?

If you write a mod, this split pays off quickly. What can be tested without the game is tested in a second.

## The look

The model uses the game's own materials, so the crane is made of the same worn steel as the gantry above it. `source/crane.py` lays the surfaces out so that they fit the game's sheet of painted steel, and `rig.h` sets the colours. Nothing of the game is copied into the mod: a path such as `/Game/...` names something that is loaded from the player's own installation.

`tools/clips.py` moves every part through its whole range and reports what it runs into. It found more mistakes than looking at the model did.

## Saves

The game asks each placed object whether its position belongs in the save, and containers say no. The mod answers yes for the ones that were moved (`remember_positions`). When a save is loaded, the game asks again, gets a yes, and puts the container to its saved place by its own means.

Nothing foreign is written into the save, so it still loads without the mod. The containers then stand where the game has them.

Two moments need care:

- **A save while a container hangs on the hook:** for that moment it is put back to where it came from. You do not see it.
- **A save while you sit in the cab:** the cab does not exist when the save is loaded. So the game is told that you stand on the walkway above.

## Power

Each room of the warehouse is a volume in the world that names the switches it waits for, and says whether they are on. The main switch is filled by the outlet outside while it gets electricity. `feel_power` looks for the hall, the one volume that waits for the main switch alone, and reads that answer. So the crane follows the game's own state and changes nothing in it. `power.h` has the part that reads the names.

## The railing

The game keeps large parts of its scenery without objects that one could ask for. The railing where the steps go through is one of them. `fence.h` finds it by its place in memory, and this is the only part of the mod that depends on such offsets. They were found by looking at the running game. Before it does anything, it checks that place, direction, size and number are the expected ones. If a game update moves them, the railing simply stays closed to the eye, and the rest of the mod works on.

## Try it from outside

While the game runs, `keelctl crane state` tells what the crane does. This needs `developer = true` below `[keel]` in `keel\keel.ini` and a restart of the game; [Keel's page about finding mistakes](https://github.com/Lotarcc/keel-tlc/blob/main/docs/authors/debugging.md#developer-mode) says more. `keelctl help` lists what else the command `crane` can do. It was made for testing, and it is a good way to repeat a problem exactly.
