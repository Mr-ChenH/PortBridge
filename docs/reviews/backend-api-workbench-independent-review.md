# Independent native API workbench review

**Current final R13 closure (`ctx_2bf77e189ac0`): accepted for the exercised native workbench scope; 0 P1 / 0 P2 / 0 P3 open.** R1–R13 are closed by aligned source corrections and native revalidation. The [final closure checkpoint](../validation/backend-api-workbench/independent-review/r13-final/review-checkpoint.md) preserves 24 fresh real Qt 6.8.3 dark/light captures, independent rendered-pixel measurements at 100/125/150%, exact source-delta and 115-input/executable continuity, full 13/13 CTest and fresh FastAPI evidence; original review attempts and R13 before-fix images remain preserved.

**Historical third pass (`ctx_7e626615736c`): changes requested; 0 P1 / 1 P2 / 0 P3 open (R13).** All twelve previously reported findings now have aligned source corrections and successful current native revalidation; the remaining directly observed defect is near-white path guidance on the new light parameter-scroll surface in dark mode. The [third-pass evidence and detailed acceptance matrix](../validation/backend-api-workbench/independent-review/third-pass/review-checkpoint.md) records the frozen final executable, full 13/13 CTest, actual native keys/mouse editing at all three software scales, real FastAPI wire receipts, source/image hashes and R13 owning fix; these passing receipts do not close the visible contrast defect.

The sections below preserve both earlier review attempts and their findings. Current cumulative counts are **2 P1 / 9 P2 / 2 P3** (13); the earlier counts refer to historical checkpoints.

**Historical second retry (`ctx_b940d315d179`): changes requested.** Fresh build-07, backend-focused-04 and Windows workbench/merge captures at 100%/150% are successful, but direct visual inspection found four further issues (R9–R12: three P2, one P3). Their evidence and owner fixes are in the appended retry section; 125% capture coverage and complete native shortcut/category/performance receipts remain to be established. The historical blocked attempt below is preserved, with an immutable [previous-attempt report](../validation/backend-api-workbench/independent-review/retry-02/previous-attempt-report.md).

## Historical first review attempt

**Review attempt blocked: native visual acceptance remains unverifiable.** Independent source inspection and central receipt review are complete, including the original **2 P1 / 5 P2 / 1 P3** findings, owner source corrections and subsequent native-test blockers. Build-03 passes, but the real-focus shortcut check fails and the screenshot fixture separately crashes before images; R1/R3/R8 and compact/scaled visual acceptance still need executed proof. This report preserves the original checkpoint and the observed partial successes, and requires a follow-up native review after B repairs the harness paths and the coordinator supplies fresh receipts.

Review checkpoint: 2026-10-10. Reviewer dispatch `ctx_76b39cb07fd6`, task `task_125e29783e0c`.

**Original checkpoint verdict: changes requested; native acceptance remains unverified.** Source inspection identified **2 P1, 5 P2 and 1 P3 findings**, all communicated to the coordinator for the original owners to handle. The central build receipt available at this checkpoint is failed; no shared build, test executable, product GUI, release operation, or HTML prototype was executed by this reviewer.

## Scope and evidence

Read `.pi/backend-api-workbench-coordination.md`, research/specification/plan documents 30/31/32, and all three `.pi/backend-api-workbench-{tree,page,dialog}-report.md` reports. Independently inspected the native directory, page, project panel, import/merge dialogs, documentation view, adapted regression sources, and the relevant MainWindow/session/store/sequence/parser call paths.

[Source checkpoint 1](../validation/backend-api-workbench/independent-review/source-checkpoint-01.json) and [source checkpoint 2](../validation/backend-api-workbench/independent-review/source-checkpoint-02.json) preserve line-numbered excerpts and full-source SHA-256 hashes before owner follow-up changes. References below identify the reviewed checkpoint and may move when owners fix code. Product files and tests were not modified by this reviewer.

Directly observed means source or an existing receipt was read. Behavioral consequences described as inferred were traced through source; they have not yet been reproduced in a running native application. The HTML prototype was not used as native acceptance evidence.

## Prioritized findings

### R1 — P1: documentation Ctrl+Enter guard depends on focus being inside the page

- **References:** `src/ui/protocol_debug_page.cpp:477`, `src/ui/protocol_debug_page.cpp:3612`; `src/ui/main_window.cpp:442`, `src/ui/main_window.cpp:1071`.
- **Concrete trigger:** Open an imported HTTP request in documentation mode, focus an outer MainWindow control such as its theme/workspace/navigation button without hiding the HTTP workspace, then press Ctrl+Enter.
- **Observed source:** ShortcutOverride is consumed only for `q` or a descendant of `ProtocolDebugPage`; MainWindow has a WindowShortcut QAction calling `send()`, which calls `triggerSend()`, which forcibly enters debug and invokes `primaryAction()`.
- **Inferred impact:** A shortcut while reading documentation can switch modes and send a business request, contrary to the legal-shortcut/mode boundary. The new regression creates a page-local shortcut with focus inside the tree and cannot establish the real MainWindow boundary.
- **Owning fix:** B owns the page integration; coordinate any MainWindow routing change with the coordinator. Enforce the documentation restriction at the actual shortcut/send dispatch boundary, independently of which MainWindow child has focus; preserve explicit public send callers as needed with a distinct contract.
- **Validation:** Real MainWindow, documentation active, focus URL/tree and outer theme/workspace/navigation controls in turn; Ctrl+Enter must leave mode/draft unchanged and produce zero business targets. Explicit debug Send and legal Ctrl+Enter should issue exactly one request; active cancellation should remain reachable.

### R2 — P1: applying document examples can fill a multipart upload path

- **References:** `src/ui/openapi_document.cpp:538`, `src/ui/openapi_document.cpp:541`; `src/ui/protocol_debug_page.cpp:1923`, `src/ui/protocol_debug_page.cpp:1950`; `src/ui/http_request_resolver.cpp:390`.
- **Concrete trigger:** Import a multipart operation whose binary property has an example/default containing a real local path, and a query example enabling Apply. Choose Apply Document Examples → Replace Current Values or Fill Empty, then inspect the file row before sending.
- **Observed source:** Parser stores `sample(schema)` as `formExamples[].example` before setting `kind=file`; both example-copy paths use matching form rows without excluding file kind. Resolver later opens a configured file on explicit send.
- **Inferred impact:** External document content can become a local upload path despite the specification saying example application must not fill local paths. This appears inherited rather than demonstrably introduced by this refactor, but remains reachable through its documentation flow and violates the stated acceptance boundary. Inspection found no automatic file read from merely opening the documentation view.
- **Owning fix:** B should exclude file-kind rows from all example application paths, including legacy formData and direct row examples, preserving existing user-selected file paths. No parser/store/transport change is necessary.
- **Validation:** Use a sentinel local path in a binary schema example/default, plus a normal text/query example. Both confirmation choices must update only allowed text fields, leave empty file rows empty and existing file selections unchanged, and perform no upload-file reads/network calls before explicit send.

### R3 — P2: real MainWindow registers a competing Ctrl+K shortcut

- **References:** `src/ui/main_window.cpp:441`; `src/ui/protocol_debug_page.cpp:892`.
- **Concrete trigger:** Display HTTP in the actual MainWindow, collapse the directory, focus a page control, and press Ctrl+K.
- **Observed source:** Existing MainWindow QAction binds Ctrl+K to navigation/URL focus; new page QShortcut binds the same key with default WindowShortcut context to restore directory/search.
- **Inferred impact:** Qt shortcut ambiguity can suppress the intended search action; even the old action's route focuses the URL rather than the required directory search. A standalone ProtocolDebugPage test does not exercise the collision.
- **Owning fix:** B with coordinator-owned MainWindow routing. Use one active shortcut owner per workspace; route HTTP Ctrl+K to a page search method that restores the sidebar, and preserve raw/WS behavior.
- **Validation:** Real MainWindow with expanded/collapsed sidebar and focus on editor/outer control: Ctrl+K reliably focuses search, restores directory, keeps request ID/draft intact, and emits no ambiguity warning or business call. Verify raw/WS key routes separately.

### R4 — P2: sequence sends bypass request-history context ownership

- **References:** `src/ui/protocol_debug_page.cpp:324`, `src/ui/protocol_debug_page.cpp:2457`, `src/ui/protocol_debug_page.cpp:3379`; `src/ui/http_sequence_runner.cpp:141`, `src/ui/http_sequence_runner.cpp:147`; `src/ui/protocol_debug_page.cpp:2633`.
- **Concrete trigger:** Save A and B, run both through the existing sequence action, then open A's history; switch to B or a fresh unsaved request and inspect history and response environment labels.
- **Observed source:** `operationContext` is populated only by `primaryAction()`. SequenceRunner starts the same session directly and provides `httpSequenceRequestId`, but page integration does not consume it. Timeline retains every operation lacking a context map entry.
- **Inferred impact:** Sequence responses appear in unrelated requests' histories, and original environment/request names fall back to unretained labels despite their identities being available at send time. Snapshot matching itself still checks operation identity; this finding concerns request/environment ownership, not borrowing a newer snapshot.
- **Owning fix:** B should capture bounded context for every business session start, including sequence steps, using the sequence request ID and send-time project/environment/name. Avoid assigning missing context to whichever draft happens to be open.
- **Validation:** A/B sequence in environment E1, later select E2 and inspect each request plus a new draft. Each history must contain only its own steps and retain E1/name; new draft gets no sequence records; clicking history sends nothing. Check pruning against the existing session budget.

### R5 — P2: a failed leaf load leaves tree and editor identities different

- **References:** `src/ui/protocol_debug_page.cpp:1383`, `src/ui/protocol_debug_page.cpp:1400`; `src/ui/http_project_store.cpp:244`; `src/ui/protocol_debug_page.cpp:2920`.
- **Concrete trigger:** Store a schema-valid HTTP record with a value accepted by `HttpProjectStore::commit` but rejected by `applyDraft`, such as `params.timeoutMs=60001`; load A then single-click that record B.
- **Observed source:** Store validates record type/ID/docs/path/assertions but not all editor/session limits. The leaf handler restores draftId for active/dirty rejection, but on apply failure only warns; no restoration occurs for failure or no matching saved row.
- **Inferred impact:** Tree selected ID/highlight indicates B while title/body/saved state still represent A. Further users may save or send the wrong visible identity.
- **Owning fix:** B should silently restore the actual draft's selection for every failed or missing request load, and preserve the draft/error. Do not broaden store/parser validation as part of the UI fix.
- **Validation:** Real mouse activation and Enter of an invalid-to-editor saved leaf; assert current tree ID, title, page identity property and draft remain A, warning names failure, and zero network calls. Include a hidden-by-filter restore and existing dirty/save-failure cases.

### R6 — P2: selecting an old error/cancel leaves latest success status displayed

- **References:** `src/ui/protocol_debug_page.cpp:2536`, `src/ui/protocol_debug_page.cpp:2629`, `src/ui/protocol_debug_page.cpp:2660`; `src/ui/protocol_debug_session.cpp:368`.
- **Concrete trigger:** Same request fails or is cancelled, then succeeds with HTTP 200; open history and select its earlier ERROR or CANCEL record.
- **Observed source:** `controls()` uses global latestResponse/lastError. `showEntry()` resets status only for no item or nonempty selected response; ERROR/CANCEL entries have empty response. User row selection invokes only `showEntry()`.
- **Inferred impact:** Header retains the unrelated latest HTTP 200/timing/size while body/record label shows the old failure or cancellation. Actual response records do update status correctly, so the existing two-success-record test misses this branch.
- **Owning fix:** B should derive response-less selected status from that entry's direction/detail, with explicit failure/cancel/pending/omitted state and no borrowed HTTP/timing/size. Active send status may be shown separately if needed.
- **Validation:** Select earlier ERROR/CANCEL after a later success; header, body, original environment and snapshot-unretained message must consistently describe the earlier operation and produce no traffic. Check a history-budget omitted response as well.

### R7 — P2: form-only document examples are unreachable

- **References:** `src/ui/http_documentation_view.cpp:403`; `src/ui/protocol_debug_page.cpp:1950`; `src/ui/openapi_document.cpp:588`.
- **Concrete trigger:** Imported urlencoded/multipart operation has text `formExamples`, no parameters and no bodyExample. Open documentation and try Apply Document Examples.
- **Observed source:** The button enablement considers bodyExample and parameter examples/defaults only; the application code supports formExamples.
- **Inferred impact:** Legitimate form text examples cannot be applied from the visible documentation action. Fixing R2 must still allow safe form text examples.
- **Owning fix:** C should include allowed non-file/non-sensitive form examples in action enablement, coordinating semantics with B.
- **Validation:** Form-only text example enables Apply and populates after explicit confirmation; file-only/private-only examples do not enable it; cancellation preserves draft and no reads/traffic occur.

### R8 — P3: category organization leaves the current breadcrumb stale

- **References:** `src/ui/protocol_debug_page.cpp:1827`, `src/ui/protocol_debug_page.cpp:1836`; `src/ui/protocol_debug_page.cpp:1673`.
- **Concrete trigger:** Load an imported request with a backend tag and empty folder (for example imported with noFolders), then use the project menu to organize categories by backend tag.
- **Observed source:** `projectDefinitionsChanged()` updates the breadcrumb while requestFolder is still empty; `categorizeBackendApi()` subsequently changes requestFolder under `QSignalBlocker` without another `updateIdentity()` call.
- **Inferred impact:** Tree/storage/request metadata move to the tag category, but the breadcrumb keeps displaying 未分类 until another identity refresh. Stable request ID and contents are preserved.
- **Owning fix:** B should refresh identity after the final blocked category adjustment.
- **Validation:** Organize a currently open unclassified imported request and immediately assert breadcrumb/category/current ID/store contents, with zero sends and unchanged dirty state.

## Requirements checked without a source finding

These are inspection conclusions, not unexecuted test claims:

- Native tree is a two-level `QAbstractItemModel`; folders have no RequestIdRole, leaf counts exclude folders, missing/duplicate IDs are handled deterministically, blank and literal 未分类 share one canonical category, and different IDs with matching names/paths remain separate. Delegate uses cached strings and no per-row widgets.
- Single-click/Enter emit request activation; folder activation and arrows are silent; double-click duplicate emission is suppressed; programmatic rebuild/search/selection have no request activation. Per-project search fold memory is separate from temporary search expansion. Existing isolated logs support these component paths at software scales 1/1.25/1.5.
- Dirty Save/Discard/Cancel and active-request rejection restore editor selection. Saving retains the same request ID; failed storage preserves candidate/draft state. R5 identifies the remaining separate load-failure path.
- WS retains a QListWidget/double-click branch and its original transport calls. Raw transport code was not changed by this reviewer or inferred validated from an HTTP screenshot.
- HTTP sidebar is a QSplitter with persistent width/collapse state; collapse button remains outside the hidden contents. Project/environment/request menus are connected to actual callbacks, including hidden-button click wrappers, rather than merely presenting text. Actual runtime reachability/geometry remains to verify.
- Imported requests choose documentation mode and free drafts choose debug; switching uses a stack and does not reload/serialize the editor. No decorative multiple-draft tabs were introduced.
- HTTP history starts hidden and response occupies the available detail width. Body/JSON/Headers/HEX/sent request/copy/export paths remain present. Historical successful response status and environment labels use selected response/context.
- `ProtocolDebugSession::requestOperation()` returns the immutable `snapshotId_`; preview checks selected operation against it before rendering. Old history does not borrow the latest snapshot. Sensitive visibility affects preview/copy/export and echo modes; portable save uses masked templates, and runtime token transport uses the existing resolver.
- Merge initializes all six policies explicitly to keep and operationId matching false, ignoring incoming presets. Advanced controls collapse; changed-policy impact remains visible; same-row differences are explicitly refreshed. Atomic revision/context/idle guards remain at confirm/store commit.
- Import opening does not fetch; remembered document file path is prefilled and read only by explicit Fetch. Source field changes invalidate cached preparation without business sending. External references remain explicitly enabled and bounded.
- Documentation uses plaintext/read-only labels/editors and item flags; no rich HTML/network/example execution. Models/raw tabs render on first access; trees keep a 2000-node and 32-depth cap, expanded initially to depth zero; parameter rows are bounded. Original 8MiB/2000-operation/512-request and 1200ms heartbeat limits remain in source.

## Validation receipts and acceptance limits

- Read `docs/validation/backend-api-workbench/build-01-result.json` and its driver log: **exit 1**, shared style header missing terminating quote. Coordinator confirmed this known failure is owner-routed; current source header had already been corrected at inspection, but no successful build receipt was yet available.
- Read copied isolated tree receipt and three scale logs; they report **13 passed / 0 failed / 0 skipped** per scale. At 1.5, 2000-row populate/search/rebuild were 10/0/11 ms. These are implementer-executed component results, not reviewer-executed full-app proof.
- Read adapted tests: they preserve `<1200ms` thresholds. New page regression exercises substantial guards/mode/history behavior but asserts action existence instead of actual menu reachability and uses a page-local shortcut rather than MainWindow shortcut ownership. Native screenshot test is opt-in and is not evidence until logs/images exist.
- Read `.pi/backend-api-workbench-dialog-fix-report.md`: the C owner reports an isolated header compile and light/dark stylesheet probe passing after removing the malformed literal; other presentation values were retained. This is an owner-produced isolated result, and does not replace the pending central rebuild.
- Follow-up page source and regression inspection shows a dedicated `triggerShortcutSend()` route, one host-owned Ctrl+K action plus standalone key handling, and `currentStepContext()` for sequence history. These are source corrections in progress; R1/R3/R4 remain provisional until stable-owner and executed-test receipts arrive.
- No central full CTest, native 100/125/150% dark/light screenshots, compact 1024×768 geometry, real FastAPI or packaged executable receipt was available at this checkpoint. Therefore no claim is made about overflow, tiny/low-contrast text, blank-frame usability, native acceptance, or preserved end-to-end transport from source alone.

## Required coordinator follow-through

Route R1–R6 and R8 to B and R7 to C; any needed MainWindow changes remain coordinator-controlled. Review the owner fixes and execute real-window regressions, central build/CTest, large fixture, native screenshots in all requested scales/themes, and existing privacy/raw/WS tests. A successful review task means this prioritized report was delivered; it does not mean the product passed native acceptance while the findings or evidence gaps remain open.

## Revalidation after owner corrections — in progress

The original checkpoint above and its source artifacts are preserved; an immutable report copy is [review-checkpoint-01.md](../validation/backend-api-workbench/independent-review/review-checkpoint-01.md). [Corrected source checkpoint](../validation/backend-api-workbench/independent-review/corrected-source-checkpoint-01.json) captures the follow-up product call paths and hashes, without claiming execution.

Read the stable B page-fix and C form-example reports and independently re-read their final sources/regressions. R1/R3 now use a dedicated shortcut-send boundary and one host Ctrl+K owner; R2 skips upload rows before every example branch; R4 captures existing immutable sequence snapshot identity/project/environment/revision and excludes unknown/unrelated history without changing sequence execution; R5 restores identity on failed/missing leaf loads; R6 derives idle status from the selected entry; R7 recognizes usable safe form text examples; R8 refreshes identity after category adjustment. All eight have aligned regression coverage. These are source corrections awaiting native proof, not closed runtime findings.

The screenshot follow-up adds actual compact collapsed-sidebar mouse-reopen/geometry assertions, expanded source top/bottom viewport/footer checks, and expanded merge policy/Apply/Cancel checks in wide/compact dark/light contexts. It captures separate native panels and honestly labeled panel-on-MainWindow composites; functional checks run even when image output is not configured. No images were generated by that source-only worker.

**Directly read central build-02 receipt:** [result](../validation/backend-api-workbench/build-02-result.json) and [log](../validation/backend-api-workbench/build-02-driver.txt) record exit 1 in 28.73 seconds. All changed `portbridge_ui` translation units compiled and the library linked, but `test_backend_api` autogen failed with `Parse error at ':'` at `tests/test_backend_api.cpp:154` (`private slots:`). The coordinator received this confirmed integration blocker; the C isolated moc probe had reported the same symptom. Test-host/fragment slot registration must be owner-fixed and rebuilt before any fresh backend-test or screenshot claim. Reviewer did not run moc/build/tests independently.

**Directly read central independent-target build receipt:** [build-independent-01 result](../validation/backend-api-workbench/build-independent-01-result.json) and [log](../validation/backend-api-workbench/build-independent-01-driver.txt) record exit 0 in 15.89 seconds, linking `PortBridge.exe`, `test_http_request_library.exe`, `test_http_projects.exe` and `test_protocol_debug.exe`. This establishes those corrected-source targets build; it does not establish backend test-host registration, executed regressions or native screenshots. A narrow owner follow-up addresses only the test host while these independent targets proceed centrally.

**Directly read executed central regression receipts:**

| Receipt / result log | Observed result | Review implication |
| --- | --- | --- |
| [tree-central-01](../validation/backend-api-workbench/tree-central-01-result.json) / [QtTest log](../validation/backend-api-workbench/tree-central-01-results.txt) | Exit 0; 13 passed, zero failures/skips, including 512/2000 rows | Native tree identity/counts/collision/search/fold/activation and silent restoration regressions pass in the shared target; 2000-row populate/search/rebuild 7/0/9 ms, original 1200ms assertions intact. |
| [sequence-central-01](../validation/backend-api-workbench/sequence-central-01-result.json) / [QtTest log](../validation/backend-api-workbench/sequence-central-01-results.txt) | Exit 0; real `sequenceHistoryUsesStepIdentityAndOriginalEnvironment` passes (3 total including init/cleanup) | **R4 closes for the exercised native sequence/request/history/environment path:** distinct wire requests, unrelated/unknown history exclusion, original labels, old snapshot rejection and zero browsing sends. |
| [visibility-central-01](../validation/backend-api-workbench/visibility-central-01-result.json) / [QtTest log](../validation/backend-api-workbench/visibility-central-01-results.txt) | Exit 0; `sensitiveValuesVisibilityAndTokenReuse` and `nativeHttpClipboardMaskAndGeometry` pass (4 total including init/cleanup) | Existing token transport, visibility, clipboard masking and native geometry paths remain supported by actual execution; not a substitute for the pending compact/scaled workbench screenshots. |

These runs were executed centrally, not by the reviewer. Offscreen `propagateSizeHints()` warnings remain visible in the logs; no failure/skip was hidden. Backend-host and screenshot results are still pending, and the original checkpoint's counts are historical rather than a final native verdict.

Read the narrow moc-fix report, current host declaration/body split and its real-host [isolated native moc receipt](../validation/backend-api-workbench/independent-review/moc-owner-state.json). The original error was reproduced before the host-only patch; after explicit dialog slot declarations in the host's `Q_MOC_RUN` branch and normal-branch fragment inclusion, native moc exited 0 with no diagnostics. The generated metadata checks find all ten workbench slots and dispatch invocations, while fragment/test-body and failed-build log hashes remain unchanged. This repairs the isolated registration path; central build-03/link/runtime remains the next gate.

**Central build-03 passed:** [result](../validation/backend-api-workbench/build-03-result.json) records exit 0 in 18.17 seconds; backend test executables now link. Its log retains nonfatal anonymous-namespace lambda capture warnings in test code; no claim of a diagnostic-free build is made.

**Observed backend-focused-01 failure:** [receipt](../validation/backend-api-workbench/backend-focused-01-result.json) / [raw QtTest log](../validation/backend-api-workbench/backend-focused-01-results.txt) records exit `3221225477` (`0xC0000005`) in 21.32 seconds, with no successful suite completion. Documentation hierarchy/laziness, merge-policy refresh, explicit file read, safe form enablement, rejected-leaf restoration, upload examples, selected error/cancel/omitted status and navigation/draft/history functions each report PASS before the failed process; those lines are direct observations, not a successful aggregate acceptance.

Two test-execution blockers were sent to the coordinator for B:

- **X1 — focus prerequisite, observed assertion; harness cause inferred:** `tests/test_backend_api_updates.hpp:375`, `workbenchMainWindowShortcutRouting`, gets null `QApplication::focusWidget()` when expecting the outer theme button. Establish and assert an exposed/active real MainWindow after import, then perform the actual focus/key interaction; do not bypass by invoking QAction, suppress ambiguity checks or skip the test. R1/R3 still require a passing genuine MainWindow run.
- **X2 — screenshot crash, observed process failure; null-row cause inferred:** `tests/test_backend_api_updates.hpp:728`, `workbenchNativeScreenshots`, imports the GET and first POST operations, then dereferences `httpPathParametersTable->item(0,1)` without checking it. Fixture POST `/upload` sorts before GET `/users/{id}` (`openapi_document.cpp:958`), so first-import selection is upload with no path rows. Explicitly load the intended GET by its stable saved ID and assert the intended documentation/path row before editing; rerun the actual screenshots with unchanged business counts and geometry assertions. This is not yet proven to be a product crash.

The parallel [projects-focused-01 log](../validation/backend-api-workbench/projects-focused-01-results.txt) again reports the sequence identity/environment regression passing. The separately executed [screenshot-focused-01 receipt](../validation/backend-api-workbench/screenshot-focused-01-result.json) and [log](../validation/backend-api-workbench/screenshot-focused-01-results.txt) reproduce the same `0xC0000005` in 0.41 seconds immediately after fixture import, without any preceding shortcut/navigation tests; that rules out dependence on the earlier failed test sequence while the exact crash stack remains unobserved by this reviewer. Native/scaled image acceptance remains blocked until the failed harness paths are repaired and executed successfully.

## Status at blocked review settlement

| Original finding | Severity | Correction and directly read execution status |
| --- | --- | --- |
| R1 documentation send shortcut | P1 | Source corrected; actual outer-focus/key proof is blocked by X1. |
| R2 upload example path fill | P1 | Source corrected; its targeted native function reports PASS before the later aggregate crash. |
| R3 Ctrl+K ownership | P2 | Source corrected; actual focus/key proof is blocked by X1; visible Body-editor text preservation coverage was requested. |
| R4 sequence history identity | P2 | Source corrected and successful isolated central sequence regression revalidates it. |
| R5 rejected leaf selection | P2 | Source corrected; its targeted native function reports PASS before the later aggregate crash. |
| R6 old error/cancel status | P2 | Source corrected; its targeted native function reports PASS before the later aggregate crash. |
| R7 safe form-only examples | P2 | Source corrected; its targeted native function reports PASS before the later aggregate crash. |
| R8 category breadcrumb | P3 | Source corrected; dedicated category repair execution has no inspected receipt yet. |

The original severity counts remain **2 P1, 5 P2, 1 P3**. Five corrected findings have observed targeted PASS evidence; three still need their executed validation, and **two native test blockers (X1/X2)** prevent the compact/scaled visual portion. No successful native capture set, full CTest, large import/update fixture, real FastAPI or package receipt was inspected in this attempt. Reviewer runtime execution was explicitly withheld by the coordinator; only the report and its owned evidence were written.

Needed follow-up: B establishes actual MainWindow activation/focus and loads the intended GET by stable ID before path editing, keeping all shortcut, draft/identity, business-count and geometry assertions. The coordinator then runs fresh backend regressions, category repair, the unchanged 1200ms import/update fixture, actual dark/light 100/125/150% docs/debug/history/menus/collapsed-sidebar/expanded-source/merge captures, full transport/privacy suites and remaining acceptance, and provides a fresh review dispatch or direct instruction for native revalidation. The blocked attempt does not assert native acceptance from source, HTML, or the failed screenshot run.

## Retry native review — dispatch ctx_b940d315d179

Read the runtime, collapsed-directory, workbench-scale and merge-scale correction reports and the fresh central receipts. [Backend-focused-04](../validation/backend-api-workbench/backend-focused-04-result.json) / [log](../validation/backend-api-workbench/backend-focused-04-results.txt) reports 11 passed / zero failed / zero skipped, including the former failed shortcut function. That run uses offscreen: its registered QAction fallback exercises action routing but is not proof of genuine native key/focus dispatch. The runtime-fix owner reports a separate Windows key-only run passing; current final-executable key-only verification is still requested.

[Native workbench receipts](../validation/backend-api-workbench/native-screenshot-results.json) and [merge receipts](../validation/backend-api-workbench/native-merge-results.json) both report exit 0 at scale 1 and 1.5. Their corresponding QtTest logs each show three passed / zero failed / zero skipped, including init/cleanup. Workbench path/query fixture preparation is explicit and the access violation is resolved; collapsed sidebar measurement is repaired; requested and actual window dimensions are distinguished in filenames/logs. No HTML prototype is involved.

Directly inspected the actual native images, rather than treating their passing geometry assertions as sufficient. [Native finding snapshots and hashes](../validation/backend-api-workbench/independent-review/retry-02/native-findings-evidence.json) preserve four original images in the review-owned directory so later central reruns cannot erase the evidence. R9–R12 were sent to the coordinator before final settlement; the coordinator has routed R9 to the tree owner and R10 to the page owner and temporarily suspended reviewer execution while those owners edit.

### R9 — P2: unselected dark directory rows are nearly unreadable

- **Direct evidence:** [dark native 100% snapshot](../validation/backend-api-workbench/independent-review/retry-02/dark-tree-100.png), plus [dark native 150% history snapshot](../validation/backend-api-workbench/independent-review/retry-02/compact-dark-history-150.png).
- **File/line:** `src/ui/http_request_library.cpp:402` (`setDarkTheme`), page integration `src/ui/protocol_debug_page.cpp:3725`.
- **Trigger:** Actual MainWindow dark theme, populated directory with selected GET and an unselected category/POST leaf; visible in compact docs and debug/history.
- **Observed impact:** Viewport and unselected rows are white, while folder/leaf foreground is near-white. Selected row remains dark and readable, but nonselected interfaces/categories cannot be comfortably read; large white directory frame also conflicts with the dark workspace.
- **Cause distinction:** The rendered mismatch is directly observed. Palette-only component styling being overridden or incompletely applied under the MainWindow stylesheet is inferred from source; the precise Qt cascade must be owner-verified.
- **Owning fix:** A/component theme owner should ensure tree, viewport, branch and unselected surfaces receive the actual intended light/dark colors under the real host stylesheet, preserving selection/method/accessibility behavior.
- **Validation:** Actual MainWindow dark/light captures and rendered pixel/text contrast for unselected folders/leaves; do not merely compare `QPalette` properties or require a non-null screenshot. Verify theme switching with unchanged IDs, counts and no calls.

### R10 — P3: reopening a populated directory displays a false empty state

- **Direct evidence:** [compact light debug 100% snapshot](../validation/backend-api-workbench/independent-review/retry-02/compact-debug-100.png) shows two leaves and category counts while the footer says 当前分类没有请求; the current filter is 全部请求.
- **File/line:** `src/ui/protocol_debug_page.cpp:1604`; `libraryEmpty` joins `libraryContents` at line 726, while correct count-dependent visibility is set separately in `refreshLibrary` near line 3285.
- **Trigger:** Collapse then reopen a nonempty HTTP library and continue browsing or switch theme.
- **Observed impact:** Visible catalogue and empty-state instruction contradict each other. Source shows reopen unconditionally makes all contents visible, including the empty label, without recomputing its state.
- **Owning fix:** B should restore empty visibility/text from the actual leaf count, search and folder filter without a store catalogue rebuild or draft reload.
- **Validation:** Nonempty collapse/reopen hides the empty label; empty project, no-match search and empty folder each retain the appropriate message; persisted collapse restoration, IDs, draft/runtime and network counts stay intact.

### R11 — P2: default compact debugging clips required parameter editors

- **Direct evidence:** [100% compact debug](../validation/backend-api-workbench/independent-review/retry-02/compact-debug-100.png) and [150% compact history](../validation/backend-api-workbench/independent-review/retry-02/compact-dark-history-150.png); the inspected light 150% debug image shows the same issue.
- **File/line:** `src/ui/protocol_debug_page.cpp:954` (plain parameter pane containing path/query widgets), `src/ui/http_documentation_view.cpp:221` (path-table geometry), and request/response splitter allocation at `src/ui/protocol_debug_page.cpp:1278`.
- **Trigger:** GET with a required path parameter and query parameter, debug mode, default split at logical 1024×768, at 100% or 150%.
- **Observed impact:** Path table header is visible but `id`/`42` row is mostly clipped; query tools overlap/obscure the first query row near the splitter. Scripted hidden-item edits made the send fixture work, but those edits do not prove users can reach/edit the fields.
- **Limit:** Full permanent unreachability after every possible splitter adjustment has not been executed; the defective default rendering is directly observed.
- **Owning fix:** B should make request-page content genuinely scrollable or enforce feasible splitter/content minima while retaining 1024×768, normal readable fonts and response access. Avoid increasing the minimum window or shrinking all text to hide the defect.
- **Validation:** Real native mouse editing of visible path/query values, plus reachable Add/Delete controls, under all scales and both themes. Check ancestor visible regions as well as table viewport rectangles, retain split adjustment and correct draft/request identity, and assert zero traffic before explicit Send.

### R12 — P2: expanded compact merge leaves no change row visible

- **Direct evidence:** [150% compact expanded merge snapshot](../validation/backend-api-workbench/independent-review/retry-02/compact-advanced-merge-150.png).
- **File/line:** `src/ui/backend_api_merge_dialog.cpp:145` (bounded policy scroll) and `src/ui/backend_api_merge_dialog.cpp:388` (vertical changes/difference splitter allocation), together with the upper notice/advanced-policy layout.
- **Trigger:** Logical 1024×768 context on the current 150% native screen, advanced policies expanded and scrolled to authentication.
- **Observed impact:** Change list shows only column headers, with no operation row visible, while the difference editor displays `executionBaseline / name` without a visible selected method/path. Apply/Cancel and policy scroll remain reachable, so their existing assertions pass; they do not establish usable item selection/impact review.
- **Limit:** Manually resizing the splitter or collapsing advanced may recover rows; current default expanded geometry and selected-operation ambiguity are directly observed.
- **Owning fix:** C should retain a usable change viewport and visible selected-operation identity while advanced is open, through bounded policy space or scrollable upper content; preserve normal fonts, defaults and confirmation guards.
- **Validation:** At compact 150%, actually select a second change by mouse with advanced open, identify its method/path, change a policy and see immediate impact for that same item. Keep all six initial policies at keep, full Apply/Cancel reachability, context/revision guards and zero business traffic.

### Native evidence limits in this retry

The successful scale-1.5 workbench log reports available logical screen `1280×688`, compact MainWindow frame `1024×789`, and native `setGeometry` warnings. Light requested 1440×1000 settles to actual 1283×768; filenames/logs distinguish it, while compact captures remain logical 1024×768. The images are real Qt widget grabs and honest native-panel/MainWindow composites; they establish widget rendering but do not prove that the complete MainWindow and its footer fit on this desktop's visible OS work area. This limitation was communicated separately from R9–R12, with larger-desktop evidence requested if full onscreen fit is required.

No 125% workbench/merge capture directory or successful receipt was available on inspection. R8 dedicated category repair, the original 1200ms large import/update fixture and final full CTests also have no inspected current retry receipt; coordinator explicitly owns full CTests after review. A fresh read-only focused execution was initially authorized, then held again while visual owners edit; this reviewer has not executed the product or test binary in this retry.

Cumulative identified product findings: **2 P1 / 8 P2 / 2 P3** (12). Fresh native visual findings still open at this checkpoint: **0 P1 / 3 P2 / 1 P3** (R9–R12). Original R1–R8 correction history and all failed receipts remain preserved; no final native acceptance is claimed yet.

## Third-pass current review — dispatch ctx_7e626615736c

**Current verdict: changes requested, with one P2 dark-theme contrast finding (R13).** Review task scope is complete at this checkpoint: independently inspected final source, corrections, adapted tests, current central logs and actual native images. R1–R12 are closed for the exercised logical client/software-scale scope; no product or test source was changed by this reviewer.

### R13 — P2: new parameter scroll surface makes dark path guidance unreadable

- **File/line:** `src/ui/protocol_debug_page.cpp:959` (new parameters container and scroll construction), `src/ui/protocol_debug_page.cpp:3722` (theme selectors), `src/ui/http_documentation_view.cpp:210` (path guidance label); references identify the preserved pre-correction checkpoint.
- **Trigger:** Real MainWindow, imported path/query GET, dark debug or open history at logical 1024×768, software scale 1/1.25/1.5; also present with collapsed sidebar.
- **Direct observation:** [100% native snapshot](../validation/backend-api-workbench/independent-review/third-pass/r13-dark-debug-100.png), [125% history](../validation/backend-api-workbench/independent-review/third-pass/r13-dark-history-125.png), [150% native snapshot](../validation/backend-api-workbench/independent-review/third-pass/r13-dark-debug-150.png) show near-white path guidance on a light scroll-content surface. [Actual pixel histogram](../validation/backend-api-workbench/independent-review/third-pass/r13-contrast.json) finds background RGB 240/240/240 and text RGB 229/237/238, approximately 1.04:1 contrast. Required-value rows are now visible and editable; this finding concerns unreadable guidance and the bright surrounding frame.
- **Cause distinction:** Colors and unreadable guidance are directly observed. A native light QScrollArea/content Window background inheriting near-white host foreground is inferred from source and must be owner-verified.
- **Owning fix:** B should explicitly theme scroll, viewport/content and guidance in the existing dark/light flow while preserving layout minima, scrolling, normal fonts, response access, field validation and WS branch.
- **Validation:** Fresh actual native dark/light debug/history/collapsed captures at all scales after theme switching; compare rendered hint/background pixels, retain actual mouse path/query editing and Add/Remove hit targets, stable identity/draft and zero traffic before explicit Send.
- **Communication:** Coordinator notified before final through `msg_83691187db29` and `msg_5505374319d9`; no reviewer product edits.

Detailed source and behavior revalidation, source/image hashes, receipt counts and execution limitations are in the [third-pass checkpoint](../validation/backend-api-workbench/independent-review/third-pass/review-checkpoint.md). In particular, this pass directly read final-02's 13/13 CTest result (162.94s), backend 37 passed / 0 failed / 2 separately covered opt-in skips, 198ms import / 244ms update GUI heartbeat gaps with unchanged 1200ms assertions, six successful native key/navigation/workbench/merge runs at 1/1.25/1.5, fifteen successful focused native checks, and real FastAPI wire acceptance. The frozen validated application hash is `9a12e9c683ff08c4402996dc2805d4aa7399efad4f54fff2e790619327708380`, before any R13 correction.

No binary/build/test was executed by this reviewer in this pass. Native Qt captures and logical-client control access support the conclusions; HTML, clean-machine installation, physical DPI/hardware or full OS-frame fit on a work area smaller than the logical client minimum are not claimed. **Open severity counts: 0 P1 / 1 P2 / 0 P3; cumulative identified: 2 P1 / 9 P2 / 2 P3 (13).** Native presentation acceptance waits for B's R13 correction and fresh capture inspection.

## Final R13 closure — dispatch ctx_2bf77e189ac0

**Current verdict: accepted for the exercised native workbench scope; 0 P1 / 0 P2 / 0 P3 open.** R13's required path guidance is now readable on the correct parameter-scroll surface in real Qt 6.8.3 dark/light captures at 100%, 125% and 150%. Independent actual PNG sampling of 24 preserved compact debug/history/collapsed and wide debug images measures dark RGB 229/237/238 on 23/28/31 at **14.46:1**, and light RGB 33/51/54 on 255/255/255 at **13.20:1**. Every sampled surround strip matches the intended background; full-image inspection confirms the dark bright frame is gone.

The exact source additions are limited to `ProtocolDebugPage::setDarkTheme` applying viewport/content palettes and auto-fill **after** its stylesheet, plus the existing native capture's surface/visibility/foreground assertions. Comparing all 115 frozen inputs finds 113 identical and only those two files changed; removing only the recorded additions in memory reconstructs the exact old hashes. Existing scrolling, actual mouse/key editing, Add/Remove hit targets, ID/draft/store/runtime preservation, zero pre-send traffic, one explicit business send, real MainWindow shortcuts, merge policies and response/history checks remain intact and pass in fresh native runs at all scales. The isolated PySide6/Qt 6.11 diagnostic is not used for application acceptance.

Fresh final-03 receipts establish successful build-10, **full 13/13 CTest**, all fifteen focused native runs, including three native screenshot/key/navigation runs with **23 passed / 0 failed / 0 skipped** each, and fresh Qt 6.8.3 FastAPI **3 passed / 0 failed / 0 skipped** with two explicit definition GETs followed by one explicit business GET. The currently validated `PortBridge.exe` SHA-256 is **`43e5306e0d5a029e39d0340c10983a547aed6a8ab444c0f5ce193981ba9fe4f5`**; all 115 current source inputs match the new freeze, and source/application stability guards pass. The old `9a12e9c683ff08c4402996dc2805d4aa7399efad4f54fff2e790619327708380` receipts remain historical before-fix evidence. Canonical `final` adds the fresh FastAPI check to final-03's otherwise exact checks.

The [detailed final checkpoint](../validation/backend-api-workbench/independent-review/r13-final/review-checkpoint.md), [actual pixel evidence](../validation/backend-api-workbench/independent-review/r13-final/actual-native-pixels.json), [source/executable continuity](../validation/backend-api-workbench/independent-review/r13-final/continuity.json), preserved full images and receipt copies distinguish the post-fix evidence explicitly. A [verbatim pre-closure report](../validation/backend-api-workbench/independent-review/r13-final/review-before-final-closure.md) preserves all three original attempts, and original R13 before-image hashes remain unchanged. The reviewer ran only file/image/hash analysis; no product/test/CMake edit or build/full CTest/package/executable run was performed.

R1–R13 are closed for normal software-scaled Qt logical-client geometry at the supported 1024×768 minimum and recorded wider actual contexts. Native geometry warnings and requested/actual dimensions remain visible; complete OS desktop/frame fit below that minimum, physical DPI, arbitrary hardware and clean-Windows installation are outside this review. **No in-scope blocker remains; cumulative historical findings stay 2 P1 / 9 P2 / 2 P3 (13), with zero currently open.**

