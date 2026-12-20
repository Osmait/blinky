# 0005: gpuzi can show coloured code today

- Status: accepted on December 19, 2026
- Plan: E8, sections 7 and 9
- Code: `e8/` in the branch `phase-0`, against gpuzi `c981a76`

## Context

gpuzi has one style for each text, so a line of code with ten colours needs ten texts. E8 asked whether that fits in the
1 ms that gpuzi gives to a frame, from outside of its repository and without changing it.

## What was done

A package that depends on gpuzi shows 60 rows of invented code with 10 colours each, and scrolls it. The time goes from
the event to the list of what the graphics card would draw. It also checks that every letter is in the same place as
in one single text: 2,211 letters, 0.00 pixels apart.

## Results

Six runs, with the computer 5% to 13% busy:

| 10 colours in each row | Limit, p99 | p50 | p99 |
| --- | --- | --- | --- |
| Three rows of the wheel | 1 ms | 0.14 to 0.15 ms | 0.47 to 0.71 ms |
| A page never seen before | | 1.32 to 1.43 ms | **1.79 to 2.39 ms** |

Changing one word was only written down with five colours: 0.21 to 0.29 ms p99. With one colour in each row, three rows
of the wheel take 0.10 ms p50.

## Decision

It passes: phase 6 can start with one text for each colour, and nothing in gpuzi blocks us.

A page never seen before is over 1 ms. The criterion was about scrolling, so it does not fail, but Page Down in a new
file is something that people do. It is the best reason to ask gpuzi for several styles in one text.

## What to ask of gpuzi

None of this blocks phases 1 to 5.

| What is missing | What happens without it |
| --- | --- |
| Several styles in one text | Ten texts in each row, and the page never seen over 1 ms |
| How wide a letter is | The experiment has the number of its font written by hand |
| `Pointed`, `TextAlignment` and `HitArea` outside of the package | Functions receive them, but their types cannot be named |
| Spaces at the end of a text count in the layout | Every piece has to be placed by hand |
| Drawing from an outside element | Only boxes, borders, shadows, texts and their marks. A wavy underline is made of pieces |
| Bold and italic as a style | They are other families of fonts |

Its limits are 16,384 nodes and 8,192 texts in a window. 60 rows with 10 colours are 600 texts, so they are enough.

## What it does not say

Nothing was measured with ligatures, with letters of different widths, or on the screen: only until the list of what to
draw is ready.
