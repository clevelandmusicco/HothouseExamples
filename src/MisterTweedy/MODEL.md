# MisterTweedy model notes

How the firmware models the amp, for anyone working on the code. Player docs are in [README.md](README.md); the ngspice reference the model is checked against is in [sim/](sim/README.md).

## What's modelled

All part values come from the [Fender schematic](resources/fender_deluxe_5e3.pdf).

- V1, a 12AY7 pair sharing one 820R / 25 uF cathode, so the two channels bias-shift each other. SWITCH 2 swaps in a 12AX7, the most common 5E3 tube change: about 4.5 dB more gain, earlier breakup, and a cooler bias (cathode at 1.3 V instead of 2.0 V) that lifts B+3 by about 20 V. Or a 5751, in between: about 3 dB more gain than the 12AY7, cathode at 1.5 V, B+3 up about 11 V. Its Koren parameters are a diyaudio.com refit of a Siemens datasheet that hits the datasheet's 250 V / -3 V point (1.0 mA, gm 1200, rp 58k); another published 5751 set misses that point's gm and rp by about 20%.
- The two 1M volume pots feeding one node, the tone pot and its 500 pF bright cap. Volume and tone interact the way they do on the amp: an unused channel's volume still loads the other one, and jumpering sums both channels.
- V2a, a 12AX7 gain stage. Grid current flows into the coupling caps upstream, so hard picking blocks and recovers.
- The cathodyne phase inverter, with its bootstrapped grid leak and its uneven clipping when overdriven. Grid current into the 6V6 coupling caps causes blocking distortion.
- The cathode-biased 6V6 pair with no negative feedback, driving the output transformer's magnetising inductance and a speaker's electrical impedance (voice coil and resonance). The bias shifts as the cathode cap charges.
- A choice of speaker loads on the 8 ohm tap. With no feedback, the voltage at the speaker follows its impedance curve, so the load changes the low-end bloom, the top end and how the 6V6s clip, even though the real speaker in the room stays the same:

  | Load | Resonance | Peak impedance | Source |
  |-|-|-|-|
  | 2x12 Jensen P12Q (4 ohm) | 90.5 Hz | 16 ohm | Two P12Qs in parallel |
  | 1x12 Jensen P12Q, stock | 90.5 Hz | 31 ohm | Jensen spec sheet |
  | 1x12 Celestion Blue | 75 Hz | 93 ohm | Celestion's Re and Fs; Qes, Qms and Le from third-party measurements |

  Every voice coil uses the P12Q's lossy inductance shape, scaled to that speaker's published inductance at 1 kHz. Each speaker's peak impedance is Re x Qms / Qes. A Jensen C12K (115 Hz, 135 ohm, from its spec sheet) is in `tweed_amp.h`, commented out.

  The line output is trimmed per load so all three play at the P12Q's level (2x12 +4.6 dB, Blue -1.0 dB). The trim comes after the amp, so each load still clips the way it would on the real amp.
- 5Y3 sag on all three B+ rails. The supply is averaged, so there's no 120 Hz ripple. The averaged rectifier, i = ((vx - B+1) / kd)^2, is within 2 V of ngspice's PT, 5Y3 pair and 16 uF from 60 to 180 mA, and within 1.5 V of its response to a load step. FOOTSWITCH 1 swaps in a GZ34: Child law with k from RCA's 17 V tube drop at 225 mA (`RECTGZ34` in `sim/models.lib`), and vx and kd fitted to the same ngspice supply from 50 to 190 mA, within 1 V. In the amp, B+1 idles at 433 V against 372 V, about 2 dB louder, with less B+1 sag on hard notes. There's no mute: playing, the rails slide over in about 50 ms; idling cranked, a swap thumps about 0.5 V at the speaker for 200 ms.
- Wall voltage (KNOB 5, 94 to 140 V, noon 117 V) scales the rectifier's vx for either tube; kd stays, since the windings' resistance doesn't move. With the 5Y3, B+1 idles at 289 V at 94 V and 457 V at 140 V; cranked, the fundamental moves -3.4 dB and +2.7 dB. The heaters follow the wall too: cathode temperature goes as Vh^0.37 from 1050 K, and Richardson's law (1.03 eV) gives the emission, 32% of nominal at 94 V and 59% at 105 V, lagging 3 s behind the knob. Emission caps the rectifier's averaged current and each 6V6's current scale with a soft ceiling, nominally 0.22 A for the 5Y3, 0.44 A for the GZ34 (in step with their 125 and 250 mA ratings) and 0.3 for the 6V6s. Those ceilings are set by ear, not data: 1.5x the cranked peaks at 117 V, so the stock refs don't move. At 94 V, cranked, the 5Y3 then sags 29 V while playing instead of 11 V, 1 dB quieter; the GZ34 barely browns. The amp warms up at 117 V, so a knob away from noon slides the rails over in about 200 ms at power-up.

- Tight (KNOB 6) is an EQ pedal in front of the amp, not a circuit change: a 12 dB/oct Butterworth high-pass ahead of V1, off below 2% of the knob, then 20 Hz to 200 Hz on a log curve (noon about 62 Hz). It's a linear trapezoidal SVF, and runs even when off, so it switches in at 20 Hz without a click.

Each tube stage is solved on its own, against a Thevenin view of the stages around it, all at 48 kHz. The idle voltages match the ngspice model in `sim/` within a few volts. Fundamental levels at the speaker are within 0.8 dB of ngspice across the reference cases in `sim/tweedsim.py`, at clean, noon and cranked settings. Low harmonics are mostly within 3 dB.

Not modelled: tube capacitances apart from V2a's Miller cap, OT leakage and winding capacitance, PI and 6V6 screen grid detail beyond Koren's equations, and supply ripple.

SWITCH 1 picks the input jack. Jumpered is the guitar in Bright Hi with a cable from Bright Lo to Normal Hi. Otherwise the guitar is in one Hi jack, and the other channel's empty Hi jack grounds its grid; its volume pot still loads the mixing node. With both volumes and the tone at noon, Normal alone has the same bass as Bright alone and about 5 dB less from 400 Hz up.

The output level (KNOB 4) has an audio taper up to noon (-20 dB), then gains another 0 to 12 dB on top of it, evenly in dB, so full up is +12 dB. At 0 dB (about 3 o'clock) a cranked amp's 99th-percentile peaks land at 0.7 of full scale, under the limiter's 0.8 knee. The extra 12 dB is for clean settings: a light-picked clean amp at low volume sits 10 to 20 dB under full scale at 0 dB. On a cranked amp it drives the limiter instead. The limiter's ceiling is the codec's full scale, about 2.8 V p-p on a Seed rev5 (WM8731, 1 Vrms at 0 dBFS) and up to 3.6 V p-p on a rev7 (PCM3060, 0.8 x its 4.5 V supply). The Hothouse output stage, an MCP6024 unity follower on 5 V biased at 2.5 V, swings further than either, so it never clips first. A V1 tube swap mutes the output for 100 ms while the shared cathode re-settles; a speaker swap mutes it for 30 ms.

## USB serial

A normal build has no USB serial. A diagnostics build prints a status line over USB serial every 2 s:

```bash
make clean && make DIAG=1
```

Run `make clean` whenever you switch between the two, since the build doesn't notice a changed flag.

```text
CPU avg 50% max 68% | over 0 late 0 near 0 | cyc/sample V1 .. V2a .. PI+power .. supply ..
```

- `avg` / `max`: audio callback load over the last 2 s.
- `over`: blocks whose callback ran longer than the block period. Each one is an audible glitch.
- `late`: blocks that started more than 1.25 block periods after the previous one, e.g. held off by another interrupt.
- `near`: blocks over 80% of the period. Not a glitch, but a warning.
- `cyc/sample`: cycles per sample spent in each section of the amp.

`over`, `late` and `near` count from power-up and never reset, so a long session that ends with `over 0 late 0` is a clean one.
