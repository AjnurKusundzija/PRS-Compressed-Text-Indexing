# Kratki izvještaj: unrolling i software prefetching

## Šta je urađeno

Na postojećoj serijskoj implementaciji FM-indeksa implementirano je šest eksperimentalnih verzija:

| Verzija | Optimizacija |
|---|---|
| V0 | Baseline, bez novih optimizacija |
| V1 | Loop unrolling 16× |
| V2 | Loop unrolling 32× |
| V3 | Software prefetching |
| V4 | Unrolling 16× + prefetching |
| V5 | Unrolling 32× + prefetching |

Unrolling je primijenjen na:

- SSE2 petlju za brojanje simbola u `count_equal`;
- skalarni fallback iste funkcije;
- petlju za konstrukciju BWT-a.

Software prefetching je primijenjen samo u BWT konstrukciji, gdje se tekst čita preko neregularnih pozicija iz suffix arraya. Testirane su udaljenosti 16, 32 i 64 reda unaprijed. Za V3–V5 odabrana je udaljenost 32 jer je bila stabilnija.

SA-IS petlje nisu ručno odmotane jer imaju zavisnosti između iteracija i induced-sorting upise u buduće elemente. Njihovo odmotavanje bi moglo promijeniti ispravnost algoritma.

## Automatizacija

Dodani su:

- CMake presetovi `v0`–`v5`;
- PowerShell skripta `scripts/benchmark_variants.ps1`;
- zapis svakog pojedinačnog benchmark mjerenja;
- automatski izračun medijane, standardne devijacije, speedupa i procenta promjene;
- provjera raspoloživog RAM-a radi izbjegavanja swapanja;
- `--timing-only` opcija za preskakanje dodatnog mjerenja memorije.

## Rezultati

Na početnom 100 MB testu izolovana BWT faza je ubrzana:

- V1, unrolling 16×: približno **4,7%**;
- V2, unrolling 32×: približno **14,3%**;
- V3, samo prefetch: približno **9,6%**;
- V5, unrolling 32× + prefetch: približno **12,5%**.

Međutim, finalni test kompletne konstrukcije FM-indeksa nije pokazao ukupno ubrzanje:

| Verzija | Vrijeme | Promjena prema V0 |
|---|---:|---:|
| V0 | 3031,65 ms | baseline |
| V1 | 3093,84 ms | 2,05% sporije |
| V5 | 3594,76 ms | 18,57% sporije* |

\* Tokom V5 mjerenja je i neizmijenjeni SA-IS bio približno 23% sporiji, što ukazuje na termalni ili frekvencijski pad procesora. Zbog toga se cijela regresija ne može pripisati samo optimizaciji.

Rank unrolling nije pomogao sa standardnim checkpointom 256. Rank tada skenira najviše 255 bajtova, odnosno 15 punih SSE vektora, pa se glavna petlja odmotana 16 ili 32 puta u normalnom radu ne aktivira.

## Zaključak

- Unrolling 32× daje mjerljivo ubrzanje izolovane BWT faze.
- Software prefetching može pomoći BWT-u, ali rezultat zavisi od udaljenosti i procesora.
- Nije potvrđeno ubrzanje kompletne FM-index konstrukcije jer najveći dio vremena zauzima neizmijenjeni SA-IS.
- V0 ostaje preporučena verzija za kompletan indeks.
- V2 je koristan eksperimentalni kandidat ako se posmatra samo BWT konstrukcija.

Sve varijante prolaze testove: ukupno **66/66 CTest testova**, a posebno je provjeren i skalarni fallback bez SSE2.

Detaljne komande i metodologija nalaze se u `BENCHMARK_INSTRUCTIONS.md`, a kompletne tabele i analiza u `OPTIMIZATION_RESULTS.md`.
