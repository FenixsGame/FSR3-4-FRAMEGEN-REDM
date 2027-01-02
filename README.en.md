# FSR 3/4 + Frame Generation for RedM

🇮🇹 [Versione italiana](README.md)

Brings **AMD FSR 4.1.2** to RedM in place of the game's FSR 2, and adds **frame generation** (AMD FSR 3.1.6) that works in borderless windowed mode.

[![Video: FSR 2 vs FSR 4 in RedM](https://img.youtube.com/vi/2LnoHz0ChbM/maxresdefault.jpg)](https://www.youtube.com/watch?v=2LnoHz0ChbM)

▶️ **[Watch the video](https://www.youtube.com/watch?v=2LnoHz0ChbM)**: FSR 2 vs FSR 4, the menu and frame generation.

> ## ⚠️ Read before installing
>
> - **This is an experimental project.** Use it at your own risk, with no warranty of any kind.
> - **Do not use it in Red Dead Online.** It replaces a game DLL: remove everything before you go online there, or you risk a ban.
> - Installing and removing are **manual**: always keep a copy of the original DLL (step 2).
> - Hobby project, **not affiliated** with AMD, Rockstar Games, Take-Two or Cfx.re. Trademarks belong to their respective owners.

## Requirements

- RedM, with Red Dead Redemption 2 for PC
- **Windows 11** (frame generation does not work on Windows 10) and the game set to **DirectX 12**
- Game in **borderless windowed** mode
- AMD Radeon card with up-to-date drivers

Tested in RedM on these setups:

| Graphics card | Processor | FSR | Frame generation |
|---|---|---|---|
| Radeon RX 7800 XT | Ryzen 7 5800X | 4.1.2 | yes |
| Radeon 760M (integrated) | Ryzen 5 8600G | 3.1.6 | yes |

The first one runs at 2560×1440 and 185 Hz, with Windows 11 and RedM build 1491. The second one was reported by a user, who went from about 60-65 to 90-100 FPS with FSR 3.1.6 and frame generation. Other cards and HDR have not been tested.

## Installation

Close RedM and RDR2 before you start.

### 1. Download the files

**From this repo:** download the ZIP from the [latest release](https://github.com/FenixsGame/FSR3-4-FRAMEGEN-REDM/releases) and extract it. You need the `copy-to-game` folder.

**From AMD's official repo** (FidelityFX SDK v2.4.0), these two DLLs. They are not included here:

- [amd_fidelityfx_upscaler_dx12.dll](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll) (58 MB, FSR 4)
- [amd_fidelityfx_framegeneration_dx12.dll](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll) (30 MB, frame generation)

### 2. Keep the original DLL

Open the **Red Dead Redemption 2** folder, the one with `RDR2.exe`. This is not the RedM folder.

Find `ffx_fsr2_api_x64.dll` and **rename** it to:

```
ffx_fsr2_api_x64_orig.dll
```

The name must be exactly this one: our DLL uses the original.

> If `ffx_fsr2_api_x64_orig.dll` is already there, the mod is already installed: **do not rename anything** and go to step 3.

### 3. Copy the files

1. Copy the **contents** of `copy-to-game` into the Red Dead Redemption 2 folder. If you are updating the mod, confirm the replacement.
2. Put the two AMD DLLs inside `fsr4_bridge`.

It should end up like this:

```
Red Dead Redemption 2\
├─ RDR2.exe
├─ ffx_fsr2_api_x64.dll          ← ours
├─ ffx_fsr2_api_x64_orig.dll     ← the original, renamed
└─ fsr4_bridge\
   ├─ amd_fidelityfx_upscaler_dx12.dll
   ├─ amd_fidelityfx_framegeneration_dx12.dll
   └─ frame_gen.ini
```

**Only want FSR 4, without frame generation?** Delete `frame_gen.ini`. The menu is then not available either.

**Coming from the first version?** Also delete the old `frame_gen.txt`, which is no longer used.

### 4. Set up the game

1. Turn off the **AMD Adrenalin metrics/overlay**: it has not been tested with this version yet and could crash the game. RivaTuner (RTSS) can stay open.
2. Start RedM.
3. In the graphics settings choose DirectX 12, borderless windowed and **FSR 2** enabled. The game will still call it FSR 2, but FSR 4 is doing the work.

## In game

| Key | What it does |
|---|---|
| **Ins** | Opens or closes the menu |
| **F10** | Turns frame generation on or off, for the current session only |

Frame generation starts by itself about a second after you enter the game world. A **counter** is shown in the top left corner, for example `85 → 167`: 85 real frames from the game, 167 shown on screen.

### Menu

![The mod's menu](docs/menu.en.png)

The arrow keys select and change entries, **Esc** closes. While the menu is open, the arrows, Enter and Esc do not reach the game.

| Entry | Values |
|---|---|
| Frame generation | On or off |
| FPS limit | Off, or Display: the game makes no more frames than your screen can show |
| FPS counter | On, off, or just a green dot |
| Counter position | The four corners of the screen |
| Sharpness | The game's own, or 0 to 100%. High values damage the image: start from 20-30% |
| FSR version | FSR 4 or FSR 3, from the next time you start the game |
| Language | IT or EN |

**FPS limit:** it follows your screen's refresh rate by itself. With frame generation on, it holds the game at about half of it (92 real FPS at 185 Hz), but never below 60. If you use it, turn off VSync and any other FPS limit in the game, RivaTuner and Adrenalin.

Your choices are saved in `%LOCALAPPDATA%\FSR3-4-FRAMEGEN-REDM\menu.ini`. Delete that file to go back to the defaults.

### Changing the keys

Open `fsr4_bridge\frame_gen.ini` with Notepad. Changes apply the next time you start the game.

| Entry | Values |
|---|---|
| `menu` | Key that opens the menu: `INS`, `HOME`, `END` or `F1` to `F24` |
| `tasto` (key) | Key that turns frame generation on and off: same values |

### Using FSR 3 instead of FSR 4

Open the menu, choose **FSR 3** and restart the game. No files to change: the AMD DLL also contains **FSR 3.1.6**. It is lighter, but the image is slightly less clean. Frame generation works the same way.

FSR 3.1.6 has been used in RedM on an integrated Radeon 760M, with frame generation on.

### How to check that FSR 4 is working

Press `Win + R`, paste `%TEMP%\fsr2_bridge.log` and open the file. You should find:

```
using FSR 4.1.2
```

With frame generation you will also find `FG ready` and `FG start`.

## Known issues

- The menu does not respond to the mouse.
- While frame generation is on, **the RivaTuner (RTSS) counter is not visible**: it stays underneath our images. Use the mod's own counter.
- **Halos or slight flicker** around the character, the crosshair and the HUD, mostly when turning the camera quickly.
- Frame generation costs about 2 ms of GPU time per frame on an RX 7800 XT.

| Problem | What to do |
|---|---|
| The log does not say `using FSR 4.1.2` | Check the file names, and that FSR 2 and DirectX 12 are enabled in game |
| The menu does not open | Check that `frame_gen.ini` exists and that the server does not already use the Ins key |
| The counter is missing | Check that it is on in the menu, then `frame_gen.ini`, borderless windowed mode and Windows 11. Finally press F10 |
| The game does not start or crashes | Remove the mod as explained below |

## Reporting a problem

There are two ways:

- **GitHub:** open a [new issue](https://github.com/FenixsGame/FSR3-4-FRAMEGEN-REDM/issues/new)
- **Discord:** open a ticket on [our server](https://discord.com/invite/ZXUBy2snJE)

**Collect the files before starting the game again.**

### What to upload

1. **The mod's log, always:** press `Win + R`, paste `%TEMP%` and take the file `fsr2_bridge.log`.
2. **If the game crashed:** the latest `CitizenFX_log_...` file from the `RedM.app\logs` folder. It is usually in `%LOCALAPPDATA%\RedM\RedM.app\logs`.
3. **If the problem is in the image:** a screenshot or a short video.

### What to write

- Graphics card, driver version and processor
- Windows version
- Screen resolution and refresh rate
- Mod version and FSR in use (4.1.2 or 3.1.6)
- Frame generation on or off
- Programs with an overlay that were open: RivaTuner, AMD metrics, Discord, Steam or others
- What you were doing when it happened, and whether it happens again

> GitHub is **public**. The RedM log may contain personal data, such as names and server addresses: if you would rather not show them, use a Discord ticket.

## Removal

With the game closed, in the Red Dead Redemption 2 folder:

1. Delete `ffx_fsr2_api_x64.dll`.
2. Rename `ffx_fsr2_api_x64_orig.dll` to `ffx_fsr2_api_x64.dll`.
3. Delete the `fsr4_bridge` folder.
4. If you like, also delete `%LOCALAPPDATA%\FSR3-4-FRAMEGEN-REDM`, which holds the menu choices.

If you lost the original, use the file verification in Steam, Epic or the Rockstar Launcher.

## How it works

1. The game loads `ffx_fsr2_api_x64.dll` believing it is FSR 2.
2. Our DLL translates the calls and hands them to FSR 4. If FSR 4 is not available, it uses the original FSR 2.
3. For frame generation it copies every finished frame, computes one in between with AMD's library, and shows them in a layer above the game window, through the Windows 11 presentation API.
4. The HUD is recognised by how it moves: if the camera turns and a pixel stays still, it is interface. Those pixels are taken from the real frame, so text does not wobble.

### Building it yourself

You need [Zig](https://ziglang.org/download/) (tested with 0.17.1) and an `sh` shell, for example Git Bash:

```sh
ZIG=/path/to/zig.exe sh src/build.sh
```

The result is `src/build/ffx_fsr2_api_x64.dll`.

| File in `src` | Contents |
|---|---|
| `shim.c` | The FSR 2 functions the game expects |
| `bridge.cpp` | Translation from FSR 2 to FSR 4 |
| `present.cpp` | Hook on frame presentation |
| `fg.cpp` | Frame generation and HUD protection |
| `menu.cpp` | Menu and counter lettering |
| `*test*` | Test programs |
| `sdk/` | AMD FidelityFX SDK headers, MIT licence included in each file |

## Licence

Our code and our DLL are under the [MIT licence](LICENSE). The files in `src/sdk` belong to AMD, with their MIT licence included in each file.

## Credits

FSR 4, FSR 3 and the FidelityFX SDK are made by [AMD](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK). The two AMD DLLs must be downloaded from their repo and are covered by [their licence](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/license.md).
