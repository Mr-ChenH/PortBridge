# Native workbench capture follow-up

Task `task_185a5126c955`, dispatch `ctx_2dfd1401a583`, worker `term_2fb8d6a6-3fdf-4ccf-8e5f-a40bd7fa602b`.

Completed the missing capture paths requested by reviewer messages `msg_151d62798ca4` and `msg_82bd861cceaf` and the coordinator's final evidence requests. Changes are limited to `BackendApiTest::workbenchNativeScreenshots` in `tests/test_backend_api_updates.hpp`, `BackendApiTest::nativeMergeFlowAndScreenshots` plus their necessary Qt/algorithm includes in `tests/test_backend_api.cpp`, and this report. Product code and all other test functions remain untouched by this follow-up.

## Added native states

| State | Capture slot | Artifact names |
| --- | --- | --- |
| Collapsed sidebar, dark/light, compact 1024×768 | `workbenchNativeScreenshots` | `workbench-sidebar-collapsed-{theme}-1024x768-scale-{scale}.png` and `workbench-sidebar-collapsed-panel-{theme}-1024x768-scale-{scale}.png` |
| Source advanced group expanded, top/bottom, dark/light, wide/compact | `workbenchNativeScreenshots` | `workbench-source-advanced-expanded-{top,bottom}-panel-{theme}-{context}-scale-{scale}.png` and separately named `...-native-panel-on-mainwindow-composite-...` |
| Source advanced viewport at bottom | `workbenchNativeScreenshots` | `workbench-source-advanced-scroll-viewport-bottom-{theme}-{context}-scale-{scale}.png` |
| Merge advanced policies expanded, top/bottom, dark/light, wide/compact | `nativeMergeFlowAndScreenshots` | `merge-advanced-expanded-panel-{theme}-{context}-{top,bottom}-scale-{scale}.png`, `merge-advanced-policy-viewport-...`, and `merge-advanced-expanded-native-panel-on-mainwindow-composite-...` |

`context` is the actual MainWindow size, either `1440x1000` or `1024x768`; raw panel images preserve the panel's actual size, which is constrained by available screen geometry. Scale comes from the existing `QT_SCALE_FACTOR` value. Existing docs/debug/history captures remain; source/menu overlay names now explicitly include `native-panel-on-mainwindow-composite`. Existing collapsed merge, refresh-source, and refreshed-editor panel names also now include software scale and context size.

Each composite contains a real native QWidget grab painted over the actual MainWindow grab. It is **not one OS screenshot**. Separate full dialog/panel grabs accompany the composites, and merge policy viewport grabs show the native scroll contents independently. No HTML or simulated widget imagery is used.

## Functional and geometry checks

- The compact sidebar capture verifies the reopen control is enabled/visible, still says `展开目录`, is at least its native minimum-size hint and text width, and fits within both the sidebar and MainWindow. A real mouse click then reopens the library and confirms unchanged draft/request identity and business-call count.
- Expanded source dialogs are resized and positioned using the intersection of the actual MainWindow client context and `screen()->availableGeometry()`. Checks require the complete dialog frame to fit the available screen, its dimensions to fit the requested context, and footer/read/cancel controls to remain visible and within the dialog. The read control remains enabled, has its definition-reading label and sufficient native width, and the dialog stays on source step zero. Both scroll positions are captured without clicking Read. Server target count and backend session epoch remain unchanged; no definition or business operation starts.
- Expanded merge dialogs run in both MainWindow sizes and use the same available-geometry constraints. Checks require an actual visible policy viewport with positive size, reachable enabled Apply/Cancel buttons with sufficient native width, and full visibility of the auth policy after scrolling. Top and bottom captures show the policies while all six choices remain `keep`. Requests/runtime/server targets remain unchanged until the existing explicit Apply.
- Existing end-of-function business/definition counts are preserved: workbench capture has exactly **one business target**; the merge flow has exactly **two explicit definition reads** and an empty business session history. Existing project/request/updated-summary assertions are preserved.
- `workbenchNativeScreenshots` no longer skips its functional assertions when output is unconfigured. Only image writing is conditional; state traversal and geometry/count/identity assertions run normally. `nativeMergeFlowAndScreenshots` likewise executes all new assertions regardless of output configuration.
- Scope guards close modal dialogs on callback assertion failures, allowing real clipping/geometry failures to be reported rather than hanging the capture loop. No product minimum size, font, footer, or policy control is altered or hidden to make captures pass.

## Output configuration and central run

Exact existing slot names for central native evidence:

- `BackendApiTest::workbenchNativeScreenshots`
- `BackendApiTest::nativeMergeFlowAndScreenshots`

The workbench slot retains `PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR` with the existing backend screenshot variable as fallback. The merge slot retains `PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR` and now accepts the workbench variable as fallback. Use the coordinator's existing native Qt runs at scales `1`, `1.25`, and `1.5`; each slot covers both themes internally.

Targeted clang-format and its `--dry-run --Werror` check passed. Explicit file whitespace/final-newline checks passed (the target files are currently untracked, so relying solely on Git diff whitespace output would not cover them). Existing 1200ms assertions in the responsive test fragment are unchanged.

**No shared build, compiler invocation, test executable, GUI/capture run, or screenshot artifact generation was executed by this worker.** Source is stable for central compilation and native image generation; actual readability, available-geometry fit, and final acceptance remain to be established by the central receipts. Source inspection found the existing dialog minima of 740×480, and this follow-up deliberately retains them and asserts real native fit rather than overriding or clipping them. Any native assertion failure exposing a product geometry defect must be routed back to the product owner.

No commit/reset/stash/push/publication occurred, and no parser/store/transport/CMake/product or other-test changes were made.
