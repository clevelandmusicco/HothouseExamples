# MisterTweedy

Contributed by Ricky Sheaves \<<code@clevelandmusicco.com>\>

## Description

MisterTweedy is a model of a stock 1950s Fender 5E3 Deluxe amp, from the input jacks to the speaker. It models every tube in the circuit. It is not a "tweed-style" overdrive. It works like a real 5E3: it sags, it compresses when you play hard, the two volume knobs change each other, and it cleans up when you turn down your guitar's volume. Being so faithful to Leo Fender's quirky creation from the mid-1950s, this effect is for the Tweed Deluxe afficionado; if you don't like a real 5E3, you probably won't like MisterTweedy. And that's fine.

In this README:

- **the model** is the 5E3 inside the pedal,
- **a real 5E3** is the actual amp from the 1950s,
- **your amp** is any amp you plug the pedal into.

The pedal's output is the signal the model sends to its speaker. There is no cab sim. A real speaker cab or an IR loader does that part.

Fender's original 5E3 schematic and layout drawing are in [resources/fender_deluxe_5e3.pdf](resources/fender_deluxe_5e3.pdf).

At power-up, the pedal needs a few seconds to warm up the model. Then the sound comes on.

### Three ways to use it

#### 1. Into your amp's FX return

This sounds most like a real 5E3 playing through your cab. Plug the pedal into the FX return (or power amp input) of an amp with a clean, solid state power amp. That skips your amp's preamp, so you hear the model through your speaker.

Use a solid state power amp if you can. The model already includes a real 5E3's power tubes, output transformer and sag. A tube power amp adds its own power tube sound on top, so you get two power amps. Connect your cab to your amp as usual, at the ohm rating your amp needs.

Set your amp's master or power amp volume for the room. Then use KNOB 4 to match the level with the bypass sound.

#### 2. Into an IR loader

Use this for silent playing, headphones or recording. Plug the pedal into an IR loader pedal, or into an audio interface with an IR loader plugin in your DAW. The IR does the job of the speaker and cab.

SWITCH 3 still matters here. It sets the speaker the model is driving, which changes how the model responds. An IR of the same speaker type is a good place to start, but any IR works.

The output is hotter than a guitar. On an audio interface, use the instrument or line input, and set the interface gain so it doesn't clip on your hardest playing. Use KNOB 4 if you need more or less level.

#### 3. Into a pedal or your amp's front end

On a pedalboard, use it like any amp-in-a-box pedal: into other pedals, or into the normal input of your amp. Set your amp clean with its EQ flat.

Keep KNOB 4 low. Around 3 o'clock, a cranked model is as loud as a boost pedal and will push most amps and drive pedals into breakup. That's fine if you want it.

### Channels and the jumper

Like a real 5E3, the model has two channels, Normal and Bright. They share one tube and one tone knob. SWITCH 1 picks the input jack the guitar is plugged into on the model:

- **Jumpered** is the classic 5E3 setup: the guitar goes into Bright, and a patch cable connects Bright to Normal. Both volume knobs work, and you blend the two channels.
- **Bright only** uses the channel with the bright cap. At low volume, it's brighter and cuts more.
- **Normal only** is darker and fatter, with less mids and treble than Bright at the same settings.

On one channel, the other channel's volume knob still changes the sound, as it does on a real 5E3. Turning it up makes the channel you're playing quieter and changes its tone. All the way up, the model gets much quieter. Some players use this on purpose.

### V1 tube

SWITCH 2 changes the model's first preamp tube:

- **12AY7** is the stock tube. It has lower gain.
- **12AX7** is the most common 5E3 tube swap. It has more gain, earlier breakup and more compression.
- **5751** is between the two. It has about two thirds of the 12AX7's extra gain.

The pedal goes quiet for a moment when you change tubes, while the model settles.

### Rectifier

FOOTSWITCH 1 changes the model's rectifier tube, so you can compare them while you play.

- **5Y3** is the stock tube. It drops a lot of voltage and sags when you play hard. This is a big part of the tweed sound.
- **GZ34** (5AR4) is the common swap. The whole model runs at a higher voltage, so it's a little louder and tighter, with more headroom and less sag.

LED 1 is on for the GZ34. The pedal always starts with the 5Y3.

### Wall voltage

KNOB 5 sets the wall voltage the model is plugged into, like a variac on a real 5E3. Noon is 117 V, the voltage a real 5E3 was designed for.

- **Turn it down:** the model gets quieter, softer and saggier, and breaks up earlier. Near the bottom, the tube heaters get weak too, and the sound gets "browner", like a real 5E3 on a variac. This takes a few seconds to come on, like a real tube cooling down. The 5Y3 browns a lot; the GZ34 browns much less.
- **Turn it up**, toward a modern 125 V wall or higher: more headroom, more volume and more punch.

### Speaker load

A real 5E3 has no negative feedback, so its speaker changes how it sounds and feels. It pushes harder at the speaker's bass resonance and in the treble. SWITCH 3 picks the speaker the model is driving:

- **1x12 Jensen P12Q** (8 ohm) is the stock 5E3 speaker.
- **2x12 Jensen P12Q** is two 8 ohm P12Qs wired to 4 ohms, like many 5E3 clones. It's tighter and flatter, with less low-end bloom and less edge in the treble.
- **1x12 Celestion Blue** has a bigger low end and a little more sparkle.

This changes how the model reacts, not the sound of a cab. Your cab or IR still does that part. All three play at about the same volume, so you can compare them fairly. The pedal goes quiet for a moment when you switch.

### Tight

A real 5E3 can sound loose and flabby, mostly when it's cranked: low notes overload it. The usual fix is an EQ pedal in front of it to cut bass. KNOB 6 is that EQ pedal, in front of the model.

- **All the way down:** off. The model is stock.
- **Noon:** cuts only the deepest lows.
- **2 o'clock:** the low E string is clearly leaner.
- **All the way up:** lean and focused, with a little less drive.

It only changes the signal going into the model. The model still sags, compresses and breaks up the same way.

### Controls

| CONTROL | DESCRIPTION | NOTES |
| - | - | - |
| KNOB 1 | Normal volume | Like a real 5E3's knob. Changes the sound even when you're not using the Normal channel |
| KNOB 2 | Bright volume | Like a real 5E3's knob. Changes the sound even when you're not using the Bright channel |
| KNOB 3 | Tone | Like a real 5E3's knob: turn it down to cut treble |
| KNOB 4 | Output level | The pedal's output, after the model. Noon is quiet. Around 3 o'clock, a cranked model is as loud as a boost pedal. Above that is extra level for clean settings; with a cranked model it starts to squash the peaks |
| KNOB 5 | Wall voltage | 94 V to 140 V. Noon is the stock 117 V |
| KNOB 6 | Tight | Cuts bass before the model. Off all the way down (stock); more cut as you turn it up |
| SWITCH 1 | Input | **UP** - Jumpered (Bright + Normal)<br/>**MIDDLE** - Bright only<br/>**DOWN** - Normal only |
| SWITCH 2 | V1 tube | **UP** - 12AX7<br/>**MIDDLE** - 12AY7 (stock)<br/>**DOWN** - 5751 |
| SWITCH 3 | Speaker load | **UP** - 2x12 Jensen P12Q<br/>**MIDDLE** - 1x12 Jensen P12Q (stock)<br/>**DOWN** - 1x12 Celestion Blue |
| FOOTSWITCH 1 | Rectifier | Switches between 5Y3 (stock) and GZ34. LED 1 on = GZ34 |
| FOOTSWITCH 2 | Bypass | The bypassed signal is buffered. LED 2 on = effect on |
