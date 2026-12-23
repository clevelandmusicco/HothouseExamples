# MisterTweedy reference circuit

An ngspice model of a stock Fender 5E3 Deluxe, from [Fender's schematic](../resources/fender_deluxe_5e3.pdf) as annotated on [robrobinette.com](https://robrobinette.com/How_The_5E3_Deluxe_Works.htm), driving a Jensen P12Q 8 ohm. The firmware model gets checked against it. Nothing here is built into the pedal firmware.

## Requirements

- `ngspice` (Debian/Ubuntu: `apt install ngspice`). Set `NGSPICE=/path/to/ngspice` if it isn't on `PATH`.
- Python 3 with numpy and scipy.

## Files

- `models.lib`: the tubes, the rectifier and the speaker.
  - Grid current is Koren's series resistor and diode, with the diode's junction and stored-charge capacitance left out: a real grid has only its interelectrode capacitance.
  - 12AX7: Norman Koren's published parameters.
  - 12AY7: a measured fit of an Electro-Harmonix 6072A posted on [diyaudio](https://www.diyaudio.com/community/threads/pspice-ltspice-model-for-12ay7-6072-wanted.59219/post-665968). It draws about 12% more plate current than the tubes on Weber's voltage chart, which is inside normal 12AY7 spread.
  - 6V6GT: nobody publishes Koren parameters for it, so `fit6v6.py` fits them to the datasheet's typical operation (250/250/-12.5 V at 45 mA and 4.1 mA/V; 315/225/-13 V at 34 mA). It lands the 5E3's idle point at 39 mA per tube against the chart's 40 without being fitted to it. Koren's pentode equation has no screen-voltage term in the plate slope, so plate resistance comes out 43k and 93k against the datasheet's 52k and 77k. The plate term is clamped at 0 V, so a plate swung below the cathode passes no current instead of conducting backwards.
  - 5Y3GT: one plate is a Child-law diode, i = k v^1.5, with k set for about 60 V of drop at 125 mA.
  - P12Q: Jensen's own Thiele-Small numbers (Re 5.6 ohm, Le 0.67 mH, fs 90.5 Hz, Qes 2.46, Res 25.5 ohm) as Re, then the voice coil inductance, then the motional parallel RLC. A real voice coil loses inductance to eddy currents as frequency rises, so its impedance climbs more like f^0.6 to f^0.75 than f. The model uses the LR-2 form, Le1 in series with Le2 parallel R2 (0.203 mH, 0.442 mH, 11.22 ohm), least-squares fitted from 1 to 50 kHz to K (jw)^0.7, with K set to match Jensen's 0.67 mH at 1 kHz. Re plus the voice coil comes to 7.4 ohm at 1 kHz, 22.6 at 10 kHz and 43 at 30 kHz; a plain 0.67 mH would give 7.0, 42.5 and 126. The fit is within 30% of the f^0.7 target over that range. The exponent matters more than the fit: it decides how hard the speaker loads the output transformer's flyback.
- `tweedsim.py`: the circuit (part values in `PARTS`) and the commands below.
- `fit6v6.py`: prints the 6V6GT parameter line in `models.lib`.
- `dk.py`: the DK-method state-space matrices the firmware is built from, taken from the same netlist ngspice runs, plus the checks below.
- `host/dkcheck.cpp`, `host/truth.cpp`: C++ programs `dk.py` builds with g++ and runs on the PC, to check `../dk.h` and to run the whole-amp truth model.

## Not on the schematic

| Item | Value | Where it comes from |
|---|---|---|
| Pot tapers | audio, all three | assumed |
| Power transformer | 360 V rms each side, 100 ohm | voltage set so B+1 idles at the chart's 370 V |
| Output transformer primary | 10 H plate to plate | assumed |
| Output transformer coupling | 0.995 | assumed; sets leakage inductance |
| Output transformer winding R | 200 ohm per primary half, 0.3 ohm secondary | primary set so the 6V6 plates idle at the chart's 362 V |
| Output transformer capacitance | 111.5 pF from each plate to ground | half of the 223 pF primary-to-secondary capacitance measured on a Hammond OT bought for a 5E3-style build ([Music Electronics Forum](https://music-electronics-forum.com/forum/amplification/guitar-amps/theory-design/31112-fender-5e3-output-transformer-winding-spec)); nobody has published measurements of an original |
| Output transformer core loss | none | no published figure |
| Voice coil above 1 kHz | impedance rising as f^0.7 (LR-2 fit) | typical of measured voice coils; Jensen's sheet plots impedance without a scale. A measured P12Q impedance curve to 50 kHz would settle it |

## Commands

```bash
python3 tweedsim.py bias [control=value ...]   # idle voltages against Weber's chart
python3 tweedsim.py sweep [control=value ...]  # clean response, guitar to speaker
python3 tweedsim.py refs [case ...]            # clipped transient references
```

Controls are `vol_normal`, `vol_bright` and `tone` (rotation, 0 to 1) and `jumper` (1: guitar in Bright Hi with a cable from Bright Lo to Normal Hi; 0: Bright Hi alone). The guitar always goes into Bright Hi.

`bias` runs the whole amp, rectifier included, for 5 s of circuit time so the 22k / 16 uF preamp supply settles. The power section lands within 1% of the chart. B+3 comes out at 234 V against the chart's 247 V, but the chart's own tube voltages put about 3.9 mA through the 22k dropper, which also gives about 233 V.

`sweep` holds B+1 at its idle voltage and runs a small-signal response from the guitar to the speaker terminals, for a set of control positions when given none. Curves go to `out/sweep/`. The speaker terminals are what MisterTweedy has to reproduce: the 6V6s run without feedback, so their output impedance is high and the voltage across the speaker follows its impedance curve. The `noon_r8` case swaps the P12Q for an 8 ohm resistor to show how much of the response that is.

`refs` runs the whole amp, rectifier included, on the cases in `REF_CASES`: noon and cranked volumes, jumpered and Bright alone, tone extremes, guitar levels from 0.05 to 1 V peak. Each case idles for 3 s so the supply settles, plays a sine for about 1.2 s (a whole number of cycles) and then 0.3 s of silence, so the traces hold sag and grid blocking setting in and letting go. ngspice runs at 192 kHz and every node in `REF_NODES` is decimated to 48 kHz before it's saved to `out/refs/<case>.npz`, with `t = 0` at the start of the note. Cases already on disk are skipped; delete them to rerun. All cases run in parallel, about a minute on a 28-thread machine.

The table it prints, from the last 0.2 s of the note (in whole cycles): speaker volts rms; H2, H3, H5 in dB below the fundamental, each projected at its exact frequency; how far B+1 and B+3 sag below idle (`sag1`, `sag3`) and how much of B+3's sag is left at the end of the release (`left3`); and how far the PI's and a 6V6's grid-to-cathode bias has moved from idle (`pi gk`, `6v6 gk`), which is grid blocking. The bias is measured against the cathode because the whole PI rides on V2A's plate: when V2A blocks too, its average plate voltage rises, and the PI's grid and cathode move up together.

Two results look odd but are the circuit. In `crank_a1_f82` H2 is as loud as the fundamental. V2A is driven into grid current on one half of the wave and cutoff on the other, so its plate already carries H2 at -2 dB. The PI passes that on as part of the signal, and push-pull only cancels the even harmonics the output stage makes itself. PI blocking is about the same, -13 to -22 V, in every case that drives its grid positive, noon or cranked: turning up the volumes changes the shape of the drive more than the charge it pumps into the coupling cap.

## DK matrices

```bash
python3 dk.py stages [control=value ...]                # per-stage matrices and sizes
python3 dk.py ac                                        # linearised DK against ngspice
python3 dk.py coupling [caps=all|miller|preamp|none]    # solver layouts against the refs
python3 dk.py check                                     # ../dk.h against dk.py
python3 dk.py compare [case ...] [fs=192000] [caps=all] # truth model against the refs
python3 dk.py rates [case ...]                          # truth's aliasing at each sample rate
```

`dk.py` parses the netlist `tweedsim.py` hands ngspice into modified nodal analysis with trapezoidal companions, and reduces it to the usual DK form: port voltages `v = Dx x + Du u + K i`, next state `x' = A x + B u + C i`, outputs `y = Ex x + Eu u + Ei i`. `x` holds one history term per capacitor and inductor, `u` the sources and the currents other stages hand back, and `i` the tube currents. Each triode has a grid port (vgk, ig) and a plate port (vpk, ip); the 6V6s add a screen port (vg2k, is).

Tube capacitances come in four sets. `all` is what ngspice has. `miller` keeps grid-to-plate only, which also breaks the grid-cathode-plate capacitor loop; with all three caps that loop gives the matrices a lossless mode at Nyquist. `preamp` keeps the grid-to-plate cap on V1 and V2A only, where it moves the response by up to 2.4 dB at 10 kHz. On the PI and the 6V6s, which have no voltage gain from grid to plate, it moves the response by under 0.1 dB.

`stages` cuts the amp where the firmware will: V1 with the volume and tone network, V2A, the PI, the power stage with the OT and speaker, and the supply. Coupling caps and grid leaks belong to the stage driving them. The next stage sees that node as a voltage source and hands back the current it draws. The PI's grid leak returns to its own cathode circuit, so V2A also holds a copy of it, driven by the PI's `pi_j` from the previous sample. It prints state, input and port counts, the spectral radius of `A`, any mode on the unit circle and whether anything can drive it, which matrices change with the knobs, and the instantaneous source resistance each stage's input sees. Matrices go to `out/dk/<stage>.npz`.

`ac` linearises the tubes at the ngspice operating point and compares the whole amp's response with ngspice's `.ac`. Evaluated at the bilinear transform's pre-warped frequencies it matches to 0.00 dB, so any difference left at 96 kHz is frequency warping alone.

`coupling` scores solver layouts (`LAYOUTS`): groups of tube ports in solve order, where a group sees a later group's currents a sample late. For every sample of every `refs` case, it pushes those late terms through the linearised tubes and reports the worst current error against that current's own swing. Because it's a linearisation, it ranks layouts and shows when a term is negligible, but it doesn't measure large errors. It also reports the B+2 and B+3 supply terms, which are better than -85 dB in every layout, so the supply can run a sample late.

`check` builds `host/dkcheck.cpp` with g++ and holds the firmware's own builder, `../dk.h`, against `dk.py`. That covers every stage plus the whole amp, at both sample rates, with every tube cap set, with B+1 fixed and with the rectifier, at the knob corners and with the jumper out. The tube and rectifier currents in `dk.h` have to match `dk.py` to 1e-9 over random port voltages, and their analytic Jacobians have to match central differences to 1e-5. Part values and model parameters have to equal `tweedsim.py` and `models.lib`, and every matrix has to agree to 1e-9 of its largest entry. A direct gain under 1e-6 is a path the circuit doesn't have, only rounding, so those are held to 1e-12 absolute instead. `dk.h` keeps the circuit in the same order as the netlist, so states, inputs and ports line up name for name.

## Truth model

`host/truth.cpp` runs the whole amp as one DK system from `../dk.h`: every tube capacitance, the power transformer and 5Y3, and all 16 ports (14 tube ports and two rectifier plates) solved together each sample by Newton on the exact equations, in double. Like the ngspice run, it starts at t = 0 with every cap empty and the transformer at zero, idles 3 s, then plays the note. The firmware's shortcuts get measured against it, so it has to agree with ngspice first.

Newton starts each sample from the previous sample's port voltages. It backtracks along its step until the squared residual falls, because the tube equations have kinks (cutoff, a plate at 0 V) that full steps bounce across. When the output transformer's flyback moves a plate hundreds of volts in one sample, Newton can't get there from the last sample at all. Then the sample is redone in 2, 4, 8, ... substeps that walk the linear part of the port voltages from the last sample's value to this one. Each run reports its mean and worst iterations, the samples that needed substeps, and failures.

`compare` runs every `refs` case through it, decimates to 48 kHz the way `refs` does, and puts both through the same 10 kHz lowpass. It checks:

- idle node voltages within 0.2% + 10 mV
- speaker level within 0.2 dB
- H2 to H9 within 1 dB, wherever ngspice has them above -40 dB
- B+1 and B+3 sag, at the end of the note and of the release, within 5% + 0.5 V
- PI and 6V6 blocking within 10% + 0.2 V

It also prints the speaker waveform error against the signal, and the 120 Hz hum at idle.

At 192 kHz every case passes with room to spare: level within 0.01 dB, harmonics within 0.35 dB, waveform error -45 to -82 dB, and no Newton failures or substeps. At 96 kHz every case passes too, with `crank_a02_f1000` the closest: H9 off by 0.86 dB, waveform error -37 dB.

## Sample rate study

`rates` runs truth at 48, 96, 192 and 384 kHz against truth at 768 kHz, on its own cases (`RATE_CASES`, no ngspice): noon and cranked, 0.2 and 1 V peak, notes from 107 Hz to 3 kHz. A note that divides the sample rate, like the `refs` cases' 1000 Hz, puts every alias exactly on a harmonic, where it can't be told apart. These notes are picked so that every rate leaves its aliases at least 21 Hz from any harmonic. Each run plays a 1.6 s note and keeps the last 0.8 s, Blackman-Harris windowed into 1.25 Hz bins, analysed at its own rate. The firmware's half-band decimator rejects 88 dB above 0.4 of the 2x rate, so it adds nothing below 10 kHz.

Per node, it measures the power between the harmonics from 20 Hz to 10 kHz (outside 6 Hz either side of each), keeps only what is above the 768 kHz run's power in the same bin, and reports that excess in dB relative to the node's signal. The excess is the aliasing. The reference's own power between harmonics, -34 to -39 dB at the speaker, is the rectifier's 120 Hz sidebands on every harmonic, and it is the same at every rate. The nodes are each stage's output (`mix`, `pi_g`, `pi_p`, `g6a`, `pwr_p1`, `spk_a`), so an alias shows up first at the stage that makes it. For the speaker it also prints H1 level and the worst harmonic error above -60 dB. A rate passes at -60 dB excess and 0.5 dB harmonics; down to -50 dB is marginal.

Speaker excess in dB (rows are the cases, then 48 / 96 / 192 / 384 kHz):

| case | 48k | 96k | 192k | 384k |
|---|---|---|---|---|
| noon_a1_f328 | -48.7 | -61.5 | -65.1 | -72.0 |
| crank_a02_f107 | -66.6 | -76.4 | -83.6 | -91.0 |
| crank_a1_f107 | -52.4 | -68.5 | -75.2 | -82.5 |
| crank_a1_f328 | -32.3 | -44.1 | -50.6 | -55.3 |
| crank_a02_f1007 | -32.9 | -45.7 | -53.5 | -64.9 |
| crank_a1_f1007 | -22.3 | -27.1 | -40.5 | -52.7 |
| crank_a02_f2028 | -20.6 | -31.6 | -44.2 | -57.4 |
| crank_a02_f3064 | -22.7 | -28.2 | -40.6 | -50.8 |

V1 makes almost no aliases: `mix` is -57 dB at 48 kHz with a 3 kHz note and better than -61 dB everywhere else. V2A's output, `pi_g`, is -43 to -100 dB at 48 kHz and -57 to -110 dB at 96 kHz; that node also carries the PI's grid current. The PI adds 10 to 25 dB of aliasing on top (`pi_p`), and the power stage another 5 to 20 dB. In the cranked cases from 328 Hz up, the PI and the 6V6s are driven into grid current at the top of the wave, which clamps their grids at the cathode, and far past cutoff at the bottom: the 6V6 grids swing to about -60 V against a cutoff near -30 V, the PI's to -80 to -110 V. So their currents switch almost like square waves, and a square wave's harmonics only fall 6 dB per octave. That is the circuit, not a model detail. Smoothing the 6V6 plate clamp, the screen current law or its grid current changes none of it. More oversampling gains only 8 to 12 dB per doubling, and even 384 kHz is marginal on those cases.

## What the reference doesn't pin down

When a 6V6 cuts off hard, its current collapses into the output transformer's leakage inductance, and the plate flies back: from about -260 V to +1 kV in `crank_a02_f1000` (as decimated to 48 kHz). How high it goes and how long it rings depends on the transformer's capacitance, leakage and core loss, and on how hard the voice coil loads the secondary at those frequencies. Nobody has published measurements of a real 5E3 transformer. A 100k core-loss resistor across each primary half costs 0.2 to 0.3 dB of level as a plain load, and moves harmonics by up to 1.3 dB in the cranked `rates` cases, mostly between 3 and 10 kHz. So comparisons against `refs` should go through a 10 kHz lowpass: above that, the reference is the transformer guess, and the P12Q has dropped 15 to 20 dB acoustically anyway. The `spk V` column in the `refs` table includes everything up to 24 kHz, so in the cranked 1 kHz case it reads high from the ringing.
