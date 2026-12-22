# OmaScan

![OmaScan](docs/screenshot.png)

AI-native Omarchy document scanner with auto-crop, auto-rotate, searchable PDF/A OCR, and human-approved DocControl filing.

## Features

- **Direct SANE capture** (auto-detects Fujitsu ScanSnap `epjitsu` scanners)
- **Automatic cleanup**: flat scanner-backing auto-crop (`ImageOps`), Tesseract OSD auto-rotate, and manual 90° rotate/crop/reset before saving
- **Searchable PDF/A OCR**: runs `ocrmypdf` off the GUI thread while preserving exact cropped page dimensions
- **AI-native DocControl filing**: combines OCR text + page vision (`GEMINI_API_KEY` or `OPENAI_API_KEY`, plus a deterministic offline fallback) to pre-fill 4-level DocControl codes (`Entity-Owner-Discipline-Type`), live next sequence preview, filename, price suffix (`INV`/`QTE`), destination folder, and PII warnings. Remote allocation only happens when you click **Approve & Save**.
- **Headless CLI for agents**: `omascan clean`, `omascan suggest --json`, and `omascan skill install` work without a display (`QT_QPA_PLATFORM=offscreen`).

## Configuration

- **Default save folder:** `~/.config/omascan/config.json` (`{ "saveDirectory": "/path/to/scans" }`), falling back to `~/Documents`.
- **DocControl API:** set `DOCCONTROL_BASE_URL` and `DOCCONTROL_TOKEN`, or place `{ "baseUrl": "https://your-host/dc", "token": "..." }` in `~/.config/doccontrol/config.json`.
- **AI vision triage:** set `GEMINI_API_KEY` or `OPENAI_API_KEY`.

## Keyboard shortcuts

| Key | Action |
|---|---|
| `Space` | Scan a new page |
| `R` / `Shift+R` | Rotate current page right / left |
| `C` | Auto-crop scanner margins |
| `A` | Run AI triage and filename suggestion |
| `Ctrl+S` | Approve and save PDF |
| `Delete` | Remove current page |
| `?` / `F1` | Show or hide shortcuts |
| `Q` / `Ctrl+Q` | Quit |

## Build & test

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```
