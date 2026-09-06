---
name: yinyeng-ui-concept-exploration
description: Generate, organise, and select premium YinYeng audio-plugin UI concepts before implementing the JUCE editor.
version: 1.0.0
---

# YinYeng UI Concept Exploration

Use this skill when the user asks for YinYeng UI directions, visual candidates, a premium East-Asian-inspired interface, or help selecting a design before implementation.

## Goal

Explore distinct visual directions without changing the plugin's audio behaviour or confusing concept art with shippable UI assets. Produce a useful decision set, not a pile of near-duplicates.

## Fixed functional grammar

Every concept should preserve the product's recognisable structure unless the user asks to redesign it:

- Yin macro on the left and Yang macro on the right.
- A small central taiji balance seal.
- Input and output meters at the outer edges.
- A compact lower utility strip for input, mix, output, quality, auto gain, and bypass.
- Sparse, legible English labels. Treat generated text as unreliable reference material, never as production copy.

## Workflow

1. State the visual hypothesis being explored: material, palette, and hierarchy.
2. Generate concepts in batches of four to six. Keep each batch materially or compositionally distinct.
3. Preserve one concept's functional grammar while varying one or two visual axes at a time:
   - material: lacquer, celadon, porcelain, paper, stone, metal, textile, glass
   - palette: ink/jade, ivory/charcoal, vermilion/black, indigo/moonlight, brass/obsidian
   - layout: compact hardware, architectural grid, gallery minimalism, split-field, ring meters
4. Save every requested candidate into `docs/ui-concepts/YYYY-MM-DD/` using ordered, descriptive names.
5. For phone review, make numbered 2x2 contact sheets and render them inline. Describe the reading order.
6. Package the requested set as a versioned zip in `docs/ui-concepts/`; do not overwrite an earlier archive.
7. After selection, extract only transferable decisions into the JUCE editor: palette tokens, panel treatment, dial hierarchy, spacing, and ornament limits. Do not attempt to use AI-rendered UI images as plugin textures.

## Selection rubric

Evaluate the strongest candidates against the rubric in `references/selection-rubric.md`. Recommend two to four candidates and state why each works or fails for the actual plugin.

## Guardrails

- The work is visual exploration, not proof of UI implementation, build success, DAW loading, or listening quality.
- Avoid stereotyped ornamental content, unreadable pseudo-script, dense frames, and imagery that fights parameter legibility.
- Preserve realtime safety: concept work must not introduce audio-thread code, allocation, locks, I/O, or logging.
- If a user asks for an actual UI change, convert the selected concept into code-native JUCE drawing primitives and verify with a build and a real render when available.
