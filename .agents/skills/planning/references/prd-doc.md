---
description: PRD (Product Requirements Document) structure for tracking feature requirements
alwaysApply: false
---
# PRD (Product Requirements Document) Standards

## Purpose

PRD documents define the requirements and behavior of features. They serve as the stable reference for what a feature does, its API surface, and its semantics.

## When to Create a PRD Document

Create a PRD document when:
- Adding a new feature or capability
- Requirements change for an existing feature
- New capabilities are added to an existing feature
- Multiple areas are affected by related changes

## PRD Document Location

**Directory**: `docs/ft/{product-area}/`

**Naming Convention**: `{feature-name}.md`

**Examples**:
- `docs/ft/state-management/external-state-api.md`
- `docs/ft/observability/engine-metrics.md`

## PRD Document Template

```
# [Feature Name] — One-Line Description

Description of what the feature provides and how external code uses it.

## API Surface

### Engine (core)

\`\`\`cpp
// Core C++ API
\`\`\`

### ProtoAutomations (Arduino facade)

\`\`\`cpp
// Arduino-facing API
\`\`\`

## Behavior

- Bullet points describing semantics, edge cases, ordering guarantees
- Thread safety model
- Interaction with other features (state tree, triggers, watches)

## [Feature-Specific Sections]

Add sections as needed for the feature (e.g., path constants, sync mechanism, metrics tracked).
```

## PRD Lifecycle

### 1. Created (planning phase)
- Written during `/plan-red` Step 4
- Presented to user for approval before changeset

### 2. Updated (during development)
- Refined as implementation reveals new details
- API surface may evolve based on test-driven design

### 3. Wrapped (after PR merges)
- `/wrap-context-docs` merges changeset knowledge into the PRD
- PRD becomes the stable reference
- Changeset is deleted

## Best Practices

### Do's
- Write in present tense ("supports", "fires", "returns") not future tense
- Include concrete API signatures with types
- Document edge cases and interaction with other features
- Keep it concise — behavior bullets, not paragraphs

### Don'ts
- Don't include implementation details (that's code, not requirements)
- Don't include process language ("we decided", "changed from")
- Don't duplicate CLAUDE.md content
- Don't include changeset/milestone tracking (that goes in the changeset doc)
