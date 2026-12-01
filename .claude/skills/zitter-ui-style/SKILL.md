---
name: zitter-ui-style
description: Zitter's UI style rules - minimal text, icons over words, one primary action per step, no admin-panel forms, consistency with docs/design-system in light and dark themes. Use before designing, building or polishing anything the user sees in Zitter (sidebar, panels, settings, dialogs, onboarding, colors, type, spacing, copy), when reviewing a UI change or a design, and when the user says "zaprojektuj", "popraw wygląd", "dodaj ekran", "zrób panel" or asks how a view should look.
---

# Zitter UI style

Keep the UI elegant, modern and consistent with `docs/design-system`.

- Keep text to a minimum: short labels, no long sentences. Explain only when the
  user truly can't proceed without it.
- The UI should need no explaining. When something needs a paragraph, rework the
  layout instead.
- Use symbols and icons instead of words where they read clearly.
- Never build "admin panel" UI: no walls of form fields, rows of equal outlined
  buttons or settings tables. Prefer compact layouts and one primary action per
  step, and hide the rest.
- Review changes in light and dark themes across the affected renderers
  (compositor and Metal).

Finish every UI change with the `verify-ui` skill.
