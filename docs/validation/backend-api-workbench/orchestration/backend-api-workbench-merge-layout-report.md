# R12 compact native merge layout and parameter table polish

Task `task_0f3ead2f05e7`, dispatch `ctx_aea2529cd594`, worker `term_5b9e6de3-442a-46c2-bfb0-45a3e12ea3f1`.

Sources are stable and ready for coordinator validation. This worker changed only `src/ui/backend_api_merge_dialog.cpp`, the existing `workbenchMergePoliciesCollapseAndRefreshCurrentRow()` body in `tests/test_backend_api_workbench_dialogs.hpp`, `src/ui/http_documentation_view.cpp` for the additional parameter-table presentation ownership authorized by message `msg_0856650e7113`, and this report. No test slot/host declarations, headers, shared style, CMake, page, parser, store, or other dialogs were changed.

## Evidence and layout

The supplied native 150% image `docs/validation/backend-api-workbench/native-1.5/merge-advanced-expanded-panel-dark-1024x768-bottom-scale-1.5.png` shows expanded policies occupying the height above a vertical list/diff splitter: the change table has only its header visible while the diff starts with `executionBaseline / name`, without a readable selected operation row.

The revised merge dialog uses:

- The existing heading and footer outside scrolling content.
- `backendApiMergeContextContent`, a resizable, frameless upper scroll area bounded to 80–240 logical pixels. Project/source, summary, local-impact explanation, advanced policy group and conflict/retention explanation remain available in this area. Opening advanced policies requests scrolling the group into view.
- The existing `backendApiMergePolicyContent` scroll area bounded to 80–160 pixels rather than 280. All six choices and operationId opt-in remain reachable by scrolling; none are removed.
- A permanently separate plain-text/selectable `backendApiMergeSelectedOperation` label immediately above the change list and impact diff. It displays the current `method` and `path`, with full text in its tooltip, and follows both row selection and policy recomputation. It wraps to a bounded 48-pixel area for long paths.
- `backendApiMergeChangesAndDetails`, a horizontal, noncollapsible splitter with a 156-pixel minimum height; its left change table also has that minimum. Both panes have a 280-pixel minimum width. This prevents expanded policies from reducing the change list to its header and gives the list and diff their own scrolling.
- Initial horizontal pane sizes 420:520; change/action and source columns start at 120 and 100 pixels with interactive resizing and existing full item tooltips. Method remains content-sized and path stretches. The existing 38-pixel operation rows are retained.
- The existing 740×480 dialog minimum and 16-pixel normal / 14-pixel auxiliary/header style remain unchanged. There is no scale-specific skip, smaller font, hidden control, or raised screen minimum.

`showDetails()` updates selected identity before rendering semantic and execution differences. If selection becomes invalid or a recomputed plan has no rows, identity changes to “未选择接口”, detail editors clear, and lazy raw-render flags reset, preventing stale selected-operation details.

## Existing QtTest extension

Only the existing `workbenchMergePoliciesCollapseAndRefreshCurrentRow()` body is extended, so no new MOC/host declaration is required. It now uses distinct GET and POST local/incoming operations and runs the actual modal dialog at both 740×480 and 984×650 with dark native styling.

Checks include:

1. Exact requested compact client size, advanced initially collapsed, all six initial `keep` choices, operationId initially false, and incoming `remote`/operationId presets ignored.
2. Advanced opened and policy content visible; scroll to the bottom auth choice and ensure the complete auth rectangle is inside both its policy viewport and the enclosing context viewport, then return policy scrolling to the top.
3. Two operation rows; the second path cell rectangle is fully inside the table viewport and viewport height accommodates both complete row heights.
4. A real `QTest::mouseClick` on that visible second row; `currentRow() == 1`; exact current method/path label and its full dialog containment.
5. Change name policy to remote without changing row selection: execution-name diff contains the second remote operation and excludes the first remote operation, and the existing local-impact text explicitly says remote overwrite. Identity remains exact.
6. Restore keep: selected row and identity remain unchanged and execution-name impact disappears immediately.
7. Both Apply and Cancel visible/enabled, at least their minimum hinted widths, and fully contained after advanced expansion and recomputation.
8. Cancel returns false with store requests and revision unchanged for each size.

A `qScopeGuard` installed immediately after finding the dialog rejects it on every callback return, including geometry/interaction diagnostic assertion failure; successful completion still explicitly clicks Cancel. Original collapse, expansion, immediate refresh, footer-fit, cancellation and store/revision assertions remain and are strengthened with the additional checks.

`workbenchDocumentationHierarchyIsReadOnlyAndLazy()` and all other test bodies/declarations are unchanged.

## Narrow documentation presentation change

`HttpDocumentationView::renderTab()` handles the parameter section with non-stretching content plus a trailing page-background stretch. After parenting/polishing the table and header, its maximum height is computed from actual model rows (up to eight 40-pixel rows), the inherited header size hint, horizontal-scrollbar height and frame chrome, capped at 360 pixels. Short parameter tables consequently stop after their rows plus necessary chrome instead of stretching a blank grid to the bottom; larger parameter sets retain ordinary scrolling. Empty parameter explanations are top-aligned with page background below.

Existing lazy construction, model contents/2000-item budget, header/schema presentation, selection, read-only flags, documentation APIs, title/metadata, examples and network behavior are unchanged. The only added include is `QScrollBar` for measuring existing scrollbar chrome.

## Validation and limits

- Output-free MinGW 13.1 `g++ -fsyntax-only` passed for both changed UI sources and `tests/test_backend_api.cpp`, which includes the extended existing test header. Defines/includes/flags were read from the existing `build/workflow-product/build.ninja`; no Ninja/CMake invocation, object write, link, MOC regeneration or shared build mutation occurred.
- The test-host syntax check reports pre-existing `-Wsubobject-linkage` warnings in `tests/test_backend_api_updates.hpp`; it exits zero. The owned UI sources have no diagnostics.
- The final merge source syntax check passed after adding invalid-selection detail/cache clearing. Test extension compilation is checked again after its final auth viewport-containment assertion.
- `clang-format --dry-run --Werror --sort-includes=false` passed for the three owned code files. A workspace `git diff --check` passed (the owned code files are existing untracked files in this shared worktree, so formatting validation covers them directly).
- No shared QtTest execution, native GUI runtime, new screenshot, business network traffic, commit, reset, stash, push or publish occurred. Existing native images were inspected as before-change evidence only.

Coordinator validation remains required: rebuild `test_backend_api` centrally; run `workbenchMergePoliciesCollapseAndRefreshCurrentRow`, `workbenchDocumentationHierarchyIsReadOnlyAndLazy`, and existing merge/cancel/context/atomic-store coverage; run `nativeMergeFlowAndScreenshots` at scales 1 and 1.5 with dark/light captures for both requested desktop contexts. Inspect operation-row visibility, selected method/path adjacent to the diff at top and bottom policy scroll positions, actual upper/policy viewport clipping, footer fit, and short/large parameter table heights. This report does not claim a fresh passing native screenshot or runtime geometry receipt.

Merge defaults, explicit overwrite impact, immediate recomputation/row restoration, lazy raw rendering, cancellation, the idle callback, captured project/environment/revision fences, and the final atomic `store->mergeBackendApi` call are preserved; there is no background-work, parser/store, or business-call behavior change.
