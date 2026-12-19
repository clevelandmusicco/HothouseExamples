# TheWhy circuit fitting

A `Variant` in `../circuit.h` is mostly the traced schematic's part values, plus bias currents from ngspice and a few fitted numbers for the input and output stages. This directory has what's needed to work those out again, check the model against ngspice, or add another circuit.

Nothing here is built into the pedal firmware.

## Requirements

- `ngspice` (Debian/Ubuntu: `apt install ngspice`). Set `NGSPICE=/path/to/ngspice` if it isn't on `PATH`.
- Python 3 with numpy.
- `g++`, for the host build of `circuit.h`. `muffsim.py` builds it into `out/` when needed.

## Files

- `models.lib`: transistor and diode models. There's no published 2N5133 model, so it's the 2N5088 with Bf lowered until in-circuit hFE is about 200. That's what builders report measuring in vintage FS36999s; the datasheet gives 60 minimum and 220 typical.
- `muffsim.py`: holds the part values for each variant (one dict per circuit, all sharing one netlist) and the commands below.
- `host.cpp`: runs `the_why::Circuit` on a PC, with any `Variant` field overridable from the command line, and `mids=boosted|flat|scooped` for SWITCH 2.
- `tune.py`: grid search over those overrides against the refs, for the fields that are fitted rather than taken from the schematic.

## Commands

```bash
python3 muffsim.py bias <variant>       # operating points, in-circuit hFE
python3 muffsim.py linear <variant>     # Q4 and Q1 fits, bias fields
python3 muffsim.py refs <variant>       # transient references into out/
python3 muffsim.py compare <variant> [field=value ...]
python3 muffsim.py sweep <variant> [field=value ...]  # clean response
python3 muffsim.py lowe <variant> [field=value ...]   # low E, octave bands
python3 muffsim.py alias <variant> [field=value ...]  # aliasing, host only
python3 muffsim.py level <variant>      # output_trim to match the V2 "Ram's Head" (#3)
python3 muffsim.py mids <variant>       # MIDS caps vs the mod's, host vs ngspice
python3 tune.py <variant> field=v1,v2,... [field=...]
```

`refs` skips cases already in `out/`, and `lowe` caches its references there too; delete the variant's folder after changing its part values.

`compare` and `lowe` check clipped playing, `sweep` checks it clean. They disagree about what's wrong more often than you'd think, so run all three after any change.

`mids` checks the MIDS caps (`MIDS` in `muffsim.py`, `kFlatC8`/`kBoostedC8`/`kMidsC9` in `circuit.h`) two ways: the circuit with them against the circuit wearing the mod's own values, and the host build against ngspice at Sustain 0 for each switch position. In the host check, read flat and boosted against the scooped row; the gap between them is the switch's own error.

## Adding a variant

1. Add its part values to `VARIANTS` in `muffsim.py`. Anything that isn't the shared four-stage layout needs new netlist and model code, not just numbers.
2. Run `bias` and check the collector voltages look like a working pedal (around 4 to 6 V).
3. Run `linear`. Make a new `Variant` in `circuit.h` from the schematic's part values and the suggested fields. Add it to `host.cpp`, to `output_trim()` in `muffsim.py`, and to `SelectedVariant()` in `the_why.cpp`.
4. Run `sweep`; with the part values right it should be within a few tenths of a dB up to 4 kHz. Then `refs`, `compare` and `lowe`, using `tune.py` on the fitted fields below if anything stands out. Weight the cases at normal playing levels (0.5 V and under) over the 1 V ones.
5. Run `level` and set `output_trim`.

## Fields that aren't part values

- `input_hp_hz`, `q4_gain`, `q4_lp_hz`: `linear` fits them to Q4's collector with C4 lifted, so nothing loads it. The network then adds Q4's output impedance, R13 in parallel with (base source R + R9 || C10) / (1 + loop gain), which it works out from the bias point.
- `q4_ic`, `q3_ic`, `q2_ic`, `q1_ic`, `hfe`: bias currents and the average in-circuit hFE, from `linear`. The transistors in the network are linear at these, with the Early voltage and Cjc from `models.lib`.
- `q4_curve`, `q4_load_r`: Q4's second harmonic, scaled by the load the Sustain pot puts on it. `tune.py` moves the H2 numbers only a little with these, because most of the H2 error comes from Q3 and Q2 not clipping against their supply.
- `q1_gain`, `output_hp_hz`: `linear` fits them from Q1's base to the output, with the volume pot full up.
- `q4_headroom`, `q4_floor`, `q1_headroom`, `q1_floor`: `linear` calculates them from the bias point and the load. They can be nudged, but they're physical numbers.
