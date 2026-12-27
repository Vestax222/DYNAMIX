# DYNAMIX

A physical modeling drum synth for the OP-1 field, in the drum engine list.

![DYNAMIX](dynamix.png)

Each sound is built from a tone, a noise and a click, with EQ, distortion and settings of its own on every key. It comes with drum kits, melodic kits and a kit editor. The different wave models make it very versatile. It contains no samples. DYNAMIX is great for making real sounding snares, hi-hats, kicks and toms, and is very capable of classic digital drum synthesis as well. DYNAMIX is best played with the OP-1 field's keybed velocity setting on 'soft' or 'hard'.

**Beta:** Please report any issues under this repository's Issues.

## Made for DYNAMIX

- Its own synthesis code, written for the OP-1 field
- No samples: every sound is calculated as you play
- 24 keys, each with its own settings
- Drum kits and playable melodic kits
- A kit editor to build your own kit
- KEY VEL LOCK to fix a key's hit strength
- A green SEQ. mark for tweaking while a sequence plays
- Its own simple screen design

## Install

You need an OP-1 field on OS 1.7.3 with [open-field](https://lap0573.github.io/open-field/). Add **dynamix** on the install page, then pick **dynamix** in the drum engine list.

## Manual

### The basics

- Press a key to hear its sound. The pages show the settings of the last key you played.
- **Turn a knob** to change the setting in the corresponding colour. Hold `shift` for the lower parameter of each pair.
- **Click/press the red knob** for the next page, **click/press the grey knob** for the previous one.
- **Click/press the blue knob** to reset the key to the kit's own settings (all keys when **EDIT ALL KEYS** is on).
- **Switch kits:** click/press the yellow knob, turn to choose a kit, then click yellow again to take you to the DYNAMIX panel.

### Drum kits and melodic kits

- **Drum kit:** every key has its own sound. A change goes to one key (unless **EDIT ALL KEYS** is on).
- **Melodic kit:** every key has the same sound at a different pitch. It starts with **EDIT ALL KEYS** on, so a change goes to all keys. Turning **PITCH** moves the whole kit up or down.
- Some melodic kits are monophonic and others polyphonic. The difference is the **MONO GROUP** setting on the CLICK page.

### TONE

<img src="images/tone.png" width="480" alt="TONE page">

<img src="images/tone-shift.png" width="480" alt="TONE page with shift">

| Knob | Setting | With `shift` |
| --- | --- | --- |
| Blue | **PITCH**: pitch of the tone | **PAN**: left, right or center |
| Yellow | **WAVE**: type of tone | **SPECTRA**: character of the wave or added interval (depending on which wave model is used) |
| Grey | **FREQ**: tone filter | **DYN FILTER**: how hit strength/velocity changes it |
| Red | **DECAY**: length of the tone | **MODE**: shape of the decay |

### BEND+NOISE

<img src="images/bendnoise.png" width="480" alt="BEND+NOISE page">

<img src="images/bendnoise-shift.png" width="480" alt="BEND+NOISE page with shift">

| Knob | Setting | With `shift` |
| --- | --- | --- |
| Blue | **TONE BEND**: pitch rise or fall | **TIME**: how long the bend takes |
| Yellow | **NOISE DECAY**: length of the noise | **MODE**: shape of the decay |
| Grey | **NOISE FREQ**: noise filter | **DYN FILTER**: how hit strength/velocity changes it |
| Red | **NOISE RESO**: filter resonance | **FILT TYPE**: type of filter |

### CLICK

<img src="images/click.png" width="480" alt="CLICK page">

<img src="images/click-shift.png" width="480" alt="CLICK page with shift">

| Knob | Setting | With `shift` |
| --- | --- | --- |
| Blue | **CLICK LVL**: level of the click | **CLICK TYPE**: which click sound |
| Yellow | **KEY LEVEL**: overall volume of this key | **MONO GROUP**: keys in one group cut each other off |
| Grey | **KEY ATTACK**: how fast the sound starts (affects all layers of the sound without changing the individual parameters of, for example, tone and noise) | **KEY DECAY**: length of the whole sound (affects all layers of the sound without changing the individual parameters of, for example, tone and noise) |
| Red | **RETRIG**: repeated hits, 1-8 | **RETRIG RATE**: speed of the repeats: 1/4, 1/8, 1/16, 1/32 etc. |

### MIX/EQ/DIST

<img src="images/mix.png" width="480" alt="MIX/EQ/DIST page">

<img src="images/mix-shift.png" width="480" alt="MIX/EQ/DIST page with shift">

| Knob | Setting | With `shift` |
| --- | --- | --- |
| Blue | **NOISE LVL**: level of the noise | **TONE LVL**: level of the tone |
| Yellow | **EQ GAIN**: boost or cut | **EQ FREQ**: on which frequencies the EQ works |
| Grey | **DIST**: amount of distortion | **TYPE**: type of distortion |
| Red | **KEY VEL LOCK**: one fixed hit strength for the individual key (a certain sound may sound best at a particular velocity; this way you can lock it and use **KEY LEVEL** to boost the volume if needed) | **EDIT ALL KEYS**: turn right for on, left for off |

With **EDIT ALL KEYS** on, a change goes to every key:

<img src="images/edit-all.png" width="480" alt="EDIT ALL KEYS ON">

### Kit list

<img src="images/kitlist.png" width="480" alt="Kit list">

Click the yellow knob, turn to choose a kit, then click yellow again to go to the DYNAMIX panel on that preset.

### KIT: make your own kit

The KIT page works in the **&lt;EMPTY&gt;** kit only. In any other kit it shows:

<img src="images/kit-factory.png" width="480" alt="KIT page in a factory kit">

1. Choose **&lt;EMPTY&gt;** in the kit list and open the **KIT** page.
2. **Blue** picks the kit to take a sound FROM. Press keys to hear its sounds.

<img src="images/kit-from.png" width="480" alt="Picking a sound">

3. **Turn red right** to grab the sound. You are automatically directed to the lower keyboard on screen.
4. Press the key where you want it.

<img src="images/kit-holding.png" width="480" alt="Holding a sound">

- **Turn red left** to let go.
- **Turn grey** to switch between FROM (upper keyboard) and TO (empty/custom lower keyboard).
- **Turn yellow left** to empty the selected key, or with `shift` the whole kit.

### SEQ. mark

<img src="images/seq.png" width="480" alt="Green SEQ. in the lower right corner">

While a sequence plays, the page stays on the last key you pressed. A green **SEQ.** means the sequencer is playing that key, so you can tweak it while it runs.

## Please note

**Unofficial.** DYNAMIX is an independent project. Teenage Engineering did not make it and does not endorse or support it, and it has no affiliation with them. "OP-1 field" and "Teenage Engineering" are named only to say which hardware it runs on; the trademarks belong to their owners.

**You use it at your own risk.** DYNAMIX needs open-field, which changes the OP-1 field's firmware. That can leave a unit unable to start, and it voids the warranty. Back up your sounds and keep a copy of your stock firmware.

## Building

The source is in `source/`. With a copy of open-field:

```bash
cd source
bash build.sh /path/to/open-field
```

## License

See [LICENSE](LICENSE).
