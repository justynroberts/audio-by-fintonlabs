# Audio by Fintonlabs

One small app that installs the Fintonlabs plug-ins and keeps them up to date: [Tenet](https://github.com/justynroberts/tenet), [Sawhenge](https://github.com/justynroberts/sawhenge), [Struay](https://github.com/justynroberts/struay), [Dark Creatures](https://github.com/justynroberts/dark-creatures), [Lothlorien](https://github.com/justynroberts/lothlorien), [Amen](https://github.com/justynroberts/amen), [Headcase](https://github.com/justynroberts/headcase), [Windscale](https://github.com/justynroberts/windscale), [Minim](https://github.com/justynroberts/minim), [KickAss](https://github.com/justynroberts/kickass) and [Clinkey](https://github.com/justynroberts/clinkey).

[ChordBlueprint](https://github.com/justynroberts/ChordBlueprint) left the app in 1.6.0. A copy you already have stays where it is and keeps working, but it is no longer updated or listed here; get it from its own repository.

Tick what you want and press Install. It downloads each plug-in, puts it where your music software looks, and can fetch the piano samples Struay plays.

**[Download for Mac](https://github.com/justynroberts/audio-by-fintonlabs/releases/latest/download/Audio-by-Fintonlabs-macOS.dmg)** (macOS 11 or newer, Apple silicon or Intel). Open the disk image and double-click the app.

**[Download for Windows](https://github.com/justynroberts/audio-by-fintonlabs/releases/latest/download/Audio-by-Fintonlabs-Windows.exe)** (Windows 10 or newer, 64-bit). It is not code-signed yet, so Windows says "Windows protected your PC": choose More info, then Run anyway.

## Updates

With "Keep my plug-ins up to date automatically" ticked, the app checks this repository's latest release every four hours and updates the plug-ins you already have. It never adds one you did not choose, and it waits while music software is open. The only thing it contacts is GitHub, and it sends nothing about you. Untick the box and press Save to stop it.

Every update list is signed, and each download has to match it. On a Mac each plug-in must also carry Fintonlabs' Apple signature. Anything that does not check out is refused.

| | Mac | Windows |
|---|---|---|
| Plug-ins | `~/Library/Audio/Plug-Ins` | `C:\Program Files\Common Files` |
| Struay's samples | `~/Library/Application Support/Struay` | `%APPDATA%\Struay` |
| Settings and `updates.log` | `~/Library/Application Support/Fintonlabs` | `%APPDATA%\Fintonlabs` |

## Build and test

```
cmake -B build && cmake --build build -j8
scripts/test-install.sh "build/Installer_artefacts/Release/Audio by Fintonlabs.app/Contents/MacOS/Audio by Fintonlabs" <older feed> <newer feed>
```

## Making a release

1. Put the new versions in `products.json`, and have each plug-in's notarised image in `../dist`.
2. `scripts/package-mac.sh` signs and notarises this app.
3. The Windows build workflow on each repository's `windows-build` branch builds and tests that plug-in, and here this app. Put their zips in one folder. (`scripts/build-windows.ps1` does the same on a Windows PC.)
4. `scripts/make-feed.py <empty folder> --windows <windows-out>` collects the downloads and signs the list with two keys in the Mac's keychain. `fintonlabs-update-key-2` is the one the app trusts: without it no update can ever be sent to people who already have the app, so keep a backup of it. `fintonlabs-update-key` is the first key, replaced in 1.4.0, and is there only so that older copies can still update themselves.
5. Attach everything in that folder to one GitHub release here. Installed copies pick it up within four hours.

## Credits

Built with [JUCE](https://juce.com). Signatures by [Monocypher](https://monocypher.org). Typeface: Archivo, SIL Open Font License. Salamander Grand Piano by Alexander Holm, CC BY 3.0.
