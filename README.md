<p align="center">
  <img src="assets/logo.png" alt="LensAnywhere Logo" width="96" height="96" />
</p>

<h1 align="center">LensAnywhere-Native</h1>

<p align="center">
  <b>Lightweight Windows visual search utility powered by Google Lens (Native C++20 Edition)</b>
</p>

<p align="center">
  <a href="https://github.com/aisthegoat/LensAnywhere-Native/releases"><img src="https://img.shields.io/badge/Releases-Download-2563EB?style=flat-square" alt="Releases"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-38BDF8?style=flat-square" alt="MIT License"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%2010%2F11-0284C7?style=flat-square" alt="Platform">
  <img src="https://img.shields.io/badge/C%2B%2B-20%20(Win32%20%2B%20GDI%2B)-blue?style=flat-square" alt="C++20">
</p>

---

## Overview

**LensAnywhere-Native** is an optimized fork of [utkarsh05kul/LensAnywhere-Desktop](https://github.com/utkarsh05kul/LensAnywhere-Desktop) by **Utkarsh Kulshrestha** (`@utkarsh05kul`).

It lets you capture any region of your Windows screen with a customizable global hotkey and instantly search it on **Google Lens** in your default browser — without browser extensions or external image hosting.

### Key Improvements in This Fork

- **Same-Session Browser Upload to Google Lens**: Replaces the broken `trycloudflare.com` + `uploadbyurl` workaround with a one-shot ephemeral `127.0.0.1` auto-submitting form to `lens.google.com/v3/upload`. The `POST` runs directly inside your default browser (preserving Google session cookies), with no `cloudflared.exe`, no permanent server, and zero temp files.
- **Fixed Persistent Configuration (`%APPDATA%\LensAnywhere\settings.json`)**: Fixes the bug where settings and `onboarding_completed` were written inside PyInstaller's temporary `_MEI*` folder and lost on every launch.
- **Native C++20 Win32 + GDI+ Rewrite (`native/`)**: Removes the Python/PySide6 runtime, PyInstaller bootloader, and embedded tunnel binary:
  - **Tiny Executable & Zero External Dependencies**: Single standalone executable with no runtime extraction.
  - **Minimal Memory Footprint**: ~`2 MB` private memory (`< 1 MB` working set after trim) with no background `cloudflared.exe` process.
  - **Instant Startup & Single Instance**: Ready immediately on launch; named mutex prevents duplicate tray instances.

---

## Download

1. Open the **[Releases](https://github.com/aisthegoat/LensAnywhere-Native/releases)** page.
2. Download `LensAnywhere.exe`.
3. Run `LensAnywhere.exe` directly — no installation required.

---

## Features

- **Instant Region Cropping**: Per-monitor DPI-aware translucent overlay (`Shift+Alt+S` by default, customizable in Settings).
- **Direct Google Lens Search**: Keeps captured PNG bytes strictly in RAM and hands them off to your default browser via a one-shot local auto-submitting form to Google Lens.
- **Clipboard & Auto-Save**: Optional automatic copy to clipboard (`CF_DIB`) and saving PNG captures to a chosen folder.
- **Background System Tray**: Minimal footprint with dark-themed Settings and Welcome windows built with native Win32/GDI+.

---

## Building the Native Edition (Windows)

### Prerequisites

- **MinGW-w64 / LLVM-MinGW** (`g++` with C++20 support and `windres`)

### Build

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\native\build.ps1
```

The standalone executable will be created at `native\build\LensAnywhere.exe`.

---

## Configuration Location

Settings are stored persistently per user at:

```text
%APPDATA%\LensAnywhere\settings.json
```

---

## Privacy & Legal Disclaimer

- **Data Handling**: LensAnywhere does not upload or persist screenshots on third-party image hosts or temp files; captures stay in memory and are handed off directly to your default browser for submission to Google Lens.
- **Non-Affiliation**: Independent open-source utility, not affiliated with or endorsed by Google LLC. *Google Lens* is a trademark of Google LLC.

---

## Credits & License

- **Original Author & Design**: [Utkarsh Kulshrestha (@utkarsh05kul)](https://github.com/utkarsh05kul) — [utkarsh05kul/LensAnywhere-Desktop](https://github.com/utkarsh05kul/LensAnywhere-Desktop)
- **License**: [MIT License](LICENSE)
