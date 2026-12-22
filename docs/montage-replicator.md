# Montage Replicator

Open Montage Replicator from the menu bar. Choose a reference and add your own footage. Analyze to inspect the shots and detected titles. Edit a title, exclude unwanted text, or assign a source and in-point to a shot. Build and review the result, then open the generated project in CAI for standard editing and export.

The workspace uses the local 3D Studio runtime. Cut detection combines frame differences with rolling thresholds. Optical flow estimates motion and measures features used to rank candidate shots. SciPy peak detection supports onset and rhythm measurements. The optional OCR downloads a pinned RapidOCR wheel on first use and verifies its SHA-256 before loading its ONNX models.

- [PySceneDetect detector reference](https://www.scenedetect.com/docs/latest/api/detectors.html)
- [OpenCV, Apache-2.0](https://github.com/opencv/opencv)
- [SciPy peak detection](https://docs.scipy.org/doc/scipy/reference/generated/scipy.signal.find_peaks.html)
- [RapidOCR, Apache-2.0](https://github.com/RapidAI/RapidOCR)
- [Pinned RapidOCR 1.4.4 package](https://pypi.org/project/rapidocr-onnxruntime/1.4.4/)
- [PaddleOCR, Apache-2.0](https://github.com/PaddlePaddle/PaddleOCR)

Edit DNA describes visible and audible signals without media paths. Individual reconstruction jobs also save their local media assignments in a separate comparison report. The score measures cut timing within two reference frames and mean exposure. The best iteration is kept. The renderer and timeline use existing CAI project fields.

A flattened video leaves the original keyframes, layered effects, fonts, and hidden source material ambiguous. The engine estimates editable settings from the visible result. Cuts already baked into replacement footage can introduce additional cut points. Review OCR before export, especially with animated or stylized lettering.
