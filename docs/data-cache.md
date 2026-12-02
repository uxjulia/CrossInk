---
title: Data Cache
nav_order: 16
---

# Data Cache

A cache is a saved copy of work the reader has already done, so it does not have to repeat it. When you open a book for the first time, CrossInk works out where every page break goes and saves the result on the SD card. The next time, the book opens much faster.

Everything is kept in a hidden folder called `.crossink` on the SD card. It holds the caches and also your personal data: settings, reading progress, bookmarks, clippings, reading stats, and saved Wi-Fi networks. CrossInk does not change the contents of your book files.

On first interactive startup with an older card, **Data Migration** offers to copy saved settings and reading data from `/.crosspoint` to `/.crossink`. Choose **Start** or **Later**. You can return through **Settings → System → Data Migration**. CrossInk keeps existing destination files and the original folder. Leave enough free space for a second copy of the saved data. Pause between files or, after an interruption, choose **Resume migration** on startup. A completed migration runs only once per card.

## Preparing books while charging

On an Xteink X3/X4 or a PSRAM reader, open **Settings > System > Prepare Books While Charging > Select Folder**. Plug in the reader and put it to sleep. An **Indexing** indicator appears while the reader prepares EPUBs. It starts with the current or most recently opened EPUB, even if it is outside the selected folder. Then it prepares the other EPUBs in the selected folder and its visible subfolders, up to 15 levels below the selected folder. Waking or unplugging stops preparation and saves any finished pages in the chapter being built. In Incremental mode, you can read those cached pages while the indexer catches up. The next charging session still looks for new EPUBs. It checks one completion record per prepared book against the current layout and the chapter directory entries. It opens chapter caches individually when the record is missing or no longer matches. Choose **Off** in the same setting to clear the folder.

Eligible Sync on Sleep transfers run before folder preparation. An unchanged prepared folder needs no indexing writes or temporary screen snapshot. Preparation reserves 1 MiB of SD space and stops after a storage write failure.

Cable insertion leaves the sleep screen in place on X3 and X4 while preparation runs. Picco redraws the sleep screen to show its charging indicator. On X3 and X4, preparation waits for a normal boot if the reader was last restarted into a network screen.

The X4 detects a plugged-in cable even at full charge. The X3 can continue at full charge while a computer keeps its USB data connection active. With a wall charger or a power-only cable, the X3 and other models that rely on active charging stop when charging ends.

## Clearing Cache Data

Deleting the whole `.crossink` folder resets everything in it: caches, settings, saved Wi-Fi and server details, bookmarks, recently opened books, reading progress, and reading stats. If an old `.crosspoint` folder is still present, deleting the whole `.crossink` folder also removes the import marker. The next boot will offer Data Migration again. To start completely fresh, back up both folders to your computer first and use a card without either folder.

If a book looks wrong after an update, or you want to free up space, you can clear just the book caches without touching your settings or all-time stats:

**Settings > System > Files & Cache > Clear Reading Cache**

Books are laid out again the next time you open them, so the first open is slower.

## Moving books

Each book's cache is tied to the book's location on the SD card. If you move or rename a book on a computer, CrossInk sees it as a new book and it may start with fresh reading progress. Moving a book inside CrossInk (for example, to the Read folder or with the File Browser move actions) keeps its cache and bookmarks.

Reader settings such as font, layout, and reading aids normally come from the global Reader settings. If you change a setting while reading a book, only that setting is saved for that book. Every other setting still follows your global choices. A book's render mode is also saved per book, so a troublesome book can be switched to Balanced or Light rendering from the File Browser or Library long-press menu before you open it.

Clippings (highlights) are saved separately from the book cache, in `/.crossink/clippings/`, so clearing the reading cache does not remove them. CrossInk also adds each clipping to a readable text file, `/My Clippings.txt`, in the top folder of the SD card. That file only ever grows. If you delete a clipping on the reader, it is removed from the reader but stays in `/My Clippings.txt` until you edit that file yourself.

Deleting a book inside CrossInk also removes its cache. If you delete books from a computer, their old cache folders stay behind until you run **Clear Reading Cache**.

Backups of your all-time reading stats are kept outside `.crossink`, in:

```text
/.crossink-stats-backup/
```

With an updated CrossPoint Sync server, replacing a card or resetting local
reading stats keeps previously synced cloud history. New reading is added to
that history. Resetting local stats does not clear your account's history;
explicit account-data deletion in Sync remains separate. Reading that was never
synced cannot be recovered from the server.

Update CrossPoint Sync before installing firmware with this protection. Older
servers report stats as unsupported and the reader keeps pending uploads.
Full SD backups must include both stats save slots and the daily directory's
`counter_id.bin` file. Restoring them keeps their original counter identities,
so resending the restored totals does not count them twice. An older restored
snapshot resumes the same counters: until they exceed the server's saved totals,
that counter set's cloud totals stay at the previously reached values.

## Library

The Library screen lists the books on your SD card. See the [User Guide](./user-guide.md#34-library-screen) for how to search, sort, and use it. This section covers what it saves.

To make the Library fast, CrossInk keeps an index of your books (titles, authors, file locations, and sort order) in `.crossink`. It checks the index against the SD card on the first visit after the reader starts, after you change files in the File Browser, and after a download or file transfer. Other visits reuse the saved index. If you changed files from a computer while the reader stayed on or asleep, choose **Refresh Library** to scan the card again.

- If a Library refresh is interrupted, run **Refresh Library** again to finish updating the list.
- **Library Settings > Use Book Metadata** chooses between the title and author inside each EPUB and the filename. TXT, Markdown, and XTC files always use the filename.
- **Date Added** uses the time the file arrived on the card. Some copy tools keep the original file's date, which can change the order.
- **Recently Opened** shows only books in your reading history (up to 18), newest first. Marking a book unfinished does not add it to the history. Opening it does.

## Copying a card to another reader

Reading stats belong to the reader that recorded them. Copying an SD card or a
book's cache folder keeps those stats on the card, but another reader starts its
own local counters and does not upload the copied history as new reading. Moving
the card back lets the original reader resume its counters. Book files and saved
reading positions can still be copied as usual.

Before copying a card from older firmware, update the original reader and open a
book once so CrossInk can record where the existing stats came from. Files copied
before that step have no origin information; the first updated reader to use them
will claim them. This change prevents future duplicates and does not automatically
correct totals already duplicated on the sync server.
