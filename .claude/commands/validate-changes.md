---
description: Analyze code changes for risks in tests, production code, security, and quality. Syncs changeset documents with actual code state.
---
## Validate Changes

Analyzes code changes to identify risks and issues in test infrastructure, production code, security, and code quality. Syncs changeset documents with actual implementation state.

## Context Documents

**Expect in context**:
- Changeset document (`docs/dev/1-WIP/YYYY-MM-DD-*.md`) - tracks implementation progress
- PRD document (`docs/ft/*/1-WIP/YYYY-MM-DD-*.md`) - tracks requirement changes

**Use these documents to**:
- Understand scope of expected changes
- Validate changes align with planned work
- Update "Validation Results" section in changeset
- Compare actual implementation to expected changes
- **If no context documents exist**: Validate existing documentation standards

## When Invoked

1. **Check for changeset document**:
   ```bash
   find docs/dev/1-WIP -name "*.md" -exec grep -l "In Progress" {} \;
   ```

2. **If changeset exists**:
   - Read the changeset document
   - Extract "Implementation Progress" or "Technical Changes" section
   - Note current item statuses (may be outdated)

3. **If NO changeset exists**:

   **Option A: Changes are code-focused**
   - Analyze git diff to understand changes
   - Create new changeset following changeset-doc structure
   - Name: `docs/dev/1-WIP/YYYY-MM-DD-{descriptive-name}.md`

   **Option B: Changes are documentation-only**
   - Skip changeset creation (changesets are for code-driven changes)
   - Proceed to documentation validation

4. **Analyze actual code changes**:
   ```bash
   git diff master...HEAD --name-only
   git diff master...HEAD --stat
   git diff master...HEAD
   ```

5. **Sync changeset with code reality**:
   - For each changeset item, analyze if code implements it
   - **Update item statuses** in changeset based on actual code
   - **Add new items** for code changes not in original changeset
   - **Write updates** back to changeset document

   **CRITICAL**: Changeset must reflect actual code state after validation

### Build Validation

```bash
cd test_host && cmake -B build -S . && cmake --build build && ctest --test-dir build --output-on-failure
```

Report:
- Build Success / Warnings / Failure
- Warnings specifically in changed files
- Test results

**If build fails**: Mark as Critical, block PR until resolved.

### Per-File Analysis

For each changed file, analyze for:

**Test Infrastructure Risks**
- Mock implementations in production code
- Test-only code paths in production
- Incorrect test file patterns

**Production Code Risks**
- Hardcoded values that should be configurable
- Missing error handling
- Unsafe type assertions
- Missing null checks

**Security & Validation**
- Exposed secrets or API keys
- Unvalidated user inputs
- Buffer overflows or out-of-bounds access

**Code Quality**
- Long functions (>40 lines)
- Deep nesting (>3 levels)
- Magic values without constants
- Duplicated code

## Output Format

```markdown
## Change Validation Report

### Context Documents
- Changeset: `docs/dev/1-WIP/YYYY-MM-DD-name.md` (existing | created)
- PRD: `docs/ft/.../1-WIP/YYYY-MM-DD-name.md` (if applicable)

### Changeset Sync Results

| Changeset Item | Old Status | Actual Code Status | Updated To |
|----------------|------------|-------------------|-----------|
| Feature X | Not Started | Implemented (a.cpp, b.cpp) | Complete |
| Test Y | Complete | Partial (3/5 tests exist) | In Progress |
| - | - | Found: Optimization Z (c.cpp) | Added |

### Files Analyzed
- file1.cpp (X lines changed) - [Maps to changeset item #1]
- file2.cpp (Y lines changed) - [Not in changeset scope]

### Risk Summary
| Category | Issues Found | Severity |
|----------|--------------|----------|
| Build Validation | X | Low/Medium/High |
| Test Infrastructure | X | Low/Medium/High |
| Production Code | X | Low/Medium/High |
| Security | X | Low/Medium/High |
| Code Quality | X | Low/Medium/High |

### Issues Detail

#### Critical (must fix)
1. **[file:line]** Description — why it's a problem — suggested fix

#### Warnings (should fix)
1. **[file:line]** Description

#### Info (consider)
1. **[file:line]** Description

### Test Impact
- Tests affected: X
- New tests needed: Y
```

## Update Changeset

**Always update changeset** (whether existing or newly created):

### 1. Update "Implementation Progress" section:

Sync ALL items with actual code state:
```markdown
## Implementation Progress

**Last Synced with Code**: YYYY-MM-DD (via /validate-changes)

**Core Features**:
- [x] Feature X — Complete (implemented in a.cpp, b.cpp)
- [~] Feature Y — In Progress (60% done, tests incomplete)
- [ ] Feature Z — Not Started (no code changes detected)

**Additional Changes** (discovered):
- [x] Optimization — Added (found: c.cpp modified)
```

### 2. Add/Update "Validation Results" section:

```markdown
### Change Validation (/validate-changes)

**Last Run**: YYYY-MM-DD
**Risk Level**: Low | Medium | High

**Changeset Sync**:
- Items updated: X
- New items added: Y
- Statuses corrected: Z

**Analysis Summary**:
- Build: success/failure
- Files analyzed: X (Y production, Z test)
- Critical issues: A
- Warnings: B
```

### 3. Add to "Refactoring Needed" section (if issues found):

```markdown
### From /validate-changes
- [ ] Issue: [Test infrastructure risk]
- [ ] Issue: [Production code risk]
- [ ] Issue: [Security concern]
```

**Key Principle**: After validation, changeset = source of truth for implementation state.
