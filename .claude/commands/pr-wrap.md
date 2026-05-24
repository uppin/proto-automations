---
description: Comprehensive PR preparation - validate, refactor, wrap docs, create PR
---
## PR Wrap - Prepare Changes for Pull Request

Orchestrate comprehensive PR preparation through validation and refactoring cycles.

**Goal**: Ensure code is clean, maintainable, tested, and production ready.

## Steps (Execute in Order)

### 1. Validate Changes
Run `/validate-changes` — analyze code changes, sync changeset, identify risks.
Fix any critical issues found before proceeding.

### 2. Validate Tests

Identify test files in changes:
```bash
git diff master...HEAD --name-only | grep test
```

For each test file, check for:
- **Always-passing tests**: No assertions, swallowed errors
- **Skipped/focused tests**: Markers that shouldn't be committed
- **Description-body misalignment**: Test name doesn't match what it tests
- **Hardcoded values**: Values that should be constants or dynamic
- **Missing edge cases**: Only happy path tested, no error handling

Fix any issues found.

### 3. Production Readiness

Check for development artifacts in production code:
- **Mock/fake code in production**: `mock`, `fake`, `stub` outside test files
- **TODO/FIXME markers**: Determine if they should be resolved or tracked
- **Unused code**: Dead imports, unreachable code, commented-out blocks
- **Test-only branches**: `#ifdef UNIT_TEST` or env detection in production code
- **Debug statements**: printf/Serial.print debugging left in

Fix issues or document them with a clear rationale for deferral.

### 4. Run Full Test Suite

```bash
cd test_host && cmake -B build -S . && cmake --build build && ctest --test-dir build --output-on-failure
```

**Do not proceed with failing tests.**

### 5. Update & Wrap Documentation

Run `/wrap-context-docs` — update changeset, move docs from WIP to stable if complete.

### 6. Create Commit

Stage all changes and create a well-structured commit (or multiple commits if logically separable).

### 7. Summary & PR

Present comprehensive summary:
- What changed (scope)
- Test results
- Issues found and resolved
- Recommendation: ready to merge or needs more work

**When ready**: Create PR with `gh pr create`.

## Progress Tracking

```
[ ] 1. Validate changes
[ ] 2. Validate tests
[ ] 3. Production readiness
[ ] 4. Full test suite
[ ] 5. Documentation wrap
[ ] 6. Commit
[ ] 7. Summary & PR
```

## Rules
- Follow all steps in order
- Don't skip validation steps
- Don't wrap incomplete changesets
- Don't proceed with failing tests
- Don't create PR without user confirmation

## Related

**Flow**: `/plan-red` → `/green` → **`/pr-wrap`**
**Sub-commands**: `/validate-changes`, `/wrap-context-docs`
