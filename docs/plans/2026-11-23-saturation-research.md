# YinYeng saturation research report (research lane, 2026-11-23)

## Answer
- The most musical results come from smooth curves whose harmonics fall off steadily. They avoid kinks and hard knees, which GedLee and Shorter weighting both penalise.
- Program-dependent compression should come from a sign-blind detector driving the gain. Tape-like frequency dependence should come from linear emphasis and loss filters wrapped around a symmetric nonlinearity.
- The YIN=odd / YANG=even split survives every one of these techniques if four rules hold:
  1. Odd paths use sign-equivariant operators.
  2. Even paths are functions of x² or |x|.
  3. Bias is projected after use, never left in the signal.
  4. Nothing nonlinear runs after the sum without being accounted for.
- YinYeng already has ADAA-1/2, a push-pull triode with grid-bias memory, the WDF diode even stage, a flux integrator and a tanh tape stage. The ranked shortlist at the end is therefore deltas against the current code, not a from-scratch list.

## 1. Symmetry rules that keep the concept unmistakable (derived, applies to every section)
- **Static odd path.** f(-x) = -f(x) gives odd harmonics only on a sine. On a two-tone input it gives only products m·f1 + n·f2 with m+n odd.
- **Static even path.** f(-x) = f(x) gives even harmonics plus DC. Two-tone products have m+n even, which includes the difference tone f2-f1 and DC.
- **Composition and linear filters.**
  - odd∘odd = odd.
  - anything∘even = even, so YANG can keep any shaper (an odd one included) after its even core.
  - Linear filters preserve both parities. That covers emphasis, head bump, gap loss and DC blocking.
- **Stateful odd path.** The test is S[-x] = -S[x]. Jiles-Atherton (JA) hysteresis and symmetric WDF circuits pass it if they start from the zero state with symmetric parameters.
- **Stateful even path.** Feed the circuit g(|x|) or g(x²). AnalogEvenStage already does this. Running two instances on ±x and averaging also works.
- **Bias.** f(x+b) is neither even nor odd, so a lane claim that envelope bias is "fine on the even path" is wrong. The constraint-respecting recipe is bias, then project:
  - YANG: y = ½[g(x+b) + g(-x+b)] - g(b)
  - YIN: y = ½[g(x+b) - g(-x+b)]
  - The bias then shapes the curve's character (knee position, order mix) without leaking the wrong parity.
- **Envelope-controlled drive.** It is symmetry-safe if the detector is sign-blind (|x|, x², RMS), because env[-x] = env[x]. So y = f(g(env)·x)/g(env) stays odd or even. This is the legal way to get "natural compression" on both paths.
- **YANG compression must come from gain.** An even static function of a sine has no fundamental, so a curve alone cannot compress YANG. A sign-blind detector driving the gain does it.
- **Post-sum nonlinearities blur parity.** Any odd shaper after YIN+YANG are summed generates cross terms: e·o products are odd, e² products are even. The current output "tape" stage (0.8·tanh, active when output gain > 0 dB, ARCHITECTURE.md) is such a stage. Either accept it as a master colour or move it in-path.
- **What the tests enforce.** The contract is spectral, not sign-flip.
  - YIN: h2 < 0.0056·f0, about -45 dBc. The comment notes a triode stray even floor near -59 dBc (Tests/DSPTests.cpp:300-327).
  - YANG: h2 > 2·h3 (Tests/DSPTests.cpp:330-346).
  - Stateful odd models only need to meet that spectral floor. Adding a sign-flip test S[-x] + S[x] ≈ 0 would make the guarantee structural.

## 2. Techniques

### 2.1 Static waveshapers
- **tanh, odd.**
  - Sound: smooth, classic warm-to-dense. Its harmonics decay monotonically at low drive.
  - Cost: fast approximations are cheap.
  - ADAA: F1 = ln cosh, with the overflow-safe form |x| + log1p(e^{-2|x|}) - ln2. F2 needs the dilogarithm Li2, which is expensive; chowdsp appears to use a lookup table (it takes a cache with defaults range 10 and N = 2^18) [aa lane; https://ccrma.stanford.edu/~jatin/chowdsp/chowdsp_utils/classchowdsp_1_1ADAATanhClipper.html].
- **x/√(1+x²), odd (Vicanek).**
  - It sounds no different from tanh in harmonic content.
  - F = √(1+x²), which is cheap and has no ill-conditioning trouble. It is the cheapest ADAA-friendly sigmoid [https://vicanek.de/articles/AADistortion.pdf, rev. 2024-09].
- **Cubic soft clip, odd.** f = x - x³/3 for |x| ≤ 1, otherwise ±2/3. It is cheap and the knee is C1 [https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html].
- **Rational shaper, odd (de Jong, 2002).** f = x(|x|+a)/(x² + (a-1)|x| + 1). One divide; it overshoots to about 1.2 at a=1 [https://www.musicdsp.org/en/latest/Effects/41-waveshaper.html].
- **Polynomial and Chebyshev.**
  - T_n(cos θ) = cos nθ, so Σ c_n T_n gives exact harmonic amplitudes, but only for a full-scale sine.
  - At other levels the balance shifts, and music adds intermodulation (IMD).
  - Odd n gives odd functions and even n gives even functions, so the family maps directly onto YIN and YANG [https://www.kvraudio.com/forum/viewtopic.php?t=70372; Squinky docs, snippet only].
  - Aliasing is bounded: the output bandwidth is N·f.
  - YinYeng history: driven raw Chebyshev linear terms once cancelled the fundamental at medium level. That was fixed in Phase 1 (/Users/sungha/dev/YinYeng/docs/harmonic-engine-v2/PROGRESS.md).
  - Inference: envelope-normalised Chebyshev, y = A·Σ c_n T_n(x/A) with A a sign-blind peak follower, would give level-independent ratios. It needs a clamp when x/A > 1.
- **Asymmetric or biased curves.**
  - A square-law term αx² adds only H2 on a sine, plus DC [https://ccrma.stanford.edu/~jos/pasp/Enhancing_Even_Harmonics.html].
  - Prior local work found that any bias rectifies into DC, measured at -0.13 to -0.43 on a biased tanh, so a DC blocker is mandatory. It also found the blocker corner matters: 5 Hz rather than 18 Hz to protect the low end (/Users/sungha/dev/audio/knowledge/dsp-patterns/asymmetric-saturation-dc-and-adaa-decision.md).
- **Pure-even generators.**
  - |x| has a kink. On a sine its even harmonics decay only about as 1/n², so it is bright, aliases badly and sounds octave-up [https://www.airwindows.com/guitar-full-wave-rectification/, snippet only].
  - x² is pure H2.
  - √(x²+ε²) - ε is a smooth soft rectifier; HarmonicEngine already uses it as evenUpper. ln cosh(x) is another (~x²/2 small, ~|x| large).
  - Of these, x² and the soft rectifiers make the "beautiful" even family.
- **Airwindows (MIT, 1292 stars, pushed 2026-11-21).** Read from source:
  - Tube, Density and PurestDrive are all odd curves (sin-fold, x - x^{N+1}/(N+1) with odd mirroring, and x + a(sin x - x)).
  - ToTape9 is an odd polynomial to x¹¹ approximating sin, plus head bump and pre/post-darkening lowpasses that tame aliasing [https://github.com/airwindows/airwindows; https://www.airwindows.com/totape9/].
  - All of them fit YIN.

### 2.2 Tube and triode
- **Koren triode.**
  - E1 = (Vp/Kp)·ln(1 + exp(Kp(1/μ + Vg/√(Kvb + Vp²)))), Ip = E1^EX/Kg1.
  - 12AX7 parameters: μ=100, EX=1.4, Kg1=1060, Kp=600, Kvb=300.
  - Grid current is modelled as a 2 kΩ resistor plus a diode to the cathode [https://www.normankoren.com/Audio/Tubemodspice_article_2.html].
  - Cost is a log, an exp and a pow per sample plus a load-line solve. As a table it is cheap.
- **Push-pull versus single-ended.**
  - Push-pull cancels even orders, so push-pull = odd projection ½[g(x) - g(-x)]. Single-ended stages are dominated by H2 [r-type.org, sound-au.com snippets; Macak & Schimmel DAFx-11 https://www.dafx.de/paper-archive/2011/Papers/05_e.pdf].
  - YIN fit: the odd part of the Koren curve. YANG fit: the even part of the biased Koren curve, using the §1 recipe.
  - Grid current and blocking or bias shift are asymmetric on transients. Use them only through projection, or as a symmetric "sag", meaning a gain drop from a sign-blind envelope.
  - YinYeng already does the projected version. Its grid-bias memory (1.5/140 ms, depth 0.30) feeds an exact odd projection ½[tanh(k(x+b)) - tanh(k(b-x))] (/Users/sungha/dev/YinYeng/Source/DSP/HarmonicEngine.cpp:740-797).
  - The YANG bias follower scales the circuit drive gain rather than adding an offset, so it stays even (HarmonicEngine.cpp:937-971).
- **Survey.** Pakarinen & Yeh 2009, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar Amplifiers", Computer Music Journal 33(2):85-100 [https://muse.jhu.edu/article/266412].

### 2.3 Diode and WDF circuits
- **Library.** chowdsp_wdf: header-only, BSD-3, 200 stars, pushed 2026-07-03. It offers Wright-Omega diode models (D'Angelo) as well as Newton-solved ones. The AnalogEvenStage.cpp comments describe the shipped stage's Newton solver flooring at about 1e-9. The library is used in BYOD and ChowCentaur [https://github.com/Chowdhury-DSP/chowdsp_wdf; Chowdhury arXiv:2210.12554].
- **References.** Yeh & Smith DAFx-08; Werner, Nangia, Smith & Abel DAFx-15 (multiport nonlinearities); Werner PhD, Stanford 2016.
- **Fit.** Asymmetric by nature, so YANG needs the |x| or two-instance projection. YIN needs an antiparallel diode pair, which is symmetric.
- **Latency.** 0. Aliasing: the same as the static curve, so it relies on oversampling.

### 2.4 Transformer
- **Physics.** Flux ∝ ∫v dt, so bass saturates first. Holters & Zölzer DAFx-16 put JA in time-domain ODE form: at 100 Hz the core saturates strongly, at 1 kHz it is nearly linear [https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_jamodel_DAFx16.pdf].
- **Measurements.** Hysteresis distortion appears only below about 150 Hz (Macak & Schimmel DAFx-11). De Paiva et al., EURASIP 2011, report below 100 Hz and below 30 Hz for two units [https://www.researchgate.net/publication/220057543, summary only].
- **Fit.** YIN, because symmetric hysteresis is half-wave symmetric.
- **Local reference.** Fullteq's transformer hysteresis covers pitch-tracked loop width, a separate HF iron-loss path, and band-linked core drive (/Users/sungha/dev/audio/knowledge/dsp-patterns/pultec-turnover-and-iron-core-hysteresis.md).

### 2.5 Tape (Chowdhury, "Real-time physical modelling for analog tape machines", DAFx-19)
- **Hysteresis core.** dM/dH = [(1-c)δM(Man-M)] / [(1-c)δS·k - α(Man-M)] + c·dMan/dH, with Man = Ms·L((H+αM)/a) and L the Langevin function.
  - The paper solves it with RK4, a trapezoidal Ḣ and a half-sample interpolation.
  - Cheap tricks: L(x) ≈ x/3 for small x, and continued-fraction coth.
  - Lower-order implicit methods went unstable at high frequency [https://www.dafx.de/paper-archive/2019/DAFx2019_paper_3.pdf].
- **Bias.** It is HF AC bias, 55 kHz in the paper, which needs about 16x oversampling. Underbias gives a deadzone, overbias gives saturation.
  - A practical plugin can leave out literal bias. ChowTape ships RK2, RK4 and NR4/NR8 solvers, with RK2 for tracks and higher orders for busses [https://chowdsp.com/manuals/ChowTapeManual.pdf].
- **Losses and frequency shaping.**
  - Spacing, thickness and gap losses: V0·e^{-kd}·(1 - e^{-kδ})/(kδ)·sinc(kg/2), with k = 2πf/v. The paper builds them as a 100-tap FIR, which costs 49.5 samples of latency at the oversampled rate if linear phase. A minimum-phase IIR fit costs 0.
  - Head bump is a low resonance.
  - The chain is pre-emphasis → hysteresis → exact inverse de-emphasis.
- **Natural compression.** It comes from three things:
  1. The hysteresis curve flattening.
  2. Level-dependent HF self-erasure. Gap loss does not depend on level [u-he Satin guide, https://u-he.com/products/satin/].
  3. HF saturating earlier than mids, effectively adaptive bias [https://en.wikipedia.org/wiki/Adaptive_biasing].
- **Cost.** A port runs the hysteresis 4-9 times per sample [https://github.com/jmdeejay/AnalogTapeModel].
- **Licence.** AnalogTapeModel is GPL-3.0 (1465 stars). Reimplement from the paper, not the code. The local Silk repo (Rust JA tape, /Users/sungha/dev/silk) is a clean in-house reference.
- **Parity caveat.** JA is sign-equivariant from the zero state. Remanence left after an asymmetric transient produces transient even content. A slow demagnetising leak of M toward 0 bounds it.

### 2.6 Dynamic / program-dependent saturation
- **Commercial examples.** Ableton Dynamic Tube modulates bias with an envelope; positive amount = louder gets dirtier [https://www.ableton.com/en/manual/live-audio-effect-reference/]. AudioThing Wave Box routes a follower to bias, curve or ceiling.
- **YinYeng fit.**
  - The envelope must drive gain or curve coefficients, never a raw bias.
  - Attack/release, drive smoothing separate from the audio path, and anti-pumping are inference only. No source was found.
  - YinYeng already has 2/80 ms density envelopes, a bias follower and 5/150 ms tape HF loss.
  - What is missing is level-dependent harmonic balance: near-pure H3 or H2 at low level, with higher orders arriving gradually and in monotonic order as level rises.

### 2.7 Antialiasing
- **ADAA latency and fallbacks.**
  - ADAA1: y = (F(x_n) - F(x_{n-1}))/(x_n - x_{n-1}). It adds 0.5 sample of latency and a cos(πf/fs) droop. Fallback: f(midpoint) when |Δx| < ~1e-5.
  - ADAA2: 1 sample of latency. It has a second 0/0 case when x_n ≈ x_{n-2}. Use double precision [Parker, Zavalishin & Le Bivic DAFx-16 https://dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf; Bilbao, Esqueda, Parker & Välimäki IEEE SPL 2017; https://faustlibraries.grame.fr/libs/aanl/].
- **Oversampling.** Alone it gains only about 6 dB per doubling on a hard-driven 1/f spectrum. ADAA1 plus 4x oversampling is "practically a non-issue" even for hard clip [Vicanek].
- **ADAA-LUT** (Gabrielli & Squartini, DAFx25) tabulates F1 for curves with no closed form [https://dafx25.dii.univpm.it/wp-content/uploads/2025/08/DAFx25_paper_30.pdf]. Silk already does this, with its F1 table built as the cumulative integral of the curve.
- **Symmetry.** f odd → F even → the ADAA1 output stays odd, and vice versa, so ADAA is symmetry-safe.
- **Time-varying curves.** Evaluate F at both points with the current parameters (local note).
- **JUCE oversampling.** FIR equiripple is linear phase with the most latency. Polyphase IIR has minimal latency but phase error near Nyquist. Report the latency from getLatencyInSamples() [juce_Oversampling.h].

## 3. Psychoacoustics (honest status)
- **GedLee Gm** (Geddes & Lee, "Auditory Perception of Nonlinear Distortion", AES 115th Conv., 2003, preprint 5891).
  - The authors report r = 0.95 against listener ratings.
  - Formula, per secondary sources (josephcrowe.com, Virtins manual): Gm = √∫[T''(x)]²cos²(πx/2)dx.
  - It penalises curvature, so higher orders weigh n(n-1). The cos² term weights low signal levels.
  - Thresholds: Gm < 1 inaudible, < 3 barely audible.
  - The same THD can score 2.2 or 0.9 depending on phase [https://josephcrowe.com/pages/measuring-gedlee-gm-distortion].
  - So smooth, low-order curves win, and kinks such as |x| or hard clip lose.
- **Shorter 1950 (BBC).** Weighting by n²/4 correlates better with subjective ratings than plain THD [stereophile snippet; https://en.wikipedia.org/wiki/Tube_sound].
- **Tan, Moore & Zacharov 2003**, "The effect of nonlinear distortion on the perceived quality of music and speech signals", JAES 51(11):1012-1031. Correction: the cited Moore & Tan JASA 2003 paper is about linear (spectral) distortion only.
- **Moore, Tan, Zacharov & Mattila 2004**, JAES 52(12):1228-1244, on predicting perceived quality under combined linear and nonlinear distortion [https://diy-audio.narod.ru/litr/Distortins-JAES_V52_12_PG1228.pdf].
- **Hamm 1973**, JAES 21(4):267-273. The overload behaviour of tubes and transistors differs. Wikipedia, not Hamm, adds that topology rather than device is the likelier cause.
- **Plomp & Levelt 1965.** Roughness peaks at about ¼ critical bandwidth between partials [https://pure.mpg.de/rest/items/item_66407/component/file_468042/content].
  - Inference, not sourced: high harmonics (7, 9, 11) crowd within critical bands and add roughness, while H2/H3 are consonant.
- **Not found.** No controlled study shows even = warm and odd = edgy as such; that is convention. No peer-reviewed source was found for "IMD is worse than HD" or "monotonic decay sounds natural". Treat both as engineering heuristics consistent with Gm and Shorter.

## 4. Ranked shortlist (deltas vs current code)

1. **JA tape hysteresis core on YIN (in-path, taking over the role of the 0.8·tanh output tape).**
   - Reimplement from DAFx-19, not from the GPL code: RK2 at normal quality, RK4 at high, no literal bias, at the existing internal rate.
   - Wrap it in linear pre/de-emphasis, an IIR head bump and a minimum-phase gap-loss IIR, plus a slow demagnetising leak of M toward 0.
   - Gives natural compression, HF-first saturation and odd-only content. Gate it with a sign-flip test and the existing h2 floor.
   - Cost: medium-high, about 4-9 nonlinear evaluations per sample. Latency: 0. Host-reported 51/47/35 unchanged. A linear-phase FIR loss filter would instead add 49.5 oversampled samples.
2. **Level-dependent odd order mix with monotonic decay (YIN, in-path).**
   - YANG already moves its knee with level (kHotKneeStart/Full, kEvenKneeHot), but YIN's 0.75/0.25 T3/T5 weights are fixed.
   - Make them a function of the sign-blind envelope: near-pure H3 at low level, with H5/H7 arriving gradually as level rises.
   - Add tests that h3 > h5 > h7 and h2 > h4 > h6 at every drive.
   - Cost: low. Latency: 0 extra. Evaluate F at both points with the current coefficients.
3. **ADAA-LUT for odd topology 1, tanh(0.75s³+0.25s⁵) (YIN).**
   - This is the only measured arrangement where h3/h1 stays monotone, because it removes the +19 dB H3 null. It is unshippable today for lack of an antiderivative.
   - Use a tabulated F1, as in Silk or Gabrielli & Squartini DAFx25.
   - Latency: it uses the existing ADAA alignment windows (ADAA-1 lag 1.0, ADAA-2 about 1.2 internal samples, HarmonicEngine.cpp:905-908). Host latency unchanged.
4. **Resolve the post-sum tape stage.** Either move it in-path or document it as a master colour that blurs parity above 0 dB output gain. Cost: trivial. Latency: 0.
5. **Transformer flux hysteresis on YIN's low band.**
   - Replace tanh(x) - x on the flux integrator with a JA or loop model.
   - Reuse Fullteq's pitch-tracked loop width and separate HF iron-loss path.
   - Cost: low-medium. Latency: 0.
6. **Koren curve inside the existing projections.**
   - Swap the tanh triodeSat for a tabulated Koren curve (with grid-current knee) inside the existing odd projection.
   - Add its even part ½[g(x+b) + g(-x+b)] - g(b) as a YANG single-ended colour.
   - Use ADAA-LUT. Cost: low. Latency: unchanged.
   - This will not remove the -59 dBc YIN stray even floor. The projection is already exact, so that floor comes from elsewhere and needs its own investigation.
7. **Offline perceptual gates (tests only).**
   - Gm of each static curve and Shorter-weighted THD.
   - Two-tone parity: YIN only m+n odd, YANG only m+n even.
   - A sign-flip test for YIN's stateful stages.
   - Runtime cost 0.
8. **Measure first: smooth the AnalogEvenStage feed.**
   - Hypothesis: replacing |x| with √(x²+ε²) - ε, already used as evenUpper, lowers high-order even harmonics and aliasing.
   - The stage subtracts |x| from the diode voltage, so the kink may largely cancel already.
   - Ship it only if a high-order-even and alias measurement shows a gain. Latency: 0.

## Lane status
| Lane | Status | Notes |
|---|---|---|
| web: static/tube/WDF | partial | DAFx-16 PDF unread; no bias-shift math source |
| web: tape/transformer | partial | ChowTape source and Airwindows ToTape math unread |
| web+academic: AA/dynamic | partial | no CPU benchmarks for ADAA vs oversampling |
| academic: psychoacoustics | partial | AES/Semantic Scholar 403; GedLee PDF unparsed |
| codebase (inline) | ok | ARCHITECTURE.md, HarmonicEngine.cpp, AnalogEvenStage.cpp, DSPTests.cpp, roadmap docs |
| local-work (inline) | ok via grep fallback | local_search.py failed (rg missing); vst3-rag hit Silk/Fullteq |
| sites (inline) | no results | only irrelevant Naver/Namuwiki hits; Reddit rate-limited |
| community (last30days), search (multi-engine) | not run | skipped for speed |

## Not covered
- The Gm formula was not confirmed from the original paper (http://www.gedlee.com/Papers/Distortion_AES_I.pdf unread).
- No CPU numbers for ADAA versus oversampling.
- No Kramer or u-he tape internals.
- No fast Li2 approximation (https://apulsoft.ch/blog/tanh-antiderivatives/ unread).
