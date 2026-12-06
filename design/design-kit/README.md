# LumenOS design kit

## Try the mirror

Open **LumenOS-demo.html** in a browser. Choose Day, Sunset or Night with the buttons, arrow keys or a horizontal drag on the display. Use **Choose video** to play a vertical iPhone clip in Day. If the browser cannot decode the original MOV, try an H.264 MP4 export. The demo uses cropped Gulf imagery by day and the supplied palm photo for sunset. Clock, weather and tide values are examples.

The portrait display is shown inset in full-height glass. Its placement is illustrative. The implementation uses a 9:16 layout for a 1080 × 1920 portrait canvas.

## Camera

In the extracted folder, run `python3 -m http.server 8000 --bind 127.0.0.1`, then open [the local demo](http://localhost:8000/LumenOS-demo.html) in Chrome or Edge. Select **Enable camera** and grant permission. Hold one open palm, swipe left for the next scene or right for the previous scene, then lower your hand before repeating. Disable Camera releases the stream. The browser downloads MediaPipe and its hand model when enabled. Camera frames and the selected video are processed locally by the demo. The first version uses a 0.18 frame-width swipe threshold within 650 ms. Tune that threshold on the actual mirror based on camera placement and viewing distance.

## Wordmarks

Each transparent SVG contains editable paths and renders without font installation. Preview the white art against a dark or photographic background.

| File | Use |
|---|---|
| LumenOS-daybreak.svg | Primary white signature with a sun-edge glint at the O |
| LumenOS-sunwash.svg | Directional highlights on the L and O for a bright opening |
| LumenOS-quiet-white.svg | Solid lettering for settings or the subdued night display |

## UI theme

The standalone CSS tokens in `theme.css` are also embedded in the demo. Day uses cool sea glass and white. Sunset warms the accent to sand. Night uses black-blue glass, muted text and a restrained amber tide line. Keep video overlays crisp and add a translucent scrim for readability over bright sky and surf.

| Role | Resource | Use |
|---|---|---|
| Interface text | [Instrument Sans](https://fonts.google.com/specimen/Instrument+Sans) | Weather, settings, tides and labels |
| Clock and numbers | [Manrope](https://fonts.google.com/specimen/Manrope) | Light clock weights with tabular numerals where supported |
| Primary icons | [Lucide](https://lucide.dev/icons/) | Sun, cloud-sun, moon, waves, hand, video and video-off |
| Alternate icon family | [Phosphor](https://phosphoricons.com/) | Consistent lighter stroke weights across the UI |
| Rounded system icons | [Material Symbols](https://fonts.google.com/icons) | Gesture controls and camera permission settings |

Use one family throughout the UI. Start with Lucide outline icons and pair unfamiliar controls with labels. The prototype uses system font fallbacks and its own simple vector elements. The linked font and icon assets can be installed locally for a kiosk build.
