# Native API workbench — form example action enablement

Task `task_5deafbab6f20`; Dispatch `ctx_39cac50ce4ed`.

Owned source/test changes are stable and ready for the coordinator's central compilation, moc registration check and runtime tests. No shared target build or product/test executable was run by this worker.

## Exact files and semantics

Changed `src/ui/http_documentation_view.cpp`:

- Apply Document Examples now considers the real `formExamples` representation: `key`, `example`, `kind`. It enables for at least one nonempty key with a usable string `example`, a non-file `kind` (omitted kind remains a normal text row), and a key that does not match the existing `workflowUi::sensitive` predicate. It never falls back from `example` to the row's current `value`, and never guesses a file selection from a path-looking string.
- Empty/whitespace-only strings, missing/null/non-string form examples, redaction text containing `已遮蔽`, and depth notices containing `[结构过深]` do not enable the action. File-only, private-only and masked-only form definitions therefore stay disabled. A mixed definition enables because of its safe text example while its file/private examples remain read-only metadata.
- Existing parameter/schema-default enablement now requires an actually usable scalar and rejects empty names, sensitive names, file markers and binary/contentMediaType schemas. Numeric zero and boolean false remain usable scalar parameter examples. Body enablement requires a usable string rather than a redaction/depth display notice. Example/default precedence matches the application branch: parameter example, schema example, schema default, using only the first defined value.
- Ordinary variable references such as `{{message}}` on a nonsensitive text key remain literal usable examples. Enablement does not resolve them, inspect user files or start business requests; sensitive keys remain excluded even when their example is a reference.
- The explicit confirmation text now mentions text form examples alongside parameters and Body. The existing Cancel / Fill Empty / Replace confirmation choices, `applyExamples(bool)` signal, metadata snapshot, read-only presentation and lazy section/model rendering remain in place.

Changed `tests/test_backend_api_workbench_dialogs.hpp`:

- Added `workbenchDocumentationFormExamplesRequireUsableText`, including its declaration in the fragment's own `Q_MOC_RUN` branch. No existing host test/CMake file was edited. Exact slot name was sent to the coordinator and B.
- The test covers text-only/implicit text kind, file-only including an explicit user-selected value, private literal/reference keys, empty/whitespace/missing/invalid examples, empty keys, masked/depth examples, normal literal references, mixed safe/file/private examples, and an empty definition.
- It checks no example signal during metadata loading, unchanged form metadata including the sentinel upload example, read-only description and lazy absence of parameter/tree models, plus legacy file/private/masked/default parameter cases and usable zero/false/reference defaults.
- It exercises the actual docview confirmation with Cancel, Fill Empty and Replace: only the appropriate signal is emitted and the documentation snapshot/sentinel remains unchanged. Actual request-editor application and upload-path preservation are B's separate end-to-end tests.

`src/ui/http_documentation_view.hpp` was inspected but not changed. Only this report was added outside the two changed source/test files.

## Coordination

Sent the form eligibility contract, exact redaction/depth predicate and literal-reference semantics to B's live Dispatch `ctx_1dc9fe727357` (`msg_f3c574db28dc`, `msg_449d77d6fc1a`). B confirmed in `msg_e4eddd811512` that page application now matches the same predicate, skips file-kind form rows and file/binary legacy examples, preserves selected file paths, and tests modern/legacy sentinels plus masked/depth/reference cases without request starts. B made no docview/test-fragment changes.

Sent the new slot/inclusion contract to the coordinator in `msg_0d0fd1b51035`; sent stable-source/isolated-header verification and the moc-probe limitation in `msg_6f978730d693`.

## Validation actually performed

- Read the independent review's R2/R7 findings, full owned documentation source/header/test fragment, and relevant existing parser serialization/sanitization, form example application, sensitivity and reference helpers. Statically reviewed the change and tests for Qt/API/type/lifetime hazards.
- `clang-format --dry-run --Werror` on documentation cpp/hpp and the owned test fragment: passed. All three files have no trailing whitespace. Initial formatting findings in the newly added test were corrected before the successful final check.
- Isolated QtTest **header syntax check**: a synthetic QObject test host included the complete owned test fragment, using the real existing test helper/includes prefix, the real product headers, Qt 6.8.3, MinGW 13.1 g++, C++17, `-fsyntax-only -Wall -Wextra -Wpedantic`, Qt/SerialPort/nodeeditor include paths and `PORTBRIDGE_TEST_SOURCE_DIR`. Exit **0**, no diagnostics. It used an OS temporary directory that was removed; no shared build file was written.
- Separate optional **moc probe did not succeed**: a synthetic QObject host including the fragment reported `Parse error at ":"` at its private-slots section, while preprocessing showed all four expected declarations including the new slot. Attempts with the Qt include paths and Q_SLOTS syntax did not establish a working standalone harness. This is an inconclusive isolated probe, not successful central moc registration or a behavioral test result; the coordinator was informed. Central build must verify the established host inclusion exposes the new slot, and any host-side adjustment is outside this worker's ownership.
- Original `docs/validation/backend-api-workbench/build-01-driver.txt` SHA256 remains `566f45f85379d9c8367021ed8c3a32e29dde4ae1a766a46800e7de920ba1cdb2`, matching the prior syntax-fix report. The successful style-header fix and all existing release/evidence files were preserved.

## Limits and remaining acceptance

No full documentation implementation translation unit was compiled by this worker, and no Qt test function was executed. The successful isolated header check verifies C++ syntax of the owned test fragment and its product-header usage; it does not prove central link/moc/runtime behavior.

Coordinator should centrally build and explicitly list/run `workbenchDocumentationFormExamplesRequireUsableText`, retain `workbenchDocumentationHierarchyIsReadOnlyAndLazy`, and run B's separate actual-application sentinel/confirmation regressions. Verify safe form-only application after explicit confirmation, private/file-only disabled action, mixed safe text with empty and existing upload selections unchanged, no upload reads/business starts, and unchanged request identity/runtime credentials. Native visual acceptance and full application acceptance remain coordinator-owned.

No page/panel/parser/store/transport/auth, unrelated tests, CMake, build logs, dist or prior report was edited. No shared build, reset, stash, commit, push, publish or external-channel message was performed.
