# MCUnreal Launcher

Signs you in, checks that your account owns Minecraft: Java Edition, gets the game's files from Mojang when they are missing, and starts MCUnreal.

Not an official Minecraft product. Not approved by or associated with Mojang or Microsoft.

## For everyone: MCUnreal-Setup.exe

One file, nothing has to be installed before. It is the installer and the launcher in one.

| Step | What happens |
|---|---|
| Folder | The player chooses it (default: `%LOCALAPPDATA%\Programs\MCUnreal`). No administrator rights. 3 GB while it installs, 1.2 GB in the end. The launcher copies itself there and makes the shortcuts and the entry under "Installed apps" of Windows |
| Minecraft Launcher | Missing? "Install it" loads Mojang's own installer (`launcher.mojang.com`), checks that Microsoft has signed it, and opens it. When it is done, MCUnreal goes on by itself |
| First sign-in there | Bubbles show the way. Once the player is signed in, it closes for a moment, so that MCUnreal can be added to its list, and opens again |
| Play, once | The Minecraft Launcher gets Minecraft 26.4.1 with its Java and hands over the sign-in |
| Download | MCUnreal from the newest release on GitHub (`mcunreal.json` there: version, sizes, SHA-256). Nothing of Mojang is in it |
| Making the files | Minecraft's files are copied from the Minecraft folder or loaded from Mojang and made ready on the player's computer, about a minute |

A newer version is only named ("MCUnreal 1.1.0 is out"); it is loaded when the player presses "Update". Worlds and settings stay. "Uninstall" in the settings of Windows takes away exactly what was installed; worlds stay if the player wants.

**Making a release** (the maker's computer): `python launcher/setup/pack_setup.py dev/release/setup`, `bash dev/release/build.sh`, `bash dev/release/launcher.sh`, `python dev/release/make.py VERSION`. The last one looks through every file for things of Mojang, source code and private names. The three files in `dev/release/assets` belong to one GitHub release with the tag `vVERSION`. Afterwards try the real download: an empty folder with `launcher`, `mcunreal/Saved`, `mcunreal.home.json` (`{}`) and the exe, then `"MCUnreal Launcher.exe" --project FOLDER --check update`.

**Day and night:** the button beside the gear. At first it follows Windows. Light is day, dark is night, and the sun sets or rises in between.

## Start in the project folder

Double-click `MCUnreal Launcher.bat`. The first time it builds the launcher, which takes a few seconds.

To build it yourself: `build.bat`. It needs the .NET SDK 10, uses no packages and asks the internet for nothing.

## Sign in

Press **Play**. The first time, and when the sign-in has run out (after about a day), the Minecraft Launcher opens; press **Play** there once. It closes by itself, MCUnreal comes back, shows how far it is, and its own Play button starts the game.

- If you are not signed in there yet, the Minecraft Launcher shows its own Microsoft sign-in first. MCUnreal never sees your password.
- "MCUnreal" should already be picked beside the Play button. If not, pick it there.
- The first time, the Minecraft Launcher tells you that this is a modified version. That is right: it is ours.
- It then gets Minecraft 26.4.1, if it does not have it yet. MCUnreal uses those files too.

A sign-in lasts about a day; the Minecraft Launcher stays closed as long as it is good. When it has run out, Play asks once: sign in again, or play singleplayer without it. Singleplayer works for 30 days after the last check.

### How it works

It is the way mod loaders go. The Minecraft Launcher starts a version of ours and gives it what every version gets: name, id and access token. A small Java program (`bridge`) hands these to MCUnreal through its standard input and ends. MCUnreal asks Mojang whether the token is good, whether it belongs to that player and whether the account owns the game. Only then it is kept, sealed by Windows for your user.

The files with the accounts of the Minecraft Launcher are never opened. No clicks or keys are sent to it. After you pressed Play on MCUnreal there, it is closed with a normal close message.

### The guide over the Minecraft Launcher

While MCUnreal waits for the sign-in, it shows the next step right over the Minecraft Launcher: "Sign in here first", "Click here for Java Edition", "Choose MCUnreal here", "Press Play once". The rest of that window gets a soft shade, and clicks beside the lit place do nothing.

- **You make every click yourself.** MCUnreal never clicks or types there and passes no click on.
- **The shade lies only on the inside of that window.** You can always move, minimize or close it.
- **It goes away at once** when MCUnreal does not know the page, when another window opens or lies in front, while Microsoft asks for your sign-in in a window of its own, while files are loading, and when MCUnreal itself hangs.
- **"Stop guiding"** beside the bubble ends it for this sign-in. The three steps stay beside the window.

In the settings, "In the Minecraft Launcher": **Guide me** (this), **Only hints** (bubbles without the shade) or **Off**.

What it looks at:

- **When:** only between pressing Play here and the arrival of the sign-in, twice a second, and only while the Minecraft Launcher is in front.
- **What:** only the inside of the Minecraft Launcher's window, at its lines, colours and buttons. It does not read any text. If the sign-in page appears inside that same window, it is in this picture too.
- **What stays:** nothing. The picture is in memory for that moment and is wiped; only a few colours of the lit place are remembered until the next look. Nothing is saved, sent or logged.

### What is added to the Minecraft folder

| What | Where |
|---|---|
| The version | `versions/MCUnreal/MCUnreal.json` |
| The small Java program | `libraries/mcunreal/bridge/1/bridge-1.jar` |
| One profile, "MCUnreal" | `launcher_profiles.json` and `launcher_profiles_microsoft_store.json` |

All other entries stay as they are. A copy of the lists is put into `launcher/data/backup` first.

**To remove it:** Settings, "Remove MCUnreal" (in the project folder: "Remove from the Minecraft Launcher"). It says first what goes and what stays. Close the Minecraft Launcher before.

If you move the MCUnreal folder, press Sign in once: that corrects the path.

### Second way: a code, without the Minecraft Launcher

This needs an app id of MCUnreal's own. Only its maker gets one, once for all players:

1. Open the [Azure portal](https://portal.azure.com), then App registrations, New registration. Any name. Supported accounts: "Personal Microsoft accounts only".
2. In the new app: Authentication, "Allow public client flows", Yes, Save.
3. Ask Mojang to approve the app: <https://aka.ms/mce-reviewappid>. This can take some days.
4. Copy the "Application (client) ID" and paste it under Settings, "Sign-in by code". It is not a secret.

The id is saved in `launcher/app_id.txt`. As soon as that file is there, Sign in shows only the code and leaves the Minecraft Launcher alone. While Mojang has not approved the id, the launcher offers the Minecraft Launcher again. Keep the file with the launcher when you give it to others.

## What it does

| Step | What happens |
|---|---|
| Check | Does this account own the game, and who is it. Without the game nothing is downloaded |
| Files | Only when something is missing: about 660 MB. What the Minecraft Launcher already has is copied from there, the rest comes from Mojang's servers. Each file is checked by size and SHA-1. A broken download goes on where it stopped |
| Set up | `setup/build_content.py` makes the game's own files in `data/content`, in about 75 seconds |
| Play | The same start as `play.bat`, with your player name |

Everything the launcher keeps is in `launcher/data`. The sign-in is sealed by Windows for your user, in the form `signin.py` uses. "Sign out" deletes it.

## When the game crashes

The launcher shows a card. **Nothing is ever sent by itself.** With "Send a report" you first see the whole report, exactly as it would be sent, and can add a comment. "Don't send" throws it away.

A report goes only to the MCUnreal website, `https://mcunreal.sommnas.org/api/crash`, never to Epic. It contains:

| Part | What it is |
|---|---|
| `format`, `id` | The version of this form, and a random number made for this one report, so that you can name it on GitHub |
| `time`, `secondsPlayed` | When it happened (UTC, to the minute) and how long you had played |
| `game`, `launcher` | When this version of the game and of the launcher was built |
| `error` | The exit code, the place in the source code and, when its form is known, the error text |
| `callStack` | The last steps of the program: part, position, function, source file. At most 60 |
| `computer` | Graphics card, driver, DirectX or Vulkan, amount of memory, processor, Windows version |
| `settings` | Render distance, graphics preset, Fabulous Look |
| `log` | At most 40 lines of known, technical kinds: amounts of terrain, chunks, models and work, and texture and shader errors |
| `comment` | What you wrote yourself, at most 1,000 characters |

Not in it: your player name or those of others, account ids, tokens, chat, server or IP addresses, world names, where you were, your Windows user name, the name of your computer, or folders. The log is not cleaned up and sent; only lines whose whole form is known get in, and all others stay out. Your comment is your own text: things that look like addresses, folders or your own names are replaced by "[removed]", so please read it once more before you send it.

As with every website, the server sees your IP address while the report is being sent.

To add a new kind of log line: the list `Harmless` in `src/Report.cs`. A line that fits no form is left out.

## Settings

| Setting | Default |
|---|---|
| Memory for your own worlds | Automatic. "Choose" adds `-mc.world.ram=GB` to the start |
| Window | 1920 x 1080 |
| Graphics | DirectX 12. Vulkan and Performance (Mode) can be chosen; it is the same setting as in the game's Video Settings |
| While you play | The launcher gets small and comes back when the game ends |

## Setting up the files

`setup/build_content.py` makes them. For players it goes along compiled (`setup.bin`), with a small Python (`python`), and with small Java programs (`dump.jar`) that ask the real game for its values. They run with the Java the Minecraft Launcher brought along, so nothing has to be installed and nothing of Mojang is given away.

In an installed MCUnreal the finished files go into `mcunreal/Game/MCUnreal/Content/MCUnreal`. In the maker's own project folder they are never put into the game.

## Tests

`build.bat tests`, then:

| Test | Checks | Time |
|---|---|---|
| `python tests/home_tests.py` | A new player's PC, all made up: folder, Mojang's installer, first sign-in, download, setup, Play, update, bad downloads, removal | 3 minutes |
| `python tests/full_home.py FOLDER` | The real release files into a folder, with all of Minecraft's files; then `python dev/release/play.py FOLDER keys...` plays there on a desktop nobody sees | 2 minutes |
| `python tests/bridge_tests.py` | The way through the Minecraft Launcher, with a made-up Minecraft folder and a stand-in for that launcher | 1 minute |
| `python tests/guide_tests.py` | Bubble, shade, opening and "Stop guiding" over the stand-in's window | 2 minutes |
| `python tests/look_tests.py` | Whether each page of the Minecraft Launcher is told correctly, on drawn pictures from 100 to 200 percent | 5 seconds |
| `python tests/report_tests.py` | The crash report: what gets in, what stays out, and sending it to the stand-in | 3 minutes |
| `python tests/run_tests.py` | Sign-in by code, downloads, start of the game | 15 seconds |
| `python tests/run_tests.py full` | Also the whole setup of the files | 2 minutes |

They use a stand-in server on this computer and a made-up account, and never touch the real Minecraft folder. Their windows stay off the screen. While the launcher is open, set `LAUNCHER_BIN=bin-new` for building and testing; its own folder `bin` is in use then. A switch the program does not know ends it at once.

After a change in `bridge/src`, run `bridge/build_bridge.bat`.

## Not tested

- **Mojang's real installer and a really new Minecraft Launcher.** The PC this was made on has it already. Only the address and the signature on the real installer were checked.
- The program is not signed: Windows SmartScreen warns about it.
- Sending a report to the real website, and a report of a real crash while playing.
- **The shade over the real Minecraft Launcher.** The bubbles have been seen there. The shade was tested on a stand-in window, and the recognition also on four pictures of the real one (version 3.47.2).
- The pages nobody has seen for this yet: signed out, the notice about modified versions, and while it downloads. They are expected to look a certain way; if they look different, there is no shade, and the three steps appear.
- The guide after a change of the Minecraft Launcher's look. Then the three steps appear too.
- The code sign-in and the downloads with the real servers. The sign-in through the Minecraft Launcher has worked for real.
- Opening a new MCUnreal window when you press Play in the Minecraft Launcher while MCUnreal is closed. In real use this goes through the Windows Explorer; the test goes a shorter way.
- Other PCs, the classic (not Microsoft Store) Minecraft Launcher, a real 150 or 200 percent screen, and use with a screen reader.
