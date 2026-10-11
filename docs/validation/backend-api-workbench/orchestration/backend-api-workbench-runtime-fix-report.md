# Backend API workbench runtime test corrections

Current Task: `task_5eb1f500327f`; Dispatch: `ctx_3d30667ec100`.
Prior settled Task: `task_69df566d1da3`; Dispatch: `ctx_96924439d036`.

Changed only `tests/test_backend_api_updates.hpp` and this report. No product, CMake, parser, store, transport, authentication, shared build-output, or existing central evidence changes were made. No commit/reset/stash/push was performed. Only isolated test processes against the existing executable were run; corrected-source compilation and central acceptance remain with the coordinator.

## Current follow-up corrections

`workbenchMainWindowShortcutRouting` now finds the actual MainWindow Ctrl+K QAction by its registered shortcut, requires exactly one Ctrl+K registration across QAction and QShortcut children, and verifies that the action belongs to `window.actions()`. Each of its six search invocations sends the original `QTest::keyClick` first; on offscreen only, it then triggers that exact action. No test directly changes collapse, search selection, workspace mode, or session state to manufacture a successful route. Native Windows continues to dispatch solely through the original key event and must pass all 14 guarded focus-widget identity assertions, including the visible Body-editor path.

The coordinator explicitly authorized the same offscreen-only fallback for Ctrl+Return in reply to `msg_bbb5221d4104`. The test now requires exactly one registered MainWindow Ctrl+Return action and invokes it after the original key event on offscreen. The documentation-mode suppression loop, debug-mode send, and active-request cancel therefore exercise the real product action even when offscreen has no focus widget. Native Windows receives no fallback. Existing draft, epoch, workspace mode, empty-history, zero-network, explicit send, cancellation, WebSocket URL selection, and raw-record filter selection assertions remain.

The explicit native screenshot reproduction passed the former path-item crash but failed waiting for its first business request. The GET fixture has required query parameter `q`; imported example/default values intentionally remain documentation rather than editor values. The capture test had filled only `id`. It now locates `q` by the query table key, checks both row presence and a non-null value item, fills `sample`, and requires successful, nonempty `requestParameters(&error)` before the existing real `triggerSend()`. This fixes test input preparation without altering product import, validation, or send behavior.

## Preserved prior corrections

- The screenshot test selects GET `/users/{id}` by documentation method/path and stable request ID, verifies current identity, requires exactly one path row and a non-null item, then sets `42`. Parsed/stored operation order is not a selection contract; the original unchecked first-row dereference crashed when POST `/upload` was selected.
- Captures opt in only through `PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR`. With that variable absent/empty, QSKIP occurs before constructing a MainWindow, server, or timer. A stale `PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR` cannot enable workbench captures. With an explicit directory, creation and all capture assertions remain required on either platform; an explicit capture failure is not skipped.
- The capture callback is owned by a local single-shot `QTimer`, with the timer itself as connection context. The timer is stopped when the action returns and destroyed before iteration-local references expire. A scope guard rejects the visible modal dialog on normal callback completion and assertion-return paths, so modal cleanup cannot leave pending references behind.
- Dark/light, 1440x1000/1024x768, docs/debug, history, collapsed-sidebar, project-menu, source, expanded-advanced top/bottom, and scrolled-viewport captures remain, together with their geometry/network/epoch assertions. Images remain direct Qt widget grabs; overlay composites retain the explicit `native-panel-on-mainwindow-composite` label.

## Isolated runtime evidence in this dispatch

Existing binary: `build/workflow-product/test_backend_api.exe`. It does not contain this dispatch's QAction fallbacks or required-query preparation. All reproduction outputs were written into fresh Windows temp directories, outside shared central evidence/build directories. PATH included Qt 6.8.3 MinGW, MinGW tools, and `.deps/qtserialport-install/bin`; platform and scale were set explicitly. QtTest was passed an explicit output filename because this Windows executable did not populate redirected stdout with `-o -,txt`.

Evidence directory: `C:\Users\THREET~1\AppData\Local\Temp\portbridge-b-followup-evidence-x0qf8p9q`.

| Isolated run | Environment | Observed result |
| --- | --- | --- |
| `shortcut-before.txt` | `QT_QPA_PLATFORM=offscreen`, scale 1 | Exit 1; `!collapse->isChecked()` fails at compiled line 411; 2 passed / 1 failed. Reproduces the central `backend-focused-02` limitation. |
| `native-shortcut-before.txt` | `QT_QPA_PLATFORM=windows`, scale 1 | Exit 0; `workbenchMainWindowShortcutRouting` PASS; 3 passed / 0 failed / 0 skipped, 1318ms. Validates the unchanged native key/focus path in the existing binary. |
| `skip-with-stale-legacy.txt` | Offscreen; workbench output variable absent; legacy backend output variable set | Exit 0; screenshot test cleanly QSKIPs at compiled line 756; 2 passed / 0 failed / 1 skipped, 5ms. No workbench output directory or window/network setup. |
| `native-scale-1.txt` | Windows, scale 1; explicit fresh workbench capture directory | Exit 1, not access violation; existing screenshot test fails `!server.targets.isEmpty()` at compiled line 796; 2 passed / 1 failed / 0 skipped, 17853ms; zero PNGs. The former path-row crash is passed, but required `q` was empty. |

Earlier exploratory isolated launches produced the same exit statuses with empty redirected stdout and are not used as detailed evidence. No corrected-source runtime PASS or new successful screenshot production is claimed.

## Retained crash evidence from the prior dispatch

Central pre-fix screenshot-only execution exited `3221225477` (`0xC0000005`) without PASS/SKIP after import-stage logging. Prior read-only GDB reproductions with explicit fresh capture directories on both offscreen and native Windows reported SIGSEGV in `BackendApiTest::workbenchNativeScreenshots() [clone .isra.0]`, top frame `0x00007ff6d411ca08`, with Qt meta-method/QtTest invocation callers rather than a product callback. Disassembly at test offset `+2584` showed `mov (%rbx),%rax` followed by the item's virtual `setData` call setup, matching the unchecked path-item dereference. The release executable did not supply a source-line debug-symbol claim.

Prior directories: `C:\Users\THREET~1\AppData\Local\Temp\portbridge-b-capture-5xmfiyjr` and `C:\Users\THREET~1\AppData\Local\Temp\portbridge-b-native-before-t3og5nbb`. An initial prior GDB launch lacking the serial-port dependency directory failed loader startup (`0xC0000135`) and was not counted as a crash reproduction.

## Static validation and central checks remaining

Static contract checks passed for both exact registered action fallbacks, all 14 native focus guards, unchanged route/state/network checks, screenshot opt-in before object construction, no legacy screenshot fallback, GET selection before path editing, required-query preparation and request validation before send, local timer lifetime, scope-guard dialog rejection, direct capture paths, and preserved backend epoch/business-call counts. Targeted clang-format dry-run with `--Werror` passed on the changed blocks. Explicit UTF-8/final-newline/trailing-whitespace checks passed on both owned files; targeted `git diff --check` was clean (the header is currently untracked, so the explicit whitespace scan is substantive).

The source is stable for the coordinator's rebuild. After rebuilding, run the shortcut test on offscreen and native Windows; the native run must pass original key-only dispatch and every focus identity. Repeat the screenshot test with workbench output absent and a stale legacy variable present, expecting a clean QSKIP. Run explicit native captures at scales 1 and 1.5, expecting all preserved captures/assertions, exactly one real business target, no source-panel definition reads or backend epoch changes, and normal modal/timer cleanup. Route any remaining product geometry/callback defect to its product owner rather than weakening assertions or introducing a skip.
