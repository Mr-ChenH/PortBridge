# Independent native API workbench review

Review checkpoint: 2026-10-10. Reviewer dispatch `ctx_76b39cb07fd6`, task `task_125e29783e0c`.

**Current verdict: changes requested; native acceptance remains unverified.** Source inspection identified **2 P1, 5 P2 and 1 P3 findings**, all communicated to the coordinator for the original owners to handle. The central build receipt available at this checkpoint is failed; no shared build, test executable, product GUI, release operation, or HTML prototype was executed by this reviewer.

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
