# Native scaled screenshot geometry adaptation

Task `task_98b4dfa90a1f`, dispatch `ctx_d807c4f16553`, worker `term_dfa862c6-71dd-475b-948a-f8dd2066b08e`.

Changed only `workbenchNativeScreenshots()` in `tests/test_backend_api_updates.hpp` and this report. No product, CMake, other-test, image, or runner modifications; no shared build/test, native GUI execution, commit, or publication occurred.

The existing central native receipt `docs/validation/backend-api-workbench/native-1.5/workbench-results.txt` records a Windows native resize constraint: requested logical 1440×1000 became actual 1283×768, and the old requested-size equality failed at line 854. The associated `native-screenshot-results.json` reports scale 1 success and scale 1.5 failure. These are existing receipts, not results of this adaptation.

## Exact adaptation

- Both requested contexts, 1440×1000 and 1024×768, still run in both dark and light themes. After each resize, allow 60 ms for native geometry events and record the settled `window.size()` as the context size.
- Require actual client width ≥1024 and height ≥768 logical pixels. Log theme, requested size, actual size, available screen rectangle, actual frame rectangle, software scale, and device pixel ratio before that assertion. There is no small-desktop fallback or screenshot-env skip added; a desktop unable to provide that minimum still fails visibly.
- Existing mode-switch equality remains, comparing against the recorded actual size, so documentation/debug transitions must retain the same native geometry.
- All workbench filenames use actual dimensions. If constrained, append `-requested-{width}x{height}` to the context; this keeps requested contexts distinct even if they settle to the same actual size. Unconstrained filenames stay unchanged. For the observed constraint, the dark docs name becomes `workbench-dark-1283x768-requested-1440x1000-docs-scale-1.5.png`; the history suffix becomes `-dark-1283x768-requested-1440x1000-scale-1.5.png`.
- The existing dialog resize and dimension assertions now inherit the actual context size. Their available-screen intersection and complete-frame containment checks stay intact, along with native footer/read/cancel visibility, enabled state, label, and minimum-width checks.
- Compact sidebar traversal keys off the requested 1024×768 context, so its capture, real reopen mouse click, full-control containment, text/minimum width, request identity, draft, and request-count assertions still execute if Windows settles that request to another usable size.
- Documentation, debug, history, project menu, source dialog, source advanced top/bottom, source advanced bottom viewport, collapsed sidebar, and sidebar panel captures remain. Real-widget composite labeling and separate native dialog/panel grabs remain. Backend epoch/idle checks and the final single business request assertion remain.

## Preserved scale 1.5 evidence and limits

Existing PNG artifacts were left untouched. A read-only PNG-header check confirmed these examples:

| Existing artifact under `docs/validation/backend-api-workbench/native-1.5/` | Physical PNG dimensions |
| --- | --- |
| `workbench-dark-1440x1000-docs-scale-1.5.png` | 2160×1500 |
| `workbench-source-advanced-expanded-bottom-panel-dark-1024x768-scale-1.5.png` | 1446×881 |
| `workbench-sidebar-collapsed-panel-dark-1024x768-scale-1.5.png` | 185×966 |

These older images do not prove the modified constrained-geometry run passed: the latest existing scale 1.5 receipt fails before its first capture, and the historical wide docs image has different dimensions from that failing native window. Central validation must generate fresh scale 1.5 images with actual context names and retain a passing receipt covering both requested contexts and both themes. PNG dimensions are physical pixels; filenames/logged client geometry are logical pixels.

The separate `nativeMergeFlowAndScreenshots()` in `tests/test_backend_api.cpp` still includes the same requested-size equality at line 1062 and requested dimensions for advanced-policy image contexts. Its six keep-policy, auth visibility, scroll viewport, Apply/Cancel, available-frame, store/runtime, and server assertions were not touched. Escalation `msg_370394dd3719` asks the coordinator to route that analogous adaptation to the owner before central merge scale 1.5 acceptance; this dispatch is authorized to edit only the workbench test fragment and this report.

## Validation

`clang-format --dry-run --Werror tests/test_backend_api_updates.hpp` passed after targeted formatting of the new statements. Source review verified both requested contexts/themes and all existing workbench state/assertion branches are retained, actual `size` feeds dialog limits, and filename contexts distinguish constrained requests. No compiler invocation or Qt test was run because the dispatch explicitly prohibits shared build/test work; runtime geometry stability, footer fit, final light-theme capture completeness, and fresh native scale 1.5/merge evidence remain central validation responsibilities.
