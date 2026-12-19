# TheWhy

Contributed by Ricky Sheaves \<<code@clevelandmusicco.com>\>

## Description

A four-transistor fuzz modeled on three Electro-Harmonix Big Muff Pi circuits, as traced by [Kit Rae](https://www.bigmuffpage.com). SWITCH 1 picks the circuit and SWITCH 2 is the common mids mod for the tone stack. The three knobs are laid out like the original's.

In order of release:

- **V1 "Triangle" (circa 1971):** the most common circuit in the Triangle enclosure. Kit Rae lists R13 as 10k or 15k; the model uses 10k.
- **V2 "Ram's Head" (1973, Kit Rae's #3):** Kit Rae rates it the closest-sounding to the Big Muff David Gilmour used live.
- **V2 "Violet" Ram's Head (1973, Kit Rae's #4):** the most common "Violet" circuit, also inside the Lyle, Marveltone and Guild Foxey Lady pedals EHX built for other brands.

### Controls

| CONTROL | DESCRIPTION | NOTES |
|-|-|-|
| KNOB 1 | Volume | Gets loud: see [Levels](#levels) |
| KNOB 2 | Tone | Bass-heavy fully counter-clockwise, treble-heavy fully clockwise. Mids at noon follow SWITCH 2 |
| KNOB 3 | Sustain | Fuzz amount. Brings hiss along with it near the top |
| KNOB 4 | Unused |  |
| KNOB 5 | Unused |  |
| KNOB 6 | Unused |  |
| SWITCH 1 | Circuit | **UP** - V1 "Triangle" (circa 1971)<br/>**MIDDLE** - V2 "Ram's Head" (1973)<br/>**DOWN** - V2 "Violet" Ram's Head (1973) |
| SWITCH 2 | Mids | **UP** - Boosted<br/>**MIDDLE** - Flat<br/>**DOWN** - Scooped, as stock |
| SWITCH 3 | Unused |  |
| FOOTSWITCH 1 | Unused |  |
| FOOTSWITCH 2 | Bypass | The bypassed signal is buffered |

Switching circuits or mids fades out over 5 ms, swaps and fades back in. All three are equally loud with the knobs at noon.

The originals use linear pots for Volume and Sustain, which crams most of the change into the bottom third of the knob. Here both are log taper (10% at noon), like most later clones and reissues. Tone stays linear.

## Background

### The circuits

All three have the same four stages on 9 V: an input gain stage, the Sustain pot, two clipping stages with diodes in their feedback loops, the tone stack that scoops the mids, and an output stage. The transistors are FS36999s (a house-numbered 2N5133) and the diodes are 1N914s. Where they differ:

| | Triangle | Ram's Head | Violet |
|-|-|-|-|
| Sustain at minimum | -42 dB | -45 dB | -45 dB |
| First clipper gain | 17x | 16x | 17x |
| Second clipper gain | 22x | 17x | 21x |
| Tone stack corners | 480 Hz / 1.2 kHz | 400 Hz / 1.2 kHz | 480 Hz / 1.2 kHz |
| Output stage gain | 3.9x | 3.4x | 3.9x |
| Total gain at 1 kHz | 59 dB | 55 dB | 60 dB |
| Total gain at 100 Hz | 62 dB | 59 dB | 62 dB |

Gains are from the ngspice simulations, with Sustain and Volume up and Tone at noon. The input stage is about 9x on all three. The Ram's Head is the mildest and darkest of the three, and its output stage nearly clips with a hot input and Tone fully dark. The other two get their extra gain in the second clipper. All three use 0.1 uF caps between stages, which take out a lot of low end and keep the fuzz tight.

There's no published SPICE model for the 2N5133, so the simulations use the 2N5088 with its gain cut to an hFE of 200, which is what builders measure in vintage examples.

### The mids switch

A popular Big Muff mod puts a three-way switch on the tone stack's two caps, C8 and C9. Kit Rae's version of it is drawn on a Ram's Head with R5 = 22k, but all three circuits here use 33k. So the caps were fitted in ngspice until each circuit, with its own R5, matches the same circuit wearing the mod's values:

| MIDS | Mod's C8 / C9 (R5 22k) | Used here (R5 33k) | Worst error | Average (rms) |
|-|-|-|-|-|
| Scooped | Stock | Stock: C8 10n (12n on the Ram's Head), C9 4n | n/a | n/a |
| Flat | 10n / 10n | 10n / 6.8n | 2.1 dB | 0.5 dB |
| Boosted | 5.6n / 10n | 5.6n / 6.8n | 2.1 dB | 0.5 dB |

The worst case is only with Tone fully clockwise, where R5 alone sets the treble level, so no choice of caps reaches it. At every other Tone position it's under 0.9 dB.

### How the model was built

Each schematic was simulated in ngspice; `sim/` has the netlist, scripts and instructions. The model has two parts:

- **The input stage** is fitted: a gain with a bass cut from C1 and a treble cut from C10, measured with nothing loading it. It clips against its supply and adds a little second harmonic. What it drives sees its real output impedance, which falls from about 3.3k to 400 ohms across the band because of C10.
- **Everything from the Sustain pot to the output stage's input** is one circuit, built from the schematic's part values and solved every sample: the pot, every cap, both clipping stages with their diodes and series caps, the tone stack and the output stage's input. The transistors run as linear amplifiers at their simulated bias point, and the diodes use the 1N4148 model. So the coupling caps' bass cut shifts as the diodes conduct, the same way it does in the pedal. The second clipping stage's diodes barely load the first's, so each diode pair is solved on its own from a table that is rebuilt whenever Sustain, Tone or a switch moves.

The output stage is a fitted gain that clips against its supply. Every part on the traces is in the model except R27, the 100M pull-down on the input jack.

To check the model, `sim/` compiles the pedal's own DSP code (`circuit.h`) as a program for your computer, plays test signals through it, and compares the result with ngspice. So the numbers below describe the code that runs on the pedal, not a separate copy of it.

With a quiet input, so nothing clips, over every Sustain and Tone position:

| Clean response error | Triangle | Ram's Head | Violet |
|-|-|-|-|
| Worst, 30 Hz to 4 kHz | 0.2 dB | 0.3 dB | 0.3 dB |
| Worst at 8 kHz | 1.5 dB | 1.3 dB | 1.3 dB |

Sixteen clipped test runs per circuit, covering the full Sustain range, all three Tone extremes, 10 mV to 1 V of input and notes from 82 to 660 Hz:

| Output level error | Triangle | Ram's Head | Violet |
|-|-|-|-|
| Average (rms) | 0.23 dB | 0.16 dB | 0.22 dB |
| Worst case | 0.6 dB | 0.5 dB | 0.5 dB |

The third harmonic is within 1.5 dB (2.1 dB on the Violet). The second harmonic only gets loud with a hot input, and there it's 6 to 8 dB off on average (rms), up to 15 dB in the worst case. That's because the clipping stages' transistors don't run into their supply in the model, and in the real circuit they do, unevenly.

A low E note with its first ten harmonics, played into the clipping circuit, comes out within 0.4 dB in every octave band. With Sustain full and a 0.3 V note, the top four octaves land up to 1.5 dB low, again because the transistors don't hit their supply.

### Levels

The DSP treats 1.0 as 1 V, and the Hothouse input passes a guitar through at its real voltage. The originals can put out over 3 V with Volume up and a hot input, so a soft limiter above 0.8 of the codec's full scale stops those peaks clipping hard.

### DSP notes

- The input stage runs at 2x oversampling with antiderivative antialiasing on its clip, and the circuit after it at 4x. With Sustain and Tone full, aliasing is at -66 dB for a 660 Hz note, and at -55 dB and -48 dB for 1.3 and 2.6 kHz notes at 1 V. Latency is 0.59 ms.
- Turning Sustain or Tone, or flipping SWITCH 1 or 2, means solving the circuit again. That takes about 3 ms and happens in the main loop; the audio thread swaps the new solution in between blocks, after the fade for a switch. Volume is smoothed every sample.
