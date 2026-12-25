# DYNAMIX

A physical modeling drum synth for the OP-1 field, in the drum engine list.

![DYNAMIX](dynamix.png)

Each sound is built from a tone, a noise and a click, with EQ, distortion and settings of its own on every key. It comes with drum kits, melodic kits and a kit editor. The different wave models make it very versatile.

**Beta.** Please report what breaks under this repository's Issues.

## Install

You need an OP-1 field on OS 1.7.3 with [open-field](https://lap0573.github.io/open-field/). Add **dynamix** on the install page, then pick **dynamix** in the drum engine list.

## Using it

- The pages along the top: **TONE**, **BEND+NOISE**, **CLICK**, **MIX/EQ/DIST** and **KIT**.
- The four knobs change the four settings shown; hold `shift` for the lower row.
- **Kits:** press the yellow knob for the list. Yellow loads, blue cancels. Loading a new kit clears your edits.
- **Your own kit:** choose **<EMPTY>**, then use the **KIT** page to pick sounds from other kits and put them on keys.

## About the sound

DYNAMIX was modeled after the Nord Drum 3P, and its sounds start from that instrument's panel settings. It contains no samples.

## Please note

**Unofficial.** DYNAMIX is an independent project. Teenage Engineering did not make it and does not endorse or support it, and it has no affiliation with them. "OP-1 field" and "Teenage Engineering" are named only to say which hardware it runs on; the trademarks belong to their owners.

**You use it at your own risk.** DYNAMIX needs open-field, which changes the OP-1 field's firmware. That can leave a unit unable to start, and it voids the warranty. Back up your sounds and keep a copy of your stock firmware.

**Not a Clavia product.** DYNAMIX is not made, approved or supported by Clavia DMI AB. Nord and Nord Drum are their trademarks.

## Building

The source is in `source/`. With a copy of open-field:

```bash
cd source
bash build.sh /path/to/open-field
```

## License

See [LICENSE](LICENSE).
