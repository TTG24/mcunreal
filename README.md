<div align="center">

<picture>
  <source media="(prefers-color-scheme: light)" srcset="assets/banner-light.webp">
  <img src="assets/banner-dark.webp" width="100%" alt="MCUnreal: a blocky coast with a lighthouse and a small sailing boat">
</picture>

**The player's side of Minecraft: Java Edition, written new in C++ for Unreal Engine.**<br>
Made by one person with the help of AI. **[Download for Windows](https://github.com/TTG24/mcunreal/releases/latest/download/MCUnreal-Setup.exe)**, always the newest version.

[![Open the website](assets/button-website.svg)][site]
[![What works](assets/button-works.svg)][works]
[![Privacy and sign-in](assets/button-privacy.svg)][privacy]
[![Questions](assets/button-questions.svg)][questions]

</div>

## Three looks

| Normal | Fabulous | Ultra |
|:---:|:---:|:---:|
| ![A village on a steep coast in even light](site/img/village-normal-768.webp) | ![The same village with sun and shadows](site/img/village-fabulous-640.webp) | ![The same village with ray traced light and waves](site/img/village-ultra-768.webp) |
| Copies Java's picture | Sun, shadows, bounced light, water and sky | Light by ray tracing, waves, wind, mist |

All three are in the game. The pictures were taken in it on 28 December 2026, at the same spot.

## Pictures

| A new world | Creatures on the test floor | 128 chunks of view |
|:---:|:---:|:---:|
| ![River landscape](site/img/game-river-640.webp) | ![Many creatures on a stone floor](site/img/game-mobs-640.webp) | ![Snow and ice to the horizon](site/img/far-snow-640.webp) |
| **Mangroves**, Ultra | **Village at night**, Ultra | **The End**, Ultra |
| ![Mangroves in front of a mountain](site/img/ultra-mangrove-640.webp) | ![Village lit by torches](site/img/ultra-night-640.webp) | ![Dark towers under a purple sky](site/img/ultra-end-640.webp) |

## State of the project

| Part | State on 28 December 2026 |
|:---|:---|
| **Parts of Java 26.4.1 that exist** | All 1,507. This counts whether a part exists, not whether every detail is the same |
| **Render distance** | Up to 128 chunks in your own worlds, 32 elsewhere |
| **Fabulous look** | In the game, still being polished |
| **Performance Mode** | In the game: a small renderer of our own, about 1,350 instead of 740 frames per second on one computer with an RTX 5090 |
| **Ultra** (ray tracing) | New in the game, tried on one graphics card so far |
| **Unreal Engine** | No longer needed to run the game. It is a program of its own since 28 December 2026 |
| **Launcher and sign-in** | Signs in through the Minecraft Launcher, on the maker's computer so far. Mojang's approval for sign-in by code is still open |
| **Download** | [MCUnreal-Setup.exe](https://github.com/TTG24/mcunreal/releases/latest/download/MCUnreal-Setup.exe) for Windows 10 and 11. You need an account that owns Minecraft: Java Edition |

## Your account

- **No password here.** You sign in on Microsoft's own page or in the official Minecraft Launcher.
- **You must own Minecraft: Java Edition.** Mojang is asked before every start, by the launcher and again by the game. Without a yes nobody plays, not even singleplayer. Game files come only from Mojang's servers or your own Minecraft folder.
- **Your sign-in stays with you.** It is kept encrypted on your computer and goes only to Microsoft, Xbox and Minecraft services. No ads, no payments, no tracking.

[All of it in plain English][privacy]

## What is in this repository

| Here | Not here |
|:---|:---|
| The source code of the game and the launcher, in [`source`](source) | Any file of Mojang's, and the tables made out of them that our program is built with |
| The website, in [`site`](site) | |
| The finished program, under [Releases](https://github.com/TTG24/mcunreal/releases) | |

---

<div align="center">

Published by TTG24. [Contact][contact]

**NOT AN OFFICIAL MINECRAFT PRODUCT.<br>NOT APPROVED BY OR ASSOCIATED WITH MOJANG OR MICROSOFT.**

</div>

[site]: https://mcunreal.sommnas.org/
[works]: https://mcunreal.sommnas.org/#works
[privacy]: https://mcunreal.sommnas.org/privacy.html
[questions]: https://mcunreal.sommnas.org/#questions
[contact]: https://mcunreal.sommnas.org/privacy.html#ask
