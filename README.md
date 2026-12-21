<div align="center">
  <img src="docs/scattah/logo.png" width="140" alt="Scattah Studio logo">
  <h1>Scattah Studio</h1>
  <p><b>The floor is your canvas.</b></p>
  <p>A free music workstation for making beats on your Mac, laid out like FL Studio: Channel Rack, Piano Roll,
  Playlist and Mixer, plus an Ableton-style clip launcher and a simple one-window mode. Opens your FL Studio,
  Ableton Live and FL Studio Mobile projects.</p>
  <p><a href="../../releases/latest"><b>Download for Mac (Intel)</b></a></p>
</div>

<p align="center"><img src="docs/scattah/wallpaper.jpg" width="640" alt="Scattah Studio's red wallpaper"></p>

## Install on a Mac

1. Open **[Releases](../../releases/latest)** and download `Scattah-Studio-…-macos-intel.dmg`.
2. Open the `.dmg` and drag **Scattah Studio** into **Applications**.
3. Open it once. macOS blocks it the first time because it isn't from the App Store: go to
   **System Settings › Privacy & Security** and click **Open Anyway**. After that it opens normally.

## What's inside

* **Pattern layout** (the FL Studio workflow): Channel Rack, Piano Roll, Playlist and Mixer
* **Clip-launch layout** (the Ableton Live workflow) and a **simple one-window layout**; switch in *View › Layout style*
* Opens **.flp**, **.als**, **.flm**, **.dawproject** and MIDI; saves back to FL Studio, Ableton Live, DAWproject and MIDI
* Built-in instruments and effects; hosts **VST3**, **CLAP** and **Audio Units**
* **MIDI controllers** such as pad controllers and keyboards
* **Scattah theme**: red accents on a maroon black, with the Scattah wallpaper behind the workspace
  (change it in *Options › Theme*)

## How new versions are built

Every push to `main` is built on a Mac by GitHub Actions (*Actions › Build Scattah Studio for Mac*) and the `.dmg`
is published under **Releases**, where the app's own update check finds it. The first build takes a few hours.

## Credits and licence

Scattah Studio is made by **Mohammed Osmani**. It is built on **[LYNX SHARE](https://github.com/Ka1-S/LYNX-SHARE)** by Ka1-S and its contributors,
with Scattah Studio's own name, disc logo, splash screen, colours and wallpaper. Like LYNX SHARE, it is free software
under the **GNU Affero General Public License v3** (see [LICENSE](LICENSE)); the full source code is in this
repository. LYNX SHARE's own README, with its full feature list and documentation, is
[README-LYNX-SHARE.md](README-LYNX-SHARE.md). Third-party components and their licences: [THIRD_PARTY.md](THIRD_PARTY.md).
