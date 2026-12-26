# Creative engine master catalog

## Contact accents, camera and Foley

In [Fight Studio](docs/FIGHT_STUDIO.md), a verified contact can drive a directional burst, transient sound and short pose hold. Misses use approach sound only. Heavy aerial landings and active side steps can move surface particles. Automatic shots account for passing distance. Manual framing remains editable. The pose canvas previews the contact treatments with simplified shapes. Diagnostic views stay clear of accents. The optional WAV is generated locally from motion events.

The designs use [Riot's clarity principles](https://www.riotgames.com/en/artedu/visual-effects) and [animation event timing](https://dev.epicgames.com/documentation/unreal-engine/animation-notifies-in-unreal-engine) as references. No shaders, art or sound samples were copied. Regression fixtures check cuts, missed contacts, cadence and actual Blender visibility.

## Marker timing

In the **Impact designer**, choose Hits and blocks, Hits only, Blocks only, Counter markers or Highlights. All seven impact styles work with these clocks. Try “camera shake on every contact” or “anime impact on every other block without flash” with a selected video. Inspect the proposed times, skip pattern and minimum gap before applying. Contact markers represent hits and Block markers represent guards. Ordinary notes, including misses, do not fire. Each accepted pattern is a set of editable effect layers. Later marker changes do not retime those keys.

Select multiple pictures, then enable **All selected clips** or ask the Director for "camera shake on every other hit across all selected clips". The pattern counts eligible times once across the selection. A stacked shot can receive the same cue on several selected layers. Gaps and audio clips receive no effect. Select each affected picture in the designer to inspect its timing before applying. The operation respects clip trims and effect limits and takes one Undo step.

The rhythm regression checks velocity changes, a nonzero sample offset, 24/30/60 fps, range starts and exclusive ends, malformed patterns, undo and decoded peaks. No new renderer, shader or asset dependency.

## Interactive effect review

The progressive transport can play the reduced-cost compositor output with independent picture and sound reuse. Paused effect-key inspection moves to the matching sample even when the render loop changes window. A title reveal can defer soft edges while the designer is moving. Final title rasterization stays unchanged. Verified with mixed signal charts, a 25-card sequence, a trimmed effect and two retimed edits. See [playback review](docs/PLAYBACK_REVIEW.md).

## Smooth playback

Timeline-only review at up to a 1280-pixel long edge. Preserve speed keys, project sampling, clip effects, transforms, titles, cuts and the mix. Use frame blending for requested motion interpolation. Omit vector shutter and Studio finishing from the draft. Use a paused frame, pre-render or final render for finishing decisions. The [transport regressions](docs/PLAYBACK_REVIEW.md) check edit preservation and audio restoration.

## Directed paired movement

[Anime rendering and pose design](https://media.gdcvault.com/gdc2015/presentations/Motomura_Junya_GuiltyGearXrd.pdf) informed the emphasis on readable silhouettes. Fight Studio draws arcs from actual sampled hand, foot and blade trajectories. Impact glints are limited to qualifying contact marks. Dust uses the ground support, takeoff or landing frame. The terrace, neutral stage and two rigged actors are original geometry. Camera cuts, trajectories and scene accents are editable in Blender. The fixed side view disables accents and shares exactly the same poses. Blender 5.3, H.264 NVENC and a 180-frame 60 fps delivery were checked on Windows. Estimated joint reach and screen bounds cannot guarantee complete mesh visibility or prevent all intersections.

## Timeline source pictures

Filmstrips are optional navigation aids. They use source coordinates after the trim and speed map. The compositor and exported output never consume cached thumbnail pixels. The timeline-filmstrip test covers source replacement, constant and variable speed, offscreen scrolling, detached sound, short cuts and a portrait still.

## Title reveal continuity

Trims and splits preserve type-on progress on the original frame grid. Title generator can restart it per fragment. Tested split and uncut MP4s, repeated cuts, and reopening. No external assets or changes to the font renderer.

## Short delivery tests

[Quality Lab test render](docs/QUALITY_TEST_RENDER.md) runs the chosen recipe on a bounded edited master. The recommendation examines enabled effects, transitions, rate curves and layer activity. The timeline and worker still apply their existing operations in order. The test adds no new effect or preset identifier.

## Visual editing

Seeking can display a temporary image while the production graph renders one frame. The paused renderer shares timing, source conversion, crop, compositing, titles and effects with the existing export code. A draft may omit expensive effects. The preview cache does not feed export. Regression coverage includes numbered source frames, video and still crops, display matrices, reordered variable-rate material with Monochrome and metadata errors. This release does not add an effect or change the effect IDs.

The [paused effects check](docs/PAUSED_SEEK.md) covers a graded and sharpened video, a title, a second overlapping video, a four-frame shutter and a second inspector adjustment on the same frame. Matching inputs can share already decoded original planes. Mixed colour formats, missing history, retiming, Studio processing and transitions keep their file-based paths. Export still opens the original inputs independently.

[Static zoom](docs/PAUSED_SEEK.md#pan-crop-and-colour-controls) preserves source detail through eligible Fit crops, pan and point colour controls by sampling the output geometry once. An opaque one-to-one crop with no grade, fully covered by limited-range BT.709 YUV420P, avoids an extra RGB conversion. Live playback can sample the visible pan directly into the viewer-sized buffer. The paused software filter graph can also process Sharpen at normal scale and [simple opaque pan or scale keys](docs/PAUSED_SEEK.md#paused-colour-on-animated-clips) after grading. Clip effects, animated transforms, transitions, masks and non-normal blends keep the existing processing order. No filter identifier or project format changed.

[Single-picture optical flow](docs/PAUSED_SEEK.md#single-picture-optical-flow) keeps the full input history for motion and cut analysis while computing fewer intermediate output images on eligible pauses. Early frames, temporal shutters, RIFE and movies retain their standard synthesis cadence. Neither effect IDs nor saved recipes changed.

## Precision editing

- **Ultra with Anime / Vibrant** preserves the last numbered RIFE sample after grade and before Temporal mix. Tested all six filters with 60 generated pictures and an NVENC encode. Fractional source trims use the source picture before the boundary, excluding an outside marker.

- **Proxy conversion** shares timeline HDR checks and display conversion before resizing. Preview encodes can still use NVENC. Exports retain the original source.
- **Audio at 1×** skips the tempo filter. Tested timed impulses including the last 12 ms and compared native and retimed H.264 streams.

- **HDR input to SDR timeline** uses linear light, a fixed Möbius highlight roll-off and BT.709 output for declared PQ and HLG inputs. Checked neutral patches, mixed transitions, saturated primaries, SDR preservation and metadata. Use Optical flow on these sources. Direct Quality Lab and clip RIFE need SDR.
- **Character Replacement shot boundaries** protect pose history and background estimation from unrelated shots in a new capture. Use a separate capture when a cut or performer assignment is uncertain. This is independent from the timeline transition picker.

- **Title generator** adds direct placement and timed inspection, key-preserving text edits, track styling and a rendered layer check. Existing title fields and effects are unchanged on disk. [Title workflow](docs/PRECISION_EDITING.md#titles-and-short-exports).
- The GPU effects path now normalizes the frame clock for a RIFE intermediate before the next animation control stream. Short Studio and Quality Lab exports bound interpolation to the retained source. Optional [media tools](THIRD_PARTY_CATALOG.md#precision-editing) add filters for recipes that cannot run with only the bundled binaries.

- 41 registered clip effects include six OpenCL passes. New controls are `style.focus_lines` and `distort.prism` (0–100%) plus `distort.shockwave` (0–100 progress). The ring expands once, with clear endpoints for consecutive hits. Center values range from 0 to 1 in the effect input. The last clip transform can reposition the whole result.
- Seven impact recipes include `impact.manga` and `impact.wave` with optional flashes and single-peak or beat-synchronized placement. Every hit remains editable. Search for “speed lines” for the graphic and “slow motion” for time controls. [Workflow and reference links](docs/PRECISION_EDITING.md#directing-the-viewers-eye).

- Effects and Transitions use responsive preview tiles. Search, categories, favorites, hover playback and drag to timeline still use the same preset IDs. Ctrl+Shift+P searches existing menu commands, including speed, effects, impact and scopes. The inspector, viewer, timeline and Quality Lab share the new editor theme. [Workspace guide and checks](docs/PRECISION_EDITING.md).

- Paste attributes transfers selected layers and keyed settings to a group. Choose between retaining timing or fitting each clip, and appending or replacing effects. Windows tests cover saved results, atomic rejection, grouped history, alpha edges around radial passes, held color changes, easing and duration boundaries. See [usage and measurements](docs/PRECISION_EDITING.md).

- Zoom Blur, Spin Blur and Light Rays use the current FFmpeg OpenCL path with fixed center and animatable strength. Require an OpenCL GPU for enabled layers. Windows tests cover 24/60 fps, transparency, separate centers, render windows, device errors and cancellation.
- Layer switches survive projects and presets. The stack supports silent before/after preview. Impact designer can distribute ordinary layers across locally analyzed beats, bass hits or transients. Placement accounts for the selected sound source and clip time. The [workflow notes](docs/PRECISION_EDITING.md) include limits and checks.

- Impact designer offers Impact punch, Prismatic burst, Camera recoil, Rush focus and Dream bloom. Each is a short editable layer sequence. The renderer supports punch zoom, shake with overscan, highlight bloom, warm halation and lens streaks. Silent loop comparison, drag placement, preset and project reload, title overlays, alpha coverage, range rendering and trimmed phase have Windows regression coverage.
- Clip RIFE, Optical flow and optional Vector Motion are separate stages. Per-clip RIFE can interpolate a changing rate against original presentation timestamps. Four monitor scopes are available under Workspace for sampled SDR preview analysis.

- The 529 transitions comprise 58 FFmpeg styles, 12 expression ports, 3 new RGB expressions, 450 bundled GPU shaders and 6 CAI signature shaders. The GPU designs are Whip Pan, Punch Zoom, Film Leak, Glass Prism, Ink Bloom and Focus Pull. Dip to black, Dip to white and Soft Dissolve run on the CPU. The Windows sweep drew all 456 shaders on one RTX 4080. All 73 software styles rendered. Pixel comparisons cover a subset. A cached strip supports hover playback and scrubbing. The transition editor uses the current pair of clips for its own preview.
- Video FX exposes clip effects, Studio project effects, saved stacks and speed search shortcuts. Animated Gaussian blur changes both axes. The clip stack editor exposes only controls supported by that tool.
- See [Precision editing](docs/PRECISION_EDITING.md) for test scope, limitations and the difference between clip motion interpolation and output frame generation.

## MMD Studio

The MMD scene worker uses textured two-band shading, edge lighting, optional imported materials, a tracking camera or VMD camera, Cycles shutter blur, and rigid body baking. Transparent output uses ProRes 4444. Test fixture and limitations are described in docs/MMD_STUDIO.md.

## Character Replacement automatic detail - Tested on short fixtures

Depth Anything V2 Small estimates nearer surfaces, FFmpeg composites an RGBA foreground, and OpenCV registers background features for an editable orthographic camera. MediaPipe face blendshapes and 21-point hand estimates drive available rig controls. Scope and evidence in docs/3D_STUDIO_RESEARCH.md.

## Character Replacement beta - Tested on a short fixed shot

A selected track's segmentation series drives a temporal background plate. A Blender orthographic render follows image hips and scales from median torso size. The original audio and composite are saved to MP4. This is a baked clip. Manual mask padding and bottom strip preservation do not provide depth ordering.

## Subframe optical-flow blur - Tested

Native clip motion interpolation with frame blending samples at twice output FPS through 60 FPS in full renders, mixes 2N-1 samples and selects even frames. Reuses [FFmpeg minterpolate and tmix](https://ffmpeg.org/ffmpeg-filters.html#minterpolate). One-second 30 FPS fixture decoded to 30 frames. Separate Studio vector motion, animated transform blur and draft playback retain their existing paths. Occlusions and cuts can still produce artifacts.

Statuses are **Not started**, **In development**, **Implemented**, **Tested**, and **Blocked**. Parentheticals limit the coverage of a tested entry. A tested subset leaves the rest of that capability open. The registered effects have a shared FFmpeg render test using an ordered stack, save/reopen, and a preview-range comparison.

## Motion and camera

| Capability | Status |
| --- | --- |
| Directional blur (horizontal and vertical) | Tested |
| Camera rotation and tilt (2D rotation only) | Tested |
| Dynamic zoom (scale keyframes) | Tested |
| Motion trails | Tested |
| Frame blending | Tested |

| Capability | Status |
| --- | --- |
| Optical flow motion blur | Tested |
| RSMB-style motion blur | Not started |
| Radial blur | Not started |
| Zoom blur | Not started |
| Vector motion blur | Tested |
| Camera shake | Not started |
| Camera tracking | Not started |
| Handheld motion simulation | Not started |
| 3D camera movement | Not started |
| Parallax | Not started |
| Ghosting and motion echoes | Not started |
| Velocity-based effects | Tested (editable continuous ramps and nearest-beat alignment) |
| Smooth acceleration and deceleration | Tested (piecewise-linear speed with continuous rate at knots) |

## Glow and lighting

| Capability | Status |
| --- | --- |
| Edge glow | Tested |

| Capability | Status |
| --- | --- |
| Advanced bloom | Tested |
| Anamorphic glow | Tested |
| Deep glow | Not started |
| Neon glow | Not started |
| Light rays | Not started |
| God rays | Not started |
| Lens flares | Not started |
| Light leaks | Not started |
| Strobe lighting | Not started |
| Dynamic exposure flashes | Not started |
| Light streaks | Not started |
| Volumetric lighting simulation | Not started |
| Reflective lighting | Not started |
| Animated shadows | Not started |

## Distortion

| Capability | Status |
| --- | --- |
| RGB displacement (opposed red/blue horizontal shift) | Tested |
| Lens distortion | Tested |

| Capability | Status |
| --- | --- |
| Turbulent displacement | Not started |
| Wave distortion | Not started |
| Ripple distortion | Not started |
| Heat distortion | Not started |
| Mesh warping | Not started |
| Fisheye | Not started |
| Bulge and pinch | Not started |
| Swirl | Not started |
| Liquify | Not started |
| Perspective distortion | Not started |
| Displacement maps | Not started |
| Shockwave distortion | Not started |
| Stretch and smear | Not started |
| Pixel displacement | Not started |

## Glitch and retro

| Capability | Status |
| --- | --- |
| RGB splitting | Tested |

| Capability | Status |
| --- | --- |
| Datamosh-style effects | Not started |
| Digital corruption | Not started |
| VHS | Not started |
| CRT | Not started |
| Scanlines | Not started |
| Signal interference | Not started |
| Pixel sorting | Not started |
| Compression artifacts | Not started |
| Screen tearing | Not started |
| Chromatic aberration | Not started |
| Analog noise | Not started |
| Retro film | Not started |
| Frame skipping | Not started |
| Digital jitter | Not started |

## Color and cinematic

[SDR delivery tests](docs/COLOR_DELIVERY_CHECKS.md#native-delivery-and-playback-cache) cover colour declarations and sample levels after grading, mirroring, monochrome and zoom.

| Capability | Status |
| --- | --- |
| Vibrance | Tested |
| Contrast adaptive sharpening | Tested |
| Debanding | Tested |
| Denoising (chroma only) | Tested |
| Film grain | Tested |
| Cinematic vignette (adjustable angle) | Tested |
| Color isolation (red only) | Tested |

| Capability | Status |
| --- | --- |
| RGB curves | Not started |
| Hue and saturation curves | Not started |
| Color wheels | Not started |
| Lift gamma and gain | Not started |
| Highlights and shadows | Tested |
| White balance | Not started |
| Selective color | Not started |
| 3D LUT import | Tested |
| HDR tone mapping | Not started |
| Clarity and texture enhancement | Not started |
| Cinematic depth of field | Tested |
| Halation | Not started |
| Film emulation | Not started |
| Gradient mapping | Not started |
| Duotone and tritone | Not started |
| Automatic color matching | Not started |

## Stylization

| Capability | Status |
| --- | --- |
| Edge detection (legacy edge glow) | Tested |
| Mosaic | Tested |
| Mirror and symmetry (flip only) | Tested |

| Capability | Status |
| --- | --- |
| Anime-style processing | Not started |
| Cel shading | Not started |
| Cartoon effects | Not started |
| Comic book effects | Not started |
| Posterization | Not started |
| Pencil and sketch effects | Not started |
| Painting effects | Not started |
| Neon outlines | Not started |
| Silhouette effects | Not started |
| Halftone | Not started |
| Pixel art | Not started |
| Kaleidoscope | Not started |
| Embossing | Not started |
| Holographic effects | Not started |

## Particles and energy

| Capability | Status |
| --- | --- |
| Particle emitters | Not started |
| Sparks | Not started |
| Fire | Not started |
| Smoke | Not started |
| Fog | Not started |
| Snow | Not started |
| Rain | Not started |
| Dust | Not started |
| Embers | Not started |
| Lightning | Not started |
| Energy trails | Not started |
| Shockwaves | Not started |
| Aura effects | Not started |
| Magic circles | Not started |
| Floating particles | Not started |
| Particle explosions | Not started |
| Particle attraction and repulsion | Not started |

## Transitions

| Capability | Status |
| --- | --- |
| Slide (one direction) | Tested |
| Cross dissolve | Tested |
| Duration control for existing presets | Tested |

| Capability | Status |
| --- | --- |
| Zoom in and out | Not started |
| Whip pan | Not started |
| Spin | Not started |
| Camera shake | Not started |
| Motion blur | Not started |
| Push | Not started |
| Swipe | Not started |
| Warp | Not started |
| Morph | Not started |
| RGB glitch | Not started |
| Datamosh-style transition | Not started |
| Flash | Not started |
| Light leak | Not started |
| Exposure transition | Not started |
| Ripple | Not started |
| Shockwave | Not started |
| Mask reveal | Not started |
| Shape reveal | Not started |
| Iris | Not started |
| Luma wipe | Not started |
| Gradient wipe | Not started |
| Particle dissolve | Not started |
| Liquid transition | Not started |
| Page curl | Not started |
| 3D cube | Not started |
| 3D flip | Not started |
| Perspective rotation | Not started |
| Dip to black or white | Not started |
| Custom shader transitions | Not started |
| Configurable direction intensity easing motion blur and synchronization across applicable transitions | Not started |

## Timeline and animation

| Capability | Status |
| --- | --- |
| Clip trimming and splitting | Tested |
| Transform controls | Tested |
| Position scale rotation and opacity | Tested |
| Blending modes | Tested |
| Effect stacking and reordering | Tested |
| Undo and redo | Tested |

| Capability | Status |
| --- | --- |
| Keyframes for all applicable parameters (transform and 16 effect parameters available) | In development |

| Capability | Status |
| --- | --- |
| Unlimited practical video and audio layers | Not started |
| Nested compositions | Not started |
| Adjustment layers | Not started |
| Compound clips | Not started |
| Graph editor | Not started |
| Custom BÃ©zier curves | Not started |
| Speed ramps | Tested (direct editing and a Director beat-ramp proposal) |
| Optical flow interpolation | In development (block-motion interpolation tested; dense or GPU interpolation still open) |
| Freeze frames | Not started |
| Reverse playback | Not started |
| Looping | Not started |
| Time remapping | In development (forward variable-rate curves tested) |
| Motion paths | Not started |
| Parenting and grouping | Not started |
| Reusable presets | Not started |
| Reusable compositions | Not started |

## Masking and compositing

| Capability | Status |
| --- | --- |
| Rectangle and ellipse masks | Tested |
| Mask feathering | Tested |
| Motion tracking (point only) | Tested |
| Multilayer compositing | Tested |

| Capability | Status |
| --- | --- |
| Custom masks | Not started |
| BÃ©zier masks | Not started |
| Animated masks | Not started |
| Mask expansion | Not started |
| Object tracking | Not started |
| Rotoscoping | Not started |
| Background removal | Not started |
| Chroma key | Not started |
| Luma key | Not started |
| Alpha mattes | Not started |
| Depth-based compositing | Not started |
| Subject isolation | Not started |
| Perspective correction | Not started |
| Planar tracking | Not started |

## Audio

| Capability | Status |
| --- | --- |
| Limiter (master output) | Tested |
| Time stretching (constant rate) | Tested |
| Audio crossfades | Tested |

| Capability | Status |
| --- | --- |
| Waveform visualization | Tested |
| Beat detection | Tested |
| BPM analysis | Tested |
| Transient detection | Tested |
| Automatic beat markers | Tested |
| Beat-synchronized cuts and effects | In development |
| Audio-reactive animation | Not started |
| Volume automation | Tested for clip-level gain curves, timed dips and boosts, linked crossfades and 48 kHz output |
| Equalizer | Not started |
| Compressor | Not started |
| Reverb | Not started |
| Echo | Not started |
| Noise reduction | Not started |
| Pitch shifting | Not started |
| Automatic ducking | Not started |
| Vocal and instrumental separation | Tested (local stems feeding lyric transcription; standalone stem placement remains open) |
| Automatic sound-effect placement and synchronization | Not started |

## Text and typography

| Capability | Status |
| --- | --- |
| Basic titles | Tested |

| Capability | Status |
| --- | --- |
| Advanced text editor | Not started |
| Arabic and RTL verification | Not started |
| Animated typography | Tested (editable fade, pop and rise transitions and character reveal) |
| Per-character animation | Tested (cluster-aware typewriter reveal using shaped glyphs) |
| Word-by-word animation | Tested (timed editable titles with per-word animation) |
| Kinetic typography | Tested (word and shaped-character animation with editable styling) |
| Typewriter effects | Not started |
| Text tracking | Not started |
| Text masking | Not started |
| Text gradients | Tested (two-color vertical fill) |
| Text glow | Tested (adjustable color and radius) |
| Text distortion | Not started |
| 3D-style text | Not started |
| Automatic subtitles | Not started |
| Animated captions | Not started |
| Lyric synchronization | Tested (editable timed word clips and per-word entry animation on real music) |
| Reusable text presets | Not started |

## AI creative intelligence

| Capability | Status |
| --- | --- |
| Scene detection | In development |
| Object recognition | In development |
| Subject segmentation | Not started |
| Depth estimation | Not started |
| Face and subject tracking | Not started |
| Speech recognition | Not started |
| Automatic captioning | Not started |
| Audio analysis | Not started |
| Gameplay highlight recognition | In development (adaptive scan and manual source-marker confirmation tested on combat and a Varesa plunge) |
| Video content understanding | In development |
| Automatic reframing | Not started |
| Shot selection | Not started |
| Automatic beat synchronization | In development |
| Automatic effect selection | Not started |
| Intelligent transition selection | Not started |
| Upscaling and restoration | Not started |
| Frame interpolation | Not started |
| Automatic cinematic editing | Not started |
| Natural-language editing commands (local model, registered tools, review before applying) | Tested |
| AI-generated editing plans (timeline metadata only) | Tested |
| AI review and refinement | Not started |

## AI-controllable tools

| Capability | Status |
| --- | --- |
| Unique IDs descriptions categories parameter definitions ranges defaults input/output compatibility keyframe support flags execution validation errors and undo for registered tools | Tested |
| Ordered JSON actions | Tested |

| Capability | Status |
| --- | --- |
| Registry coverage for all editing operations | In development |

| Capability | Status |
| --- | --- |
| Automatic preview evaluation and refinement | Not started |
| Model invocation from the editor | Not started |

## Technical

| Capability | Status |
| --- | --- |
| C++20 | Tested |
| Qt 6 | Tested |
| FFmpeg integration | Tested |
| Shared preview/export pipeline | Tested |
| CUDA compositing where eligible | Tested |
| NVENC | Tested |
| Cached proxy segments and prefetch | Tested |
| RTX 4080 validation | Tested |

| Capability | Status |
| --- | --- |
| Broader modular rendering and multithreading optimization | In development |

| Capability | Status |
| --- | --- |
| NVDEC verification | Not started |
| ONNX Runtime integration | Not started |
| TensorRT integration | Not started |
| OpenCV integration | Not started |
| Optical flow processing | Tested (Studio Farnebäck vector blur applied to retimed footage; GPU path remains open) |
| Shader-based effects | Not started |
| Dedicated GPU resource management | Not started |
| Hardware-aware quality profiles | Not started |

## Effect management

| Capability | Status |
| --- | --- |
| Categories | Tested |
| Search | Tested |
| Adjustable parameters | Tested |
| Effect stacking | Tested |
| AI-accessible effect metadata | Tested |

| Capability | Status |
| --- | --- |
| Favorites (local browser preferences) | Implemented |
| Saved presets (creative effect stacks) | Tested |
| Live browser thumbnails | Not started |
| Balanced and maximum-quality profiles | Not started |
| Custom user presets (creative effect stacks) | Tested |

## Registered tools in this checkpoint

`transition.library` exposes 58 built-in FFmpeg styles and 12 GL Transitions ports. Tested native families include directional wipes and slides, circle and rectangle reveals, black and white fades, dissolve, pixelize, zoom-in, horizontal blur, and radial. Duration is adjustable and the adjacent clips receive audio crossfades. Easing, intensity and motion-blur controls across the whole library remain open.

The legacy GL ports include CrossWarp, Crosshatch, Cube, Doorway, Dreamy, Hexagonalize, Pinwheel, PolkaDotsCurtain, RandomSquares, Swap, Swirl and WaterDrop. They run as fixed-parameter CPU expressions in FFmpeg.

The 450 compatible upstream two-input MIT shaders are **Tested** for direct OpenGL compilation and rendering with defaults on the RTX 4080. The same registry exposes them with the `gpu.` prefix. GPU CrossWarp, Cube and Swirl also passed timeline rendering, including a sampled preview/export comparison. External textures, arbitrary custom shaders, shader parameter animation and OpenFX hosting remain open.

OpenFX hosting is **In development**. The Windows reference worker renders caller-supplied, tightly packed RGBA frames in one plugin instance with the SDK's invert plugin and checks every output byte from the isolated fixture. Production plugin discovery, parameter mapping, and shared timeline rendering remain open.

`blur.gaussian`, `blur.horizontal`, `blur.vertical`, `distort.chroma`, `distort.lens`, `retro.rgb`, `retro.grain`, `color.cas`, `color.deband`, `color.hue`, `color.lift`, `color.contrast`, `color.saturation`, `color.vignette`, `color.vibrance`, `color.exposure`, `color.chroma_denoise`, `color.isolate_red`, `style.mosaic`, `style.negative`, `style.mirror`, `style.flip`.

Example selected-clip action: `{"tool":"color.vibrance","parameters":{"amount":0.25}}`. Use **Effects â†’ Copy tool manifest** for the current descriptors.

Timeline tools `clip.move`, `clip.trim`, `clip.split`, `clip.remove`, and `effects.clear` are **Tested**. An optional `clipIndex` refers to the zero-based clip order immediately before each action. The complete batch either applies as one undo step or leaves the project unchanged.

**Effects â†’ Plan edits with local AI** connects to a running Ollama service on loopback port 11435 or 11434. It sends timeline metadata and the tool manifest, then offers the generated JSON for review and execution. The planner receives no media frames or source file paths.

Beat tracking, BPM and transient detection use local librosa analysis. Source-relative beats persist with the clip and inform timeline snap points and cut commands. A synthetic 120 BPM source verified detected beats, editable cuts, project reopen and shared rendering. Automated effect synchronization and musical-drop detection remain open.

## Reference-guided lyric titles - v0.4.6

`text.placeLyrics` accepts an optional strictly validated `referenceStyle` with installed font, uppercase flag, Normal/Difference blend, animation choice and up to eight normalized position/size layouts. New words remain individual editable timeline titles. Natural reference-lyric requests run local frame analysis before source-audio transcription and offer one atomic proposal. Sparse frame analysis uses hard word changes; exact motion reconstruction is not claimed.

Difference composition is shared by preview/export and persists as an appended blend enum. Synthetic validation covers retained edits/retiming, rollback, persistence, pixel inversion, transparent background and preview/export parity. Real Qwen reference recognition and full local speech integration require their own hardware checks. No effect engine or model runtime was added.

### v0.4.7 fade editing and preview boundaries

Existing video/title and audio fade fields now have draggable timeline handles and painted ramps. Matching linked A/V events receive corresponding fades through the same undoable project command; persistence and shared preview/export filters are reused. A title-boundary fallback fix allows preview render windows to span successive words. No new effect algorithm or separate export path. Regression covers fade gestures, linked values, undo/redo, reopen and render-window boundaries; existing creative-render coverage verifies shared fade composition.

### v0.4.11 audio envelopes and preview budgeting

Clip automation uses gain points keyed to source time and existing FFmpeg volume filtering before track effects. Bounded preview windows lower the concurrent graph cost of non-normal blend events. Export retains original media and the existing final rendering path. Range export regression measures the expected gain dip across a render-window offset.

## Creative expansion — look pack A (development, unverified on Windows)

Eight fixed-strength looks are registered in the shared native creative action registry: monochrome, sepia, warm amber, cool blue, high-key, low-key, posterize and solarize. They use existing `hue` and `lutyuv` filters and are exposed to the effect browser and Director manifest. They are static presets, not keyframeable parameters. The test suite includes individual application, preset round-trip, and shared render-window comparison. Windows CI is pending; no new plugin host or templates are included in this checkpoint.

## 3D Studio

The separate workspace generates an animated rig scene and transparent video. CAI composites the MOV through its existing alpha layer path. [3D Studio guide](docs/3D_STUDIO.md)

## v0.5.0 Composition Studio

Native vector shapes, parent transforms, time keys, polygon masks, tint and opacity stacks, blend modes, seeded particles, sine oscillation and temporal supersampling are integrated. Alpha snapshot rendering and edited Blender camera, light and bone delivery verified. Automatic roto and full nested timeline rendering remain open.

## Montage reconstruction

Montage Replicator assembles existing timeline cuts, transitions, motion curves, velocity keys, grades, masks, and effects. Review exports are generated by the native exporter. The comparison score measures cut timing and average exposure.

## Finishing presets

The [finishing preset workflow](docs/FINISHING_PRESETS.md) reuses the clip's primary look and color, project track faders and audio effects, and the existing Quality Lab encoder and picture controls. It neither rebuilds nor replaces a clip's effect stack. The two-rate marked-range test checks all selected and control pictures, all 48 interior audio windows, persistence with a missing library entry and live-render history protection.
