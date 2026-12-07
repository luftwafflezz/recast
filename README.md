# Recast

A Linux desktop front end for [FFmpeg](https://ffmpeg.org), written in C++20 with Qt 6 Widgets.

"Recast" is a working title. To rename the app, change the project name in `CMakeLists.txt`,
`kAppName` in `src/ui/mainwindow.cpp`, the names set in `src/main.cpp`, and the files in `resources/`.

![The Convert page](docs/convert.png)

More pictures: [Trim](docs/trim.png), [Subtitles](docs/subtitles.png), [the queue at work](docs/queue.png),
[Preferences](docs/preferences.png). The pictures show a KDE desktop with a dark Kvantum theme; the app
takes its look from whatever desktop theme it runs under, light or dark.

## What it does

| Tool | What you get |
| --- | --- |
| **Convert** | Batch conversion with presets, or your own choice of container, video codec, quality or bitrate, resolution, frame rate, audio codec and more. |
| **Trim** | Cut one section out of a file, picking start and end on a two-handled slider with frame previews. Fast (no re-encoding) or frame-accurate. |
| **Make GIF** | Turn a section of a video into an animated GIF, with a palette built from the clip. |
| **Extract Audio** | Save the sound of one or many files, untouched or converted to MP3, AAC, Opus, Vorbis, FLAC or WAV. |
| **Merge** | Join files end to end. Matching files are joined without re-encoding; anything else is re-encoded to fit the first file. |
| **Subtitles** | Burn subtitles into the picture (with a live preview, for text and for Blu-ray/DVD picture subtitles), add a subtitle file as a selectable track, or extract a track to a file. |

Every page shows the exact `ffmpeg` command it is about to run, and you can copy it.

All work goes through one queue at the bottom of the window, with live progress, speed and time
left, plus cancel, retry, a per-job log, and a pause switch for the queue. The window title shows
the queue's overall progress.

A few details that are easy to miss:

- **Save as** takes a full path, a bare name (saved in the last folder you used) or a folder
  (saved there under the proposed name). A name typed without an extension, such as `holiday cut`,
  gets the tool's own. A name you typed is kept when you reorder files or change options; only its
  extension follows the output format.
- **Subtitle files that are not UTF-8** (common for older `.srt` files) bring up a *Text encoding*
  choice on the Subtitles page: Western, Central European, Cyrillic, Greek, Turkish, Hebrew,
  Arabic, Baltic, Vietnamese, Japanese, Chinese or Korean. The preview uses it, so you can see
  which one is right.
- **Same as source bitrate**: in bitrate mode, Convert can use each file's own video bitrate, and
  each audio track can keep its own bitrate (within what the audio codec offers; a lossless track
  gets the codec's highest). Matroska files made by FFmpeg don't store a video bitrate, so it is
  estimated from the whole file's, and the page says so. Moving to a more efficient codec (H.264
  to HEVC or AV1) at the same bitrate makes a bigger file than it needs.
- **Large folders**: adding hundreds or thousands of files to Convert or Extract Audio keeps the
  window responsive. Reading them takes about as long as `ffprobe` itself.
- If FFmpeg was missing when files were added, they are read again by themselves once it is found.
- **Keyboard**: Tab goes down each page in reading order and ends on the page's main button.
  Labels have Alt+letter shortcuts, and no two clash on one page.
- Hint text is a muted shade of your theme's text color, kept at 4.5:1 contrast or better in light
  and dark themes. Without an icon theme (on a bare window manager, say) the six tools get icons
  of their own.

## Requirements

- Qt 6.5 or newer (Core, Gui, Widgets; Test for the test suite)
- CMake 3.21 or newer and a C++20 compiler
- FFmpeg 6.1 or newer, with `ffmpeg` and `ffprobe` on the `PATH` or their locations set in
  Preferences. Developed against FFmpeg 9 (what Arch ships); 6.1 is the version in Ubuntu 24.04 LTS
  and is tested on every push. Support for 6.1 is planned to be dropped in favour of a newer
  minimum later.

On Arch-based systems: `sudo pacman -S --needed qt6-base qt6-svg cmake ninja ffmpeg`

Some FFmpeg builds leave parts out, most often libass and libvorbis. Without them everything
works except burning in *text* subtitles and making Vorbis audio. The Subtitles page and Extract Audio say so instead of starting a job that would
fail. Install an FFmpeg built with libass and libvorbis to use those two.

## Build and run

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/recast
```

Files given on the command line are opened in the Convert page: `./build/recast clip.mkv`.

To install system-wide (program, menu entry and icon): `sudo cmake --install build`.

## Tests

```bash
ctest --test-dir build --output-on-failure
```

- `units` (246 tests): the command builders, parsers and naming rules. Needs no FFmpeg.
- `engine` (121 tests): runs the real FFmpeg. Covers every preset, every hardware encoder that works
  on the machine, each tool's options, Blu-ray and DVD picture subtitles (written by the test
  itself), awkward file names, and the safety and failure paths described below.
- `widgets` (26 tests): each shared widget, the queue panel and the dialogs on their own, driven
  with mouse and keyboard events, including readable hint colors, whole-line text boxes and
  Alt+letter shortcuts.
- `ui` (34 tests): drives every page the way a user would, headless, and checks the files produced,
  the Tab order and the shortcuts. One test adds 300 files to a page and fails if the window stops
  responding for a second.

Set `RECAST_SCREENSHOT_DIR` to a folder when running `tst_widgets` or `tst_ui` to also save a
picture of every page, the queue and the dialogs.

The `engine`, `widgets` and `ui` tests are skipped when FFmpeg is not installed.

On GitHub, every push builds the app and runs all four suites on Ubuntu 24.04 with Qt 6.5, the
oldest supported, and Ubuntu's FFmpeg 6.1
([`.github/workflows/ci.yml`](.github/workflows/ci.yml)). Each run keeps pictures of every page
under the run's artifacts.

To run the tests against that same FFmpeg 6.1 on any x86-64 Linux, without installing it:

```bash
tools/ubuntu-ffmpeg.sh
PATH="$HOME/.cache/recast/ubuntu-24.04/bin:$PATH" ctest --test-dir build --output-on-failure
```

The script downloads Ubuntu 24.04's base system (about 30 MB, checked against a known checksum)
into `~/.cache/recast/ubuntu-24.04`, installs Ubuntu's `ffmpeg` package there with apt and writes
`ffmpeg` and `ffprobe` scripts that run it with bubblewrap: about 520 MB in all. It needs `bwrap`
and `curl`, but no root access. Running it again updates the package; deleting the folder removes
everything.

## How it treats your files

- **Nothing is written in place.** A job writes to a temporary file next to its destination
  (`name.part.ext`) and the file is moved into place only when FFmpeg has finished successfully.
  A failed or cancelled job leaves nothing behind.
- **Existing files are kept** unless you say otherwise. Batch tools add a number to the new name
  (`clip (1).mp4`); one-file tools ask whether to replace, keep both or cancel.
- **Replacing is all or nothing.** When you do choose to replace a file, the new one takes its place
  in a single step, so a failure keeps the old file intact.
- **No job writes over a file another job needs.** No job overwrites its own source, another file
  in the same batch, or a file a queued or running job reads or writes, whatever the
  replace setting says. Files are compared by identity, so symbolic links and linked folders do not
  get around this. Two jobs aimed at the same name get separate names, and each job's temporary file
  is its own.

## Hardware encoding

FFmpeg lists every hardware encoder it was compiled with, whether or not the machine can use it.
Recast instead runs a tiny test encode for each one at start-up, on each graphics device, and only
offers the ones that work. Encoders that claim 10-bit support get a second, 10-bit test in the
background; if it fails, Convert offers that encoder in 8-bit only. Preferences shows what was found.

VAAPI and Vulkan encoders are tested. The argument recipes for NVIDIA NVENC, Intel Quick Sync and
AMD AMF are included but could not be tried on the development machine; they only appear if their
test encode succeeds. Hardware AV1 and VP9 encoders use their own quality scale (1 to 255), not the
1 to 51 of H.264 and H.265.

## Known limits

- FLAC files are re-encoded (losslessly) when they are cut or joined "without re-encoding",
  because a copied FLAC header would keep reporting the old length.
- Subtitle tracks are left out of anything that is trimmed. FFmpeg keeps a subtitle line that is on
  screen at the cut whole, which shifts the picture and stretches the file; the app avoids that.
  Add the subtitles back afterwards with the Subtitles tool.
- Picture subtitles (Blu-ray PGS, DVD VobSub) are burned in from tracks inside the video only;
  `.sup` and `.idx` files are refused with a message. They appear one frame late (about 33 ms at
  30 fps), which is FFmpeg's behaviour, and the preview and the job agree on this. When the video
  has been cropped smaller than the subtitles' canvas (a 1920×800 film with 1920×1080 subtitles),
  the subtitles are scaled to fit the picture, so they come out squashed (to about three
  quarters of their height in that example) rather than off screen.
- The Subtitles preview looks back 10 seconds for a picture subtitle that is already on screen. A
  cue that started earlier than that (such as a final cue with no end time) is missing from the
  preview, but the job burns it in correctly.
- A frame-accurate Trim of an ALAC `.m4a` saves AAC; use the fast mode to keep ALAC.
- The fast Merge check compares the tracks the files share. If the first file has more audio tracks
  than the others, the extra tracks run short in the joined file.
- The file list's column widths are refitted when files are added or read, so a width you dragged
  is reset at the next change. Merge recalculates its whole list each time a file is read, which is
  slow for lists of many hundreds of files.
- The time fields cannot show positions of 24 hours or more.
- No two-pass encoding, and a running job cannot be paused (the queue can).
- Linux only for now: it has never been built on Windows or macOS.
- Of the hardware encoders, only VAAPI and Vulkan have been run (on AMD). NVENC, Quick Sync and AMF
  are untested.

## Layout of the code

```
src/core/     The engine. Everything that talks to FFmpeg; no widgets, so it is tested headless.
  commands    Pure functions that turn options into ffmpeg arguments (one per tool)
  codecs      Tables of encoders and containers: add a row here to offer a new encoder
  toolchain   Finds ffmpeg, reads its capabilities, tests hardware encoders
  jobqueue    The queue: scheduling, progress, temporary files, cancel and retry
  ...
src/ui/       The interface
  pages/      One file per tool page; all derive from ToolPage
  widgets/    Shared widgets: file list, range slider, frame preview, command preview...
tests/        Unit, engine and interface tests
tools/        ubuntu-ffmpeg.sh: Ubuntu 24.04's FFmpeg 6.1 for test runs
resources/    Icon and desktop entry
packaging/    aur/: the PKGBUILD for the recast package in the Arch User Repository
```

## License

MIT. See [LICENSE](LICENSE).
