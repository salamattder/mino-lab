<p align="center"><img src="docs/splash.png" width="240" alt="MINO-LAB: the minotaur"> <img src="docs/screen.png" width="240" alt="MINO-LAB: the maze, THE MAZE playing"></p>

# MINO-LAB

**A parallel generative synth for the M-VAVE FM-1, in a maze.** Inspired by Moog's Labyrinth: two oscillators, a
wavefolder and a filter side by side, and two generative sequencers that rewrite themselves as they play. On the
screen, the sequencers' steps are rooms in a labyrinth: Theseus walks SEQ 1's rooms on the way in, the Minotaur walks
SEQ 2's deeper inside, and a room CORRUPT rewrites flashes violet.

MINO-LAB is not affiliated with Moog Music or M-VAVE; Labyrinth is Moog's, FM-1 is M-VAVE's.

## The sound

| | |
| --- | --- |
| **VCO** | a sine, played by SEQ 1 (or the keys) |
| **MOD VCO** | a triangle, played by SEQ 2, or tracking the VCO (TRACK ON: harmonic FM, bells) |
| **FM** | through-zero linear FM of the VCO by the MOD VCO |
| **Mixer** | VCO, MOD VCO, ring modulation and noise, into a saturating mix |
| **Wavefolder** | FOLD and BIAS; EG1 and SEQ 1 fold it further |
| **Filter** | a 2-pole state-variable filter, LP morphing to BP, with resonance; EG1 and SEQ 2 sweep it |
| **Routing** | folder > filter, filter > folder, or parallel; BLEND mixes the two outputs |
| **Envelopes** | two decays: EG1 moves pitch, fold and cutoff, EG2 is the VCA (or the VCA OPEN: a drone) |
| **Sequencers** | 8 steps each (LENGTH 1-8), quantised over 1-5 octaves to 16 scales. CORRUPT rewrites a step's note as it plays; past half way it flips the rhythm too. TRIG mixes how hard each sequencer strikes the envelopes. CHAIN joins them into one walk of 16 steps |

## Playing it

| Control | What it does |
| --- | --- |
| **PLAY** | start / stop the sequencers |
| **Keys** | set the root (the sequences transpose); stopped, they play the voice |
| **OCT- / OCT+** | the keys' octave |
| **SELECT** | walk through the pages |
| **LFO / GLO / FX / EDIT / SEL / ENV / ARP** | the pages OSC, MIX, FOLD, FILTER, ROUTE, ENV, CLOCK |
| **SEQ** | SEQ 1's page, press again for SEQ 2's (it also picks the sequencer CORRUPT and BIT FLIP act on) |
| **KNOB 1-4** | the four values of the page |
| **ALGORITHM** | CORRUPT of the sequencer in hand, from any page |
| **REC** | BIT FLIP: the step playing now turns on or off |
| **HOME** (tap) | a new maze: new sequences, new walls |
| **HOME** (hold) | fm1-dock's picker |
| **PRESETS** | the sounds: 12 factory (F01-F12), 8 of your own (U1-U8) |
| **SAVE** | keep the sound and its sequences in a user slot (a factory sound goes to the first empty one) |

The pages:

| Page | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 |
| --- | --- | --- | --- | --- |
| OSC | PITCH | MOD (semitones) | FM | EG>PIT |
| MIX | VCO | MOD | RING | NOISE |
| FOLD | FOLD | BIAS | EG>FLD | S1>FLD |
| FILTER | CUTOFF | RESO | LP<>BP | EG>VCF |
| ROUTE | ROUTE | BLEND | S2>VCF | TRACK |
| ENV | DECAY1 | DECAY2 | TRIG (SEQ 1 ... SEQ 2) | VCA (EG / OPEN) |
| SEQ 1 | CORRUPT | LENGTH | RANGE (octaves) | SCALE |
| SEQ 2 | CORRUPT | LENGTH | RANGE | SCALE |
| CLOCK | TEMPO | RATE 2 (SEQ 2 against SEQ 1: /4 ... X4) | CHAIN | MIDI out |

The white keys' lights follow the sequencers: SEQ 1 on the lower octave, SEQ 2 above, a glow for a step that plays.

**MIDI**: notes in (any channel) set the root as the keys do. MIDI clock in drives the sequencers (Start, Stop,
Continue). With MIDI out ON, SEQ 1 plays out on channel 1 and SEQ 2 on channel 2: MINO-LAB sequences your other
synths.

**Factory sounds**: THE MAZE, BULL KICK, BRONZE BELLS, ELECTRIC BONGO, ARIADNE, FOLDED STONE, TORCHLIGHT (a drone),
DAEDALUS (CHAIN: 16 steps), THESEUS RUN, MAZE DRUMS, ALIEN TONES, DEEP DARK. Hear them:
[docs/mino-lab-factory-sounds.mp3](docs/mino-lab-factory-sounds.mp3) (rendered by the test bench).

<p align="center"><img src="docs/all-sounds.png" width="720" alt="the twelve factory sounds, each in its own maze"></p>

## Install

From the [FM-1 Firmware Hub](https://thefirmwarehub.com) (once listed), or with the `.fwsc` of a
[release](../../releases) in any FM-1 installer in Chrome or Edge. Installing firmware is at your own risk; the
update loader is in the package, so any other firmware, or M-VAVE's own, installs over it again. Holding OCT- while
switching on is fm1-dock's USB rescue.

## Build

MINO-LAB is an [fm1-dock](https://github.com/joakimeriksson/fm1-dock) module (`module/`), built as a solo
firmware on fm1-dock (in `fm1-dock/`, the parts the build uses, from a pinned commit: `fm1-dock/VENDORED.md`): its USB, update loader, rescue and screen driver are
fm1-dock's.

```sh
git clone <this repository>                 # fm1-dock/ is in it
fm1-dock/tools/get_toolchain.sh             # JieLi's Linux toolchain, as fm1-dock builds
./build.sh --release 0.1                    # -> build/mino-lab-0.1.fwsc, identity FM-1_96410
sh tests/run_host.sh                        # the module on this computer: screens, sound, sanitisers
```

A tag `vX.Y` builds the release on GitHub with the hub's shared workflow
([zvenson/fm1-build](https://github.com/zvenson/fm1-build)), which attests the package.

`tests/host.c` runs the module unchanged on a computer against a fake fm1-dock host: a script presses keys and turns
knobs, out come the screens (PNG), the sound (WAV) and the render's time per block. `tools/gen_sprites.py` makes
`module/sprites.h` from the pixel art (`assets/mino-lab.png` and the sprites drawn as text in it).

## Credits

- The minotaur on the splash screen: Chewie (`assets/mino-lab.png`).
- [fm1-dock](https://github.com/joakimeriksson/fm1-dock) by Joakim Eriksson, the platform MINO-LAB runs on, and
  through it Felucca and Dinghy (Leo Kuroshita, Hügelton Instruments) and SLOOP (isod89). Its font is theirs.
- The idea: Moog's Labyrinth (Moog Music). No code, sound or artwork of Moog's is in MINO-LAB.

GPL-3.0-only (LICENSE), as fm1-dock.
