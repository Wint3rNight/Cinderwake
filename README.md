# Cinderwake

A souls-like boss fight in Unreal Engine 5.8, written in C++. You're a fast sword fighter. He's a 3.7 m floating executioner with a hammer. One arena, one boss, two phases.

The whole fight works, from waking him up to killing him. Menus, settings, key rebinding, gamepad support and saved records are in too. I'm still tuning it from playtests, and it needs proper sound and music before I put up a build.

## How he fights

He has nine moves in phase one and twelve in phase two. He picks by distance, angle, cooldowns and what you've been doing. He keeps a score for six habits, like dodging a lot, keeping away or healing from range, and leans toward the moves that answer them. He sees you a quarter of a second late, so he can't react to your button presses.

He chains moves into strings, but only with moves you've already seen on their own.

His soul attacks tear off part of your max health. Healing won't bring it back, you have to hit him for it.

## The code

The combat rules are plain C++ that runs without a level, so they're easy to test. Unreal components feed them input and carry out what they decide.

Attacks are data assets timed in seconds. The animation is posed from the same clock every frame, so it can't drift from the hit windows or hit-stop.

Good places to start, all in `Source/BossTest`:

- `Combat/HitResolver.cpp`: every hit goes through one function here
- `Boss/BossDirector.cpp`: how he picks his next move
- `Boss/BehaviourAnalyzer.cpp`: the habit scores
- `Boss/BossStateMachine.cpp`: owns his state, and times it out if he gets stuck
- `Player/PlayerActions.cpp`: what you can do and when

## Running it

The characters and arena pieces are Epic's free Paragon assets. They can't be redistributed, so you have to add them yourself.

1. Get these from Fab and add them to the project: Paragon: Sevarog, Feng Mao, Kwang, Aurora, and Agora and Monolith Environment.
2. Build with the editor closed. On Linux:
   ```
   <Engine>/Engine/Build/BatchFiles/Linux/Build.sh BossTestEditor Linux Development -Project="$PWD/BossTest.uproject"
   ```
3. Run `Scripts/build_borrowed_clips.py` once (the command is at the top of the file). It makes the retargeted and mirrored clips. Without it, some attacks won't play for either fighter.
4. Open `BossTest.uproject`.

## Controls

| | Keyboard | Gamepad |
|---|---|---|
| Light attack | LMB | RB |
| Heavy attack | RMB or F | RT |
| Charged heavy | LMB + RMB | RB + RT |
| Dodge | Space | B |
| Sprint | Shift | A |
| Guard | Q | LB |
| Heal | E | X |
| Lock on | Tab | R3 |

Guard just before a hit lands for a perfect guard. Everything can be rebound in the settings.

## Tests

There are about 370. Most check the rules on their own. Around 50 load the arena and play it with simulated input, including a bot that fights the whole boss and one that just mashes buttons.

```
UnrealEditor-Cmd BossTest.uproject -ExecCmds="Automation RunTests BossTest.;Quit" -unattended -nullrhi
```

## Licence

The code is MIT (see `LICENSE`). The Paragon assets belong to Epic Games. The Cinzel font is under the OFL.
