---
name: plan-tdd-red-handoff
description: Plan feature development AND write failing tests in one flow — interviews the user, produces PRD + changeset, then writes and validates acceptance tests and lower-level unit/integration tests (red phase). Use when planning a feature that should hand off with failing tests ready for /green, or when the user wants the full plan-to-red pipeline without stopping between planning and test writing. This combines /plan-tdd-handoff and /red into a single end-to-end skill.
disable-model-invocation: true
---

# Plan TDD Red Handoff

End-to-end flow: interview the user, produce PRD + changeset, then write and validate all failing tests. Hands off documented requirements AND a complete failing test suite ready for `/green`.

## Reference Templates

Follow these templates strictly:
- PRD structure: `.agents/skills/planning/references/prd-doc.md`
- Changeset structure: `.agents/skills/planning/references/changeset-doc.md`

## Execution Flow

---

### Phase 1: Planning

Follow the planning phase from `.agents/skills/planning/references/planning-phase.md` — Steps 1 through 5 (interview → code analysis → product area → PRD → changeset).

Check off the first two TODO items in the changeset (`Create/update PRD documentation` and `Create changeset`). Additional items are checked off as the red phase completes below.

---

### Phase 2: Red — Acceptance Tests

These are high-level tests that validate the PRD's acceptance criteria and the changeset's deliverables. They describe *what* the feature should do from the user's perspective.

#### Step 6: Capture Pre-existing Test Failures

Before writing any new tests, run the existing test suite to establish a baseline:

```bash
cd test_host && cmake --build build && ctest --test-dir build --output-on-failure
```

Record any pre-existing failures — these are not caused by this changeset and should be documented separately in the changeset (Step 13). This prevents confusion during `/green` when a test fails but isn't related to the new feature.

#### Step 7: Write Acceptance Tests

For each acceptance test defined in the changeset (Step 5):

1. Create the test file in `test_host/tests/`
2. Write the test that captures the desired high-level behavior
3. **Fully implement the test** — complete setup, execution, and assertions. Not a placeholder or skeleton.
4. Test names should describe behavior, not implementation details
5. Tests should define the public API through usage — show how the feature should be called
6. Register new test files in `test_host/CMakeLists.txt`

What makes a good acceptance test:
- It validates a requirement from the PRD or changeset scope
- It exercises the feature end-to-end (or as close as the test level allows)
- It would pass once the feature is correctly implemented
- It fails right now because the implementation doesn't exist yet

#### Step 8: Run Acceptance Tests

Run each acceptance test file individually. Capture the output.

**Evaluate each failure:**

- **Failing for the right reason** (missing export, missing function, unimplemented module) — this is correct. The test is red because the feature doesn't exist yet.
- **Failing for the wrong reason** (syntax error in test, wrong import path, bad assertion logic) — fix the test immediately. The test itself must be correct; only the *implementation* should be missing.
- **Passing unexpectedly** — see Step 11 (Refine Passing Tests). A passing test means it's not actually testing the new behavior.

#### Step 9: Present Acceptance Test Results

**MANDATORY — Present to user:**

For each acceptance test:
- Test title
- File path with line number
- What it validates (which PRD requirement or changeset deliverable)
- Pass/fail status and failure reason

```
Acceptance Tests:
✗ should evaluate nested field references (test_host/tests/test_nested_fields.cpp:12)
  Validates: PRD requirement "Nested message field access"
  Fails: linker error: undefined reference to `resolveNestedField` — correct, function not implemented

✗ should emit encoded response on trigger (test_host/tests/test_emit.cpp:8)
  Validates: Changeset scope "Emit action encoding"
  Fails: Cannot find header 'emit_encoder.hpp' — correct, header not created
```

**USER REVIEW — Acceptance tests created — MANDATORY**
Wait for user approval before proceeding to lower-level tests.

---

### Phase 3: Red — Lower-Level Tests

These are unit and integration tests that cover implementation details, edge cases, and error scenarios. They're more granular than acceptance tests and drive the actual coding during `/green`.

Not every feature needs separate lower-level tests. If the acceptance tests already cover the implementation at sufficient granularity, skip this phase and say so.

#### Step 10: Write Unit/Integration Tests

Analyze the changeset's technical delta to determine what lower-level tests are needed:

1. **Main functionality** — individual functions, methods, class behavior
2. **Edge cases** — boundary values, empty inputs, large inputs
3. **Error scenarios** — invalid arguments, missing dependencies, failure modes
4. **API boundaries** — type contracts, return value shapes, error types

For each test:
- Fully implement (complete setup, execution, assertions)
- Define the public API through test usage — function signatures, parameter types, return values
- No conditional logic in tests
- No try/catch blocks or fallbacks

#### Step 11: Refine Passing Tests

Any test that passes on first run needs attention — it means the test isn't actually verifying new behavior. For each passing test:

1. **Diagnose why it passes** — Is it testing existing behavior? Is the assertion too weak? Is it hitting a code path that already works?
2. **Tighten the assertion** — Make it specific to the new behavior that doesn't exist yet
3. **Verify it now fails** — Re-run and confirm the failure reason is "missing implementation"

A test suite where everything passes is not a red phase — it's a green phase with no work to do.

#### Step 12: Run Lower-Level Tests

Run each test file. Apply the same evaluation as Step 8:
- Failing for right reason — good
- Failing for wrong reason — fix the test
- Passing — apply Step 11 refinement

---

### Phase 4: Summary

#### Step 13: Update Changeset TODOs

Before presenting results, update the `## TODO` section in the changeset document — check off every item that was completed during this flow. By handoff time the checklist should look like:

```markdown
- [x] Create/update PRD documentation
- [x] Create changeset (this document)
- [x] Create failing acceptance tests
- [x] Run acceptance tests (verify they fail)
- [x] USER REVIEW — acceptance tests
- [x] TDD Red — write failing unit/integration tests
- [ ] TDD Green — implement with quality code
...
```

If lower-level tests were skipped (Step 10), leave "TDD Red" unchecked.

#### Step 14: Append Test Results to Changeset

Add a `## Red Phase — Test Results` section to the changeset document listing every test and its status. This gives the `/green` phase a clear picture of what needs to pass.

```markdown
## Red Phase — Test Results

### Pre-existing failures

> Tests that were already failing before this skill ran. Not caused by this changeset.

| Test | File | Failure reason |
|------|------|----------------|
| should handle edge case | test_host/tests/test_edge.cpp:44 | Timeout — flaky, pre-existing |

_(or "None" if all pre-existing tests were passing)_

### Acceptance tests (new)

| Test | File | Status | Failure reason |
|------|------|--------|----------------|
| should evaluate nested refs | test_host/tests/test_nested.cpp:12 | ✗ FAIL | undefined reference to resolveNestedField |
| should emit on trigger | test_host/tests/test_emit.cpp:8 | ✗ FAIL | Cannot find header 'emit_encoder.hpp' |

### Unit/integration tests (new)

| Test | File | Status | Failure reason |
|------|------|--------|----------------|
| resolveField returns correct value | test_host/tests/test_resolve_unit.cpp:5 | ✗ FAIL | resolveField is not defined |
| resolveField throws on invalid path | test_host/tests/test_resolve_unit.cpp:22 | ✗ FAIL | resolveField is not defined |

_(or "Skipped — acceptance tests are granular enough" if Phase 3 was skipped)_
```

#### Step 15: Present Complete Results

Present the full picture:

```
═══════════════════════════════════════════
        PLAN + RED PHASE COMPLETE
═══════════════════════════════════════════

PRD:       docs/ft/{area}/1-WIP/PRD-YYYY-MM-DD-feature.md
Changeset: docs/dev/1-WIP/YYYY-MM-DD-feature.md

ACCEPTANCE TESTS (high-level):
✗ should evaluate nested field references
  → test_host/tests/test_nested.cpp:12
✗ should emit encoded response
  → test_host/tests/test_emit.cpp:8

UNIT/INTEGRATION TESTS (lower-level):
✗ resolveField returns correct value
  → test_host/tests/test_resolve_unit.cpp:5
✗ resolveField throws on invalid path
  → test_host/tests/test_resolve_unit.cpp:22

ALL TESTS FAILING ✓ (for correct reasons)

═══════════════════════════════════════════
Next: /green to implement production-quality code
═══════════════════════════════════════════
```

## Rules

- Never skip the user interview — requirements come from the user, not assumptions
- Never skip code analysis — State A must reflect actual current implementation
- Always present PRD for user approval before creating changeset
- Always present acceptance tests for user approval before writing lower-level tests
- Take extra time on testing strategy — don't rush
- Tests must be fully implemented, not placeholders or skeletons
- No conditional logic in tests
- No try/catch blocks or fallbacks
- Never put "red phase" or "green phase" in code comments or test descriptions
- Tests that pass initially must be refined to fail for the correct reason
- Quality first — never compromise code quality

## Flow

```
/plan-tdd-red-handoff → /green → /pr-wrap
```

**This skill replaces**: `/plan-tdd-handoff` + `/red` as a single flow. Use this when you want planning and failing tests in one session.

## Related

**Commands**: `/plan-red`, `/red`, `/green`
**Skills**: `plan-tdd-handoff` (planning only, no tests)
**References**: `.agents/skills/planning/references/prd-doc.md`, `.agents/skills/planning/references/changeset-doc.md`, `.agents/skills/planning/references/planning-phase.md`
