# Repository audit · Phase A

The intended first publication is a private source repository. This document inventories the local snapshot. It does not choose a license for Abdullah's work or authorize redistribution.

## What travels

- The source, build definitions, launchers, controls, [project brief](../ALBATROSS_PROMPT.md), [agent instructions](../AGENTS.md), docs, tests, workflow and four assets belong in the checkout. The largest asset is the 18.7 MB HDR sky. The [asset manifest](../assets/SHA256SUMS) guards against truncated files and accidental pointer files.
- Keep the small, curated files in [evidence](evidence). They include the 200-step example, plots, JSON reports, offline HTML and historical clock logs. The original socket names under temporary directories are historical data. Do not edit them or ignore all logs. Exact comparisons depend on the original bytes.
- [Git exclusions](../.gitignore) keep local builds, raw runs, downloads, UI state, Python caches, personal context and common credential files out. Screenshots, Markdown and logs still need review before publication. No personal memory export is required. The brief includes project ambitions and target machine details.
- Build from the repository root. No absolute home directory is needed. The standalone build reads JSBSim from the checkout cache and assets from source. Native paths can be set via `VZLAB_ROOT`, `ALBATROSS_LAB` and `ALBATROSS_LAB_BUILD` as described in the [board guide](board-investigation.md). Never copy the full sibling project here.

## Provenance inventory

| Material | Local use and source |
|---|---|
| ALBATROSS | No project-wide license has been selected. Keep that decision with Abdullah. |
| Berlin DGM1, TrueDOP and LoD1 | [Provenance and rebuild instructions](../assets/README.md) identify Berlin's data and the Zero 2.0 terms. Keep the data sources and coordinate conversions with the derived files. |
| Evening Road 01 (Pure Sky) | [Sky credits and CC0 source](../assets/README.md#sky-and-aircraft). The original Cub rendering code is separate. |
| JSBSim 1.3.3, Cub and engine files | [Pinned source](../dynamics/jsbsim.cmake) and [upstream COPYING](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/COPYING) identify LGPL 2.1. The build downloads source, generates modified aircraft XML and links the library. Those outputs stay local. Review model files and linking separately before distributing binaries. |
| [Tern A1](tern.md) | Original layout, mass budget, Blender generator, renders and flight study. The tracked Tern.xml includes estimated aerodynamic axes generated with a temporary modified AeromatiC++ from the pinned JSBSim source. The upstream propeller file stays in the dependency. Keep the scene binaries and raw flights local. |
| Virtual ZedBoard Lab | [Pinned sibling](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/tree/141b98a1194f454abf54e057d19d16ea11561d5f) has its own MIT license and a separate dependency inventory. The release archive cannot replace a complete source build. |
| QEMU host patches | [Board patches](../board/clock) include upstream context. The lab pins [Xilinx QEMU](https://github.com/Xilinx/qemu/tree/488775712d92e26f0bae2af8993a2f073371004b). Its LICENSE identifies GPLv2 for the emulator with individual file terms. Check the original file headers, notices and patch terms before public release. The upstream emulator and firmware stay outside this tree. |
| Native UI | [Build inputs](../world/CMakeLists.txt) use Dear ImGui (MIT), SDL3 (zlib), stb_image (MIT or public domain) and system OpenGL. The headers, linked dependencies and optional fonts are not bundled in the source snapshot. |

This inventory reflects the local dependency files and documented asset sources. It is not a legal clearance for a public release or a binary distribution.

## Local preflight · 29 December 2026

The candidate tree had 206 files, about 52 MB. A separate temporary Git index and object directory let us export exactly the intended files without staging anything in the working repository. All exported files matched their sources, the launcher scripts retained executable mode and all local Markdown file targets resolved. Gitleaks 8.30.1 reported no findings in the export. We also inspected the screenshot contact sheet and checked for local home paths, private profile files, credential filenames and accidental build artifacts. These checks do not guarantee that every sensitive detail is absent.

Actionlint 1.7.12 accepted the [workflow](../.github/workflows/headless.yml). The checkout action is pinned to a commit, with read-only repository contents and credential persistence disabled. The workflow awaits a hosted run. The [handoff](PROGRESS.md#phase-a--portable-checkout-and-cloud-handoff) records which tests actually ran.

## Before the first push

1. Inspect `git status --short --branch`, `git remote -v` and `git ls-files --cached --others --exclude-standard`. Check the actual login, destination, privacy and existing history. Do not overwrite an existing repository.
2. Review the intended files and staged diff. Scan the publication set for secrets with redaction, including first-party scripts, docs and evidence. Inspect screenshots separately. A clean scanner is useful evidence and has blind spots.
3. Check that the scripts are executable and that `.github/workflows/headless.yml` is present. Validate it with actionlint. Run the [portable suite](CLOUD.md) on a clean checkout containing only the intended files. Preserve the hash output.
4. After publication is authorized, review CI on the actual hosted runner. Configure Codex Cloud separately. Record hosted results independently of the local rehearsal.
