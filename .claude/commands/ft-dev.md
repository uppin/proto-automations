---
description: Execute feature development from A to Z using TDD red-green-refactor cycle
---
## Feature Development

Executes complete feature development using failing acceptance tests as guides and TDD red-green-refactor cycle.

## Prerequisites

Development plan should exist from `/plan-red`:
- Changeset document: `docs/dev/1-WIP/YYYY-MM-DD-changeset.md`
- PRD document: `docs/ft/*/1-WIP/PRD-YYYY-MM-DD-*.md`

## Workflow

### 1. Review Development Context

Read the changeset document:
- Affected components
- Implementation milestones
- Testing plan
- Acceptance tests list

### 2. Verify Branch Alignment

Ensure working on correct branch (not master/main).

### 3. Create Failing Acceptance Tests

For each acceptance test in changeset:
1. Write test that captures desired behavior
2. **CRITICAL**: The test should be fully implemented, not a placeholder
3. Test should fail due to missing functionality (GOOD!)
4. Verify test fails for the right reason
5. If tests are passing, they are not verifying anything new — remove them
6. Add test files to `test_host/tests/` and register in `test_host/CMakeLists.txt`

**After creating tests, present to user**:
- List of all test titles created
- File paths with line numbers
- Brief summary of what each test validates
- Confirmation all tests are FAILING

### 4. Implement Using TDD Red-Green Cycle

For each milestone:
1. **Red**: Write failing test
2. **Green**: Make test pass with minimal code (`/green`)
3. **Refactor**: Improve code quality
4. Check off milestone in changeset when complete

### 5. Update Changeset Progress

As work progresses:
- Check off completed milestones
- Check off passing acceptance tests
- Document technical decisions
- Track technical debt discovered
- Update status when complete

### 6. Run All Tests

```bash
cd test_host && cmake --build build && ctest --test-dir build --output-on-failure
```

Ensure all tests pass before considering feature complete.

## Implementation Strategy

**Follow TDD cycle:**
```
1. Write failing test (Red)
2. Make test pass (Green)
3. Improve code (Refactor)
4. Repeat for next test
```

**Track progress in changeset:**
- Milestone completion
- Acceptance test status
- Technical debt items
- Design decisions

**Maintain test quality:**
- No conditional logic in tests
- No try/catch workarounds
- No fallback assertions
- 100% deterministic behavior

## When Complete

Feature is complete when:
- All milestones checked off
- All acceptance tests passing
- All regular tests passing
- No skipped tests
- Changeset status = Complete

## Output

Update changeset status and print:

```markdown
Feature development complete!

Changeset: docs/dev/1-WIP/YYYY-MM-DD-changeset.md
Status: Complete

Next steps:
1. Run `/validate-changes` to assess code quality
2. Run `/wrap-context-docs` to update documentation
3. Create pull request
```

## Best Practices

**Do:**
- Follow TDD red-green-refactor cycle
- Update changeset as work progresses
- Write deterministic tests
- Check off milestones when complete
- Document decisions in changeset

**Don't:**
- Don't skip tests to make progress faster
- Don't add fallbacks to make tests pass
- Don't leave milestones unchecked
- Don't forget to update changeset
- Don't consider complete with failing tests

## Related

**Commands**: `/plan-red` (planning), `/green` (implementation), `/validate-changes`, `/wrap-context-docs`
