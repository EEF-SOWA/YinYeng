# YANG even-path high-level decline: saturation, not an antiphase null

Date: 2026-09-29. Source: `0b89ee9`. This report answers the open question
left by item 3 of `docs/plans/2026-09-22-premium-sound-quality.md`: the odd
path's H3 dip was attributed to an antiphase null, and the even path's
high-level decline had not been separated into the same or a different
mechanism. It is an offline source/render result, not a listening verdict.

Conclusion: **a different mechanism.** The even path has no antiphase null.
Its second harmonic keeps one sign at every drive level and its decline is the
ordinary collapse of the residual's AC content as the drive saturates.

## Why phase decides it

A cancellation between two second-harmonic-producing terms drives the H2
phasor through zero: the magnitude reaches a minimum and the phase, referenced
to the fundamental's own multiple (2x for H2, 3x for H3, which cancels a fixed
path delay), flips by 180 degrees. Plain saturation keeps the sign fixed while
the magnitude decays. The odd path's null was reproduced earlier by a
memoryless expression, so the same test applied to the even residual is the
direct comparison.

Static analysis of both residuals, sine input of drive amplitude `a`, one
period resolved on 8192 points (`evidence/static-residuals.txt`):

| Drive `a` | even H2 dB | even H2 abs phase | odd H3 dB | odd H3 abs phase |
| ---: | ---: | ---: | ---: | ---: |
| 0.100 | -42.53 | 180.0 | -74.61 | 90.0 |
| 0.500 | -15.31 | 180.0 | -34.45 | 90.0 |
| 1.000 | -5.74 | 180.0 | -22.04 | 90.0 |
| 1.400 | -2.82 | 180.0 | -20.29 | 90.0 |
| 2.000 | **-1.60** | 180.0 | -27.65 | 90.0 |
| 2.500 | -1.82 | 180.0 | **-28.88** | **-90.0** |
| 4.000 | -4.10 | 180.0 | -13.17 | -90.0 |
| 10.000 | -11.31 | 180.0 | -8.24 | -90.0 |

The even residual (`1.5 tanh^2 + 0.5 tanh^4`) holds its H2 phase at exactly
180.0 degrees across a sixtyfold drive range while the magnitude peaks at
`a = 2.0` and then decays. The odd residual (`0.75 tanh^3 + 0.25 tanh^5`) does
the opposite: its H3 magnitude has a minimum at `a = 2.5` and the phase steps
from 90 to -90 degrees exactly there, then H3 grows back in the inverted phase.
That step is the null. The even path never produces one.

## Confirmation on the plug-in path

The renderer was driven directly so `--input-db` could be swept; the repo's
`_render` helper pins that switch at 0. YANG-only (`yin=0`, `yang=1`), 1 kHz,
48 kHz, quality High, auto gain off, and the phase referenced to twice the
fundamental's measured phase so a fixed path delay cancels exactly.
Shipped blend 0.35 (`evidence/yang-sweep-blend-035.txt`):

| Input dB | H2 rel dB | H4 rel dB | even H2+H4+H6+H8 dB | H2 phase deg | H4 phase deg |
| ---: | ---: | ---: | ---: | ---: | ---: |
| -12.0 | -47.03 | -59.24 | -46.72 | -367.2 | -545.6 |
| -6.0 | -30.86 | -41.33 | -30.45 | -366.9 | -546.1 |
| 0.0 | -20.84 | -27.11 | -19.92 | -366.7 | -548.3 |
| 6.0 | **-18.76** | -20.22 | -16.09 | -366.5 | -549.6 |
| 9.0 | -19.63 | **-19.56** | **-15.70** | -366.5 | -549.9 |
| 18.0 | -24.13 | -22.48 | -17.83 | -366.5 | -550.1 |
| 24.0 | -27.06 | -25.25 | -20.38 | -366.7 | -550.1 |
| 30.0 | -27.06 | -25.25 | -20.38 | -366.7 | -550.1 |

Every harmonic magnitude peaks and then declines while both phases stay put
inside a 0.7 degree band. The pure-polynomial build (blend 0.00,
`evidence/yang-sweep-blend-000.txt`) behaves identically, so the decline is
carried by the analytic residual itself and not by the WDF circuit blend.

## The decline is saturation, not the DC blocker

As the drive rises, `tanh` approaches a square wave, so `x^2` and `x^4` both
approach the constant 1 and the residual flattens toward a DC level. Its AC
content must therefore vanish. Subtracting the period mean changes nothing at
the H2 bin, which rules the DC blocker out as the cause, and the decay
continues monotonically to zero (`evidence/even-tail.txt`):

| Drive `a` | H2 dB | H4 dB | AC RMS dB |
| ---: | ---: | ---: | ---: |
| 2.0 | -1.60 | -10.71 | -4.07 |
| 8.0 | -9.44 | -10.18 | -6.88 |
| 32.0 | -21.30 | -21.35 | -12.46 |
| 256.0 | -39.35 | -39.35 | -21.37 |

Each doubling of the drive costs roughly 6 dB, the expected `1/a^2` fall of a
residual converging on a constant, and the harmonic magnitudes converge on the
total AC level. This is the intended behaviour of a saturating even stage, not
a defect.

## Protocol note and limits

The plan recorded the even path's peak at about +18 dB input. This protocol
puts the peak at +6 dB for H2 and +9 dB for the combined even energy, so the
two figures do not correspond and the older one should not be reused without
its own protocol. The likely cause is a different sweep axis or gain structure
rather than a change in behaviour, but that was not established here.

The YIN control run (`evidence/yin-control-blend-035.txt`) did not reproduce a
visible H3 null on the plug-in path: H3 sat at -34.74 dB at -12 dB input,
dipped to -43.02 dB at -6 dB, then rose to -9.59 dB and flattened from +24 dB
onward. Its relative phase stayed between -497.8 and -540.0 degrees, that is
between -138 and -180 degrees modulo 360, so it never left the negative
half-plane and showed no 180 degree step; the low-level end of that range is
the span where H3 sits near the noise floor. The odd-path null is reproduced
here only in the static model, which is what the comparison against the even
residual actually needs; a render-level reproduction of the odd null would need
the drive-depth axis the plan describes and remains open. Because
`--input-db` trims only the driven copy and leaves the dry branch at host
level, every relative figure above is a ratio to a constant dry fundamental.

Measurements are 48 kHz, offline, on the arm64 Release plug-in renderer. They
do not extend to listening, host load, or the installed binary.

## Consequence for the plan

Item 3 lists two levers for the odd path's null, moving it out of the used
range or changing the topology, and both act on the YIN branch. Neither applies
to YANG: there is no null to move, and the even path's decline is the normal
shape of a saturating stage. If the even path should hold its harmonic density
longer, the lever is the residual's saturation curve or the drive depth, not a
null fix. Nothing in the source was changed by this measurement.
