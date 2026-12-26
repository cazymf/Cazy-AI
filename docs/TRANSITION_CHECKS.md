# Transition pictures and timeline ranges

## Behavior

With a transition, the outgoing and incoming shots now start from separate images of the canvas. An incoming portrait in **Fit** mode fades through to the lower track or to the empty canvas along its margins. Masks, reduced scale, straight-alpha pixels and partial opacity use that same background. A plain overlap without a transition still uses the previous layer.

A transition can span independently edited fragments of the outgoing shot. The compositor keeps the background from before those fragments. Where layer order differs from time order, it restores the complete stack after the overlap. Native GL passes receive the same pair of images as the CPU graph. Later layers continue in the subsequent pass.

Marked exports, selection, content, manual previews, Quality Lab ranges and the two-shot transition preview use `ExportSettings::setTimelineRange`. Both endpoints are rounded on the timeline frame grid. The out point is exclusive. An interval covering the whole final event preserves the last picture of the full timeline, including a project with only a sub-frame clip. A smaller selection that contains no complete frame reports the problem. Requested playback chunks still round the duration independently. Paused inspection still clamps to a single sample.

Manual preview files use distinct generated names and retain their absolute start and end. Playback chunks have a separate cache. The dialog regenerates its private loop for each request. There is no shared persistent cache key across these paths.

## Local verification

Use a Release build and run CTest for `transition-editor`, `effect-stack`, `split-clock`, `paused-frame`, `timeline-range-and-export`, `crop-clock` and `gpu-stack`. The last two need a desktop OpenGL 3.3 context with an offscreen surface. Qt's offscreen platform alone can skip the GL section even when the graphics device is available.

The permanent transition test generates solid plates and a transparent source, decodes exported MP4 frames, and checks the first, midpoint and last pictures. Its assertions cover visible margins, lower tracks, straight alpha, a nonchronological layer order, a dip to black, straight overlap, range extraction, duration-only requests and invalid effects. The input materials are synthetic.

Additional native release checks used 320 × 180 test frames and a moving chart. For a 400 ms fade at 30 fps, the red channel in the incoming portrait's margin was 217 before the fade, 108 at its midpoint, 15 on its last overlapping frame and 0 at the cut. The earlier build held it at 217 until the cut. With a green lower track, the middle pixel in that margin was RGB 120, 115, 42 and the last overlapping sample was RGB 38, 185, 61. The green source then measured RGB 23, 199, 65.

At 24 fps, the marked intervals 620–1020 ms and 680–1030 ms each contain nine pictures. Previously the first included one picture of the next shot and the second lost a picture. Requesting 400 ms and 350 ms of playback at those starts still yielded ten and eight pictures respectively.

The independent checks compared split shots, rotation, masks, stacked effects, lower-layer video, dual transitions and ripple edits. An early fix lost a later shot when it appeared between the transition pair in insertion order. After limiting the background substitution, the mean absolute RGB difference between the later range and its full export fell from 80.39 to 0.018 levels. A native GL fade had a range difference of 0.016 at 30 fps and 0 at 24 fps. H.264 rate control can make excerpts differ slightly from full renders.

The checks are targeted. They do not certify every shader, blend mode, third-party media decoder or arbitrary overlap arrangement.
