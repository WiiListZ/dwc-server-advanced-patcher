<p align="center">
  <img src="docs/logo.svg" alt="dwc-server-advanced logo" width="96" height="96">
</p>

# dwc-server-advanced-patcher

Client-side patches for **[dwc-server-advanced](https://github.com/WiiListZ/dwc-server-advanced)**, the open source replacement server for Nintendo Wi-Fi Connection. The server runs the online services; this repository builds the code that runs on the Wii and makes games connect to that server.

Mario Kart Wii's welcome popup follows the server's **Server → Settings → General** setting. When the owner turns the popup off, the server omits its message and current builds of this payload skip the popup. Rebuild and reinstall payload files after updating the patcher; previously installed payloads may still show their built-in welcome text.

> [!NOTE]
> This project is a fork of **[WiiLink24/wfc-patcher-wii](https://github.com/WiiLink24/wfc-patcher-wii)** (the WiiLink WFC Patcher) by the WiiLink team and contributors. Almost all of the code is theirs. It keeps their license, described in [License](#license).

## Contents

- [How it works](#how-it-works)
- [Changes from upstream](#changes-from-upstream)
- [Patcher GUI](#patcher-gui)
- [Requirements](#requirements)
- [Building](#building)
- [Using it with dwc-server-advanced](#using-it-with-dwc-server-advanced)
- [Checking that it works](#checking-that-it-works)
- [Repository layout](#repository-layout)
- [License](#license)

## How it works

The original Nintendo servers are gone. A game has to be patched to talk to another server, and the patch must stay small enough to type in as a Gecko code. So the patch is split into three stages. Each stage downloads the next one from your server.

```text
 Wii / Dolphin                                         dwc-server-advanced
 ─────────────                                         ───────────────────
 Stage 0  Gecko code, patched disc or launcher
          points the game at your domain  ── GET /w0 ──▶  payload/stage1.bin
 Stage 1  checks itself against a fixed hash
          asks for the game payload  ── GET /payload?g=<game> ──▶  payload/binary/payload.<game>.bin
                                                          signed on every request with
                                                          payload/private-key.pem
 Stage 2  checks the RSA signature, then patches
          the running game
```

| Stage | Directory | What it does |
|---|---|---|
| **Stage 0** | [`patch/`](patch) | The patch applied to the game. It replaces the Nintendo URLs with your domain, hooks the NAS login to run stage 1, and skips the GameSpy availability check. It is built as Gecko codes (`patch/build/*.txt`), one per game. |
| **Stage 1** | [`stage1/`](stage1) | A small loader that is the same for every game. Stage 0 downloads it from `/w0` (or `/w1`) and checks it against a hash, so it cannot be swapped. It downloads stage 2 and checks its RSA-SHA-256 signature before running it. |
| **Stage 2** | [`payload/`](payload) | One payload per game and version. It patches the running game: fixes for remote code execution bugs that other players or a server could exploit, support for the server's error messages and login popups, and general bug fixes. For Mario Kart Wii it also adds features such as Open Host and race reporting. |
| SBCM exploit | [`exploit/`](exploit) | Mario Kart Wii only. A QR2 packet that starts stage 1 inside a game that has no stage 0 patch. The server sends it during matchmaking, so unpatched clients that reach the server get patched on the fly. |
| Launcher | [`launcher/`](launcher) | A Wii channel/homebrew that boots a disc with the patches applied, as an alternative to Gecko codes. |

Every stage 2 payload is signed with the private key made by the build. Its public key is compiled into stage 1. A client only runs a payload signed with the matching key, so nobody else can serve code to your players.

## Changes from upstream

Based on upstream payload **0.3.1** ([`0d9d7a6`](https://github.com/WiiLink24/wfc-patcher-wii/commit/0d9d7a6)), which includes every upstream security patch, such as the fix for the stack overflow in `DWCi_GPRecvBuddyMessageCallback`. This fork adds:

- **Server-requested race end (Mario Kart Wii).** In the dwc-server-advanced panel, a moderator can choose **End race** on a room, and the server sends a QR2 match command (`0xFE`). The payload waits until the race has started and then calls the same function the game uses when the outcome is decided. The game shows its own message (*"Results have been determined. The race has ended."*, in its own language), then the results, and goes on to the next course selection with the same players. Nobody is disconnected. Players without the payload finish by themselves: the game ends their race about 30 seconds after the first player has finished. Each step is reported to the server as `wl:mkw_end_race`:
  - `waiting_for_race` when the race has not started yet;
  - `race_decided` when the race has ended on this console;
  - `finished` when the race is over for everyone;
  - `end_failed` when the game did not run the request within 5 seconds;
  - `not_in_race` when the command arrives outside a race.
- The message of the day is shown again whenever the server sends a new one.
- `misc/generate-key.py` works with Python versions that need an explicit byte order.
- `exploit/make-sbcm-patch.py` no longer crashes with a game filter (`-gRMCP`), and also accepts a full title ID (`-gRMCPD00`).
- `.gitattributes` keeps `*.sh` with Unix line endings, so `make.sh` runs in bash even when cloned on Windows.
- A desktop program in `gui/` that builds and installs the patches step by step and updates itself from GitHub (see [Patcher GUI](#patcher-gui)).
- WiiLink's CI workflows and release settings are removed.

Upstream sometimes adds more security patches. Merge [WiiLink24/wfc-patcher-wii](https://github.com/WiiLink24/wfc-patcher-wii) regularly so your players keep them:

```sh
git remote add upstream https://github.com/WiiLink24/wfc-patcher-wii.git
git fetch upstream
git merge upstream/main
```

## Patcher GUI

A desktop program for Windows, Linux and macOS that does everything on this page for you: it checks the tools, builds the patches, puts them on your server and gives you the Gecko code. No commands to type.

![The Build page of the patcher GUI](gui/screenshots/build.png)

### Getting started

1. Download the program for your system from the [latest release](https://github.com/WiiListZ/dwc-server-advanced-patcher/releases/latest) and put it in a folder of its own.
2. Open it and follow the six steps on the left. The button at the bottom right is always the next thing to do. When it cannot be used yet, the text beside it says what is missing.

| Step | What you do there |
|---|---|
| **1 Requirements** | Click **Download patcher files** to get the source of the patches, or choose the folder where you cloned this repository. The page lists the tools the build needs and has a button to fix each one that is missing. |
| **2 Server** | Enter your domain. **Test connection** checks the DNS name, port 80 and the files the games ask for. Then say where the server runs: on this computer, or on another one. |
| **3 Signing key** | Nothing: the first build makes the key. You can replace it here if someone else got hold of it. |
| **4 Build** | Choose **All games**, **Mario Kart Wii** or a single title, and click **Build**. The page shows how far it is. If it fails, it shows the first error. |
| **5 Install** | Click **Install** to copy the patches into the `payload/` folder of your server. For a server on another computer, **Save files** makes a folder to upload in its panel, under **Server → Files**. |
| **6 Gecko codes** | Search your game by title, region or ID, and copy its code into Dolphin or your cheat manager. |

A step with a green check is done. A yellow or red mark says what needs attention, for example *Build again* after you changed the domain.

| | |
|---|---|
| ![Requirements](gui/screenshots/requirements.png) | ![Server](gui/screenshots/server.png) |
| ![Signing key](gui/screenshots/keys.png) | ![Install](gui/screenshots/install.png) |
| ![Gecko codes](gui/screenshots/gecko.png) | ![Updates](gui/screenshots/updates.png) |

### Updates

**Updates**, at the bottom left, looks for new releases on GitHub when the program starts and every six hours. It shows the release notes and installs the new version from there. There are two parts, in this order:

1. **The program.** Click **Update now**, then **Restart now**. The download is compared with the `checksums.txt` of the release, and the program is only replaced when it matches.
2. **The patcher files** the patches are built from. Click **Update files**. Your signing key and settings stay. Files that change are first copied to `backup/v<old version>/`, so your own changes are not lost. A folder cloned with Git is updated with `git pull` instead.

Then build and install the patches again. If the release notes say that the Gecko codes changed, copy the new one and delete the old one in Dolphin.

> [!NOTE]
> Version 1.0.6 and older cannot update themselves. Download the new program once by hand and put it in place of the old one: it keeps using the same settings.

### Good to know

- **It runs the real `make.sh`**, through WSL or MSYS2 on Windows and bash on Linux and macOS, so the result is the same as building by hand. The Build page shows the exact command, and **Show output** what it prints.
- **The first download** of the patcher files needs `curl` and `tar`, which Windows 10 and newer, macOS and most Linux systems have. It never overwrites a file that is already in the folder.
- **After changing the domain** the next build starts from scratch and keeps your signing key. The Install step refuses patches that were built for another domain.
- **A server on the same PC.** `localhost` alone is not enough, because the games look for names such as `nas.localhost` and `gpcm.gs.localhost`. The Server page has a **Copy hosts entries** button; paste them into the hosts file with administrator rights. See the server's [local setup guide](https://github.com/WiiListZ/dwc-server-advanced/blob/main/docs/LOCAL_SETUP.md).
- **A server in your network.** Use a name such as `wfc.home.arpa` and point it to the server's address, together with the [names under it](https://github.com/WiiListZ/dwc-server-advanced/blob/main/docs/HOSTNAMES.md). An IP address does not work, because the games put `nas.` in front of it.
- **HTTPS certificates** are made by the server, in **Server → Settings → HTTPS** of its panel. See the [HTTPS certificate guide](https://github.com/WiiListZ/dwc-server-advanced/blob/main/docs/HTTPS_CERTIFICATES.md).
- **Settings** are saved in `patcher-gui.ini` next to the program. Game titles come from a bundled [GameTDB](https://www.gametdb.com/Wii/Downloads) catalog and work offline.

### Building the GUI

You only need this to change the program: every [release](https://github.com/WiiListZ/dwc-server-advanced-patcher/releases) has ready-made ones. It is written in C++ with [Dear ImGui](https://github.com/ocornut/imgui). CMake downloads the libraries (Dear ImGui 1.91.8 and GLFW 3.4) with fixed checksums.

**Windows** (Visual Studio 2022 or newer with *Desktop development with C++*):

```bat
gui\build-windows.bat
```

It produces `gui\build\dwc-patcher-gui.exe`, a single program without extra DLLs.

**Linux** (CMake 3.20+, a C++20 compiler and the X11/OpenGL headers, for example `sudo apt install cmake g++ libgl-dev xorg-dev`) and **macOS** (Xcode command line tools and CMake):

```sh
cmake -S gui -B gui/build -DCMAKE_BUILD_TYPE=Release
cmake --build gui/build
ctest --test-dir gui/build
./gui/build/dwc-patcher-gui
```

Command line options:

- `--page <requirements|server|keys|build|install|gecko|updates>` opens a page;
- `--run` starts that page's main action (server test, build, install or update);
- `--scale <number>` sets the size of the interface, for example `1.5`, instead of the one of your display;
- `--screenshot <file.bmp>` saves the window to a file and exits, without showing the window.

The fonts in `gui/assets/fonts/` are [Geist](https://github.com/vercel/geist-font) (SIL Open Font License) and icons from [Lucide](https://lucide.dev) (ISC License). `gui/tools/generate_fonts.py` makes the reduced files from the original ones.

## Requirements

- **Python 3.11+** with the `cryptography` module (`pip install cryptography`)
- **devkitPPC** from [devkitPro](https://devkitpro.org/wiki/Getting_Started), with the `DEVKITPPC` environment variable set
- **The domain your server is reachable on** (for example `wfc.example.com`). Stage 0 contains it, so the game connects to `naswii.wfc.example.com`, `gpcm.wfc.example.com` and so on. See the server's [docs/HOSTNAMES.md](https://github.com/WiiListZ/dwc-server-advanced/blob/main/docs/HOSTNAMES.md) for the DNS records.

On Windows, build from WSL or the devkitPro MSYS2 shell.

## Building

The [Patcher GUI](#patcher-gui) does this for you. By hand:

```sh
git clone https://github.com/WiiListZ/dwc-server-advanced-patcher
cd dwc-server-advanced-patcher
DOMAIN=wfc.example.com
./make.sh --all -- -j8 -DWWFC_DOMAIN=\"${DOMAIN}\"
```

`--all` builds the payloads, stage 1 and the patches, and makes a new key pair if there is none yet. Other options:

| Option | Builds |
|---|---|
| `--keys` | A new key pair. `misc/private-key-OUT.pem` is the private key; the public key is copied to `include/wwfcPayloadPublicKey.hpp` |
| `--payload` | Stage 2 payloads into `dist/binary/` |
| `--stage1` | `dist/stage1.bin` |
| `--patch` | Gecko codes into `patch/build/` |
| `--exploit` | Mario Kart Wii SBCM packets into `exploit/sbcm/` |
| `--clean`, `--clean-keys` | Remove build output or the keys |

To build everything including the Mario Kart Wii exploit:

```sh
./make.sh --all --exploit -- -j8 -DWWFC_DOMAIN=\"${DOMAIN}\"
```

Output:

```text
dist/
  private-key.pem              signs the payloads (keep it secret)
  stage1.bin                   stage 1
  binary/payload.<game>.bin    stage 2, one per game and version
exploit/sbcm/payload.RMC*.bin  Mario Kart Wii SBCM packets (with --exploit)
patch/build/*.txt              Gecko codes for players
```

> [!WARNING]
> `dist/private-key.pem` and `misc/private-key-OUT.pem` are your signing key. Anyone who has them can run code on your players' consoles. Never commit them (`.gitignore` excludes them) and keep them only on the server. `misc/private-key-dev.pem` is the public development key from upstream and must not be used for a real server.

Keep the same key between builds. With a new key, every stage 1 and payload must be rebuilt and redeployed together.

## Using it with dwc-server-advanced

1. **Install the server** and finish its setup wizard: see the [dwc-server-advanced README](https://github.com/WiiListZ/dwc-server-advanced#installation). Point your domain's DNS records at it.

2. **Copy the build into the server's `payload/` directory.** It sits in the server's data directory, next to `config.yml`: `/var/lib/dwc-server-advanced/payload` with the Linux installer, `./data/payload` with Docker, or the folder you run the binary from.

   ```sh
   SERVER_DATA=/var/lib/dwc-server-advanced
   mkdir -p "$SERVER_DATA/payload/sbcm"
   cp -r dist/. "$SERVER_DATA/payload/"
   cp dist/stage1.bin "$SERVER_DATA/payload/stage1v1.bin"  # Gecko patches request /w1
   cp exploit/sbcm/*.bin "$SERVER_DATA/payload/sbcm/"   # Mario Kart Wii only
   ```

   The server expects this layout:

   ```text
   payload/
     private-key.pem
     stage1.bin
     stage1v1.bin
     binary/payload.<game>.bin
     sbcm/payload.RMC*.bin
   ```

   `private-key.pem` and the files in `binary/` must come from the same build, or clients reject the payload.

3. **Configure the server** in **Panel → Server**, or in `config.yml`:

   ```yaml
   payloadServerAddress: ""        # empty: this server serves and signs /payload itself
   allowNoSSLCheatClients: false   # true only for local Dolphin tests with NoSSL codes
   ```

   Set `payloadServerAddress` only if another service answers `/payload`. The server reads `/w0` from `payload/stage1.bin` and `/w1` from `payload/stage1v1.bin`.

4. **Give players the patch.** They can use the Gecko code for their game from `patch/build/` (with a USB loader, Riivolution or Dolphin's cheat manager). They can also use a disc or the launcher built from it. Mario Kart Wii players who already reach your server through DNS get patched during matchmaking by the SBCM exploit.

5. **Restart is not needed.** The server reads the files on every request. Replace them whenever you rebuild.

The server's [docs/PAYLOADS.md](https://github.com/WiiListZ/dwc-server-advanced/blob/main/docs/PAYLOADS.md) covers the client modes (NoSSL, server-injected, external payload server), the HTTPS certificates and troubleshooting.

## Checking that it works

```sh
curl -I http://nas.wfc.example.com/w1         # 200 means Gecko stage 1 is served
curl -I http://nas.wfc.example.com/w0         # 200 means SBCM stage 1 is served
```

Then connect with a patched game. In the dwc-server-advanced panel, **Live** lists the player, and for Mario Kart Wii it marks patched clients with **Payload**. The player's profile says *Payload features active*. If the game shows an error code instead, look it up on the server's `/errors` page.

Common problems:

- **Payload rejected, or the game freezes after login**: `private-key.pem` does not match the payloads or stage 1. Copy the whole `dist/` from a single build.
- **Mario Kart Wii disconnects when entering Worldwide**: the client is already patched by a NoSSL code and also receives the SBCM exploit. Use one method only (see the client modes in docs/PAYLOADS.md).
- **Game cannot connect at all**: check the DNS records and that `-DWWFC_DOMAIN` matches the server's domain.

## Repository layout

```text
patch/      Stage 0: Gecko code generator
stage1/     Stage 1: downloader and signature check
payload/    Stage 2: game payloads (security fixes and features)
exploit/    Mario Kart Wii SBCM matchmaking exploit
launcher/   Disc launcher channel
include/    Shared headers, including the payload public key
misc/       Key generation and address search tools
gui/        Patcher GUI (C++, Dear ImGui)
gamedefs.csv  Addresses of every supported game and version
make.sh     Build script
```

## License

Unless a file explicitly states otherwise, everything in this repository is licensed under a custom BSD-style license, detailed in the [LICENSE](LICENSE) file. The purpose of this license is to allow easy integration into permissively licensed projects, while requiring strict attribution to discourage implementation into the existing closed-source, proprietary environment.

The above license may not be compatible with copyleft licenses such as the GPL. For this reason, this software is also made available under the GNU General Public License version 2 (or any later version). You may choose the terms of the above license or the GPL, but not both. A copy of the GPL version 2 is available online at: https://www.gnu.org/licenses/gpl-2.0

Original work © the WiiLink team and contributors ([WiiLink24/wfc-patcher-wii](https://github.com/WiiLink24/wfc-patcher-wii)). This project is not affiliated with or endorsed by Nintendo or WiiLink.
