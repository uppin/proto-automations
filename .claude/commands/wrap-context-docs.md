---
description: Update and wrap documentation - transfer knowledge from changesets/PRDs into permanent docs
---
## Wrap Documentation

Updates and wraps documentation by transferring knowledge from changesets and PRDs into the actual documentation, tracking progress and maintaining up-to-date project documentation.

## Core Principle: Transfer Knowledge, Not Just References

**CRITICAL**: "Wrapping" means:
1. **Extract final state** from changeset/PRD
2. **Update actual documentation** with new content (README, dev docs)
3. **Add changelog entry** as audit trail

**NOT**:
- Only adding a changelog/changesets entry
- Leaving feature/dev docs unchanged
- Creating links to archived PRDs/changesets

The changeset/PRD knowledge must be **transferred into** the documentation before the source is deleted.

## When Invoked

1. **Find relevant documentation**:
   - Changesets: `docs/dev/1-WIP/`
   - PRDs: `docs/ft/*/1-WIP/`

2. **Update or wrap** based on status.

## Update Documentation

### Scope Checkbox Updates

Track progress by updating checkboxes:

| Status | Meaning |
|--------|---------|
| `[ ]` | Not started |
| `[~]` | In progress |
| `[x]` | Complete |

### What to Update

- **Documentation**: `[x]` after planning complete
- **Implementation**: `[~]` during → `[x]` when complete
- **Testing**: `[x]` after acceptance tests pass
- **Integration**: `[x]` after verification
- **Technical Debt**: `[x]` after production readiness
- **Code Quality**: `[x]` after linting/review

### Milestone Tracking

Update milestone checkboxes as work completes:
```markdown
## Milestones
- [x] Phase 1: Setup
- [x] Phase 2: Implementation
- [ ] Phase 3: Testing  ← Update when tests pass
```

## Wrap Documentation

### Prerequisites for Wrapping

**ALL must be true:**
- All Scope checkboxes marked `[x]`
- All acceptance criteria met
- Status changed to Complete

### Wrapping Process

1. **For Changesets**:
   - **Extract final state (State B)** from changeset (ignore deltas, process descriptions)
   - **Identify merge points** in dev documentation (README.md, architecture docs)
   - **Apply content transformations** to documentation
   - **Transform language**: "Changed to X" → "Uses X", "Now supports Y" → "Supports Y"
   - **Merge operations**: Replacement, addition, enhancement, or removal of sections
   - **Update change history**: Add entry to changelog
   - **Delete source**: Remove changeset from `docs/dev/1-WIP/` (not archived)

2. **For PRDs**:
   - **Extract final state (State B)** from PRD (ignore change rationale, deltas)
   - **Identify merge points** in feature documentation
   - **Apply content transformations** to feature documents
   - **Transform language**: Remove "changed", "updated", "new" language → state final state cleanly
   - **Merge operations**: Replacement, addition, enhancement, or removal of sections
   - **Update change history**: Add entry to changelog
   - **Delete source**: Remove PRD from `docs/ft/1-WIP/` (not archived)

**State B, Not Delta**: Documentation must read as cohesive, unified documents without traces of change process. No "previously", "now", "changed from", or temporal language.

### Decision Logic

```
IF all checkboxes [x] AND all criteria met:
    → Extract final state (State B) from changeset/PRD
    → Apply content transformations to target docs
    → Update changelog/changesets history files
    → Delete source document (not archived)
    → Report success
ELSE IF incomplete:
    → Report what's missing
    → Display WRAPPING BLOCKED disclaimer (see below)
    → Skip wrapping
    → Keep for future work
ELSE:
    → No documents found
```

---

## When Wrapping is Blocked

**IF prerequisites are not met, display a prominent disclaimer:**

1. Collect gap information: document name, current status, incomplete items
2. Display a box-drawn disclaimer showing:
   - Document name and current status
   - All incomplete items with their status
   - Impact of not wrapping
   - Three action options:
     - **Option 1: Complete All Work** (recommended) — finish incomplete items, update status, wrap again
     - **Option 2: Accept Current State** — mark items as deferred with justification, wrap partial
     - **Option 3: Keep Working** — continue development, call again when ready
3. Ask user to choose an option

The disclaimer must be the FIRST thing in the response, impossible to miss, and actionable.

---

### What "Apply to Target Docs" Means

**NOT just adding changelog entries!** You must:

1. **Read and understand** the changeset/PRD completely
2. **Extract final state** (State B) - what the docs SHOULD say after wrapping
3. **Find merge points** - which sections in target docs need updates
4. **Transform content** - convert changeset/PRD language to final-state language
5. **Merge intelligently** - replace, add, enhance, or remove sections
6. **Update the actual feature/dev docs** with the new content
7. **THEN** add changelog entry as audit trail

## Output Format

### Update Report
```markdown
## Documentation Update Report

### Changesets Updated
| Document | Progress | Status |
|----------|----------|--------|
| 2026-01-22-feature.md | 4/6 complete | In Progress |

### Updates Made
- [x] Implementation: Marked complete
- [x] Milestone 2: Marked complete
- [ ] Testing: Still pending

### Next Steps
- Complete acceptance tests
- Run production readiness check
```

### Wrap Report
```markdown
## Documentation Wrap Report

### Wrapped Documents
| Source | Target | Status |
|--------|--------|--------|
| 1-WIP/feature.md | README.md | Applied |

### Deleted
- `docs/dev/1-WIP/2026-01-22-feature.md`

### Skipped (Incomplete)
| Document | Missing |
|----------|---------|
| 1-WIP/other.md | Testing, Code Quality |

Reason: Complete remaining work before wrapping.
```

## Common Mistakes to Avoid

- **WRONG**: Only adding changelog entry without updating docs
- **WRONG**: Creating links to deleted PRD/changeset files
- **WRONG**: Keeping delta language ("changed from X to Y") in final docs
- **WRONG**: Leaving feature/dev docs unchanged

- **CORRECT**: Extract content from PRD/changeset → Update feature/dev docs → Add changelog entry → Delete source
