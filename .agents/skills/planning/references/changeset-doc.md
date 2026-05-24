---
description: Changeset document structure for tracking development changes
alwaysApply: false
---

# Changeset Documentation

## Purpose

Changeset documents track implementation progress for a feature branch. They are **living documents** during development and get wrapped into stable docs when complete.

**Key Concept**:
- **Feature docs** (`docs/ft/`) = Stable reference (what the feature does)
- **Changeset** (`docs/dev/1-WIP/`) = Development tracker (what's done, what's left)

## Document Structure

### Required Sections

#### 1. Header

```markdown
# Changeset: {Feature Name}

**PRD**: `docs/ft/{product-area}/{feature}.md`
**Branch**: `{branch-name}`
```

#### 2. Checklist

Track implementation progress with checkboxes:

```markdown
## Checklist

- [x] Create/update PRD documentation
- [x] Create changeset
- [ ] Write acceptance tests
- [ ] Write unit tests
- [ ] Implement feature
- [ ] Wire ProtoAutomations facade
- [ ] Update CMakeLists.txt
```

#### 3. Files to Create / Modify

```markdown
## Files to create

| File | Purpose |
|------|---------|
| `lib/.../new_file.hpp` | Description |

## Files to modify

| File | Change |
|------|--------|
| `lib/.../engine.hpp` | Add new API |
| `lib/.../engine.cpp` | Implementation |
| `test_host/CMakeLists.txt` | Register new test file |
```

#### 4. Design Decisions

```markdown
## Design decisions

### Decision Title
Description of the decision and rationale.
```

#### 5. Acceptance Tests

```markdown
## Acceptance tests

1. Test name — what it validates
2. Test name — what it validates
```

#### 6. Unit Tests

```markdown
## Unit tests

1. Test name
2. Test name
```

## Changeset Lifecycle

### 1. Created (planning phase)
- Written during `/plan-red` Step 5
- All checklist items unchecked except PRD + changeset

### 2. In Progress
- Check items as work completes
- `/validate-changes` syncs checklist with actual code state

### 3. Complete
- All checklist items checked
- All tests passing

### 4. Wrapped
- `/wrap-context-docs` transfers knowledge to stable docs
- Changeset deleted from `docs/dev/1-WIP/`

## Best Practices

### Do's
- Keep the checklist up to date as work progresses
- Document design decisions as they're made
- List ALL files that will be created or modified
- Define acceptance tests with descriptive names

### Don'ts
- Don't include process instructions in changeset content
- Don't skip the files-to-modify section
- Don't create changeset without reading current code state
- Don't guess at scope — read code first
