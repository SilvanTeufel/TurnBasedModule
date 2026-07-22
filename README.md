# TurnBasedModule — Unreal Engine Plugin Source Files

This repository contains the source files for the **TurnBasedModule** Unreal Engine plugin. If you are
in need of the full plugin project, including example blueprints and levels, you're in the right place.

TurnBasedModule adds **turn-based gameplay** on top of the **RTSUnitTemplate** plugin: teams take
turns, and only the active team's units may move, attack, and cast. Everything is
**server-authoritative** and replicated, so it works in single-player, listen-server, and
dedicated-server multiplayer.

> **Requires the [RTSUnitTemplate](https://www.fab.com/listings/4a251276-1063-41b2-b443-f02d75cd610d)
> plugin** and its dependencies (**GameplayAbilities**, **MassGameplay**, **MassAI**). Enable all of
> them in your project. TurnBasedModule only *calls* RTSUnitTemplate's public API — it does not modify it.

## Features

- **Real turn-based flow** — each turn, every inactive team's units are frozen (`CanMove` / `CanAttack`
  disabled) and the active team is unfrozen, turning RTSUnitTemplate's always-on Mass combat AI *into*
  the turn mechanic.
- **Per-turn movement budget** — each unit may travel a limited distance per turn.
- **Per-turn action pool (Mana)** — a unit's Mana is its action-point pool, restored each turn
  (full / partial / none). GAS/Mana-costed abilities integrate automatically — no hard dependency.
- **Win / lose** — elimination, optional turn limit decided by score, surrender, and draw handling, all
  replicated so late-joiners and spectators see the outcome.
- **AI / human-less teams** — a team with no human controller takes short automatic turns.
- **Turn HUD** — turn timer, End-Turn button, a "YOUR TURN / TEAM X'S TURN" transition overlay, plus
  tab-targeting, marked-target reticle, and mouse-over feedback.

## Download Link for the Full Plugin Project

If you require a download link for the complete plugin project, please send an email to
[info@teufel-engineering.com](mailto:info@teufel-engineering.com), and I will provide you with a Google
Link containing the plugin content, example blueprints, and levels.

## Usage

With these source files, you can create a plugin on your own and replace the existing source folder. To
set up:

1. Right-click on the Project File.
2. Choose "Generate Visual Studio Project Files".
3. Compile the plugin in the Unreal Engine Editor.
4. Once successfully compiled, you can create blueprints from these classes.

Quick start once compiled:

1. **GameMode** — set your map's GameMode to **`BP_TBSGameMode`** (subclass of `ATBSGameMode`). It
   installs `ATBSGameState`, which hosts the turn director (`UTBSTurnGameStateComponent`).
2. **PlayerController** — use **`BP_TBSPlayerController`** (subclass of `ATBSPlayerController`) and set
   its `TBSHUDWidgetClass`.
3. **Units** — add a **`UTBSUnitComponent`** to any unit Blueprint that should have a movement budget.
4. **Teams** — set **`ExplicitTeamIds`** on the GameMode, or leave it empty to auto-gather. Team **0**
   is the spectator team by default.

Remember, if you purchase the plugin from the Fab Store, it already includes example blueprints and
levels for a more seamless setup.

## Documentation

For a detailed understanding of the classes, refer to the documentation available at
[wiki.teufel-engineering.com](http://wiki.teufel-engineering.com). I am trying to keep the documentation
updated regularly.

## ⚖️ License & Usage (Source-Available)

This repository operates under a **Dual-Licensing Model** (Free for Non-Commercial / Paid for
Commercial).

* **Free for Non-Commercial Use:** You can download, fork, modify, and use this plugin entirely for free
  in your personal, educational, and non-monetized projects.
* **Paid for Commercial Use:** If you plan to sell your game or monetize it in any way (including
  microtransactions, ads, or Patreon), you **must** purchase a commercial license from the official Fab
  Store.

**⚠️ Important Restriction for all users:**
Regardless of whether you use the free or paid tier, **you are strictly prohibited from reselling or
redistributing this source code (unmodified or modified) as a standalone plugin, asset pack, template,
or development tool.** For the complete legal terms, please read the [LICENSE](LICENSE.txt) file included
in this repository.

---

© 2026 Silvan Teufel — Teufel-Engineering.com. All rights reserved.
