# Cazy AI development checkpoints

For changes to timeline playback, effects or rendering, see the [editor verification workflow](.agents/skills/cazy-ai-editor/SKILL.md). If a local review library is available, use the AI project and provide only a concise problem description. Confirm each proposed fix against a real decoded export.

GitHub is the source of truth. Start by reviewing the working tree, fetching the remote branches, and reading `DEVELOPMENT_LOG.md` and `ROADMAP.md`. Resume from the latest checkpoint on `development`. Preserve changes from other contributors.

- Write source changes to the checkout as you work. Before a major implementation, save and checkpoint any unfinished work on `development`.
- After each completed feature or meaningful milestone, update the development log in the same checkpoint, inspect the complete diff, commit it on `development`, and push it to `origin/development`. Verify the remote commit. When stopping with unfinished work, record it as unfinished, including the last successful check, known failures, and the first step to take on resumption.
- Keep `DEVELOPMENT_LOG.md` current with completed features, current tasks, known bugs or limitations, modified files, build status, and exact next steps. Update `ROADMAP.md` when scope, status, or priorities change.
- Before building an effect, transition, render algorithm, or AI capability from scratch, research existing implementations online. Verify Windows compatibility, render quality, performance, maintenance, and licensing for the exact code and assets. Prefer compatible libraries and check installed runtimes before downloading. Keep `THIRD_PARTY_CATALOG.md` and `FX_MASTER_CATALOG.md` current with the decision and test status.
- Before committing, check for credentials, tokens, private media or paths, unrelated files, and model weights. Keep those out of Git. Record checks and results without copying private logs into the repo.
- Keep `main` for stable releases. Open a pull request from `development` and require a passing Windows build and smoke test before merging tested release changes. Never overwrite a published tag or its release files. The app updater reads stable GitHub releases.
- Publish every verified user-facing fix or update through the stable app updater. Verify the published installer and updater manifest before reporting the release complete.
