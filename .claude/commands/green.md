---
description: TDD Green Phase - Implement production-quality code to make failing tests pass. Quality over forcing test passage.
---
## Green Phase - Implement Production Code

Implement production-quality code to make failing tests pass. The goal is correct, maintainable implementation — not making tests pass at any cost.

**CRITICAL**: Code quality > Test passage. Never compromise code to force tests to pass.

## Prerequisites

1. **Failing tests must exist** — use `/plan-red` first to write comprehensive failing tests
2. **Tests failing for right reasons** — missing implementation, not test bugs
3. **Don't start** if failing test suite not ready

## Workflow

### 1. Review Failing Tests

Understand what needs to be implemented:
- Which tests are failing?
- What functionality do they require?
- What API do tests expect?

Run tests to see current state:
```bash
cd test_host && cmake --build build && ctest --test-dir build --output-on-failure
```

### 2. Implement

- Analyze failing tests to understand requirements
- Implement production-quality code
- Focus on correct, quality implementation
- Verify each step with test runs
- Use minimal but proper implementation approach
- Keep tests unchanged (unless absolutely necessary)

**IMPORTANT**: If implementation is correct but tests still fail:
- That's acceptable — document why tests fail
- DO NOT compromise code quality to force passage
- May indicate test issues or incomplete understanding
- Better to have quality code with failing tests than bad code with passing tests

## Goals

1. Review and understand failing tests
2. Minimal production-quality implementation
3. Focus on functionality over form
4. Real code (not fake/hardcoded)
5. Quality implementation (tests passing is goal, not requirement)

## What NOT to Do

- Don't refactor existing code (unless necessary)
- Don't add extra features not covered by tests
- Don't focus on optimization or performance
- Don't make significant test structure changes
- **Don't add workarounds to make tests pass**
- **Don't use environment detection to force passage**
- **Don't ignore errors indicating real problems**
- **Don't hardcode values just to pass tests**

**CRITICAL**: If tests fail, fix implementation, not the test.

## Implementation Quality Principles

**Never compromise these for test passage:**

### Acceptable — Quality Production Code

```cpp
// Real production implementation
bool ExprEvaluator::evaluate(uint32_t root_idx) {
    if (root_idx >= spec_.expr_nodes_count) {
        return false;
    }
    Value result = eval_node(root_idx);
    return result.as_bool();
}
```

If tests fail with this quality code: document why and investigate.

### NOT Acceptable — Compromised Code

```cpp
// Hardcoded for tests
if (node_idx == 42) return Value(true);

// Test-specific branch
#ifdef UNIT_TEST
    return mock_data;
#endif

// Workaround to force passage
try { return realImpl(); } catch(...) { return fakeResult; }
```

**These are NEVER acceptable** — even if tests fail without them.

## Clean Code

**CRITICAL**: Never put "red phase" or "green phase" in:
- Code comments
- Test descriptions
- Production code

Remove any such comments if you see them.

## Update Documentation

**If changeset/dev doc exists**: Update with implementation status:
- Check off completed milestones
- Update scope item statuses
- Document technical decisions made during implementation

## Output

When complete, report:

```markdown
## Green Phase Complete

### Implementation Created
- `path/to/file.cpp` — Description
- `path/to/file.hpp` — Description

### Test Results
- X tests passing, Y tests failing
- [If failures exist: reason and next steps]

### Code Quality
- Real production code (not fake/hardcoded)
- No test-specific branches
- No workarounds
- Quality NOT compromised for tests

### FIXME/TODO Markers Added
- [ ] TODO: Description (file:line)

**Next**: Use `/validate-changes` to assess, then `/wrap-context-docs` when complete.
```

## Success Criteria

- Reviewed and understood failing tests
- Quality implementation complete (production-quality, not fake)
- Minimal implementation (no over-engineering)
- Tests remain largely unchanged
- No workarounds added
- Code quality NOT compromised
- Tests passing is goal, not hard requirement

## Related

**Commands**: `/plan-red` (previous phase), `/validate-changes`, `/wrap-context-docs`
