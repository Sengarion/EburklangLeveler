# The optical model

Light in, conductance out, inside a feedback loop. Labels as in docs/CIRCUIT.md.

## The loop

With `x` the input at the unit's terminals, `u` the photocell's conductance times 28.8k (68k, 100k and 100k in parallel):

1. `a(u)`, `b(u)`: node voltages before and after R7, by Kirchhoff (*schematic*, R7 *fit*). `b` is the audio, `a` drives the sidechain.
2. `v = F{ k(PR) a(u) x }`: Peak Reduction's gain `k`, a treble lift around 5.3 kHz (up to 1.53 times: corner *schematic*, size *fit*), then a high-pass at
   20 Hz, a shelf (above 242 Hz: 0.72 times) and a low-pass at 7.6 kHz (*fit*).
3. `V = v / (1 + |v / D|^2.4)^(1/2.4)`: the driver valve's largest swing and how gradually it is reached (*fit*).
4. `f = V - p`, `i = A exp(-8 / sqrt(|f|))`, `A` = 2.7 one way and 1 / 2.7 the other (*fit*), `dp/dt = K i sign(f)`, `L = S i`: the panel, explained below (*theory* in shape, `K` and `S` *fit*).
5. `u = cell(L)`, one of the models below.
6. `u + 0.52 cbrt(u) |b x|` is what the audio meets: the cell conducts better under voltage (*measured* on the first unit, below). `x` is in units of
   digital full scale.

Panel and photocell each have a brightness law. Only the two together show in recordings, so `L` is "the conductance this light would
settle at", not a brightness. The number 8 is a unit: any other value gives the same model with rescaled gains.

### The panel

An electroluminescent panel is a capacitor filled with phosphor. The field `f` inside it drives charge through the phosphor, and the light is that
current. The moved charge `p` piles up at the insulating walls and works against the voltage, until the voltage turns; then it works with it.
The exponential is the usual law for such panels (freed, its exponent brought nothing). The charge leaks away with 3 s (*set*; anything
above 2 s does as well). That this happens in the units' panels is an explanation that fits, not something measured on a panel. One constant, `K` = 14 million per second, gives four things that the
recordings show:

- **Bass makes less light than treble** (the 1966 manual says so on page 4). Once the charge has caught up, the panel is dark until the voltage changes.
- **The first half wave after a pause gives about half the light of the next ones.** That is how the wait at sudden onsets was found: the recorded units hardly
  react to the first pulse of a drum hit and fully to the second, equally loud one.
- **Light while the voltage falls back.** An earlier version needed an unexplained factor of 5.8 for that.
- **The third harmonic in deep bass,** 7 dB too weak before, within 1 to 2 dB now.

It replaced a high-pass at 211 Hz and that factor, one constant for two, and it is better on all choice sets (docs/DEEP_REDUCTION.md). The
sidechain's own high-pass, which every earlier fit pushed to 0 Hz, now settles at 20 Hz (first unit) and 26 Hz (second) by itself.

**One way easier than the other.** With `A` the light flickers at the tone's own frequency too, not only at twice that, and this gives the second
harmonic: at Peak Reduction 8 to 10 it was 11 to 14 dB too weak and is now 3 to 4 dB off (computed with the output amplifier). `A` replaced an asymmetry of the driver valve, which came out at 1.0
as soon as both were free. Fitted separately, the two units gave 1.8 and 1.5, from either side of 1. Two sides of a phosphor layer that aren't alike are
the likely reason, not a proven one.

**The two units nearly agree on the sidechain.** `K` is shared. Fitted separately, the shelf came out at 242 and 237 Hz with 0.72 and 0.72, the driver's limit at 0.82 and 0.93, the low-pass at 7.6 and 9.6 kHz. With
the old panel they had seemed to differ clearly in bass.

**The treble lift** is the first sidechain valve's cathode capacitor: C8 (0.03 uF) across R31 (1k) takes the valve's own feedback away above
5305 Hz (*schematic*). Left free, the corner came out at 5175 Hz on its own, so the schematic's value is set. The size is fitted; it follows what the drawing predicts with
typical data for that valve up to about 7 kHz (2.1 dB against 2.0 at 5 kHz) and stays below it higher up (3.1 against 4.4 dB at 10 kHz).

After the loop come the output amplifier and the unit's own frequency response (*measured*, docs/MEASUREMENTS.md).

Models A to D use an earlier form of steps 2 to 4 and no step 6 (`asInModelsAToD`), so that their results can be repeated.

## The five photocell models

| Model | Idea | Origin |
|---|---|---|
| **A** | One state, one attack and one release time | Baseline |
| **B** | Two-stage release in dB with a memory | Eburklang Opto's Fix/2A recovery without its fast peak branch; refitted |
| **C** | Recombination that speeds up with carrier density, and two linear traps | *Theory* in shape, *fit* in numbers |
| **D** | C with the slow trap replaced by four traps that can fill up | *Theory* in shape, *fit* in numbers |
| **E** | Trapped electrons don't conduct; they are taken from the free ones and given back | *Theory* in shape, *fit* in numbers. **The reference model** |

### Model E

```
mobile electrons dM/dt   = (L - n) / 14 ms - sum_j ( c n (N_j - s_j) - s_j / t_j )
free and bound   M       = n + 5.2 n / (n + 0.23)
slow traps       ds_j/dt = c n (N_j - s_j) - s_j / t_j,   c = 2.4 per s,   t_j = 0.29, 1.1, 4.6 s,   N_j = 8.3 each
middle trap      the same with c = 4.4 per s, t = 30 ms, N = 16
gain in light    dm/dt   = (0.23 n - m) / 2.8 s,   never above its target
quick part       dq/dt   = (0.0040 L n - q) / 0.30 ms
conductance      u = n + m + q
```

- **Free electrons recombine one by one,** the simplest law there is. Model D needed the 13th power of the density for the same job, and until the driver's knee was
  fitted model E had a term for recombination in pairs. That term then fitted itself away.
- **Attack and release obey one law.** Empty traps swallow electrons first, so the first response after silence is slower; full traps hand
  theirs back ever more slowly, and that is the two-stage release.
- **The bound electrons** are one more store, so quick that it is always in balance with the free ones. It takes nearly all of the first electrons, so a dark cell hardly answers
  until it is full. It began as a trap with a time of its own; the fit made that shorter and shorter, down to every limit it was given.
- **The middle trap** empties in 30 ms, much faster than the ladder, and catches more eagerly than the ladder does. With it the ladder moves to slower times. Held-out errors
  fell from 0.296 to 0.291 dB on the first unit and from 0.206 to 0.201 on the second. A ladder of four equal traps with a sloping capture
  doesn't do the same job: its fit stopped earlier, at 0.247 against 0.240 dB on the material it was fitted to.
- **After long darkness** both units need up to a second of music before they reach heavy reduction. In the fitting tool a deep trap stands for that (c = 1.7 per s, N = 41, never emptying). The plugin
  leaves it out: it behaves like a unit that has been playing. So the very first loud second after minutes of silence is reduced more than on the hardware, by 2.5 to 4 dB at Peak Reduction 9 and 10.
- **What the two units share.** Given its own copy of a constant, the second unit wanted a different value for only two things: how fast and how
  much the slow traps catch, and R7. Decay, `m`, the bound electrons and the panel came out alike or
  are shared at no cost.
- It is better than model D on every training score, and it has only a few more constants in the cell.

### Model D

```
free carriers    dn/dt  = k (R(L) - R(n)),   R(n) = n (1 + n / n0)^12 / tau,   k = 0.09 rising, 1 falling
quick trap       ds/dt  = (2.29 n - s) / (0.131 s filling, 0.011 s emptying)
trap ladder      dq_j/dt = c n (N_j - q_j) - q_j / t_j,   t_j = 0.022, 0.086, 0.34, 1.38 s,   N_j = 5.0, 1.8, 0.63, 0.22
conductance      u = n + s + q_0 + q_1 + q_2 + q_3
```

## What the distortion shows (*measured*, first unit)

The sweeps' third harmonic was compared with the recording in size **and phase** (`tools/dataset/harmonics.py`).

- **Peak Reduction 2 to 5:** the harmonic lies at 170 to 180 degrees at every frequency from 300 Hz to 1.8 kHz: the cell conducts better exactly when the voltage
  across it is highest, without delay. Flickering light can't do that; it lags and fades with frequency. Dividing the uncompressed recording by the
  compressed one shows the same directly: at position 2 and 59 Hz the conductance is about 0.007 at the peaks and 0.002 to 0.004 near the zero
  crossings.
- One constant in `cbrt(u) |v|` matches it over positions, levels and frequencies. On that unit's **music**, which played no part in
  this, it lowers the waveform difference from -43.0 to -48.6 dB at position 2 and from -34.9 to -39.3 dB at position 3.
  These two were measured with `sqrt(u)`, the first guess. Left free, the exponents came out at 0.32 and 1.02, so it is now the cube root: levels unchanged, the third
  harmonic at positions 2 and 3 off by 3.3 and 1.7 dB instead of 6.4 and 4.1.
- **The second unit doesn't do this.** On its music the best constant is zero, and half the first unit's value already costs up to
  1.8 dB, where it would show most. So this belongs to a unit, not to the circuit.
- **Heavy settings:** what flicker leaves unexplained behaves like a small part of the cell that answers within a millisecond. That is the quick part above:
  the electrons that are already free conduct better while light falls on them. A first version followed the light alone, squared. It fitted these tones as well, but it also
  reacted to the first instant of a sudden sound, which the recorded cell doesn't.
  It doesn't help on the second unit either and is off there.

## What to be careful about

- `n`, `s`, `m` and `q` are names for parts of a fitted curve. The recordings can't show that these processes happen in the cell.
- Several constants trade against each other. Between two fits of nearly equal error, `m` and its time changed several times over.
- The slowest trap releases in about 4.6 s; it was 5.5 s a few fits earlier and 1.5 s before the middle trap was added: nearly the same scores, so the recordings hardly tell. The manuals
  speak of up to 5 or even 15 s.
- Once the traps are full, more exposure changes nothing. The reissue manual says long, bright exposure lengthens the release; model E
  only shows that for bursts shorter than about 0.3 s.
