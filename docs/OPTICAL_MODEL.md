# The optical model

Light in, conductance out, inside a feedback loop. Labels as in docs/CIRCUIT.md.

## The loop

With `x` the input at the unit's terminals, `u` the photocell's conductance times 28.8k (68k, 100k and 100k in parallel):

1. `a(u)`, `b(u)`: node voltages before and after R7, by Kirchhoff (*schematic*, R7 *fit*). `b` is the audio, `a` drives the sidechain.
2. `v = F{ k(PR) a(u) x }`: Peak Reduction's gain `k`, then a high-pass at 21 Hz, a shelf (above 186 Hz: 0.72 times) and a low-pass at
   17 kHz (*fit*).
3. `V = v / (1 + (v / D)^4)^(1/4)`: the driver valve's largest swing (*fit*).
4. `f = V - p`, `i = A exp(-8 / sqrt(|f|))`, `A` = 1.7 one way and 1 / 1.7 the other (*fit*), `dp/dt = K i sign(f)`, `L = S i`: the panel, explained below (*theory* in shape, `K` and `S` *fit*).
5. `u = cell(L)`, one of the models below.
6. `u + 0.52 cbrt(u) |b x|` is what the audio meets: the cell conducts better under voltage (*measured* on the first unit, below). `x` is in units of
   digital full scale.

Panel and photocell each have a brightness law. Only the two together show in recordings, so `L` is "the conductance this light would
settle at", not a brightness. The number 8 is a unit: any other value gives the same model with rescaled gains.

### The panel

An electroluminescent panel is a capacitor filled with phosphor. The field `f` inside it drives charge through the phosphor, and the light is that
current. The moved charge `p` piles up at the insulating walls and works against the voltage, until the voltage turns; then it works with it.
The exponential is the usual law for such panels (freed, its exponent brought nothing). The charge leaks away with 3 s (*set*; anything
above 2 s does as well). That this happens in the units' panels is an explanation that fits, not something measured on a panel. One constant, `K` = 3.2 million per second, gives four things that the
recordings show:

- **Bass makes less light than treble** (the 1966 manual says so on page 4). Once the charge has caught up, the panel is dark until the voltage changes.
- **The first half wave after a pause gives about half the light of the next ones.** That is how the wait at sudden onsets was found: the recorded units hardly
  react to the first pulse of a drum hit and fully to the second, equally loud one.
- **Light while the voltage falls back.** An earlier version needed an unexplained factor of 5.8 for that.
- **The third harmonic in deep bass,** 7 dB too weak before, within 1 to 2 dB now.

It replaced a high-pass at 211 Hz and that factor, one constant for two, and it is better on all choice sets (docs/DEEP_REDUCTION.md). The
sidechain's own high-pass, which every earlier fit pushed to 0 Hz, now settles at 21 Hz (first unit) and 26 Hz (second) by itself.

**One way easier than the other.** With `A` the light flickers at the tone's own frequency too, not only at twice that, and this gives the second
harmonic: at Peak Reduction 8 to 10 it was 11 to 14 dB too weak and is now 3 to 4 dB off. `A` replaced an asymmetry of the driver valve, which came out at 1.0
as soon as both were free. Fitted separately, the two units gave 1.8 and 1.5, from either side of 1. Two sides of a phosphor layer that aren't alike are
the likely reason, not a proven one.

**The two units nearly agree on the sidechain.** `K` is shared. Fitted separately, the shelf came out at 188 and 199 Hz with 0.71 and 0.74, the driver's limit at 1.04 and 1.02. With
the old panel they had seemed to differ clearly in bass.

After the loop come the output amplifier and the unit's own frequency response (*measured*, docs/MEASUREMENTS.md).

Models A to D use an earlier form of steps 2 to 4 and no step 6 (`asInModelsAToD`), so that their results can be repeated.

## The five photocell models

| Model | Idea | Origin |
|---|---|---|
| **A** | One state, one attack and one release time | Baseline |
| **B** | Two-stage release in dB with a memory | LustreOpto's Fix/2A recovery without its fast peak branch; refitted |
| **C** | Recombination that speeds up with carrier density, and two linear traps | *Theory* in shape, *fit* in numbers |
| **D** | C with the slow trap replaced by four traps that can fill up | *Theory* in shape, *fit* in numbers |
| **E** | Trapped electrons don't conduct; they are taken from the free ones and given back | *Theory* in shape, *fit* in numbers. **The reference model** |

### Model E

```
free electrons   dn/dt   = R(L) - R(n) - sum_j ( c n (N_j - s_j) - s_j / t_j ),   R(n) = n (1 + n / 143) / 16 ms
slow traps       ds_j/dt = c n (N_j - s_j) - s_j / t_j,   c = 1.1 per s,   t_j = 0.28, 1.1, 4.4 s,   N_j = 11 each
middle trap      the same with c = 3.6 per s, t = 42 ms, N = 11
fast trap        the same with c = 1470 per s, t = 2.8 ms, N = 4.3
gain in light    dm/dt   = (0.22 n - m) / 0.40 s,   never above its target
quick part       dq/dt   = (0.0014 L^2 - q) / 0.28 ms
conductance      u = n + m + q
```

- **R(n) is the textbook's:** electrons recombine alone or in pairs. Model D needed the 13th power of the density for the same job.
- **Attack and release obey one law.** Empty traps swallow electrons first, so the first response after silence is slower; full traps hand
  theirs back ever more slowly, and that is the two-stage release.
- **The fast trap** catches the first few milliseconds of light and lets go again just as quickly. Without it the held-out error is
  0.02 dB higher.
- **The middle trap** (added last) empties in 42 ms, between the fast one and the ladder, and catches more eagerly than the ladder does. With it the ladder moves to slower times. Held-out errors
  fall from 0.296 to 0.291 dB on the first unit and from 0.206 to 0.201 on the second. A ladder of four equal traps with a sloping capture
  doesn't do the same job: its fit stopped earlier, at 0.247 against 0.240 dB on the material it was fitted to.
- **What the two units share.** Given its own copy of a constant, the second unit wanted a different value for only two things: how fast and how
  much the slow traps catch, and R7. Decay, density, `m`, the fast trap and the panel came out alike or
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
- **Heavy settings:** what flicker leaves unexplained behaves like a small part of the cell that answers in 0.1 to 0.5 ms. That is the quick part above.
  It doesn't help on the second unit either and is off there.

## What to be careful about

- `n`, `s`, `m` and `q` are names for parts of a fitted curve. The recordings can't show that these processes happen in the cell.
- Several constants trade against each other. Between two fits of nearly equal error, density and `m` changed by half or more.
- The slowest trap releases in about 4.4 s, before the middle trap was added in 1.5 s: nearly the same scores, so the recordings hardly tell. The manuals
  speak of up to 5 or even 15 s.
- Once the traps are full, more exposure changes nothing. The reissue manual says long, bright exposure lengthens the release; model E
  only shows that for bursts shorter than about 0.3 s.
