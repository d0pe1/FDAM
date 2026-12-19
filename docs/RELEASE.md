# Releasing FDAM to the VCV Library

Status 2026-12-19. The VCV Library builds open-source plugins from their public
source for Windows, macOS (x64 and arm64) and Linux; a release is a request on
github.com/VCVRack/library naming the plugin and the commit.

## Decisions for Nico

- [ ] **Public repository.** The Library builds from public source. FDAM is a
      local git repo; it needs a public GitHub remote (e.g. d0pe1/FDAM). Push only
      when Nico says so.
- [ ] **Name and slug.** The slug `FDAM` can never change after the first
      release. "FDAM" and "...Mother" echo Moog's DFAM ("Drummer From Another
      Mother"); VCV refuses plugins that trade on others' trademarks. Decide whether
      to keep the name, and keep Moog out of the panel and the module description
      either way (the README states the inspiration and the non-affiliation).
- [ ] **Brand / author fields** in `rack/plugin.json`: brand, author, contact
      (authorEmail or authorUrl), pluginUrl, sourceUrl, manualUrl (the README).

## Engineering checklist

- [x] GPL-3.0-or-later, LICENSE shipped in the plugin folder
- [x] Panel text drawn at runtime, no fonts or images of others
- [x] Factory presets (`rack/presets/FDAM`, from `tools/make_presets.py`)
- [x] DSP tests headless (106 checks), anti-aliasing measured
- [x] UTF-8 paths for wavetables (`std::filesystem::u8path`)
- [ ] **Build on macOS and Linux.** Only Windows (MinGW) is built so far. The
      code is standard C++17 and the Rack API. Watch `std::filesystem` on macOS
      (it needs 10.15; if the Library toolchain targets older, read the WAV with
      Rack's `system::readFile` in the plugin instead), and the Serum folder
      detection (`HOME/Documents/Xfer/...` on macOS).
- [ ] **Sample rates.** Tested at 48 kHz. Run the checks at 44.1, 96 and 192 kHz
      (4x at 192 kHz is 768 kHz internally: check CPU).
- [ ] **CPU** under Rack's own meter with several FDAMs (headless: 1.8 % of a
      core per voice at 2x).
- [ ] **Panel polish**: the layout is functional; a designed SVG (section lines,
      a logo) would help the Library screenshot.
- [ ] **Manual**: the README serves; set it as manualUrl.
- [ ] **Version**: `2.0.0` for the first release; bump for every Library update.

## The rackbridge side (if released together)

rackbridge (LINK, CLOCKS, SEND, RECV, VOICE) has its own list: a public repo,
the "LINK" name next to Ableton's trademark, and leaving the timing-probe VST3
out of releases.
