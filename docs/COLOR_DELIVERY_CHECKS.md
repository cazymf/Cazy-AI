# Studio HQ color delivery

## Scope

Studio HQ and tone-mapped HDR delivery request limited-range BT.709. FFmpeg may negotiate the correct YUV samples while the encoder writes an incomplete H.264 video usability information (VUI) header. The bundled NVENC path wrote unspecified primaries and transfer even with a declared BT.709 matrix. The Media Foundation fallback could omit all four fields.

`VideoExport::deliveryEncoderSettings` now requests the delivery space consistently and uses the existing FFmpeg H.264 metadata filter on every encoder serving those outputs. The filter writes the sequence header. The preceding conversion and pixel format still determine the samples. Native SDR output retains its source-dependent behavior.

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

## Remaining limitations

Unknown matrix and range cannot be reliably inferred from pixel dimensions. On this machine Qt hardware playback chose BT.709 for untagged HD, while the paused graph used 601. Qt offscreen software readback also differed on some explicitly tagged BT.709 sources. The hardware path matched the tagged charts within one level on average. These viewer differences remain separate from the export fix. No global default was changed, and these checks do not certify every display, driver, decoder or external effects worker.
