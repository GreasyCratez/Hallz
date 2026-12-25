# Hallz: how it is made

Brief: `briefs/reverb-duo-2026-12-25-brief.md`; plan: `briefs/Hallz-brief.md`. Everything here was measured with `tests/dsp_test.cpp`,
`tests/ir_render.cpp` and `tools/ir_compare.py`; nothing was measured on a real unit.

## Where the facts come from

The original's published owner's manual (what each control does, ranges, the printed factory settings, the words about Shape and Spread, Spin
and Wander) and descriptions in the press. No firmware, no code, no impulse responses, no pictures copied. The network is our own.

## The network (`src/hz_engine.h`)

Low stop, Convert, four all-passes a side, one long line a side, twenty taps a side (the contour), a tank of sixteen lines with an all-pass in
each, a 16 x 16 Hadamard and three-band losses, two chains of all-passes at the end. Five sets of numbers (`kVoice`) make the five algorithms.

**One contour for everything (`src/hz_contour.h`).** Shape and Spread do not pick taps, they draw a wanted loudness curve E(t). A room fed with p(t)
sounds with p(t) convolved with exp(-kt), so the feed is E' + kE, never negative: each tap gets the part of that feed that falls into its span. The
same taps feed the early sound and the tank, their powers always add up to 1 (Shape and Size change the level by less than 3 dB), and the picture
on the glass is the same sum.

**Moving taps that stay in tune.** Two lines are turned into each other by an angle, one is delayed by up to Wander, and they are turned back
by another. The angles walk at random at the rate of Spin. A turn is energy-preserving, so the sound cross-fades to new places in the loop
with no loss at all: Reverb Time stays true at any Spin, Hold loses 0.3 dB in a minute, and no delay slides, so there is no Doppler. A held sine
stays within 2 cents on average. The contour's taps cross-fade inside Wander too. All delays are whole samples: no interpolation, no lost treble.

**Losses.** Each line has a low, a middle and a high gain on two one-poles. Averaging decibels is wrong when a line loses 20 dB a pass, so the
middle gain is solved exactly (a quadratic per line) for the loss at one reference frequency (700 to 1200 Hz).

**Level.** The feed follows the square root of the decay rate: the whole answer has the energy of the click, whatever the Reverb Time.

**No leaning.** Both sides read the same taps; only all-passes tell them apart. A mono sound therefore has the same level left and right
at every frequency in the early sound and in the tail (they still add up differently, up to 3 dB on one single note).

**Short times.** Below about half a second the lines shrink and every all-pass gets a gain that dies within the Reverb Time; otherwise the
all-passes alone would ring for 0.4 s.

**Same bits at every block size.** Everything moves on a grid of 16 samples and glides in between. Under the bend Clock the reverb has its own
grid, on its own slower clock.

## Decisions

- Controls of the original that are here: all of its reverb page, with the four preechoes, Shelf, Decay Opt, Link, Tail Level. Ours: Hold, Low Cut,
  Duck, Width, Sync, Convert, Output and BENT.
- Sixteen sliders on HALL, not four soft ones: the MPC has sixteen Q-Links, the remote's idea is "everything under the fingers".
- Rolloff and HF Cutoff are one slider (the original gives them the same job under two names in two algorithms).
- "Wet never pushes the sum past full scale": above 0.85 what the reverb adds bends towards 1. The dry sound is never touched.

## The face

A black rack unit with one bright blue stripe, the remote below it. `tools/panel_geom.py` holds every place, `panel_paint.py` prints,
`face3d.py` bakes in Blender (rounded plates, slots, keys, a slider cap on a shadow catcher), `make_skin.py` adds what moves. The slider is
one film strip of 121 places shared by all 24 sliders. Names of sleeping controls are film strips on Algorithm.

## Not matched, or guessed

- Fixed numbers inside the original (line lengths, diffuser structure, the exact law of Spin and Wander) are not published: ours are chosen by ear-like
  measures (density, colour, onset), not copied.
- Spin's rate is a guess that keeps the manual's rule (8 steps = twice as fast): at 48 a tap moves about four times a second.
- The second plateau's level and place against Shape is read from the manual's words only.
- The original's converters and its two-machine routing are not modelled; Convert is a flavour.
