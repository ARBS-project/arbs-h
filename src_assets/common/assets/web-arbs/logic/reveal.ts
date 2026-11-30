// ARBS-H 0.3.2 (H032 §1): "보기 / 가리기" toggle state, docs/analysis/H032.md §1-2.
// One click shows the value, the next click hides it again. Every other event hides it: the wizard moving to another
// step (or the same step button pressed again), the value itself changing, and the page going to the background.
// Leaving the page needs no event: the component is unmounted and its state is gone.
// (0.3.1 used "shown while pressed" with pointer capture; the user chose a plain toggle instead, H032 §1.)
// Pure function so scripts/reveal.test.ts can check every input.

export type ToggleEvent = 'click' | 'reset' | 'hidden';

/** Next "shown" state: click flips it, reset (step change / new value) and hidden (page in the background) hide it. */
export function nextToggle(shown: boolean, ev: ToggleEvent): boolean {
  return ev === 'click' ? !shown : false;
}

/**
 * provide / inject key: a number the remote access page increases whenever the wizard moves (go()). Every toggle on the
 * page watches it and hides its value.
 */
export const REVEAL_RESET = 'arbs.reveal.reset';
