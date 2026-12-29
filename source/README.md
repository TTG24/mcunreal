# MCUnreal: the source code

The code of MCUnreal: a client for Minecraft: Java Edition 26.4.1 (protocol 779) in C++ for Unreal Engine 5.9, and its launcher.

**Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.**

| Folder | What is in it |
|---|---|
| `mcunreal/Source/mcunreal` | The game |
| `mcunreal/Source/MCTerrainGpu` | Drawing on the graphics card: terrain, creatures, the realistic looks, Performance Mode |
| `mcunreal/Shaders`, `mcunreal/Config` | Shaders and settings |
| `mcunreal/Tools` | Scripts that make the game's data from your own copy of Minecraft, and the part that runs your own worlds on Mojang's server program |
| `launcher` | The launcher and installer |
| `release`, `pack` | How a release is built and checked |

[DESIGN.md](DESIGN.md) explains how it is built.

## Nobody plays without owning Minecraft

- The launcher asks Minecraft's own service before every start whether the signed-in account owns Minecraft: Java Edition: [`launcher/src/Account.cs`](launcher/src/Account.cs), `Resume` and `Check`.
- The game asks again itself, before its title screen: [`MCAccount.cpp`](mcunreal/Source/mcunreal/Private/Net/MCAccount.cpp), `MCOwner_Ask`. No answer counts as no. Without a yes there is no title screen, no world of your own and no server.
- There are no offline names. You play under the name Mojang gives for your account.
- The password is typed on Microsoft's own page or in the Minecraft Launcher, never here. Sign-ins are sealed by Windows and go only to Microsoft, Xbox and Minecraft services.
- The maker's automatic tests ask a stand-in on the same computer instead of Mojang. The file that allows it (`MCTestDoor.h`) is not in this folder and not in any release; `release/make.py` stops a release that contains it, and `release/owner.py` tries to get past the check.

## What is not here

- Anything of Mojang: textures, sounds, texts, models, and the tables made out of them. [NOT_HERE.txt](NOT_HERE.txt) lists the missing files, so this folder does not build as it is.
- The plugins of NVIDIA (DLSS) and Intel (XeSS). They come from their makers.
- Paths of the maker's computer are replaced by neutral ones.

The code is copied here from the working folder with every release.
