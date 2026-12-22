# GTA VI Self Radio & Radio Subtitles

[简体中文](README.md) · **English**

**Switch languages** — Open **Ctrl+Alt+7 → 语言 / Language** and choose **English** with the left or right arrow. The mod starts in Simplified Chinese. Changes apply immediately and persist across sessions. In RadioManager, click **简体中文 / English** at the bottom left of the main list. The manager follows the plugin until you choose a language there.

[Download](https://github.com/Rxdey/radio-subtitles-mod/releases/latest) · [Installation](#installation) · [Internet radio guide](docs/network-radio.en.md) · [Development](https://github.com/Rxdey/radio-subtitles-mod/blob/main/DEVELOPMENT.md)

## Features

- **Self Radio** adds a station to the existing wheel in vehicles and on headphones. Play your own music or listen to live stations. Customize its name, icon and playback order.
- **RadioManager** lets you discover, preview and organize streams. MP3, AAC and HLS are supported.
- **Built-in radio and podcasts** show a single line of dialogue or three scrolling lines of lyrics with song and artist details. English mode shows the source text alone, including dialogue recorded in other languages. Lines without source text are skipped. Chinese mode retains bilingual lyrics where available. Local LRC files and stream metadata always keep their original language.
- **Police radio** shows dispatch, officer and air unit messages above the lyrics. English mode uses the original dispatch text and recorded lines where matched. Brackets indicate an event summary.

The mod matches subtitles locally without a microphone or online speech recognition.

![English interface showing Ni Le Cabe with three lines of Spanish lyrics](docs/screenshots/ep_en.png)

English mode keeps lyrics in the language of the recording. Here, the song is in Spanish.

### Police radio is experimental

<details>
<summary>View a police dispatch and officer reply in Chinese mode</summary>

![Police messages above Self Radio lyrics](docs/screenshots/ep_compressed.png)

</details>

Dispatch is blue, officers orange and air units green. The last three messages fade out in order. Background calls may be inaudible. Only the latest one appears in a separate row above the pursuit. Some messages can be missed or attributed to the wrong speaker.

Under **Subtitles**, turn off **Police radio (beta)** or just **Background calls**. **Background opacity** defaults to 50%. At 0%, the text remains visible.

## Installation

Tested on Windows x64 with Xbox Series build 1.0.2.1. Use a launcher with native mod support and [ViceHook 0.10.1 or later](https://github.com/0x000NULL/vicehook/releases). Follow the [ViceHook setup instructions](https://github.com/0x000NULL/vicehook/blob/main/docs/INSTALL.md). The ZIP includes the mod and its companion files. Supply the launcher, loader and ViceHook separately. Other mods can share an existing compatible ViceHook installation.

1. Exit the game and RadioManager. Enable native mods in your launcher.
2. Extract the release ZIP into the launcher root and merge the `mods` folder. Check for `mods/radio-subtitles.asi` and `mods/self-radio/`.
3. Start the game and look for the version and settings shortcut after gaining control. Stock subtitles work immediately. If the menu is in Chinese, press **Ctrl+Alt+7** and select **语言 / Language**.

For upgrades, close both programs, extract over the existing files and restart the game fully. Insert cannot replace a resident module. Your settings, favorites, library cache and custom icon are kept. Back up `mods/self-radio/` before migrating, plus `mods/self-radio.sqlite` if you still use a legacy index.

## Self Radio

![In-game settings with Language selected](docs/screenshots/menu_compressed.png)

### Internet radio

Open `mods/self-radio/RadioManager/RadioManager.exe`. Save a station from **Discover** or use **Add station**. Only checked favorites appear in game. Drag a handle to reorder stations. If the game is running, choose **Internet radio → Reload stations**. Enable Self Radio, change **Source** to **Internet radio** and select it on the wheel. No scan or background application is required.

![RadioManager discovery page](docs/screenshots/radio%20manager.png)

Live streams can provide artist and title information. Synchronized lyrics are unavailable. See the [RadioManager guide](docs/network-radio.en.md) for proxies, custom streams, groups and connection tests.

### Wheel controls

Keep the wheel open with Self Radio selected. Turning the radio off disconnects a live stream. Tuning back in rejoins the live broadcast.

| Action | Keyboard | XInput |
| --- | --- | --- |
| Previous song or station | Comma | LT |
| Next song or station | Period | RT |
| Switch between local and live | Page Down | X |

### Local music

1. Open **Ctrl+Alt+7 → Local music → Music folder** and choose a folder.
2. Select **Scan**. Subfolders are included by default. You can close the menu while scanning.
3. When the scan finishes, select **Self Radio** on the wheel. Rescan after editing files, tags or lyrics. **Rebuild index** ignores cached results.

MP3, OGG (Vorbis), FLAC, WAV, M4A, MP4, AAC and WMA are supported. Except for Vorbis, codec availability depends on Windows Media Foundation. Unplayable files are skipped.

Any filename works. The mod reads audio tags by default, falling back to the filename and a blank artist. Place `Song.mp3` beside `Song.lrc`. Two lines with the same timestamp can display together. Missing or invalid lyrics do not block playback.

**Optional filename parsing** — For downloads such as QQ Music's `Song - Artist_H.ogg` and `Song - Artist_H.lrc`, turn on **Song details → Use file names**. This ignores tags and splits at the last spaced ` - `. Without a separator the name is treated as a title. **Quality suffix** can remove known endings (`_H`, `_HQ`, `_SQ`, the default), keep them or remove everything from the last underscore. Artist underscores become spaces unless you disable that option. LRC pairing always uses the full stem.

### Playback and appearance

- Shuffle is on by default. Ordered playback follows file paths. **Keep time while away** advances the playlist while tuned away. Disable it to resume where you left off. Pauses and loading freeze the clock. Losing focus alone does not.
- Volume ranges from 0% to 200%. Above 100% the mod boosts local and live audio with peak limiting.
- Highlight any station in **Internet radio** and use left/right to adjust its volume in 5% steps without switching stations. Press R / X to restore the global volume or Enter / A to tune in. RadioManager also lets you preview and save per-station levels. Volume changes sync without reconnecting.
- New installations use native mixing and the game radio volume. If the vehicle keeps playing after you exit, lyrics disappear but playback continues. To enable native mixing, tune away from Self Radio and VCRR, choose **More settings → Audio output → Native (restart)** and **restart the game fully**.
- Set **More settings → Station name** and press Enter. For an icon, place a square PNG at `mods/self-radio/logo.png` and restart. Use 256 or 512 pixels, up to 4096. Keep `default-logo.png` as a fallback.

## Configuration and shortcuts

Edit the UTF-8 file `mods/self-radio/config.ini`. Select **More settings → Reload all settings** with your old shortcut or restart. Invalid edits leave the active configuration unchanged. Language accepts `zh-CN` and `en-US`.

<details>
<summary>Default configuration</summary>

```ini
[General]
Language=zh-CN

[Radio]
Enabled=true
Name=Self Radio
Logo=logo.png
UnlockThrillbilly=false
AudioMode=native

[Music]
Folder=
Recursive=true
Shuffle=true
RadioClock=true
Volume=80

[Broadcast]
Online=false
Station=
ShowTitle=true
Reconnect=true

[Metadata]
UseFilename=false
ReplaceUnderscore=true
QualitySuffix=known

[Subtitles]
Enabled=true
Radio=true
Podcast=true
Music=true
SelfRadio=true
Police=true
AmbientDispatch=true
AmbientOpacity=50

[Diagnostics]
PoliceCapture=false

[Hotkeys]
OpenSettings=Ctrl+Alt+7
PreviousTrack=Ctrl+Alt+Left
NextTrack=Ctrl+Alt+Right
```

Keep all three shortcuts. Each requires Ctrl, Alt or Shift plus a letter, digit, F1–F24, arrow, PageUp, PageDown, Home, End or NumPad0–9. Avoid duplicates and reserved Insert, Esc, Alt+F4, Ctrl+Shift+F2 and Ctrl+Shift+F4. Resetting defaults preserves the music folder, language and shortcuts.

</details>

## Troubleshooting

- **No menu** — Check ViceHook, the mod toggle and `mods/ViceHook.log` for `plugin radio-subtitles.asi loaded`.
- **Station missing** — Enable Self Radio and scan your library or enable a stream. Tune away from VCRR before reopening the wheel.
- **Silent or wrong audio** — Tune away, try **Independent** output and tune back in.
- **Missing captions** — Install both updated TSV files. Some recordings have no match. For local lyrics, check the full filename and rescan.
- **Blank icon** — Verify the PNG path and restart. Another mod or the visible VCRR station may occupy the same slot.

## License and credits

Original code is [MIT licensed](https://github.com/Rxdey/radio-subtitles-mod/blob/main/LICENSE). Third-party components and data retain their own terms.

| Project | Contribution |
| --- | --- |
| [Vodka](https://github.com/skuza-oss/vodka) · [LarpCity](https://github.com/larpcity/larp) · [ViceHook SDK](https://github.com/0x000NULL/vicehook) | Runtime, loader and game interfaces |
| [Veyra LocalizationPlus](https://github.com/liusihang/Veyra-LocalizationPlus/releases/tag/localizationplus-db-2026.12.7) | Radio and music captions and metadata |
| [LocalizationPlus 翻译社区](https://github.com/liusihang/GTAVI-LocalizationPlus-Translations) | Selected and reindexed police replies. Community translations are [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), excluding third-party source material |
| [SixNG](https://github.com/holdmysocks/SixNG) | Audio indexing and resource checks |
| [Our Radio v0.2.0](https://github.com/Salutatorian/our-radio/tree/v0.2.0) | Wheel layout reference |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) · [VI-Patch](https://github.com/ZiZc3/VI-Patch) | Station slots, textures and native mixing references |
| [Radio Browser](https://www.radio-browser.info/) · [Radio Browser API](https://api.radio-browser.info/) | Station directory and search |
| [GTA-6-Custom-Radio-Station-VODKA](https://github.com/JaredWogan/GTA-6-Custom-Radio-Station-VODKA) · [GTA6-FM](https://github.com/mastersword64/GTA6-FM) | Internet radio controls and playback references |
| [libcurl](https://curl.se/libcurl/) · [nlohmann/json](https://github.com/nlohmann/json) | Networking and configuration |
| [stb_vorbis](https://github.com/nothings/stb/blob/033efa1bcb750136ac98e997d53833b758e0089b/stb_vorbis.c) · [MinHook 1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4) | Vorbis decoder and hooks. Keep radio-subtitles-licenses.txt with the mod |
