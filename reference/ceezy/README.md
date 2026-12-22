<p align="center">
  <img src="assets/app-icon.png" alt="ceezy" width="160" height="160">
</p>

<h1 align="center">ceezy</h1>

<p align="center">
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_macos.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_macos.yml/badge.svg" alt="macOS"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_windows.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_windows.yml/badge.svg" alt="Windows"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_linux.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_linux.yml/badge.svg" alt="Linux"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_ios.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_ios.yml/badge.svg" alt="iOS"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_android.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_android.yml/badge.svg" alt="Android"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/build_wasm.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/build_wasm.yml/badge.svg" alt="WebAssembly"></a>
  <a href="https://github.com/kunitoki/ceezy/actions/workflows/coverage.yml"><img src="https://github.com/kunitoki/ceezy/actions/workflows/coverage.yml/badge.svg" alt="Coverage"></a>
</p>

**ceezy** is a phase distortion synthesizer inspired by the Casio CZ-101. Play it
as a standalone instrument or load it in your DAW. Its 3D front panel flips
between the original-style controls and a hands-on performance view.

> Formats: **CLAP · VST3 · AU · AUv3 · LV2 · Standalone · AAX (optional)**

![ceezy's main panel with its LCD, tone controls and playable keyboard](assets/screen-main.png)

> [!TIP]
> No MIDI keyboard? Focus the instrument window and play the white keys with
> **A S D F G H J K** and the black keys with **W E T Y U**. Shift octaves with **Z** and **X**.

---

## Play your first sound

1. Open **ceezy Plugin** on its own or add it to an instrument track.
2. Press **PRESET** and pick a numbered tone. Try **1** for Brass Ensemble,
   **4** for Electric Piano or **7** for Reso Bass. **SELECT** switches the
   eight buttons between tones 1–8 and 9–16.
3. Play a MIDI keyboard, click the on-screen keys or use your computer keyboard.

## Shape the sound

Press **PERFORM** to flip the panel. Both views edit the same sound, so you
can switch between them as you play.

![ceezy in Perform mode, with knobs and envelope sliders for both synth lines](assets/screen-perform.png)

Try **Brass Ensemble** and hold a chord. Turn **BRIGHT** on **LINE 1** to hear
how phase distortion changes the tone. Then raise the **A** (attack) slider
under **DCA 1 AMP** and play the chord again for a softer entrance.

Each tone can use one or two **lines**, the building blocks of a sound. One
line gives you eight notes at once. Use two for a thicker, detuned sound with
four notes at once.

For finer edits, press **PERFORM** again. Choose a parameter, use **CURSOR**
to select a value on the display and **VALUE** to change it. **COMPARE**
lets you hear your edits against the original tone.

## Build from source

You'll need Git, CMake 3.31 or newer and a C++20 compiler. From the repository
root, run:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_APP=OFF
cmake --build build --config Release --target ceezy
```

The first build downloads the dependencies. Choose a target for the second command:

| Target | Builds |
|--------|--------|
| `ceezy` | The standalone instrument and all enabled plugin formats |
| `ceezy_standalone_plugin` | Just the instrument you can play without a DAW |
| `ceezy_vst3_plugin` | The VST3 plugin |
| `ceezy_clap_plugin` | The CLAP plugin |
| `ceezy_au_plugin` | The Audio Unit (AU) plugin for macOS |
| `ceezy_auv3_plugin` | The Audio Unit v3 (AUv3) app extension |
| `ceezy_lv2_plugin` | The LV2 plugin |
| `ceezy_aax_plugin` | The optional AAX plugin for Pro Tools |

> [!NOTE]
> All formats except AAX are enabled by default on supported platforms.
> To enable AAX, add `-DYUP_AAX_SDK_ROOT=/path/to/AAX_SDK` to the first CMake command.
> On Android, keep `-DBUILD_APP=OFF` so the APK opens the instrument.

## Project layout

The [synth engine](patch/Ceezy.cmajor) is written in [Cmajor](https://cmajor.dev/).
[YUP](https://github.com/kunitoki/yup) powers the [interface](ui/ceezy.yui)
and hosts the engine in each plugin format.

```text
patch/          Cmajor synthesizer and patch description
ui/             Front panel, 3D models and textures
source/plugin/  Audio processor, panel controls and editor
assets/         App icons and screenshots
packaging/      Installers and release archives
```

## License

ceezy is released under the [ISC license](LICENSE). The bundled Zen Dots
font is covered by the [SIL Open Font License](ui/title-OFL.txt).
