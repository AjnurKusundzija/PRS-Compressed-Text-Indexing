# Rezultati OpenMP paralelizacije

Rezultati po komponentama, redoslijedom kojim su paralelizovane. Okruženje, serijski
profil i raspodjela vremena po funkcijama su u [baseline.md](baseline.md); postupak
mjerenja u [README.md](README.md).

**Uslovi mjerenja (za sve tabele ako nije drugačije navedeno):** AMD Ryzen 5 5625U
(6 jezgara / 12 niti), 15,3 GB RAM, laptop na punjaču, GCC 16.2.0 (MSYS2 UCRT64), `-O3`,
ulaz 100 MB ponavljajućeg DNA teksta (`testing files/test-100MB/test-100MB.txt`),
medijan od 5 pokretanja nakon jednog zagrijavanja (`scripts/measure_timing.ps1`).

Oznake: `T` vrijeme faze, `S(p) = T_release / T(p)` ubrzanje u odnosu na serijski
`release` build, `E(p) = S(p) / p` efikasnost.

## 1. BWT (`src/bwt.cpp`)

### Implementacija

- Svaki red BWT-a zavisi samo od `SA[row]` i teksta (čita `SA[row]`, piše `bwt[row]`) →
  iteracije su nezavisne („embarrassingly parallel“ map).
- `#pragma omp parallel for schedule(static)`: jednak posao po iteraciji, pa svaka nit
  dobija jedan neprekinut blok iste veličine; niti pišu u odvojene dijelove niza, pa nema
  false sharinga osim na granicama blokova.
- Provjera neispravne SA pozicije ne baca izuzetak unutar regiona: `reduction(||: invalid)`
  skuplja privatne zastavice niti, a izuzetak se baca nakon petlje.
- `if(n >= 65536)`: mali ulazi ostaju serijski (trošak pokretanja regiona je veći od posla).
- Testovi: veliki tekstovi (1 MiB, abecede 4 i 256, ponavljajući) i neispravan SA u paralelnoj
  grani; u OpenMP buildu se `bwt` i `fm_index` testovi pokreću sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12.

### Mjerenje

| Build / niti | BWT [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 0,173 | 1,00 | — |
| `omp-release`, 1 | 0,180 ¹ | 0,96 | 0,96 |
| `omp-release`, 2 | 0,131 | 1,32 | 0,66 |
| `omp-release`, 4 | 0,143 | 1,21 | 0,30 |
| `omp-release`, 6 | 0,134 | 1,29 | 0,22 |
| `omp-release`, 12 | 0,160 | 1,08 | 0,09 |

¹ Iz 5 naizmjeničnih pokretanja `release` / `omp-release` (0,174 naspram 0,179–0,182 s).
U prvom mjerenju skriptom dobijeno je 0,216 s, ali je u istom krugu i (nepromijenjena) faza
sufiksnog niza bila ~7 % sporija → šum stanja računara, ne trošak OpenMP-a.
Stvarni trošak OpenMP-a sa 1 niti je ~3–4 % (izdvojena funkcija petlje, poziv runtimea).

Ukupna izgradnja se ne mijenja mjerljivo: BWT je ~6 % izgradnje (Amdahl: najviše ~1,05×),
a dobitak od ~0,04 s je manji od šuma faze sufiksnog niza (±5–10 %).

### Dijagnostika: zašto ubrzanje staje na ~1,3×

Zaseban dijagnostički program (izvan repozitorija) je razdvojio fazu na dijelove:

```
A  alokacija std::vector(n) (serijski):           0,021 s

niti                                          1       2       4       6      12
build_bwt iz biblioteke (A + petlja) [s]  0,183   0,132   0,137   0,142   0,165
B  samo petlja (memorija vec dodirnuta)   0,154   0,110   0,117   0,135   0,140
C  citanje SA (800 MB) [GB/s]              22,2    34,5    36,6    32,7    25,3
D  first-touch: alokacija + petlja        0,168   0,114   0,119   0,123   0,142
```

- **A:** serijsko nuliranje i page faultovi su samo ~12 % faze — nisu glavni uzrok.
- **B:** ni sama petlja se ne skalira preko 2 niti, a sa više niti je sporija.
- **C:** i najjednostavnije paralelno čitanje memorije dostiže maksimum (~36,6 GB/s) već sa
  4 niti i opada sa više (miješanje zahtjeva više niti, konkurencija u memorijskom sistemu).
  Jedna nit već koristi ~60 % maksimalne propusnosti → za paralelizaciju ostaje ~1,6×.
- **D:** alokacija bez nuliranja uz first-touch u paralelnoj petlji uklanja ~0,02 s
  (BWT ~1,5× umjesto ~1,3×), što je ~0,7 % ukupne izgradnje.

### Zaključak

BWT petlja je **ograničena propusnošću memorije** (memory-bound): čita SA od 800 MB
(`size_t` po elementu), piše 200 MB i čita tekst, a računanja skoro da nema. Ubrzanje
~1,3× (najbolje sa 2–4 niti) je granica ovog hardvera, a ne greška u implementaciji;
više niti (pogotovo 12, SMT) samo povećava konkurenciju za memoriju.

First-touch varijanta nije uvedena: za ~0,7 % ukupnog vremena trebalo bi promijeniti tip
koji `build_bwt` vraća (`std::vector` uvijek nulira), što se prenosi i na `CheckpointRank`.
Veći efekat bi imalo smanjenje količine podataka (npr. 32-bitni SA: 400 MB umjesto 800 MB),
ali to je promjena formata indeksa i zasebna odluka.

Napomena: ulaz je ponavljajući tekst, pa su čitanja teksta relativno lokalna; na nasumičnom
tekstu bi pristupi tekstu bili nasumični i ograničenje memorijom još izraženije.
Rezultati važe za ovaj računar — na drugom hardveru (druga propusnost memorije, broj i vrsta
jezgara) mijenjaju se brojke, ali ne i zaključak o uskom grlu.
