# 호스트 레이트별 alias 스윕 — 96 kHz 열화 주장 재검증

측정일: 2026-10-23
렌더러: `build/YinYengQualityRender` (Release, WDF ON, 플러그인 경로)
프로브: 10 kHz 사인, `analyse_alias` (H2–H32 폴드 성분 합, 정상 대역 배음 제외)

## 요약

1. **`handoff-yinyeng-2026-10-23.md`의 "96 kHz에서 −56 dB"는 재현되지 않는다.**
   같은 `quality_order.py` 프로토콜로 측정하면 96 kHz가 48 kHz보다 **약 3.5 dB
   더 깨끗하다**. alias는 호스트 레이트가 올라갈수록 개선된다.
2. **`quality_order.py`에 측정 결함이 있었다.** 고정 16384/4096 윈도우는
   48 kHz에서만 우연히 기본파 정수 주기다. 44.1 kHz에서 돌리면 여섯 케이스가
   전부 −50.2 dB로 뭉개져 지표가 입력과 무관해진다. 수정했다(§3).
3. **192 kHz에서 Normal과 High의 렌더가 비트 동일하다.** 품질 선택자가
   해당 레이트에서 아무 일도 하지 않는다(§4).
4. 실제 최악값은 **yin-hot**(yin=1, yang=0, 진폭 0.8)이며, 레이트와 무관하게
   약 −53…−57 dB에 머문다. High 티어는 이 케이스에서 3–5 dB만 개선한다.

---

## 1. 재측정 결과

`quality/quality_order.py`와 동일한 6케이스 프로토콜, 중앙값, 단위 dB.

| 호스트 레이트 | Eco | Normal | High |
|---:|---:|---:|---:|
| 44 100 | −70.35 | −70.35 | −72.98 |
| 48 000 | −72.61 | −72.60 | −75.97 |
| 96 000 | −76.17 | −76.27 | −79.40 |
| 192 000 | −75.18 | −75.18 | −75.18 |

방향이 명확하다. 48 kHz 대비 96 kHz가 3.5 dB, 44.1 kHz 대비 96 kHz가 5.8 dB
더 깨끗하다. **96 kHz 열화는 존재하지 않는다.**

### 핸드오프 수치와의 차이

핸드오프는 `48 kHz: Eco −71.4 / Normal −74.2 / High −78.3`과
`96 kHz: Eco −56.0 / Normal −56.3 / High −57.9`를 나란히 적었다.
전자는 중앙값, 후자는 최악값에 가깝다. 같은 실행 안에서 서로 다른 통계량을
비교하면 "레이트가 오르면 20 dB 나빠진다"는 결론이 만들어진다.
이번 측정에서 96 kHz 최악값은 −53.5 dB(yin-hot, Eco)로, 핸드오프의 −56.0과
같은 대역이다. **두 줄은 같은 지표가 아니었다.**

## 2. 최악 케이스는 레이트가 아니라 매크로 조합이 결정한다

6케이스 개별값(단위 dB, 순서: yin-medium, yin-hot, yang-medium, yang-hot,
balanced-medium, balanced-hot).

| 레이트 | 티어 | 개별값 | 최악 |
|---:|---|---:|---:|
| 44 100 | Eco | −67.4 −56.1 −91.1 −81.7 −72.7 −61.8 | **−56.1** |
| 44 100 | High | −69.3 −61.7 −91.2 −81.3 −74.6 −68.0 | −61.7 |
| 48 000 | Eco | −70.1 −56.5 −97.1 −89.9 −75.1 −62.0 | **−56.5** |
| 48 000 | High | −73.4 −59.8 −102.3 −92.4 −78.5 −65.4 | −59.8 |
| 96 000 | Eco | −73.3 −53.5 −90.4 −80.4 −79.1 −62.0 | **−53.5** |
| 96 000 | High | −76.4 −53.9 −94.1 −82.9 −82.4 −63.2 | −53.9 |

- 최악은 항상 **yin-hot**이다. 홀수 경로를 최대로 밀고 입력이 뜨거울 때다.
- High 티어는 44.1/48 kHz에서 4–6 dB 개선하지만, **96 kHz에서는 0.4 dB**다.
- 따라서 "레이트별 열화"가 아니라 **"yin-hot 경로의 절대 상한"**이 실제 과제다.

## 3. `quality_order.py` 측정 결함 (수정 완료)

`analyse_alias`는 창함수 없는 단일 빈 DFT(`_tone_magnitude`)를 쓴다.
분석 구간이 기본파의 정수 주기가 아니면 기본파가 인접 빈으로 새어
대칭 스커트를 만들고, alias 스캔이 이를 폴드 성분으로 계산한다.

- 48 kHz: 본문 12 288 샘플 = 정확히 2560 주기 → 누설 없음 (우연)
- 44.1 kHz: 같은 12 288 샘플 = 2786.395 주기 → 누설 발생

44.1 kHz에서 고정 윈도우를 쓸 때와 정수 주기 윈도우를 쓸 때:

| 윈도우 | Eco | Normal | High | 개별값 분산 |
|---|---:|---:|---:|---|
| 고정 16384/4096 | −50.24 | −50.24 | −50.38 | 거의 없음 (전부 −50.2…−50.4) |
| 정수 주기 (본문 11 025) | −70.35 | −70.35 | −72.98 | −56.1 … −91.1 |

고정 윈도우에서는 **여섯 케이스가 모두 같은 값**으로 붕괴한다. 지표가 신호를
반영하지 않는다는 명백한 신호다. 이 상태로 44.1 kHz를 측정하면 약 20 dB의
거짓 회귀가 보고된다.

### 수정 내용

`quality/quality_order.py`:

- `analysis_window(sample_rate, duration, warmup)` 추가 — 본문 길이를 기본파
  주기의 정수배로 내림 정렬한다. 48 kHz에서는 12 288이 이미 48의 배수이므로
  **출력이 비트 동일하게 유지된다**(수정 전후 모두 −72.61 / −72.60 / −75.97).
- `--sample-rate` 인자 추가 — 게이트를 48 kHz에 고정하지 않고 다른 레이트에서
  돌릴 수 있다.
- 임계값(`MAX_NORMAL_REGRESSION_DB`, `HIGH_VS_NORMAL_TOLERANCE_DB`)은
  **변경하지 않았다.**

### 검증

| 확인 | 결과 |
|---|---|
| 48 kHz 수정 전후 동일 | −72.61 / −72.60 / −75.97 (동일) |
| 44.1 kHz 정상화 | −70.35 / −70.35 / −72.98 |
| 96 kHz | −76.17 / −76.27 / −79.40 |
| 192 kHz | −75.18 / −75.18 / −75.18 |
| 선형 경로 null 대조 (yin=0, yang=0) | 44.1 kHz −155.53 dB, 48 kHz −150.77 dB, 96 kHz −153.18 dB |

null 대조가 세 레이트 모두 −150 dB 이하이므로, 오버샘플러와 보상 지연을
포함한 선형 경로는 투명하다. 44.1 kHz의 거대한 "열화"는 제품이 아니라
측정창이 만든 것이었다.

## 4. 192 kHz에서 Normal과 High가 동일하다

동일 입력(1 kHz, 진폭 0.4, yin=yang=1)을 세 티어로 렌더한 SHA-256:

```
192 kHz  q0 (Eco)     eacdf2419c7f61574840a89f23f83206f7512fd5d9683457064aaaddc19389c1
192 kHz  q1 (Normal)  47f8b6e1a7a7b3efc51b33b33f7c1d559f7d77e68c6a353e3cf231cdbac04afe
192 kHz  q2 (High)    47f8b6e1a7a7b3efc51b33b33f7c1d559f7d77e68c6a353e3cf231cdbac04afe
```

Normal과 High가 **바이트 단위로 같다**. 96 kHz에서는 세 티어가 모두 다르다
(`33fe48…`, `134158…`, `587d49…`).

### 원인

`Source/PluginProcessor.cpp` `QualityPath::prepare`:

```cpp
const int shift = juce::jmax(0, juce::roundToInt(std::log2(juce::jmax(1.0, sampleRate) / 48000.0)));
activeStages = static_cast<std::size_t>(juce::jlimit(1, 3, static_cast<int>(stages) - shift));
```

192 kHz에서 `shift = 2`이므로 Eco 2−2→1, Normal 2−2→1, High 3−2→1.
세 티어가 모두 1 스테이지로 수렴한다. Eco만 `ecoStage0` 필터 뱅크 차이로
구분되고, Normal과 High는 완전히 같은 경로다.

### 성격

`ARCHITECTURE.md`는 "QualityPath::prepare drops one stage per host-rate doubling
above 48 kHz (clamped to >=1) so the 2- and 3-stage paths keep an internal rate
near their 48 kHz value"라고 기술한다. 의도된 동작이지만, **사용자에게 보이는
품질 선택자가 192 kHz에서 Normal/High 사이에서 아무 효과가 없다**는 점은
문서화되지 않았다. 이것은 버그라기보다 계약 공백이다.

판단은 사운드 오너 몫이므로 이번 회차에서는 수정하지 않는다. 선택지는 §5.

## 5. 후속 선택지 (결정 필요)

| # | 선택지 | 비용 | 비고 |
|---|---|---|---|
| A | 192 kHz 동작을 문서화하고 UI에서 티어를 비활성/통합 | 낮음 | 정직한 최소 조치. `ARCHITECTURE.md`와 툴팁 수정 |
| B | 192 kHz에서 High를 2 스테이지로 유지 (768 kHz 내부) | CPU 큼 | 실측 개선이 있어야 정당화됨 |
| C | 192 kHz에서 `shift` 상한을 1로 제한 | CPU 중간 | 내부 레이트가 384 kHz로 올라가 측정 필요 |

어느 쪽이든 Tier A 변경이므로 사운드 오너 승인과 청취 게이트가 필요하다.

## 6. 재현

```bash
# 렌더러
cmake --build build --target YinYengQualityRender --parallel

# 레이트 스윕 (표 1, 표 2)
cd quality
python3 alias_by_rate.py --renderer ../build/YinYengQualityRender
python3 alias_by_rate.py --renderer ../build/YinYengQualityRender --verbose

# 게이트 (수정 후)
python3 quality_order.py --renderer ../build/YinYengQualityRender
python3 quality_order.py --renderer ../build/YinYengQualityRender --sample-rate 44100
python3 quality_order.py --renderer ../build/YinYengQualityRender --sample-rate 96000
```

## 7. 미수행

- DAW 로드, CPU 소크, 블라인드 청취 — 이 보고서는 오프라인 결정론 측정만 다룬다.
- 44.1/88.2 kHz에서의 청취 확인. 수치상 44.1 kHz는 48 kHz보다 2.3 dB 낮지만
  들리는 차이인지는 확인하지 않았다.
- `yin-hot` 이외의 매크로 조합에 대한 광범위 스윕.
