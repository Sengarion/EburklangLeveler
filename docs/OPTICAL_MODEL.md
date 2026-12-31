# The optical model

Light in, conductance out, inside a feedback loop. Labels as in docs/CIRCUIT.md.

## The loop

With `x` the input at the unit's terminals, `u` the photocell's conductance times 28.8k (68k, 100k and 100k in parallel):

1. `a(u)`, `b(u)`: node voltages before and after R7, by Kirchhoff (*schematic*, R7 *fit*). `b` is the audio, `a` drives the sidechain.
2. `v = F{ k(PR) a(u) x }`: Peak Reduction's gain `k`, then a high-pass at 4 Hz (*set*, see below), a shelf (above 164 Hz: 0.54
   times) and a low-pass at 17 kHz (*fit*).
3. `V = |v| / (1 + (v / D)^4)^(1/4)`: the driver valve's largest swing, 1.05 times as far up as down (*fit*).
4. `L = S exp(-8 / sqrt(V)) |w / V|`: the panel's light. The exponential is the usual law for electroluminescent panels (*theory*; freed, its
   exponent came out at 0.50 to 0.52 for theory's 0.5). `w` is the limited voltage after a high-pass at 211 Hz, which dims the light at low
   frequencies (dependence: *specification*; shape: *fit*). While the voltage falls back towards zero the light counts 5.8 times (*fit*,
   unexplained).
5. `u = cell(L)`, one of the models below.
6. `u + 0.69 sqrt(u) |b x|` is what the audio meets: the cell conducts better under voltage (*measured* on the first unit, below). `x` is in units of
   digital full scale.

Panel and photocell each have a brightness law. Only the two together show in recordings, so `L` is "the conductance this light would
settle at", not a brightness. The number 8 is a unit: any other value gives the same model with rescaled gains.

The fit has no use for the high-pass and would push it towards 0 Hz, where the loop feeds its own even harmonics back as DC. It is set to
4 Hz; anything from 1 to 8 Hz costs nothing in level.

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
free electrons   dn/dt   = R(L) - R(n) - sum_j ( c n (N_j - s_j) - s_j / t_j ),   R(n) = n (1 + n / 22) / 21 ms
slow traps       ds_j/dt = c n (N_j - s_j) - s_j / t_j,   c = 3.7 per s,   t_j = 0.071, 0.28, 1.1 s,   N_j = 5.6 each
fast trap        the same with c = 1110 per s, t = 6.6 ms, N = 2.8
gain in light    dm/dt   = (0.39 n - m) / 0.19 s,   never above its target
quick part       dq/dt   = (0.0021 L^2 - q) / 0.12 ms
conductance      u = n + m + q
```

- **R(n) is the textbook's:** electrons recombine alone or in pairs. Model D needed the 13th power of the density for the same job.
- **Attack and release obey one law.** Empty traps swallow electrons first, so the first response after silence is slower; full traps hand
  theirs back ever more slowly, and that is the two-stage release.
- **The fast trap** catches the first few milliseconds of light and lets go again just as quickly. It took a fifth off the error at sudden
  onsets on the first unit's recordings.
- **What the two units share.** Given its own copy of a constant, the second unit wanted a different value for only two things: how fast and how
  much the slow traps catch, and R7. Decay, density, `m`, the fast trap and the light law came out alike without being forced to, the
  traps' time constants within 1 %.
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
- One constant in `sqrt(u) |v|` matches it over positions, levels and frequencies. On that unit's **music**, which played no part in
  this, it lowers the waveform difference from -43.0 to -48.6 dB at position 2 and from -34.9 to -39.3 dB at position 3.
- **The second unit doesn't do this.** On its music the best constant is zero, and half the first unit's value already costs up to
  1.8 dB, where it would show most. So this belongs to a unit, not to the circuit.
- **Heavy settings:** what flicker leaves unexplained behaves like a small part of the cell that answers in 0.1 to 0.3 ms. That is the quick part above.
  It doesn't help on the second unit either and is off there.

## What to be careful about

- `n`, `s`, `m` and `q` are names for parts of a fitted curve. The recordings can't show that these processes happen in the cell.
- Several constants trade against each other. Between two fits of nearly equal error, density and `m` changed by half or more.
- The slowest trap releases in about 1 s. The manuals speak of up to 5 or even 15 s. The recordings end too early to tell.
- Once the traps are full, more exposure changes nothing. The reissue manual says long, bright exposure lengthens the release; model E
  only shows that for bursts shorter than about 0.3 s.
