# Planning Phase — Shared Reference

Canonical steps for interviewing the user, analyzing the codebase, and producing PRD + changeset documents. Referenced by planning skills and commands — follow these steps exactly.

## Step 1: Interview the User

**MANDATORY** — Ask the user these questions before proceeding. Do NOT skip or assume answers.

1. **What** — What is the feature or change? New feature or modification to existing?
2. **Why** — What problem does this solve? What is the motivation?
3. **Where** — Which areas of the codebase are affected? (e.g. `lib/proto_automations/core/`, `proto/`, `test_host/`)
4. **Constraints** — Any specific requirements, performance targets, memory limits, compatibility needs?
5. **UX** — API surface, expression integration, Arduino facade exposure?
6. **Scope** — What is explicitly out of scope?

Adapt follow-up questions based on answers. Keep interviewing until requirements are clear enough to write the PRD.

## Step 2: Analyze Existing Code

**MANDATORY** — Read the codebase before writing any documents.

For each affected area:
1. Read `CLAUDE.md` (repo root) for project conventions and judgment boundaries
2. Read relevant source files to understand current architecture, APIs, and behavior
3. Read `docs/` for existing documentation on the affected area
4. Check `docs/dev/1-WIP/` for conflicting active changesets
5. Check `docs/ft/{product-area}/` for existing feature docs

Document findings as **State A** (current state) — this becomes the baseline for the changeset.

## Step 3: Identify Product Area

Determine which product area the feature belongs to:
- `state-management` — StateTree, external state API, watches
- `expressions` — ExprEvaluator, expression nodes, conditions
- `triggers` — TriggerDispatcher, fire modes, actions
- `encoding` — Decoder, Encoder, wire format
- `observability` — Metrics, diagnostics, debugging
- `infrastructure` — Build system, proto schema, tooling
- Other — create new product area directory if needed

## Step 4: Create PRD Document

**Location**: `docs/ft/{product-area}/` (feature docs live alongside stable docs, not in a WIP subdirectory)

Follow the PRD template from `.agents/skills/planning/references/prd-doc.md`.

Include:
- Summary of what the feature provides
- API surface (core + Arduino facade)
- Behavior and semantics
- Edge cases and constraints

**Present PRD to user and wait for approval before proceeding.**

## Step 5: Create Changeset Document

**Location**: `docs/dev/1-WIP/{feature-name}.md`

Follow the changeset template from `.agents/skills/planning/references/changeset-doc.md`.

Include all required sections:
- Header metadata (PRD link, branch)
- Checklist tracking implementation progress
- Files to create / modify
- Design decisions
- Acceptance tests (descriptive names, file paths, what each validates)
- Unit tests (comprehensive coverage)

**CRITICAL**: Take extra time on the testing strategy. This directly feeds the red phase — every acceptance test defined here becomes a real test file. Define:
- Descriptive test names that read as behavior specifications
- Exact file paths where each test will live
- What each test validates and why it matters

## Rules

- Never skip the user interview — requirements come from the user, not assumptions
- Never skip code analysis — State A must reflect actual current implementation
- Always read existing docs/code before writing State A
- Always present PRD for user approval before creating changeset
- Take extra time on testing strategy — don't rush
- List ALL affected areas, even for minor changes
- Make milestones specific and measurable
- Define acceptance tests with descriptive names and file paths
- Don't include process instructions in changeset content
- Quality first — never compromise document quality
- Respect proto-automations hard rules from CLAUDE.md (no heap after setup in Arduino code, no wire-format changes without consent, etc.)
