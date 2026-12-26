---
title: Plugins
nav_order: 10
---

# Plugins

Plugins add features such as online book catalogs and connections to other
services. Some work on the reader; others are used from its web page on your
phone or computer. Each plugin has its own setup instructions.

## Enable plugins

1. Open **Settings > System > Plugins** and choose **Enabled**.
2. Return to **Home** and open **Plugins**.

Plugins are off on a fresh installation. If you upgrade with plugins already
on your SD card, they may already be enabled.

## Install Plugin Hub

Plugin Hub lets you discover, install, and update plugins.

1. Open **Home > Plugins** and select **Plugin Hub**.
2. Choose **Download**, then connect to Wi-Fi when asked.
3. Wait for the download to finish, then return to the plugin list and open
   **Plugin Hub**.
4. Browse the catalog, select a plugin, read its description and any notices,
   then follow the download prompts.

**Hide** removes the Hub installation offer from the list. To bring it back,
turn Plugins off and on again in Settings. The Hub is optional; you can also
install a plugin manually.

## Install from a computer

1. Download the plugin from its publisher and unzip it if needed.
2. Copy its complete plugin folder into `/plugins/` on your SD card. For
   example, a plugin named `my-library` goes in `/plugins/my-library/`.
3. Keep the files directly inside that folder. Avoid an extra folder layer
   such as `/plugins/my-library/my-library/`.
4. Safely eject the card, put it back in the reader, and open **Home > Plugins**.

`/.crosspoint/plugins/` and `/.plugins/` are also supported. Use just one copy
of each plugin. If duplicates exist, the reader prefers `.crosspoint/plugins`,
then `plugins`, then `.plugins`. Folders starting with a dot may be hidden by
your computer's file manager.

You can download the Hub itself from
[Plugin Hub releases](https://github.com/crosspoint-reader/crosspoint-plugin-hub/releases)
if its on-reader download is unavailable.

## Dessen apps and custom Home launchers

Interested in creating your own app? See the [Dessen Apps development guide](./development/plugin-development.md#dessen-apps).

A plugin with a compatible Dessen `app.bin` and `manifest.json` can run on the reader.
An installed manifest with `"home": true` also makes that app available under
**Settings > Display > Home Launcher**, while Plugins is enabled. The default is
the built-in CrossInk Home. Hold Back for a second or long-press the top-left
header area on touch readers to return to the built-in Home. Invalid, missing,
quarantined or out-of-memory apps fall back without replacing the factory theme.
Disable Plugins to prevent app execution.

Apps run inside the Dessen interpreter. They can access files in their own app
folder and ordinary user-visible SD files, and use the existing bounded plugin
network transport, so install apps only from sources you trust. Firmware
settings, credentials, system paths and other plugin directories are protected.
An app's manifest, executable, and installation markers cannot be overwritten
by the app itself. Existing declarative catalog and event plugins are unchanged.

### Reading stats for Dessen apps

When **Track Reading Stats** is enabled, a Dessen app can read a summary
of your reading activity. Install only apps you trust. This summary contains
no titles, paths, account information or individual session times.
The underlying stats files remain private.
Apps cannot change the counters. As on the built-in stats screen, the first
read may initialize storage or migrate older stats to the current format.

Use the existing Dessen file API to request a virtual resource. No file needs
to be added to the card.

```c
static const char path[] = "/.crossink/reading-stats-v1";
unsigned char stats[124];
int n = dsn_fs_read(path, sizeof(path) - 1, stats, sizeof(stats));
```

Only parse a result of exactly 124 bytes. Multi-byte fields are unsigned,
little endian. The first request captures one snapshot per app launch.

| Byte offset | Size | Meaning |
| --- | --- | --- |
| 0 | 2 | Local year |
| 2, 3 | 1 each | Month and day, starting at 1 |
| 4 | 1 | Weekday, Monday 0 through Sunday 6 |
| 5 | 1 | Number of days in the preceding month |
| 6, 8 | 2 each | Current and best streak in days |
| 10 | 2 | Reserved, zero |
| 12 | 112 | 28 daily totals in seconds, four bytes each, oldest first. Today starts at byte 120. |

Daily time uses this reader's local calendar and includes accepted time still
in memory. A day without a counter returns zero. Streaks use CrossInk's
local history plus the saved sync calendar when available, so they may
include activity outside the chart or on other readers.

Turning off **Track Reading Stats** returns `DSN_ERR_DENIED`, even for
a previously captured snapshot. An undersized buffer returns
`DSN_ERR_TOO_BIG`. An unavailable clock returns
`DSN_ERR_UNAVAILABLE`, and a storage failure returns `DSN_ERR_IO`. Older
CrossInk builds may return `DSN_ERR_DENIED`. Only the exact path above works
through `dsn_fs_read`. The resource does not support writing, listing or
partial reads.

## Open and set up a plugin

### On the reader

Open **Home > Plugins** and select a plugin that offers an on-reader catalog.
Connect to Wi-Fi if asked, then browse and download from its lists. Some
catalogs also offer search or several collections to choose from.

If sign-in is required, follow the plugin's instructions. It may ask you to
sign in through the web page, or show a code and a QR link to approve on your
phone or computer. If a code expires, start sign-in again.

### On your phone or computer

1. Open **Home > File Transfer > Join a Network** on the reader.
2. Connect your phone or computer to the same Wi-Fi network.
3. Open the web address shown on the reader.
4. Open **Plugins** on the web page to see what is installed and open its
   browser settings. Plugins that work in **File Manager** still appear there.
   Existing bookmarks to the web **Settings** page still work.

Keep File Transfer and the browser page open while using a browser plugin.
See [File Transfer](./webserver.md) for connection help. A **Web-only plugin**
entry does not open a catalog on the reader; use its browser page instead.
Some plugins work in the background after setup and have no catalog to open.

Downloaded books appear in their chosen folder. If a book is missing from
Library, choose **Refresh Library** or look in **Browse Files**.

## Update, disable, or remove a plugin

- **Update:** Open Plugin Hub and use its update option when available. Follow
  the publisher's instructions for manually installed plugins. Back up any
  personal plugin settings before replacing files yourself.
- **Disable all plugins:** Choose **Disabled** in **Settings > System > Plugins**.
  This stops plugin features and background activity while keeping their files.
- **Remove one plugin:** In **Home > Plugins**, highlight it and hold **Confirm**
  for about one second, or touch and hold its row. Choose **Uninstall** and
  confirm. This deletes that plugin's folder and everything inside it, including
  settings and sign-in details stored there. Books saved elsewhere stay on the
  card. **Cancel** keeps the plugin.

## Privacy and borrowed books

Install plugins only from publishers you trust. Browser plugins can manage files
through the reader's web page. Some plugins can send reading activity to a
service; their description in the plugin list shows **Receives:** followed by
activity such as opening a book or going to sleep. Check the plugin's own
privacy information before connecting an account.

Plugin settings and sign-in details may be stored on the SD card. Do not share
plugin folders that contain your account details. Use File Transfer on a
trusted network, and close it when finished.

Borrowed or protected books need a plugin supported by the lending service.
Copying their files to a different reader may not let that reader open them.
If a loan expires, renew it through the service. If the reader asks to check
the time, connect it to Wi-Fi and try opening the book again.

## Troubleshooting

| Problem | What to try |
| --- | --- |
| **Plugins** is missing from Home | Enable it in **Settings > System > Plugins**. |
| A manually copied plugin is missing | Check the folder location, unzip the download, and remove any extra folder layer. Reopen Plugins. The list supports up to 16 plugins. |
| A plugin appears but does not open | Check whether it is web-only or works in the background. Follow its setup instructions in the browser. |
| Sign-in fails or expires | Check your account details and restart sign-in. Approve a new code before it expires. |
| A catalog or download fails | Check Wi-Fi and SD-card free space, then retry. Check for a plugin update or a service outage. |
| The browser shows an old plugin page | Refresh the page after updating. Check for duplicate plugin folders if the old version keeps returning. |

Plugin authors can use the separate
[Plugin Development Guide](./development/plugin-development.md).
