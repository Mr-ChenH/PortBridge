# Independent R13 final closure checkpoint

Task `task_2ad3c083a988`, dispatch `ctx_2bf77e189ac0`, 2026-10-10. **Accepted for the exercised native workbench scope: 0 P1 / 0 P2 / 0 P3 open.** R13 is closed by the exact narrow source correction, real Qt 6.8.3 application captures and independently measured rendered pixels. R1–R12 closure remains supported by unchanged source paths and fresh final-03 execution. Cumulative historical findings remain **2 P1 / 9 P2 / 2 P3 (13)**.

This follow-up changes only the review report and evidence in this directory. No product, test, CMake, build, full CTest, packaging or release operation was performed by the reviewer. The reviewer executed the image/hash inspection script, not the application or QtTest binaries; coordinator-executed native receipts are explicitly identified below.

## Exact source and executable continuity

Read the theme owner's report, actual `ProtocolDebugPage::setDarkTheme`, parameter-scroll construction, path explanation construction, and existing native capture/assertion body. The HTTP scroll exists before the theme method runs. After `setStyleSheet`, both viewport and content receive `design::textPalette`, dark/light `Window` and `Base` surfaces, and background auto-fill. The actual owning change is preserved in [exact-r13-additions.txt](exact-r13-additions.txt).

[Continuity receipt](continuity.json) independently compares all **115** frozen inputs from final-02 and final-03: no added or removed inputs, **113 identical**, and only the following two changed:

| Input | Before SHA-256 | After SHA-256 |
| --- | --- | --- |
| `src/ui/protocol_debug_page.cpp` | `c62cd332ccc03c8cfaf8300d558afef0b95d64a4bded81cb2723c6750833d8aa` | `edd8a550e33f651589c66f6cddcb657bbfeef75c3a1ca61b9b566ae336e1d851` |
| `tests/test_backend_api_updates.hpp` | `e6261fc81beac1b6d5f7c5c6d71afebdc5edfdc4e31460191cd5d10f6c1b8484` | `38993da9e863cb885c699b3eab5da95c5e099dac80a7725d7f7a1368f6135822` |

Removing just the recorded palette block and recorded native-capture assertion block **in memory** reconstructs each exact before hash. This proves the changes are additions confined to those blocks, including whitespace; layout, scroll access, field validation, shortcut/mode behavior, ID/draft/store/runtime assertions, mouse editing, traffic boundaries and WS branch were not otherwise changed. All 115 current inputs independently match final-03 at measurement time.

The new on-disk `PortBridge.exe` hash is **`43e5306e0d5a029e39d0340c10983a547aed6a8ab444c0f5ce193981ba9fe4f5`**. It matches final-03 and the fresh FastAPI receipt; both source/application freeze guards passed. The old validated executable was `9a12e9c683ff08c4402996dc2805d4aa7399efad4f54fff2e790619327708380`, whose receipts demonstrate earlier closure but cannot establish the R13 fix. Canonical `final/result.json` has the exact final-03 checks plus one successful fresh FastAPI check. The coordinator's `msg_c189aed0b6bd` explicitly confirmed central completion, stopped tests, correct frozen receipts and optional focused execution permission; no reviewer Qt execution was needed.

## Real native pixels: R13 closes

Directly inspected full native dark/light debug images at all three scales, dark history/collapsed images, query-scroll and toolbar captures, and all 24 explanation crops in the [contact sheet](actual-hints-contact-sheet.png). These are actual Qt 6.8.3 Windows MainWindow grabs from final-03, not the isolated PySide6/Qt 6.11.1 diagnostic or HTML. The guidance text is fully visible and legible; the dark parameter surround is dark throughout the observed content. Light guidance remains legible on the intended white content surface.

[Actual pixel measurements](actual-native-pixels.json) preserve original source paths, full-image SHA-256, physical image dimensions, software scale, exact crop coordinates, background/glyph counts and histogram samples for **24 copied full images**. Eighteen cover compact debug/history/collapsed in both themes at 100/125/150%; six cover dark/light wide debug contexts. Reproduce with [inspect_evidence.py](inspect_evidence.py) from the repository root; it reads files and writes review-owned evidence only.

| Software scale | Compact physical capture | Dark actual solid glyph / surface | Dark contrast | Light actual solid glyph / surface | Light contrast | Contexts measured |
| --- | --- | --- | --- | --- | --- | --- |
| 100% | 1024×768 | RGB 229/237/238 on 23/28/31 | **14.46:1** | RGB 33/51/54 on 255/255/255 | **13.20:1** | Debug, history, collapsed; both themes; wide debug also |
| 125% | 1280×960 for 1024×768 logical client | Same | **14.46:1** | Same | **13.20:1** | Same |
| 150% | 1536×1152 for 1024×768 logical client | Same | **14.46:1** | Same | **13.20:1** | Same |

The measurements use actual solid glyph and background RGB from the PNG histogram with the WCAG sRGB relative-luminance formula. ClearType/antialias edge pixels appear in the histograms and are not substituted for solid glyph color. Every sampled text-free surround strip contains only the intended background; the original dark bright frame is absent in the full images. Contrast is measured on rendered glyph pixels independently of the regression's palette assertion. The native regression separately grabs actual scroll-content and viewport images, checks their margin surface and equality, and confirms the label's full ancestor visibility and foreground separation after real theme switching.

Representative preserved full images: [100% dark debug](images/workbench-dark-1024x768-debug-scale-1.png), [125% dark history](images/workbench-history-dark-1024x768-scale-1.25.png), [150% dark collapsed](images/workbench-sidebar-collapsed-dark-1024x768-scale-1.5.png), [150% light debug](images/workbench-light-1024x768-debug-scale-1.5.png). The old measured near-white text on RGB 240/240/240 was approximately **1.04:1** and remains preserved in [third-pass before-fix evidence](../third-pass/r13-contrast.json). No original failing image was overwritten.

## Fresh execution and preserved behavior

These are centrally executed receipts inspected by the reviewer, with copies and original hashes in this directory:

- [Build-10](receipts/build-10-result.json): exit 0, 28.46 seconds, after the R13 additions.
- [Final-03](receipts/final-03/result.json): complete/passed, all 16 checks exit zero, all 115 source inputs and application unchanged during validation. [Full CTest log](receipts/final-03/ctest-all-driver.txt): **13/13**, 162.70 seconds in CTest output (162.73 seconds driver duration).
- [Backend CTest log](receipts/final-03/test-reports/backend_api.txt): **37 passed / 0 failed / 2 opt-in skips**. The screenshot and framework functions skipped here are actually executed in the native/FastAPI runs below. Large 5,554,794-byte import / 512-request update has GUI heartbeat maxima **200ms / 249ms**; original `<1200ms` assertions are unchanged.
- Native `import-refresh-results.txt` at [100%](receipts/final-03/native-1/import-refresh-results.txt), [125%](receipts/final-03/native-1.25/import-refresh-results.txt), [150%](receipts/final-03/native-1.5/import-refresh-results.txt): each **23 passed / 0 failed / 0 skipped** under Qt **6.8.3**, GCC 13.1.0, Windows. Each includes `workbenchNativeScreenshots`, real Windows `workbenchMainWindowShortcutRouting`, navigation/history, rejected-leaf restore, safe upload examples, selected failure/cancel/omitted status, safe form enablement, category repair and merge screenshots/policy checks.
- The existing native capture source still performs actual mouse/double-click/key path `42` and query `sample` editing after ancestor and hit-target checks, scrolls Add/Remove into view, mouse-clicks both, verifies exported draft/ID, unchanged saved requests/runtime variables, inactive sessions and zero business targets **before** the explicit mouse Send. It then checks exactly one `/users/42?q=sample` target and repeats compact editing/scrolling in both themes without extra calls. History and collapse/reopen preserve draft/ID and one target. These assertions execute successfully at all three scales; the old action-routing fallback cannot replace real Windows keys.
- Three native protocol privacy/token/clipboard/geometry logs each report **4 passed / 0 failed / 0 skipped**; three sequence request/history/environment logs each report **3 passed / 0 failed / 0 skipped**; three tree logs each report **15 passed / 0 failed / 0 skipped**. Their full copies are under `receipts/final-03/native-*`.
- [Fresh FastAPI result](receipts/framework-fastapi/result.json) and [QtTest log](receipts/framework-fastapi/results.txt): **3 passed / 0 failed / 0 skipped**, new application hash, sources unchanged. [Actual wire receipt](receipts/framework-fastapi/wire-receipts.json) is two explicit GET `/openapi.json` reads followed by one explicit business GET `/api/users/42`; business requests occur only after explicit Send.

R1–R12 remain closed on their previously recorded correction reasoning and these fresh executions. The exact two-block delta establishes no additional product change that would require reopening those findings. No new in-scope blocker was observed.

## Preservation and acceptance limits

[Review before final closure](review-before-final-closure.md) preserves all three earlier review attempts verbatim, including the old current header, original counts, failed receipts, owner triggers and third-pass R13 finding. The original third-pass R13 and corrected-merge image hashes were rechecked against `checkpoint-before-r13.json` and remain exact. `final-before-parameter-theme` and `framework-fastapi-before-parameter-theme` preserve old central receipts; final-02 and native-visual-02 continue to identify the older executable and are not relabeled as post-fix proof.

Acceptance covers normal software-scaled Qt logical-client geometry at the supported **1024×768 minimum** and the recorded wider requested/actual contexts. Native 150% `setGeometry` warnings remain visible: requested wide 1440×1000 may settle to 1283×768 on an available 1280×688 logical work area; 125% wide may settle to 1440×849. Images and logs retain the actual dimensions. Complete OS desktop/frame fit below the minimum, physical DPI, arbitrary display hardware and clean-Windows installation are outside this scope. No package validation is claimed by this reviewer.

**Final current verdict: R13 closed; R1–R13 closed for the exercised scope; 0 P1 / 0 P2 / 0 P3 open.**
