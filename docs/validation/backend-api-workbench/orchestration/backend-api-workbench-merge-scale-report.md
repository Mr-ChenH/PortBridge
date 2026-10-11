# Native merge screenshot scale adaptation

Task `task_90facb66223c`, dispatch `ctx_201f624a7017`, worker `term_cf58913f-8534-4cb6-83e2-a99547568a0f`.

Changed only `BackendApiTest::nativeMergeFlowAndScreenshots()` in `tests/test_backend_api.cpp` and this report. No product, CMake, other-test, screenshot artifact, build, or runner changes; no shared build/test, native GUI execution, commit, reset, stash, or push occurred.

The coordinator identified the native merge test's requested-size equality as analogous to the Windows scale 1.5 constraint addressed by the separate workbench screenshot worker. This adaptation does not claim a fresh passing native receipt.

## Adaptation

- Both requested contexts, 1440×1000 and 1024×768, still execute for dark and light themes. After each resize, allow 60 ms for native geometry events, then snapshot the settled `window.size()`.
- Require actual MainWindow client size ≥1024×768 logical pixels. Log theme, requested size, actual size, available screen rectangle, MainWindow frame rectangle, software scale, and device pixel ratio before asserting that minimum. A smaller desktop fails; no scale-specific skip or reduced minimum was introduced.
- Existing `QCOMPARE(window.size(), size)` now compares against the actual snapshot, so it verifies that dialog resizing/positioning does not change the settled MainWindow size. Dialog dimension limits use actual size; available-screen intersection and full native frame containment remain intact.
- Refresh-source, merge, refreshed-editor, expanded merge panel, policy viewport, and native panel/MainWindow composite filenames all use the actual MainWindow context. If constrained, append `-requested-{width}x{height}` to distinguish requested contexts that settle to the same actual size. Unconstrained names remain unchanged.
- Initial show and the post-Apply 1440×1000 restoration also settle for 60 ms before subsequent captures. The filename helper reads actual geometry at capture time.

For an actual 1283×768 window from a requested 1440×1000 at scale 1.5, example names become:

- `refresh-source-dark-1283x768-requested-1440x1000-scale-1.5.png`
- `merge-dark-1283x768-requested-1440x1000-scale-1.5.png`
- `merge-advanced-expanded-panel-dark-1283x768-requested-1440x1000-top-scale-1.5.png`
- `merge-advanced-policy-viewport-dark-1283x768-requested-1440x1000-bottom-scale-1.5.png`
- `merge-advanced-expanded-native-panel-on-mainwindow-composite-dark-1283x768-requested-1440x1000-bottom-scale-1.5.png`
- `refreshed-editor-dark-1283x768-requested-1440x1000-scale-1.5.png`

These are naming examples, not newly generated artifacts. Context dimensions describe logical MainWindow client geometry; separate dialog and viewport grabs retain their native dimensions. The composite remains explicitly identified as two real widget grabs composed for context.

## Preserved assertions and behavior

All 30 existing non-capture assertions are retained verbatim modulo whitespace. They include advanced-group expansion, visible/nonempty/full-contained policy viewport, enabled/visible/minimum-width/full-contained Apply and Cancel controls, fully visible bottom auth control, six keep policies (`name`, `folder`, `address`, `parameters`, `body`, `auth`), unchanged server targets/store requests/runtime variables during policy exploration, empty session entries, stage completion, expanded capture completion, stable project/request identity, one stored request, refreshed documentation summary, and final exact two discovery targets with no session traffic. All six existing capture save assertions and both top/bottom capture calls remain. There are now 38 assertion sites versus the original 36, adding screen presence and the minimum actual client geometry check.

## Static validation and remaining work

- A baseline file snapshot comparison verified the file prefix before this function and suffix after it are unchanged; ownership stays inside the assigned function.
- A source assertion comparison verified all 30 original non-capture assertion expressions remain, and source checks verified actual-size snapshot/minimum enforcement and removal of hard-coded requested dimensions from filenames.
- `clang-format --dry-run --Werror --sort-includes=false --lines=961:1215 tests/test_backend_api.cpp` passed. A first whole-file formatting check identified the pre-existing include-order violation at line 176, outside ownership; it was left untouched, and new formatting issues inside the function were corrected.
- No compiler or Qt test was run, as explicitly required by the dispatch. Central validation must run `nativeMergeFlowAndScreenshots` at software scales 1 and 1.5, retain fresh dark/light captures for both requested contexts with actual context names, and confirm runtime geometry, footer fit, Apply flow, identity, and exact discovery/business counts.
