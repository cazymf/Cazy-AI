# Colour delivery

## Scope

Studio HQ and tone-mapped HDR delivery request limited-range BT.709. FFmpeg may negotiate the correct YUV samples while the encoder writes an incomplete H.264 video usability information (VUI) header. The bundled NVENC path wrote unspecified primaries and transfer even with a declared BT.709 matrix. The Media Foundation fallback could omit all four fields.

`VideoExport::deliveryEncoderSettings` now requests the delivery space consistently and uses the existing FFmpeg H.264 metadata filter on every encoder serving those outputs. The filter writes the sequence header. The preceding conversion and pixel format still determine the samples. Standard SDR retains its source-dependent matrix and levels. The [native delivery check](#native-delivery-and-playback-cache) covers recovery of complete source declarations.

## Reproduction

Run the `hdr-delivery` CTest from a Release build with the bundled FFmpeg and FFprobe. It generates independent 10-bit PQ and HLG charts, exports them, and passes the verified SDR master through the same compositor again. It checks decoded patch codes, frame counts and both MP4 and extracted Annex B H.264 metadata. The hardware part probes NVENC HQ support and verifies which encoder actually ran. If the probe fails the test reports that portion as skipped.

The original NVENC export failed the SDR repeat at exit 9. The sequence described limited-range BT.709 matrix coefficients with unknown transfer and primaries. After the fix all four values match. The check also covers NVENC HDR preview, software encoding, a marked range, segmented delivery and incompatible input.

## Independent Windows checks

An isolated harness used a second chart of 24 patches, shifted halfway through 12 pictures. The source codes were computed from RGB directly with 601 or 709 matrix coefficients and full or limited quantization. The 601 test kept BT.709 primaries and transfer to isolate matrix conversion. Both a 320 × 180 chart and a 1280 × 720 chart were exercised. The fallback encoder was explicitly selected in the harness.

Mean absolute RGB error at patch centers, on a 0–255 scale, measured with the Windows Media Foundation RGB32 reader on 320 × 180 Studio HQ High outputs follows.

| Encoder | Input matrix and range | Before | After |
| --- | --- | ---: | ---: |
| OpenH264 | BT.709 limited | 0.31 | 0.31 |
| NVENC | BT.709 limited | 5.51 | 0.31 |
| NVENC | BT.709 full | 5.40 | 0.47 |
| NVENC | 601 limited | 5.31 | 0.46 |
| Media Foundation | BT.709 limited | 5.65 | 0.65 |
| Media Foundation | BT.709 full | 9.17 | 0.73 |
| Media Foundation | 601 limited | 0.91 | 0.65 |

- Media Foundation NV12 and FFmpeg software decoding yielded identical YUV samples on the nine corrected combinations. The maximum channel error on the NVENC 709 limited chart fell from 30 to 1 in the Windows RGB32 reader.
- Compared every decoded YUV byte across 60 paired OpenH264 and NVENC exports, including transforms, tagged and untagged sources, and default and Studio HQ profiles. All 720 pictures were unchanged. Native profile tag values also stayed unchanged. The separate Media Foundation fallback needed the actual range and matrix request as well as the sequence header.
- The local Athena color check accepted the corrected NVENC and Media Foundation SDR outputs against matching square-pixel BT.709 references at pictures 0, 6 and 11. The old NVENC signal failed the metadata prerequisite.

## Native delivery and playback cache

A clean BT.709 chart exported through the ordinary edited timeline kept its limited range and matrix on OpenH264 and NVENC but lost primaries and transfer. The same issue occurred in a graded variable-rate edit at 60 fps. The Media Foundation encoder could omit all four fields. A Windows RGB32 reader then decoded some strongly coloured patches up to 30 levels away from their reference. The YUV pictures agreed between FFmpeg and Media Foundation NV12.

The normal compositor now preserves a declared BT.709 signal when every video contributing to the requested range agrees on BT.709 matrix, transfer, primaries and full or limited levels. It accepts 8-bit planar 4:2:0 with those tags. Generated titles and audio tracks do not supply a source declaration. Stills, external motion passes, GPU shader transitions, Studio FX, conflicting declarations and incomplete inputs retain the existing negotiation. A marked range containing just the known portion can qualify independently. Purposeful Studio HQ conversion and validated HDR tone mapping retain their separate delivery policy.

The final filter supplies primaries and transfer for the MP4 muxer. The matrix and range still negotiate through the encoder. The H.264 metadata filter fills in the VUI. The original `ffprobe` stream check could pass when only the VUI was present, so the regression also reads the MP4 `colr` box's `nclx` values, extracts the elementary stream and decodes every test picture. The assembly checks use 26 distinct cuts to exceed the 24-input budget in both the MOV copy and lossless HQ paths. Two adjacent cuts alone did not test that path.

Run `ctest --test-dir $build -R '^hdr-delivery$' -V` with the bundled media tools. The test includes full and limited SDR, incomplete and mixed declarations, marked selections, playback caches and PQ/HLG. The [finishing benchmark](FINISHING_PRESETS.md#paused-color-and-encoder-fallback) checks all four colour fields, the MP4 box, visible patches and audio separately.

Using the independent 24-patch chart above, the Windows RGB32 results on limited 320 × 180 BT.709 were as follows. Each pair gives mean absolute error and maximum channel error on the 0–255 scale.

| Encoder | Standard before | Standard after | Playback cache before | Playback cache after |
| --- | ---: | ---: | ---: | ---: |
| OpenH264 | 5.514 / 30 | 0.306 / 1 | 5.528 / 30 | 0.319 / 2 |
| NVENC | 5.514 / 30 | 0.306 / 1 | 5.514 / 30 | 0.306 / 1 |
| Media Foundation | 5.771 / 30 | 0.764 / 3 | 5.771 / 30 | 0.764 / 3 |

- Compared 105 standard, Studio, playback and control files plus 40 effect files against `1b4a672`. All 1,740 pictures matched byte for byte in the visible YUV planes, excluding decoder alignment padding. The two decoders also agreed. Controls included mixed levels, 601, missing transfer, different gamma and unknown tags. All 16 paused PNGs matched. The limited 709 paused chart had 0.875 mean error and 3 maximum.
- Five reopened edits in the [animated-clip fixture](PAUSED_SEEK.md#paused-colour-on-animated-clips) matched 260 PNGs and 505 independently decoded RGB pictures against the older `162f37e` control. The local colour check on the tagged 60 fps hold previously rejected missing primaries and transfer. The revised file passed at pictures 5, 8, 19, 49, 69, 108, 137 and 155.
- Windows Media Foundation RGB32 misinterpreted full range even in the input file (9.139 mean, 19 maximum). The full-range OpenH264 output kept the source levels, measured 1.076 mean error using the declared matrix and levels directly, and measured 9.194 via that Windows reader. Changing the stored levels to suit that reader would change the intended signal. Studio HQ can produce a separate limited-range delivery.

## Remaining limitations

Unknown matrix and range cannot be reliably inferred from pixel dimensions. On this machine Qt hardware playback chose BT.709 for untagged HD, while the paused graph used 601. Qt offscreen software readback also differed on some explicitly tagged BT.709 sources. The hardware path matched the tagged charts within one level on average. These viewer differences remain separate from the export fix. No global default was changed, and these checks do not certify every display, driver, decoder or external effects worker.
