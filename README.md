<div align="center">
  <img src="docs/scattah/logo.png" width="140" alt="Scattah Studio logo">
  <h1>Scattah Studio</h1>
  <p><b>The floor is your canvas.</b></p>
  <p>A free music workstation for making beats on your Mac, laid out like FL Studio: Channel Rack, Piano Roll,
  Playlist and Mixer, plus an Ableton-style clip launcher and a simple one-window mode. Opens your FL Studio,
  Ableton Live and FL Studio Mobile projects.</p>
  <p><a href="../../releases/latest"><b>Download for Mac (Intel)</b></a></p>
</div>

<p align="center"><a href="https://scattah.github.io/Scattah-Studio-DAW/#hear"><img src="docs/app-glass-s.webp" width="820" alt="Scattah Studio: neon tracks, the flame playhead, the live visuals and the Sk@H bar"></a></p>
<p align="center"><a href="https://scattah.github.io/Scattah-Studio-DAW/#hear"><b>Hear beats Sk@H made</b></a> · <a href="CHANGELOG.md">What's new</a></p>

## Install on a Mac

1. Open **[Releases](../../releases/latest)** and download `Scattah-Studio-…-macos-intel.dmg`.
2. Open the `.dmg` and drag **Scattah Studio** into **Applications**.
3. Open it once. macOS blocks it the first time because it isn't from the App Store: go to
   **System Settings › Privacy & Security** and click **Open Anyway**. After that it opens normally.

## What's inside

* **Pattern layout** (the FL Studio workflow): Channel Rack, Piano Roll, Playlist and Mixer
* **Clip-launch layout** (the Ableton Live workflow) and a **simple one-window layout**; switch in *View › Layout style*
* Opens **.flp**, **.als**, **.flm**, **.dawproject** and MIDI; saves back to FL Studio, Ableton Live, DAWproject and MIDI
* **Sk@H**, the AI producer that runs on your Mac: beats, whole songs, sample flips, mixing and vocals
  from plain words. "Make a beat for this acapella" keeps your voice whole. Free, with no online service
* **Sk@H Studio**: create songs, upload audio, extend, replace a part, remix, stems, covers
* Built-in instruments and effects; hosts **VST3**, **CLAP** and **Audio Units**
* **MIDI controllers** such as pad controllers and keyboards
* **2027 theme**: liquid glass and neon, a flame playhead and live visuals; or the classic red Scattah theme
  (change it in *Options › Theme*)

## How new versions are built

Every push to `main` is built on a Mac by GitHub Actions (*Actions › Build Scattah Studio for Mac*) and the `.dmg`
is published under **Releases**, where the app's own update check finds it. The first build takes a few hours.

## Licence

Scattah Studio is made by **Mohammed Osmani** in Toronto. It is free software under the
[GNU Affero General Public License v3](LICENSE); the full source code is in this repository. Open-source credits:
[NOTICE.md](NOTICE.md) and [THIRD_PARTY.md](THIRD_PARTY.md).
