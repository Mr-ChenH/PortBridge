# Backend API workbench collapsed directory geometry fix

## Scope and evidence

Only `src/ui/protocol_debug_page.cpp` and this report were edited for this dispatch. Existing checkout changes were preserved; no tests, CMake files, other product files, builds, commits, resets, stashes, or pushes were performed.

Read both native validation logs:

- `docs/validation/backend-api-workbench/native-1/workbench-results.txt`
- `docs/validation/backend-api-workbench/native-1.5/workbench-results.txt`

Both Windows Qt 6.8.3 runs fail `BackendApiTest::workbenchNativeScreenshots` at `tests/test_backend_api_updates.hpp:890`, checking `reopen->width() >= reopen->minimumSizeHint().width()` after directory collapse at 1024×768. The scale-1.5 log also contains native window geometry warnings; this change does not address those separate warnings.

The original toggle handler imposed an 80-pixel minimum / 100-pixel maximum on the panel but requested a 52-pixel first splitter section. Its expanded branch also calculated the second section using a constant 280 rather than the restored sidebar width. The deferred show restore excluded collapsed panels altogether, so persisted collapse could retain a construction-time allocation.

## Product change

`Impl::restoreSidebarWidth()` now provides one geometry calculation for both the toggle handler and the deferred show restore:

- After library contents are hidden and the toggle text becomes `展开目录`, collapsed panel minimum `M = max(80, libraryPanel->minimumSizeHint().width())`.
- Collapsed maximum `max(100, M)` permits the complete reopen control and its surrounding layout margins to fit.
- Expanded HTTP minimum/maximum remain 220/520; WebSocket values remain 180/420. Expanded preferred width still comes from `httpWorkbench/sidebarWidth`, default 280, clamped to 220–520.
- Available splitter content width `A = max(0, horizontal->width() - horizontal->handleWidth())`.
- Preferred collapsed width is `M`; requested sidebar width is `min(preferredWidth, max(M, A - 240))`; requested work section is `max(240, A - sidebarWidth)`.

Thus the collapsed request is exactly its measured minimum, never the old 52 pixels, and the expanded request is bounded by available width while retaining its existing minimum. Both paths account for the splitter handle. Qt still arbitrates actual child geometry if the container cannot fit the children's combined minima.

The related collapsed maximum adjustment was approved by the coordinator through question `msg_3c7dc80adcb8`: “Apply narrow minimum-and-cap fix.” Static inspection of the inherited main-window stylesheet found 16px text and 20px horizontal button padding plus borders, while the sidebar layout adds 24px horizontal margins. Four Chinese characters can therefore require approximately 110px overall, exceeding the old 100px maximum; this is a source-based estimate, not a native measurement. The implementation measures the actual panel hint rather than hard-coding that estimate.

No directory content, request state, persisted expanded width, request sending, or unrelated geometry was changed.

## Verification and remaining work

Statically inspected the complete collapse handler, persisted-collapse initialization, and deferred `QEvent::Show` restore. Both runtime paths call the same helper; collapse updates visibility and button text before measuring the panel. The helper recalculates the hint during deferred show, when inherited style and final page geometry are available. Confirmed the 52-pixel collapsed request is gone and the splitter remains non-collapsible.

`git diff --check -- src/ui/protocol_debug_page.cpp` completed successfully with only the checkout's LF-to-CRLF warning. No build or test was run, per dispatch instructions.

Coordinator must rebuild centrally and rerun the existing software/native workbench captures at scale 1 and 1.5, especially 1024×768 in both themes. Existing assertions should confirm the full reopen button fits its own minimum hint, stays inside its panel and the window, and restores the directory on click while preserving the draft/current request and request count. Native button/panel pixel measurements and a passing runtime result remain unverified by this worker.
