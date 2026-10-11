# Native backend API workbench — dialog/documentation worker report

Task `task_f75d51b28b78`; Dispatch `ctx_160bf78551a7`.

Implementation is ready for the coordinator's central compilation and runtime acceptance. No product/test target was built or executed by this worker, as required by the dispatch. Native screenshots, performance measurements, integration tests and release evidence remain coordinator-owned.

## Changes within ownership

- `src/ui/backend_api_import_dialog.cpp`: consistent “导入接口定义” / “更新接口定义” titles; readable workflow introduction; persistent current-project/definition-source context across source, selection and confirmation; labeled source and target/impact sections; selection-count objectName/accessibility. New import retains three steps; updates retain two visible steps with “读取最新定义” then “预览更新差异”, followed by the existing merge confirmation. Step navigation uses a separate current-step style so only the footer action has primary emphasis. Existing source/external-reference/document-access and target settings remain collapsed. Existing 401/403 auto-opening remains intact. Cancellation wording now describes the actual update/import result. Minimum geometry is reduced to 740×480 logical pixels; existing scroll pages and compact preview remain available for constrained screens.
- `src/ui/backend_api_merge_dialog.cpp`: compact project/source and calculated summary, explicit default local-impact text, collapsed six-policy/operationId controls in a bounded scroll region, text naming any selected overwrite policy even when advanced controls are collapsed, and clear unchanged/not-returned/unselected/conversion-unavailable labels. Retained rows explicitly explain local preservation; not-returned rows do not imply that a business endpoint is offline. Policy changes retain the current row and immediately refresh its execution-field difference. Raw before/after documentation is serialized only when its tab is opened and when the displayed object changes. Confirmation/cancellation, context/revision and idle guards, policy validation and store atomic commit are preserved.
- `src/ui/backend_api_dialog_style.hpp`: common light/dark neutral surfaces and low-contrast borders, 16 logical-pixel body / 14 auxiliary typography, readable table rows/headers, one primary action, separate current-step treatment, and consistent collapsed section/tab styling. Its existing signature is retained; the helper also respects a dialog's explicit darkTheme property.
- `src/ui/http_documentation_view.cpp/.hpp`: separate title, monospaced method/path and read-only snapshot metadata; section headings for description, request parameters, Body/media/model/examples, response status/media/model/examples, authentication, source/conversion details and raw snapshot. Parameters have a bounded, lazy, read-only model/table with type/required/description/document example columns. Model trees retain their 2000-node/32-depth budget and initial bounded expansion, with clearer schema/content/example labels. Missing examples and response/body definitions have explicit empty states; document examples are labeled as distinct from real responses. Removed description repetition in snapshot notices. Each section is still rendered once on demand, and unchanged documentation retains its existing models.
- `tests/test_backend_api_workbench_dialogs.hpp`: three meaningful new private-slot fragments, providing their own Q_MOC_RUN declarations. B confirmed it will include this fragment in `BackendApiTest` in `tests/test_backend_api.cpp`, outside the existing Q_MOC_RUN conditional. Existing tests were not edited by this worker.

## Public interface and stable objects

`HttpDocumentationView` constructor, public methods, `documentation()`, and `applyExamples(bool)` signal are unchanged. It has its own layout and can be reparented into B's top-level documentation mode. Existing import/update/merge objectNames, operation-preview QTableView/model contract and signals are retained.

Added objects useful for integration/tests:

- `backendApiWorkflowContext`, `backendApiSourceHeading`, `backendApiTargetHeading`, `backendApiStep-0/1/2`, `backendApiSelectionCount`.
- `backendApiMergeHeading`, `backendApiMergeSource`, `backendApiMergeAdvancedPolicies`, `backendApiMergePolicyContent`, `backendApiMergeLocalImpact`.
- `httpDocumentationHeading`, `httpDocumentationEndpoint`, `httpDocumentationMetadata`, `httpDocumentationParameters`, `httpDocumentationSectionHeading`, `httpDocumentationSchema`, `httpDocumentationExampleStatus`.

## Important coordinator clarification applied

The coordinator corrected the task's broad file-path shorthand in message `msg_5628633d06b7`: remembered OpenAPI definition-file sources remain prefilled for updates and are read only after explicit Fetch; business upload paths remain separately protected. The final implementation preserves `file->setText(u.toLocalFile())` for a remembered document source and never reads it automatically. This worker did not change business-upload/example application logic.

## Validation and remaining acceptance

Read the coordination note, research documents 30/31 and all three clickable prototype files; reviewed the owned code, merge-plan status semantics and relevant existing regressions. `clang-format --dry-run --Werror` passed on all six owned source/test files. Per-file no-index `git diff --check` produced no whitespace findings; its difference exit code and Git LF-to-CRLF notices are expected for these untracked files.

No compiler, Qt test executable, product GUI or screenshot driver was run by this worker. Suggested central test filters after B includes the fragment:

- `workbenchDocumentationHierarchyIsReadOnlyAndLazy`
- `workbenchMergePoliciesCollapseAndRefreshCurrentRow`
- `workbenchFileSourceWaitsForExplicitRead`

The tests exercise read-only/lazy headers and parameter models, missing-document-example labels, collapsed advanced policies/toggle, immediate same-row keep/remote difference updates, reachable confirmation geometry, cancel preserving requests/revision, and remembered definition-file prefill with no initial read/submission followed by an explicit successful read.

Also run existing `documentationTabsRenderOnDemand`, `updateSnapshotReportsRetentionAccurately`, `fileUpdateWithNoRemainingOperations`, native policy/default/context/cancel regressions and `largeDefinitionResponsiveImport`. No existing 1200ms performance threshold or metadata/privacy guard was relaxed. Coordinator should review collapsed/expanded policy geometry, long source/endpoint text and dark/light documentation at the planned Windows 100/125/150% software scales.

No core parser/store/transport/auth/sync implementation, page/panel, CMake, existing test, dist or historical evidence file was edited by this worker. No commit/push/reset/stash/publish was performed.
