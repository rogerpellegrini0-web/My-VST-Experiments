# Robotmakers logo assets

Put this folder in your project, for example at `assets/logo/`.

## Files

| File | Use |
|---|---|
| `robotmakers-mark-color.svg` | Robot mark in full color. Works on dark or light backgrounds. |
| `robotmakers-mark-white.svg` / `-black.svg` | One-color robot mark. The eyes, mouth and screen are transparent cut-outs. |
| `robotmakers-logo-on-dark.svg` | Color robot with light text, for dark plugin UIs. |
| `robotmakers-logo-on-light.svg` | Color robot with dark text, for light backgrounds. |
| `robotmakers-logo-white.svg` / `-black.svg` | One-color full logo. |
| `png/` | Pre-rendered PNGs of the mark (64–1024 px) and the logos (48/96/192 px tall, so 1x/2x/4x). |

The SVGs use only flat paths and solid fills: no gradients, filters, embedded fonts or `<text>` elements. They render correctly in JUCE's `Drawable` SVG parser and similar lightweight renderers.

## Colors

| Role | Hex |
|---|---|
| Head (silver) | `#B8B8BE` |
| Body (blue) | `#1F4FA8` |
| Ears and waveform (yellow) | `#F2C230` |
| Eyes, mouth and screen | `#141416` |
| Light text | `#EDEDED` |

## Font note

The wordmark is converted to vector outlines, so no font is needed at runtime. The outlines are drawn from **Roboto Condensed Medium** (SIL Open Font License), a free stand-in for Futura Condensed. To switch to real Futura, get a licensed copy of the font and regenerate the outlines.

## Example prompt for Claude Code

> Add `assets/logo/robotmakers-logo-on-dark.svg` to the plugin header. Embed it with BinaryData, draw it with `juce::Drawable::createFromImageData`, keep its aspect ratio, make it 40 px tall, and left-align it with 16 px padding.
