# Audio (`src/audio`) and platform services (`src/platform`)

## Page-turn sound (`PageTurnSound`, QML singleton `Sound`)

FlipX ships no audio assets: the page-turn sounds are synthesised on first
use, written as WAV files to `AppPaths::soundsDir()/pageturn-<name>.wav` and
played through `QSoundEffect`.

### Synthesis (`PageTurnSound::synthesizeWav(name, sampleRate = 44100)`)

Fully deterministic: a fixed-seed xorshift64* PRNG per voice and pure
double-precision DSP, so two calls (and two machines) produce byte-identical
files. Each voice is the sum of:

1. **Paper friction** - white noise through a band-pass biquad whose centre
   frequency glides exponentially over the sound (e.g. 3.2 kHz -> 1.8 kHz for
   "soft"), followed by a 250 Hz high-pass, plus a narrower, brighter
   "texture" band-pass mixed in. Shaped by a smoothstep attack and an
   exponential decay envelope, with slight amplitude modulation (two detuned
   sines, 11-29 Hz) so it sounds like fibres catching rather than hiss.
2. **Whoosh** - low-passed (480 Hz) noise in a short Gaussian bump just before
   the page lands.
3. **Flap** - a soft low sine thump (62-140 Hz) with a 3 ms attack, a slight
   downward pitch glide and an exponential decay, near the end.

A 12 ms linear fade-out removes the end click. The mix is normalised so the
peak is exactly -3 dBFS, quantised to 16-bit and wrapped in a 44-byte
RIFF/WAVE header (PCM, mono).

| Variant | Duration | Character |
|---|---|---|
| `soft` (default) | 0.42 s | gentle paper slide, soft landing |
| `crisp` | 0.32 s | brighter, faster snap |
| `heavy` | 0.55 s | deeper whoosh and a stronger thump |

Biquads use the RBJ Audio-EQ-Cookbook coefficients in transposed direct form
II; the friction band's coefficients are recomputed every 32 samples.

### Playback

* `QSoundEffect`s are created lazily, one per variant, the first time a sound
  is needed. Before that the WAV file is (re)written when missing or when its
  size differs from the freshly synthesised data (`QSaveFile`, atomic).
* `volume` (0..1, from the settings slider) is perceptual; it is mapped to a
  linear gain with `QtAudio::convertVolume(Logarithmic -> Linear)`.
* `play(speed)` is a no-op when disabled, unavailable or at volume 0; it stops
  any other playing variant and restarts the effect from the beginning if it
  is already playing (rapid page flips). `preview()` ignores `enabled`.
* **Speed:** `QSoundEffect` cannot change the playback rate, so turns faster
  than `speed > 1.5` use the short, bright `crisp` variant for snappier
  feedback, regardless of the chosen sound.
* **Failure handling:** no audio output device, an unwritable sounds
  directory, or a `QSoundEffect` reporting `Error` sets `available = false`,
  logs one warning (`lcAudio`) and releases the effects. A `QMediaDevices`
  watcher re-enables playback when an output device appears later.

## Platform services (`PlatformServices`, QML singleton `Platform`)

* `osName`: `"Windows"`, `"macOS"`, `"Linux"` (else `QSysInfo::productType()`).
* `systemDarkMode` from `QGuiApplication::styleHints()->colorScheme()`,
  `systemDarkModeChanged` forwarded from `QStyleHints::colorSchemeChanged`.
* Versions: `appVersion` (`QCoreApplication::applicationVersion()`, falling
  back to the CMake project version), `qtVersion` (`qVersion()`),
  `pdfiumVersion` (compile definition `FLIPX_PDFIUM_VERSION` taken from
  `third_party/pdfium/pdfium.lock.cmake`, currently `160.0.8193.0`).
* `logFilePath`: `Logger::logFilePath()` with native separators.
* Graphics info (`graphicsApi`, `hardwareAccelerated`, `graphicsError`) is
  pushed in by the application after scene-graph initialisation.

### External URLs (security)

`isSafeExternalUrl()` accepts only:

* `http` / `https` with a non-empty host and **no user info** (credentials in
  URLs are mostly used to disguise the real target);
* `mailto:` with an address containing `@` and no fragment.

Everything else is refused: `file:`, `javascript:`, `data:`, `ftp:`, custom
protocol handlers (`ms-settings:`, `search-ms:` ...), relative or
scheme-less strings, URLs longer than 4096 characters, and any string
containing whitespace, control characters or Unicode format characters
(zero-width spaces, bidi overrides) after trimming. Parsing uses
`QUrl::StrictMode`. `openExternalUrl()` calls `QDesktopServices::openUrl`
only for safe URLs; the UI is responsible for asking the user first. PDF link
annotations are never opened automatically.

### File manager, clipboard, file-open events

* `revealInFileManager(path)`: Windows runs `explorer.exe /select,"<native
  path>"` with `QProcess::startDetached` (native arguments, because explorer
  does not understand QProcess' quoting); macOS `open -R <path>`; elsewhere the
  containing folder is opened with `QDesktopServices`. A missing file falls
  back to opening its folder.
* `copyToClipboard`, `urlToLocalFile` (local URLs and scheme-less strings
  only), `localFileToUrl`.
* The constructor installs the object as an event filter on `qApp` (if one
  exists); `QEvent::FileOpen` (macOS "Open With", Finder drops on the Dock
  icon) is turned into `fileOpenRequested(path)` and consumed.

### Native title bar (`applyWindowTheme`)

Windows (`PlatformServices_win.cpp`): `DwmSetWindowAttribute(hwnd,
DWMWA_USE_IMMERSIVE_DARK_MODE = 20, ...)` on `QWindow::winId()`, retrying with
the pre-20H1 value 19; on success the frame is refreshed with
`SetWindowPos(SWP_FRAMECHANGED)`. Failures (old Windows) are logged at debug
level and ignored. Other platforms (`PlatformServices_generic.cpp`): no-op,
the window manager follows the system theme.

## Tests

* `tests/audio/tst_pageturnsound.cpp`: RIFF/WAVE header fields, 44.1 kHz mono
  16-bit, duration per variant, peak within -3 dBFS (+0.05 dB) and not below
  -3.5 dBFS, RMS not silent, no start/end click, determinism, variants differ,
  custom sample rate, invalid input, property validation.
* `tests/audio/tst_platformservices.cpp`: safe/unsafe URL tables (schemes,
  credentials, whitespace, control/format characters, length), versions, URL
  helpers, graphics-info signals, `QFileOpenEvent` forwarding.
