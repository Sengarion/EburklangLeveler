# The optical model

Light in, conductance out, inside a feedback loop. Labels as in docs/CIRCUIT.md.

## The loop

With `x` the input at the unit's terminals, `u` the photocell's conductance times 28.8k (68k, 100k and 100k in parallel):

1. `a(u)`, `b(u)`: node voltages before and after R7, by Kirchhoff (*schematic*, R7 *fit*). `b` is the audio, `a` drives the sidechain.
2. `v = F{ k(PR) a(u) x }`: Peak Reduction's gain `k`, then a high-pass at 22 Hz, a shelf (above 121 Hz: 0.32 times) and a low-pass at
   9.5 kHz (*fit*).
3. `V = |v| / sqrt(1 + (v / D)^2)`: the driver valve's largest swing (*fit*).
4. `L = S exp(-8 / sqrt(V)) |w / v|`: the panel's light. The exponential is the usual law for electroluminescent panels (*theory*); `w` is
   `v` after a high-pass at 346 Hz, which dims the light at low frequencies (dependence: *specification*; shape: *fit*).
5. `u = cell(L)`, one of the models below, used for the next sample.

Panel and photocell each have a brightness law. Only the two together show in recordings, so `L` is "the conductance this light would
settle at", not a brightness. The number 8 is a unit: any other value gives the same model with rescaled gains.

## The four photocell models

| Model | Idea | Origin |
|---|---|---|
| **A** | One state, one attack and one release time | Baseline |
| **B** | Two-stage release in dB with a memory | LustreOpto's Fix/2A recovery without its fast peak branch; refitted |
| **C** | Recombination that speeds up with carrier density, and two linear traps | *Theory* in shape, *fit* in numbers |
| **D** | C with the slow trap replaced by four traps that can fill up | *Theory* in shape, *fit* in numbers. **The reference model** |

### Model D

```
free carriers    dn/dt  = k (R(L) - R(n)),   R(n) = n (1 + n / n0)^12 / tau,   k = 0.09 rising, 1 falling
quick trap       ds/dt  = (2.29 n - s) / (0.131 s filling, 0.011 s emptying)
trap ladder      dq_j/dt = c n (N_j - q_j) - q_j / t_j,   t_j = 0.022, 0.086, 0.34, 1.38 s,   N_j = 5.0, 1.8, 0.63, 0.22
conductance      u = n + s + q_0 + q_1 + q_2 + q_3
```

- **Two-stage release** isn't programmed in. Bright light decays fast because recombination speeds up with density; the ladder then
  releases ever more slowly.
- **Full traps** explain what the recordings show: the slow leftover is nearly the same after moderate and after heavy reduction.

What to be careful about:

- The exponent 12 sits at the limit the fit allowed. The data only say "very steep".
- `k` below 1 doesn't mean a slow attack: the steep recombination term makes up for it. In the predictions most of the reduction
  is there within about 10 ms.
- `n`, `s` and `q` are names for parts of a fitted curve. The recordings can't show that these processes happen in the cell.
- The slowest trap releases in 1.4 s. The manuals speak of up to 5 or even 15 s. The recordings end too early to tell.
- Once the traps are full, more exposure changes nothing. The reissue manual says long, bright exposure lengthens the release; model D
  only shows that for bursts shorter than about 0.3 s.
