---
name: plan-tdd-handoff
description: Plan feature development by interviewing the user, analyzing code, and producing PRD + changeset documents. Use when planning a feature handoff, creating development documentation from scratch, or when the user wants to define requirements and technical approach before implementation. Produces docs ready for /green or /red phase.
disable-model-invocation: true
---

# Plan TDD Handoff

Analyze the codebase, interview the user, and produce two artifacts:
1. **PRD document** — product requirements in `docs/ft/{product-area}/1-WIP/PRD-YYYY-MM-DD-feature-name.md`
2. **Changeset document** — technical delta in `docs/dev/1-WIP/YYYY-MM-DD-feature-name.md`

## Reference Templates

Follow these templates strictly:
- PRD structure: `.agents/skills/planning/references/prd-doc.md`
- Changeset structure: `.agents/skills/planning/references/changeset-doc.md`

## Execution Flow

### Planning Phase

Follow the planning phase from `.agents/skills/planning/references/planning-phase.md` — Steps 1 through 5 (interview → code analysis → product area → PRD → changeset).

Check off the first two TODO items in the changeset (`Create/update PRD documentation` and `Create changeset`). All remaining items stay unchecked — they are completed by subsequent skills.

### Present Next Steps

After the planning phase completes, append to the summary:

```
Next steps:
1. Review documents
2. Use /red to write failing tests from the changeset's acceptance tests
3. Use /green to implement production-quality code
4. Use /pr-wrap to validate, wrap docs, and prepare PR
```

## Flow

```
/plan-tdd-handoff → /red → /green → /pr-wrap
```

**This skill produces**: PRD + changeset documents, stopping before test writing.

## Related

**Commands**: `/plan-red`, `/red`, `/green`
**References**: `.agents/skills/planning/references/prd-doc.md`, `.agents/skills/planning/references/changeset-doc.md`, `.agents/skills/planning/references/planning-phase.md`
