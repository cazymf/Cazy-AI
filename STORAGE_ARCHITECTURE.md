# Cazy AI storage architecture

## Drive roles

The primary workspace on this workstation is `G:\CazyAI` on NVMe. It contains Application, Development, Models, Dependencies, SDKs, Plugins, Effects, Shaders, Transitions, Presets, Cache, Temp, Projects, ActiveAssets, Build and Logs. The verified Git checkout is `Development\Cazy-AI`, the portable Qt, FFmpeg, SDK and packaging bundle is `Development\BuildEnvironment`, and fresh build outputs are under `Build`. Shared Visual Studio Build Tools and the NVIDIA driver remain system-managed.

The archive workspace is `F:\CazyAI_Storage` on HDD. It contains ModelLibrary, AssetLibrary, StockFootage, AudioLibrary, SoundEffects, Music, Textures, Templates, LUTs, ArchivedProjects, FinishedExports and Backups. Existing projects retain their original media references. Copying a source into the managed cache does not alter those references or delete the source.

## Current behavior

- **Settings → Storage and Resources** persists the primary and secondary workspace and free-space reserve. It detects missing/read-only folders, shows capacity and reports Windows seek-penalty media type when the device exposes it. The reserve defaults to 100 GiB.
- **Measure folder usage** scans configured Cazy AI directories in the background and reports file sizes by category. It skips symbolic links and junctions and counts a nested portable application separately from the development folder.
- New project dialogs start in the primary Projects directory. Preview and updater downloads use the primary Cache directory. Restart after changing the preview-cache location.
- Rendering uses primary Temp when available. A different-volume final MP4 is remuxed without re-encoding to a temporary directory beside its destination and atomically published there. If no primary Temp is available, rendering falls back to the output volume.
- **Settings → Stage an asset on primary storage** offers explicit background staging from another drive. It hashes the source, reuses an existing verified copy when possible, checks the reserve before a new copy, and publishes using an atomic file commit. Source preview, timeline preview and final export can use the verified copy while projects retain the original path. The editor falls back to the original if its size or modification time changes or the cached file is missing.
- Automatic staging is enabled for archive files used on the timeline when both workspace drives are configured. It runs one transfer at a time, skips already indexed and smaller files, and honors the free-space reserve. Adjust the default 64 MiB minimum or turn it off in Storage and Resources. Progress appears in the status bar and pending transfers can be cancelled from Settings.
- The resource panel samples Windows physical RAM and NVIDIA GPU memory every five seconds. The live Ollama list separately shows the VRAM that Ollama reports per loaded model.
- Select a disk model row to copy it to the other managed store. The copy runs in the background with cancellation and progress, checks each SHA-256 digest, reuses verified destination blobs, preserves the original, and publishes the manifest after the blobs are verified. A conflicting destination tag is preserved. An interrupted transfer can reuse any completed verified blobs on retry.
- The local planner checks the dedicated loopback endpoint on port 11436 first. Its Ollama instance uses the active primary model store and leaves other Ollama services and global settings alone. Secondary Ollama manifests/blobs are an archive and are not exposed by that running endpoint.
- A build running from the `CazyAI\Application` layout passes its directory to the verified installer when applying an update. The existing Inno per-user registration remains responsible for ordinary installed updates. Resource folders are siblings of the binaries and settings are stored separately. Update downloads respect the primary reserve and reuse a matching, checksum-verified cached installer. The portable development folder has a .cazy-development-preview marker so it cannot launch a stable installer against the registered copy.

## Migration verification and limits

The stable application payload on G: was copied and smoke-tested. The registered installation remains on F: because the attempted installer relocation was blocked by automatic approval. A separate portable development copy on G: was also smoke-tested and configured for both drives. No stable release was replaced.

Windows build, startup, relocated storage, checksum staging and duplicate reuse, project round-trip, GPU shader sweep, preview/final rendering, G-to-F output and local model inference were verified. The OpenFX SDK reference fixture was compiled on the NVMe from existing source and its plugin passed the reference render. Ordinary installation/updater migration against the registered application still needs verification.

Pending work includes usage-aware cache scoring, eviction and crash-recovery cleanup, a model download dashboard, and a full model manager for download, provider selection and RAM/VRAM scheduling. Storage and Resources lists the model manifests on the primary and secondary disks alongside models reported by local Ollama services. It checks offline blob presence and declared size and shows the running models and their reported VRAM use. Refresh updates the entries without loading models. The existing originals are deliberately retained until a verified cutover and cleanup are authorized.
