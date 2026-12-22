# Internet radio and RadioManager

[简体中文](network-radio.md) · **English**

Click **简体中文 / English** at the bottom left of the main list. The manager follows the plugin until you switch it manually. In game, use **Ctrl+Alt+7 → 语言 / Language**.

## First broadcast

1. Launch `mods/self-radio/RadioManager/RadioManager.exe`. Favorites start empty.
2. Preview a station in **Discover** and select **Save**, or choose **Add station** and enter a name and direct stream URL.
3. Check the station in **Favorites** to enable it in game. You can close the manager.
4. Press **Ctrl+Alt+7**. If the game was already running, select **Internet radio → Reload stations**. Enable Self Radio and set **Source** to **Internet radio**.
5. Select **Self Radio** or your custom station name on the radio wheel. No library scan is required.

Keep the wheel open. Press comma or period (LT or RT) to change stations. Page Down (X) switches to a scanned local library and back. Turning off the radio disconnects the stream. Returning joins the current broadcast. Song information and automatic reconnection are enabled by default. ICY artist and title data depend on the broadcaster. Live lyrics are unavailable.

## Discovery and favorites

[Radio Browser](https://www.radio-browser.info/) lists stations by popularity. Search by name, region, tag or language. Type your own tag or language if needed. Select the filled heart to remove a favorite. Edit names, descriptions, URLs, routes and headers in Favorites.

Each page contains up to 30 results. The directory provides no total page count. Enter a page number and press Enter. From an empty page you can return to the last page with results. Adjacent duplicates are filtered when the preceding page is cached. Common formats filters MP3, AAC and HLS on the current page.

The manager caches up to 64 pages for 30 minutes. **Refresh** clears the discovery cache and reloads the current page. **Reset** clears filters and returns to page one. Recently played covers the current session.

## Station volume

Stations follow the global volume by default. An override replaces that value. For example, a station set to 125% plays at 125% even when the global setting is 80%. The range is 0–200%. Zero mutes the station while leaving it connected. Local music still uses the global level.

- Highlight any station in **Internet radio**. The dot marks the current station. Press or hold left/right on the keyboard or D-pad for 5% steps without changing stations. R / X restores the global volume. Enter / A tunes in. Rows marked **Global** show the inherited percentage when highlighted.
- In RadioManager, edit a favorite, uncheck **Use global volume**, then click **Preview** and drag the slider. Save to sync with the game, or cancel to discard changes. The bottom-right preview control only affects desktop playback.
- Volume changes sync without reloading stations or reconnecting. Overrides appear as percentages and persist across renames and group moves. Back up `station-volumes.json` alongside the other configuration files.

## Groups and order

Saving adds the station to the default group and enables it. Checkboxes control availability in game. Enable all, disable all or invert the current list. Use **Select** to move or delete multiple favorites. Check the selection count before confirming, as hidden selections can be included. Deleting a group moves its stations to the default group.

Choose **Play order** to drag handles or use Alt + ↑ / ↓. Other sort orders affect browsing until you click **Save order**. Hidden stations keep their positions. Reload stations in game after edits.

## Connection tests

Click a signal icon to measure time to the first decoded audio frame. These results measure startup speed. They cannot predict future dropouts.

| Signal | MP3 / AAC | HLS |
| --- | --- | --- |
| Green | Up to 1.2 s | Up to 3 s |
| Yellow | Up to 3 s | Up to 6 s |
| Orange | Under 10 s | Under 15 s |
| Red | Timeout or failure | Timeout or failure |

HLS limits apply to HLS labels or URLs containing `.m3u8`. In Favorites or a group, **Test** checks the filtered list including disabled stations. Up to five hosts run concurrently, one station per host. Cancel at any time to keep completed results. Batch tests skip successes from the last 30 minutes of this session. Individual tests always run. Discover and Recently played support single tests only.

## Proxy and buffer

Configure one server in **Settings**. Windows reads the manual system proxy without PAC scripts. For HTTP or SOCKS5, enter a host and port. The default is direct. A station override takes precedence over its group, which overrides the global default. Proxy failures do not fall back to direct connections.

Discovery routing applies only to directory requests. Unsaved streams use the global route. Saved streams use the same rules for tests, previews and in-game playback. Directory access can succeed even if audio is unavailable.

Set connection timeout to 1000–60000 ms and buffer to 250–5000 ms. Larger buffers can smooth interruptions but delay playback. Restart previews and reload in-game stations after changes. Test timeouts remain independent.

## Custom streams

Use direct HTTP or HTTPS URLs, preferably HTTPS. Include fixed query parameters in the URL. Optional headers take one line each, for example `Referer: https://example.org/`. **Configuration is plain text. Keep passwords, tokens and other credentials out of it.**

Supported formats include MP3, ADTS AAC, simple M3U and PLS playlists, and unencrypted live HLS with AAC or MPEG-TS segments. Website extraction, login flows, dynamic signatures, encrypted streams, fragmented MP4 and byte-range playlists are unsupported.

## Troubleshooting and backup

- If the game has no stations, check that the manager belongs to the same launcher, enable a favorite and reload stations.
- If previews fail, check the signal icon and route. Some streams expire or restrict access by region.
- If the title is missing, check **Show song info**. The station may supply no readable title.
- If wheel hints are missing, keep Self Radio highlighted or choose a station directly under **Internet radio**.

The manager reads and writes its parent folder, normally `mods/self-radio/`. Changing folders applies to the current session. Back up `stations.json` for stations, groups and routes, `network.json` for proxy and buffering, `manager-language.txt` for the manager language, and `config.ini` for in-game options. Updates preserve these files.

Directory by [Radio Browser API](https://api.radio-browser.info/). Playback and controls reference [GTA-6-Custom-Radio-Station-VODKA](https://github.com/JaredWogan/GTA-6-Custom-Radio-Station-VODKA) and [GTA6-FM](https://github.com/mastersword64/GTA6-FM).
