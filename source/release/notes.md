**New in 1.0.14** (ULTRA, except for the far land)

- **Single footprints instead of a trail:** left and right, set down when that leg stands on the ground, and the sound of your step comes with them. Animals and other players leave theirs too. Seen from the side they have real depth.
- **Snow and sand are pushed aside:** what you tread down rises round the print, and deep drifts go to both sides when you walk through.
- **Loose leaves under trees:** whoever walks through kicks them up. They fly, rock down and stay where they land.
- **Real fur:** animals up close have strands of hair instead of dots, and the wool of sheep curls.
- **Fixed: snow, sand and leaves were blurry and grainy** while you moved.
- **Fixed: ice far away stayed bright blue** in the haze.
- **Snow and wetness stay on capes and on held things** as they do on the body.
- **Far land, in every look:** hills of grass show earth with a green edge again, no longer stretched green.

**New in 1.0.13** (the version before, all of it in ULTRA)

- **Snow, sand and fallen leaves lie in piles.** They drift against walls and smooth the steps between layers of snow. Your feet sink in, and footprints and trails stay for a while. It only looks that way, the blocks and the way you move stay the same. "Snow Drifts & Leaves" in Advanced Graphics switches it off.
- **Puddles** grow while it rains, mirror the sky and dry up slowly afterwards. Steps and jumps throw rings.
- **Fixed: the "ghost" of your arm and of blocks in water.** The ground that they hide now looks exactly like the rest.
- **Fixed: grass under trees had another colour in the rain**, with a hard edge at every block.
- **Water:** its light and colour change smoothly, no longer block by block.
- **Fixed: particles in the air left trails** when you moved.
- **Fixed: a blurry pane with straight edges** over far land when you looked down from high up.
- **Finer details up close** on snow, sand and leaves, also on players and mobs. The earth of grass blocks no longer looks like grass, and frost at the edge of the screen looks like ice.

**New in 1.0.12**

- **ULTRA is much faster where many things glow:** in a cave full of glow berries the light needs less than half the time on the graphics card, at night in a village and in a forest it is faster too. It looks the same. Counts from 3 rays per pixel on the most.
- **No more dark or bright lines in the sky** when you look around, after the time of day was set, or after lightning.
- **Rain and thunder from high up** look right: no hard line at the horizon, no pattern in the sky, no dark specks in the haze. In thunder you see less far. No stars shine through rain.
- **Drops on water stay where they land.** They went along with the player like a pattern.
- **Snow and wetness on players and mobs lie where they fell.** Arms and legs no longer turn white all at once when they swing.
- **A click on the name of a screenshot in the chat** opens the picture in your image viewer, as in Minecraft.

**New in 1.0.11**

- **Weather in ULTRA:** real drops and flakes instead of stripes, splashes on the ground, dry under roofs. Every biome has its own: blizzards, sandstorms, downpours, petals in the wind. In thunder, squalls shake leaves, grass and lanterns. It only looks that way, nothing in the game changes. Can be switched off ("Real Rain & Snow").
- **Much faster at large distances:** land beyond 32 chunks gets simpler shapes with the real pictures of its blocks. At 128 chunks the graphics card needs about a third less time when you look over the land, and the land a third of the memory. Plants and fences are left out that far away. In your own worlds, in every look; "Simple Far Land" in Advanced Graphics switches it off.
- **ULTRA: no more hard outline of hazy land.** Far land now goes over into the sky behind it, in fog and storms too.
- **Capes are cloth** in FABULOUS and ULTRA: they swing, trail and settle when you run, jump, fall or swim. FAST and FANCY keep Minecraft's movement.
- **Zoom has settings** (Accessibility): hold or toggle, the starting zoom, remember the last zoom, smooth or at once.

**New in 1.0.10**

- **Fixed: your own skin** is now there in your own worlds (hand, F5, inventory) and on the friends page.
- **Fixed: the mouse** is no longer taken when you minimize another program.
- **Fixed (ULTRA): the outlines in water** round blocks, your arm and the lower edge of the picture, and the cut-off shadow of your own body.
- **New: zoom.** Hold C, and turn the mouse wheel to go nearer or farther. Another key can be chosen in the key binds or in the accessibility settings.
- **New: 3D skin layers** (Advanced Graphics, off at first): hats, jackets and sleeves stand out from the body.
- **ULTRA looks better:** clouds throw shadows, hills and forests far away do too, mirrors and water show creatures and items with their real pictures, and the grain in soft sun shadows on your hand and on the ground is gone while you move.
- **Resource packs in the LabPBR format** (ULTRA and FABULOUS): the relief, shine, metal and glow of their blocks. New, and so far only tried with a small pack of our own.
- **Block clouds** can be seen from above in ULTRA.
- **Faster:** at 128 chunks the drawing takes about half the time it took, most of all while flying. Rooms with many torches need about a third less of the graphics card in ULTRA.

**New in 1.0.9**

- **Fixed: "Bundled server failed to start" after an update.** When the launcher was paused or closed during the last minute of an update, it later offered "Play" although the files for own worlds were still the old ones. Now it finishes the update first, and it repairs copies where this has already happened. No world was damaged by it.

**New in 1.0.8**

- **Mods, as a beta: Fabric (with Fabric API), NeoForge and Forge.** Choose one in the launcher (Settings) and put the mods into the folder. New blocks, items, creatures, fluids, effects, particles and sounds work, and so do the pages, keys, maps and displays that mods bring.
- How: your own Minecraft runs unseen beside MCUnreal and shows what the mods draw. It needs about 1.3 GB of memory more, and only when a mod wants it. Without mods nothing of it runs.
- Seen working: JEI, Jade, Xaero's Minimap, AppleSkin and Mod Menu with Fabric; JEI, Jade and Xaero's Minimap with NeoForge; Xaero's Minimap with Forge. Most other mods have not been tried.
- **Servers with mods can be joined** when you have the same mods in your folder.
- Will not work: mods that replace the renderer (Sodium, Iris, OptiFine), shader packs, and mods that change how Minecraft's own world or the player's hands look.
- **Fixed: Windows no longer asks at the first start whether MCUnreal may be reached from the network.** The game engine opened a port for its own measuring tools in every version so far. Now it can only be reached from your own computer.
- **Fixed: rain and snow could not be seen**, always in Performance Mode, and otherwise when you joined a world before the title screen was done preparing shaders.
- **Now all of our code that followed Minecraft's is written new. We said that about 1.0.7, and it was wrong:** more than a quarter was still open then. It is done now, the shaders included.
- Fixed: a small test hill (stone, dirt, gold) was drawn into every world near -470 70 263. It was never really there.
- Fixed: a crash with resource packs whose new models only use Minecraft's own pictures.
- Fixed: far land looks sharper, and the picture filter needs half as much work.

**New in 1.0.7**

- Fixed: a crash when many enchanted things came into view, black horse armour under a saddle, old menu pictures after a change of the resource pack, Tab and Enter pressing "Quit Game".
- Since 1.0.6 MCUnreal can only be played with an account that owns Minecraft: Java Edition.

New in 1.0.5: NVIDIA DLSS as a beta (Video Settings, Upscaler), for the realistic looks. NVIDIA and NVIDIA RTX are trademarks of NVIDIA Corporation. MCUnreal is not sponsored or endorsed by NVIDIA.

An update keeps your worlds, servers and settings. Only servers added in version 1.0.0 were lost, because that version never saved them.

Already have MCUnreal? Open its launcher and press "Update". Worlds and settings stay.

**Download `MCUnreal-Setup.exe` and open it.** It asks for the folder, brings the Minecraft Launcher when it is missing, shows you where to sign in and gets everything else by itself. The other two files are loaded by it; you do not need them.

- You need an account that owns **Minecraft: Java Edition**. Without it nothing is downloaded.
- 3 GB of space while it installs, about 1.2 GB afterwards. No administrator rights.
- MCUnreal never sees your password. [What is sent, and to whom](https://mcunreal.sommnas.org/privacy.html)
- Windows may warn before it opens the file, because it is not signed yet.
- If the download crawls, cancel it and start it again. GitHub sometimes hands out a slow line; the launcher changes to a faster one by itself.
- Nothing of Mojang is in these files: Minecraft's own files come from your Minecraft Launcher and from Mojang.

This is an early version, tried on one computer. Please report what goes wrong under [Issues](https://github.com/TTG24/mcunreal/issues).

Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.
