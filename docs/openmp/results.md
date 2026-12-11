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

### Nasumični ulaz

Isti build, ulaz `random-100MB.txt` (vidi [README.md](README.md#ulazi-za-mjerenje)),
medijan od 3 pokretanja:

| Build / niti | BWT [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 0,782 | 1,00 | — |
| `omp-release`, 1 | 0,820 | 0,95 | 0,95 |
| `omp-release`, 2 | 0,562 | 1,39 | 0,70 |
| `omp-release`, 4 | 0,457 | 1,71 | 0,43 |
| `omp-release`, 6 | 0,440 | 1,78 | 0,30 |
| `omp-release`, 12 | 0,451 | 1,73 | 0,14 |

Serijski je BWT 4,5× sporiji nego na periodičnom tekstu: čitanje `text[SA[i]-1]` je sada
nasumično po 100 MB teksta (≫ L3 keš), pa skoro svako čitanje promaši keš. Takvo čitanje je
ograničeno **latencijom**, a ne propusnošću: više jezgara istovremeno čeka više promašaja, pa se
faza skalira bolje nego na periodičnom ulazu (1,78× naspram 1,32×) i dobitak je i apsolutno veći
(~0,34 s naspram ~0,04 s). Zasićenje nastupa i ovdje već oko 4 niti — nasumični pristupi
RAM-u (svaki dovlači cijelu liniju od 64 B, uz promašaje TLB-a) imaju svoju granicu
propusnosti, nižu od sekvencijalnog čitanja. Ukupna izgradnja je i dalje određena SA-IS-om
(93 % izgradnje na ovom ulazu).

First-touch varijanta nije uvedena: za ~0,7 % ukupnog vremena trebalo bi promijeniti tip
koji `build_bwt` vraća (`std::vector` uvijek nulira), što se prenosi i na `CheckpointRank`.
Veći efekat bi imalo smanjenje količine podataka (npr. 32-bitni SA: 400 MB umjesto 800 MB),
ali to je promjena formata indeksa i zasebna odluka.

Napomena: ulaz je ponavljajući tekst, pa su čitanja teksta relativno lokalna; na nasumičnom
tekstu bi pristupi tekstu bili nasumični i ograničenje memorijom još izraženije.
Rezultati važe za ovaj računar — na drugom hardveru (druga propusnost memorije, broj i vrsta
jezgara) mijenjaju se brojke, ali ne i zaključak o uskom grlu.

## 2. C tabela (`src/c_table.cpp`)

### Implementacija

- Brojanje simbola je asocijativno i komutativno: BWT se dijeli na `p` neprekinutih blokova
  (`[n·t/p, n·(t+1)/p)`, razlika u veličini najviše 1 element), svaki se broji posebno i
  rezultati se saberu. Cjelobrojno sabiranje je tačno, pa je rezultat bit-identičan za
  svaki broj niti.
- Jedini konflikt je pisanje u iste brojače (write-write), a ne prava zavisnost podataka →
  **privatizacija**: svaka nit broji u lokalni histogram na svom steku (4 pod-histograma
  ≈ 8 KB, ostaje u L1) istim serijskim kernelom (`count_range`, zadržan ILP trik sa 4
  pod-histograma). U petlji nema atomika ni dijeljenih linija keša.
- Na kraju nit jednom upiše rezultat u svoj slot `ThreadHistogram` sa `alignas(64)`
  (257 × 8 = 2056 B nije višekratnik od 64, pa bi bez poravnanja susjedni slotovi dijelili
  liniju keša — false sharing).
- `#pragma omp parallel default(none) shared(...) firstprivate(n) reduction(||: invalid)
  if(n >= 65536)`; stvarna veličina tima se bilježi kroz `single nowait` (čita se tek nakon
  implicitne barijere). Nevažeći simbol samo postavlja zastavicu, izuzetak se baca poslije
  regiona; slotovi se alociraju prije regiona (`bad_alloc` ne smije nastati unutar njega).
- Merge (p × 257 sabiranja), provjera sentinela i ekskluzivna prefiksna suma (257 elemenata,
  prava zavisnost `C[s]` ← `C[s−1]`) ostaju serijski — premalo posla za paralelizaciju.
- Odbačena alternativa: zajednički histogram sa `#pragma omp atomic`. Na DNA tekstu se
  koristi ~5 brojača u jednoj liniji keša, pa bi linija stalno putovala između jezgara
  (true sharing) i kod bi bio sporiji od serijskog.
- Testovi: nizovi veličine 2²⁰ + 7 (nedjeljivo brojem niti), abecede 4 i 256, sentinel na
  početku/sredini/kraju, veličine oko praga, niz istog simbola, periodični niz, te greške
  (nevažeći simbol u bloku prve/zadnje niti, dva sentinela u različitim blokovima, bez
  sentinela). Poređenje sa nezavisnim serijskim brojanjem; u OpenMP buildu `c_table` test se
  pokreće i sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12.

### Mjerenje

| Build / niti | C tabela [s] | S(p) | E(p) | Propusnost ≈ 200 MB / T |
|---|---|---|---|---|
| `release` (serijski) | 0,027 | 1,00 | — | 7,4 GB/s |
| `omp-release`, 1 | 0,028 | 0,96 | 0,96 | 7,1 GB/s |
| `omp-release`, 2 | 0,014 | 1,93 | 0,96 | 14 GB/s |
| `omp-release`, 4 | 0,008 | 3,38 | 0,84 | 25 GB/s |
| `omp-release`, 6 | 0,006 | 4,50 ¹ | 0,75 | 33 GB/s |
| `omp-release`, 12 | 0,007 | 3,86 | 0,32 | 29 GB/s |

¹ `--timing` ispisuje milisekunde, pa 0,006 s znači 5,5–6,5 ms → S(6) ≈ 4,2–4,9×.

Nasumični ulaz (`random-100MB.txt`, medijan od 3):

| Build / niti | C tabela [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 0,030 | 1,00 | — |
| `omp-release`, 1 | 0,032 | 0,94 | 0,94 |
| `omp-release`, 2 | 0,017 | 1,76 | 0,88 |
| `omp-release`, 4 | 0,009 | 3,33 | 0,83 |
| `omp-release`, 6 | 0,007 | 4,29 | 0,71 |
| `omp-release`, 12 | 0,007 | 4,29 | 0,36 |

Rezultat je praktično isti kao na periodičnom ulazu: C tabela čita BWT sekvencijalno i njen
posao ne zavisi od sadržaja (trik sa 4 pod-histograma uklanja razliku između dugih nizova
istog simbola i nasumičnih simbola).

Ukupna izgradnja (periodični ulaz): `release` 2,900 s, `omp-release` 2,795–2,908 s. Razlike potiču uglavnom od
šuma faze sufiksnog niza (2,493–2,560 s, nije paralelizovana) i od BWT-a; C tabela donosi
najviše ~0,021 s (~0,7 %). Amdahl: udio faze ~0,9 % → najviše ~1,009× ukupno.

### Zaključak

- Za razliku od BWT-a, jedna nit ovdje nije ograničena memorijom (~7,4 GB/s, ~20 % od
  maksimalnih ~36 GB/s), nego računanjem (load, provjera, inkrement u L1). Zato se faza
  skalira skoro linearno do 2 niti, a sa 6 niti dostiže ~33 GB/s — blizu maksimalne
  propusnosti, i tu prelazi u memory-bound režim.
- 12 niti (SMT) je sporije od 6: dvije logičke niti dijele izvršne jedinice iste jezgre, a
  memorija je već zasićena, pa dodatne niti samo povećavaju konkurenciju.
- Pouka (roofline): potencijal paralelizacije petlje zavisi od toga koliko je jedna nit
  daleko od granice propusnosti memorije — BWT (~60 % na jednoj niti) → ~1,3×, C tabela
  (~20 %) → ~4,5×.
- Obrazac privatni histogram + merge koristićemo u CheckpointRank-u (#4) i za brojanje
  bucketa u SA-IS-u (#7).

**Algoritamska alternativa (nije uvedena):** histogram BWT-a je jednak histogramu teksta
plus jedan sentinel. C tabela bi se mogla računati iz teksta (100 MB bajtova umjesto 200 MB
`uint16_t`) ili brojati unutar BWT petlje, čime ovaj prolaz potpuno nestaje. To bi uštedjelo
više od paralelizacije, ali mijenja interfejs i nezavisnost modula (`build_c_table(bwt)`
validira BWT), a ukupni dobitak bi i dalje bio < 1 % izgradnje.

## 3. CheckpointRank (`src/checkpoint_rank.cpp`, konstrukcija)

### Implementacija

Dvoprolazni blok-scan. BWT se dijeli na `p` neprekinutih dijelova (chunk) čije su granice
**višekratnici veličine bloka** (`first_block(c) = complete_blocks · c / p`), pa svaka nit
posjeduje cijele checkpoint blokove; zadnji dio uključuje i rep iza zadnjeg punog bloka.

1. **Prolaz 1 (paralelno):** nit validira simbole svog dijela, pakuje ih u bajtove
   (`symbol − 1`) i broji frekvencije u privatni histogram (4 pod-histograma, kao u C tabeli),
   te bilježi broj i poziciju sentinela. Rezultat upisuje jednom u svoj slot `ChunkState`
   (`alignas(64)`, 2056 B nije višekratnik od 64 B). Nevažeći simbol samo postavlja zastavicu
   (`reduction(||: invalid)`); izuzetak se baca poslije regiona.
2. **Prefiksna suma (serijski):** `p × 257` sabiranja pretvaraju histograme dijelova u
   ekskluzivne offsete („koliko simbola `s` je prije ovog dijela“); završni zbir je histogram
   cijelog BWT-a, iz kojeg se računaju kolone i provjerava tačno jedan sentinel.
3. **Prolaz 2 (paralelno):** nit popunjava checkpoint redove svojih blokova, pokrećući
   brojače od svog offseta. Redovi su disjunktni, pa nema sinhronizacije.

- Histogram po simbolu iz prolaza 1 se **ponovo koristi** kao „prvi prolaz“ blok-scana, pa
  nema dodatnog čitanja BWT-a: ukupan posao je isti kao u serijskoj verziji.
- Podjela se vrti kao `parallel for schedule(static)` nad indeksom dijela (`chunks =
  omp_get_max_threads()`), pa je ispravna i ako runtime da manji tim; rezultat ne zavisi od
  broja niti jer su sva sabiranja cjelobrojna.
- Sentinel: u bajtnom nizu je placeholder (bajt 255 = simbol 256), pa se brojač simbola 256
  koriguje. Offseti iz histograma već izostavljaju sentinel (broji se kao simbol 0), pa se
  korekcija primjenjuje samo za checkpointe **iza** sentinela unutar istog dijela
  (`sentinel_position ∈ [chunk_begin, checkpoint · B)`); inače bi se korigovalo dvaput.
- `if(n >= 65536)`; manji ulazi imaju jedan dio i rade serijski. Ostaje serijski:
  `bytes_.resize(n)` i `checkpoints_.resize(...)` (nuliranje memorije), prefiksna suma.
- Testovi (`checkpoint_rank_tests`, i sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12): ulazi veličine
  2¹⁸ + 7, abecede 4 i 256, blokovi 64, 256, 1000, 4099 i blok veći od ulaza (nema punog
  bloka), sentinel na početku/sredini/kraju i tačno oko granice bloka, samo simbol 256,
  periodični niz, stvarni BWT ponavljajućeg teksta, veličine oko praga i greške (nevažeći
  simbol u prvom/srednjem/zadnjem dijelu, dva ili nijedan sentinel). Poređenje je s običnim
  sekvencijalnim prefiksnim brojanjem: svaki checkpoint za svih 257 simbola plus nasumični
  prefiksi. Provjera osjetljivosti: namjerno pokvarena korekcija sentinela pada u testu sa 4
  niti (`Large rank mismatch ... symbol 256`), a prolazi sa 1 niti.

### Mjerenje

> **Preliminarno.** Intel Core i5-1240P (4 P-jezgra sa SMT + 8 E-jezgara = 12 jezgara /
> 16 niti, hibridni procesor), 15,7 GB RAM, GCC 16.2.0 (MSYS2 UCRT64), `-O3`. **Laptop je bio
> na bateriji (19 %) i imao je ~4 GB slobodnog RAM-a**, što krši pravila mjerenja; tabele
> treba ponoviti na punjaču. Skripta `scripts/measure_timing.ps1`, medijan nakon jednog
> zagrijavanja, `release` i `omp-release` u istoj sesiji. 100 MB = ponavljajući DNA tekst
> (`ACGTGCTAGCTAACGTACGTTGCA\n`), 50 MB = slučajni DNA tekst (3 pokretanja umjesto 5).

100 MB ponavljajući DNA, Rank (Occ) [s]:

| Build / niti | T [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 0,233 | 1,00 | — |
| `omp-release`, 1 | 0,223 | 1,04 | 1,04 |
| `omp-release`, 2 | 0,140 | 1,66 | 0,83 |
| `omp-release`, 4 | 0,094 | 2,48 | 0,62 |
| `omp-release`, 6 | 0,086 | 2,71 | 0,45 |
| `omp-release`, 12 | 0,081 | 2,88 | 0,24 |

50 MB slučajni DNA:

| Build / niti | T [s] | S(p) |
|---|---|---|
| `release` (serijski) | 0,070 | 1,00 |
| `omp-release`, 1 | 0,071 | 0,99 |
| `omp-release`, 2 | 0,043 | 1,63 |
| `omp-release`, 4 | 0,032 | 2,19 |
| `omp-release`, 6 | 0,044 ¹ | 1,59 |
| `omp-release`, 12 | 0,026 | 2,69 |

¹ Isti krug je imao i faza sufiksnog niza 9,95 s naspram ~7,2–7,7 s u ostalim, pa je to šum
stanja računara (baterija), a ne pad skaliranja.

Ukupna izgradnja se ne mijenja mjerljivo: Rank je ~5 % izgradnje (0,233 od 4,8 s), pa je po
Amdahlovom zakonu gornja granica ~1,05×; dobitak ~0,15 s je unutar šuma faze sufiksnog niza.

### Zaključak

- Skaliranje je lošije od C tabele (2,9× sa 12 niti naspram 3,9–4,5×). Faza čita 200 MB
  (`uint16_t` BWT), piše 100 MB bajtova i čita ih ponovo u prolazu 2, pa je vjerovatno blizu
  zasićenja memorije (propusnost nije mjerena kao za BWT); iz mjerenja se Amdahlova serijska frakcija procjenjuje na ~0,3 (1/2,88 = s + (1−s)/12).
- **Hipoteza (nije izmjereno):** dio te frakcije je serijsko nuliranje `bytes_` (100 MB) i
  page faultovi pri prvom dodiru, kao kod BWT-a. Provjera zahtijeva first-touch alokaciju bez
  nuliranja; to bi mijenjalo tip članova klase i ovdje nije urađeno.
- Efikasnost 1 niti (1,04) pokazuje da OpenMP ne dodaje trošak: za razliku od BWT-a, petlja
  je ista kao serijska (samo je podijeljena na dijelove).
- Hibridni procesor: s 12 niti dio posla ide na sporija E-jezgra i SMT parove, pa statička
  podjela na jednake dijelove vjerovatno nije savršeno balansirana (hipoteza, nije mjereno).
  Ponoviti na Ryzenu (homogena jezgra).

## 4. Locate (`src/locate.cpp`)

### Implementacija

Za interval od `k` redova SA (`k >= 65536`, više od jedne niti):

1. **Kopija (paralelno):** `parallel for schedule(static)` — iteracija `i` čita `SA[begin+i]` i
   piše `positions[i]`; zastavica `invalid` (`reduction(||)`) za sentinel/poziciju van teksta,
   izuzetak poslije regiona. Bafer rezultata i radni bafer (`k` elemenata) alociraju se **prije**
   regiona, da `bad_alloc` ne nastane unutar njega.
2. **Sortiranje (taskovi):** merge sort sa `#pragma omp task`; `parallel` + `single nowait`
   pokreće rekurziju, ostale niti uzimaju taskove. Dijelovi manji od `2¹⁴` elemenata sortiraju
   se serijski `std::sort`-om (cutoff ispod kojeg task košta više od posla).
   - Svaki nivo sortira obje polovine u **suprotni** bafer i spaja ih natrag, pa nema prolaza
     kopiranja osim u serijskom baznom slučaju.
   - Spajanje je također paralelno (`merge_ranges`): medijan duže polovine traži se u kraćoj
     (`std::lower_bound`) pa se dvije nezavisne polovine spajaju kao taskovi. Bez toga bi zadnji
     (najveći) merge bio serijski i ograničio ubrzanje na ~2×.
3. Sa 1 niti (ili `FM_INDEX_OPENMP=OFF`) koristi se tačno stara serijska putanja
   (`reserve` + `push_back` + `std::sort`), bez dodatnog bafera.

- Testovi (`locate_tests`, i sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12): intervali oko praga
  (`threshold − 1`, `threshold`, `threshold + 1`), 2²⁰ + 6 redova, neparne dužine, interval do
  zadnjeg reda, već sortiran i obrnut redoslijed, mnogo jednakih elemenata, prazan i jednočlan
  interval, te sentinel/vrijednost van teksta u prvom/srednjem/zadnjem dijelu. Poređenje je
  sa `std::sort` istih redova.

### Mjerenje

Isti uslovi i napomena (baterija, preliminarno) kao u sekciji 3. Vrijeme je `Locate:` iz
`fm_index_cli --timing PATH A` (pretraga obrasca `A` + `locate`); `S(p)` je prema serijskom
`release` builda.

100 MB ponavljajući DNA (24 000 000 pojavljivanja):

| Build / niti | T [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 1,611 | 1,00 | — |
| `omp-release`, 1 (serijska putanja) | 1,607 | 1,00 | 1,00 |
| `omp-release`, 2 | 0,390 | 4,13 | 2,07 ² |
| `omp-release`, 4 | 0,340 | 4,74 | 1,18 ² |
| `omp-release`, 6 | 0,297 | 5,42 | 0,90 |
| `omp-release`, 12 | 0,282 | 5,71 | 0,48 |

50 MB slučajni DNA (12 500 000 pojavljivanja, 3 pokretanja):

| Build / niti | T [s] | S(p) | E(p) |
|---|---|---|---|
| `release` (serijski) | 0,979 | 1,00 | — |
| `omp-release`, 1 (serijska putanja) | 0,916 | 1,07 | 1,07 |
| `omp-release`, 2 | 0,624 | 1,57 | 0,78 |
| `omp-release`, 4 | 0,451 | 2,17 | 0,54 |
| `omp-release`, 6 | 0,484 ¹ | 2,02 | 0,34 |
| `omp-release`, 12 | 0,217 | 4,51 | 0,38 |

² **Super-linearno ubrzanje nije paralelizam.** Merge sort prinudno pokrenut sa 1 niti (privremeno
izmijenjen uslov, nije u kodu) radi isti posao za 0,39–0,44 s na ponavljajućem tekstu, ali
1,02–1,06 s na slučajnom (naspram 0,98 s za `std::sort`). Vjerovatno objašnjenje (nije provjereno
posebnim mjerenjem): na ponavljajućem tekstu su pozicije u SA intervalu sastavljene od dugih
sortiranih/obrnutih serija, pa je spajanje skoro kopiranje, dok `std::sort` (introsort) tu ne
profitira. Na slučajnom ulazu, koji je realniji za
`locate`, ubrzanje je čisto paralelno: 4,5× sa 12 niti.

¹ Šum (isti krug kao u sekciji 3).

### Zaključak

- Locate je dominantno **sortiranje**: kopija je jedan prolaz kroz `k` elemenata, a sortiranje
  O(k log k). Zato se ova faza skalira bolje od BWT-a (koji je samo propusnost memorije):
  više posla po bajtu, pa jedna nit nije blizu granice propusnosti.
- Cijena su `k` dodatnih elemenata (radni bafer, isti red veličine kao rezultat) i
  činjenica da se 1 nit namjerno ne šalje u merge sort: na slučajnom ulazu je ~5 % sporiji od
  `std::sort`, a na strukturiranom brži; razlika zavisi od ulaza i ostavljena je serijskoj
  putanji radi jasnog poređenja.
- Ovo nije dio izgradnje indeksa (Amdahl se ne odnosi na izgradnju); utiče samo na upite sa
  vrlo velikim brojem pojavljivanja. Za upite s malo pojavljivanja (`k < 65536`) kod je
  serijski i nepromijenjen.
- Cutoffi (`2¹⁶` za kopiju/sort, `2¹⁴` za taskove) su razumna početna vrijednost, **nisu
  podešeni** mjerenjem; to ostaje za završno mjerenje na punjaču.

*(Sekcija 5, batch upiti: čeka dogovor o interfejsu prije implementacije.)*

## 6. Sufiksni niz: SA-IS i proširenje SA (`src/suffix_array.cpp`)

SA-IS se paralelizuje u koracima; induce skenovi (inherentno sekvencijalni) za sada ostaju
serijski. Ulazi: periodični (`test-100MB.txt`, medijan od 5) i nasumični (`random-100MB.txt`,
medijan od 3) — vidi [README.md](README.md#ulazi-za-mjerenje). Testovi: linearna provjera
ispravnosti SA za velike ulaze (permutacija + uslov `rank[a+1] < rank[b+1]` za susjedne redove
s istim prvim znakom; provjera je i sama testirana na namjerno pogrešnim nizovima), ulazi
nasumični (abecede 2, 4, 256), periodični, `aaaa…`, dugi nizovi istih znakova, polovično
bez LMS pozicija, Fibonaccijeva riječ (duboka rekurzija), veličine oko praga; u OpenMP
buildu sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12.

### Korak 1: proširenje SA na `size_t` i `fill(-1)` u `induce`

- Proširenje 32-bitnog SA u `size_t` (`build_with_index`): čist map (`sa[i]` → `result[i+1]`),
  `parallel for schedule(static)`, prag 65536. **Zadržano.**
- `std::fill(sa, -1)` na početku `induce` (2× po nivou, 400 MB za 100 MB teksta) je
  paralelizovan kao `parallel for`, pa **vraćen**: faza sufiksnog niza na periodičnom ulazu
  je bila 2,538 s (`release`) naspram 2,609 s (`omp-release`, 1 nit) i 2,553–2,656 s
  (2–12 niti) — bez dobitka, a sa 1 niti ~3 % sporije.
- Uzrok: kompajler serijski `std::fill` sa −1 (svi bajtovi `0xFF`) pretvara u `memset`
  (`release`: 36 referenci na `memset` u `suffix_array.cpp`, `omp-release`: 28 — nestali su
  upravo paralelizovani `fill`-ovi). U OpenMP regionu vrijednost stiže kao `firstprivate`
  varijabla, pa kompajler generiše obične upise. Običan upis u liniju keša koje nema u kešu
  prvo čita cijelu liniju iz RAM-a (*read-for-ownership*), pa popuna 400 MB pomjera ~800 MB;
  bibliotečki `memset` za velike blokove (vjerovatno) koristi upise bez tog čitanja (~400 MB).
  Više niti samo nadoknadi udvostručeni saobraćaj. (Saobraćaj nije direktno izmjeren —
  Hyper-V onemogućava hardverske brojače; zaključak iz mašinskog koda i izmjerenog efekta.)
- Pouka: kod memory-bound petlji bitna je i količina prenesenih bajtova, ne samo broj niti;
  optimizovana bibliotečka funkcija je jak serijski protivnik. Moguće kasnije: `memset` po
  bloku u svakoj niti (paralelizam + upisi bez RFO), zajedno s nuliranjem `std::vector`-a.

Korak 1 nije zasebno mjeren nakon vraćanja `fill`-a (proširenje je ~0,02 s, ispod šuma); ulazi
u mjerenje koraka 2.

### Korak 2: izdvajanje sortiranih LMS pozicija

Serijski (`for (v : sa) if (lms_map[v] != -1) sorted_lms.push_back(v)`) je ~17 % vremena
SA-IS-a na periodičnom ulazu (baseline, linije 95–96), zbog nasumičnog pristupa `lms_map[v]`.
Provjera je nezavisna po elementu, ali mjesto upisa zavisi od broja LMS pozicija prije
elementa → **filter sa očuvanim redoslijedom (kompakcija)**:

1. svaka nit (ručna statička podjela `sa`) sabije LMS pozicije svog bloka **na početak tog
   bloka u `sa`** (indeks upisa nikad ne prestiže indeks čitanja) i upiše broj u svoj
   `alignas(64)` slot — nasumični pristup `lms_map` se radi samo jednom po elementu;
2. `#pragma omp barrier`, pa `#pragma omp single` (bez `nowait` — prolaz 3 čita rezultat):
   ekskluzivna prefiksna suma p brojeva → offset bloka u rezultatu;
3. svaka nit sekvencijalno kopira svoj sabijeni blok na svoj offset.

`sa` se smije koristiti kao radni prostor jer ga sljedeći `induce` ionako cijelog prepiše;
zato nema privatnih bafera po nitima (do m × 4 B dodatne memorije). Jedan region sa dvije
sinhronizacione tačke („persistent team“) umjesto više regiona. Rezultat je identičan
serijskom: blokovi su poredani po rednom broju niti, a unutar bloka se redoslijed ne mijenja.

#### Mjerenje (koraci 1 + 2)

Periodični ulaz:

| Build / niti | Sufiksni niz [s] | S(p) | E(p) | Ukupno izgradnja [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` (serijski) | 2,540 | 1,00 | — | 2,905 | 1,00 |
| `omp-release`, 1 | 2,499 | 1,02 | 1,02 | 2,864 | 1,01 |
| `omp-release`, 2 | 2,410 | 1,05 | 0,53 | 2,713 | 1,07 |
| `omp-release`, 4 | 2,313 | 1,10 | 0,27 | 2,629 | 1,10 |
| `omp-release`, 6 | 2,311 | 1,10 | 0,18 | 2,642 | 1,10 |
| `omp-release`, 12 | 2,306 | 1,10 | 0,09 | 2,631 | 1,10 |

Nasumični ulaz:

| Build / niti | Sufiksni niz [s] | S(p) | E(p) | Ukupno izgradnja [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` (serijski) | 13,337 | 1,00 | — | 14,309 | 1,00 |
| `omp-release`, 1 | 13,624 | 0,98 | 0,98 | 14,637 | 0,98 |
| `omp-release`, 2 | 13,567 | 0,98 | 0,49 | 14,366 | 1,00 |
| `omp-release`, 4 | 13,347 | 1,00 | 0,25 | 14,075 | 1,02 |
| `omp-release`, 6 | 13,207 | 1,01 | 0,17 | 13,890 | 1,03 |
| `omp-release`, 12 | 12,822 | 1,04 | 0,09 | 13,444 | 1,06 |

Efikasnost faze je niska po definiciji: paralelizovan je samo mali dio faze, a ostatak
(induce) je serijski — S(p) i E(p) ovdje mjere Amdahlov efekat, ne kvalitet paralelne petlje.

#### Analiza

- **Periodični ulaz:** faza pada za ~0,23 s (9 %), u skladu s procjenom (2,25–2,35 s);
  ukupna izgradnja je **1,10× brža** — prvi dobitak jasno iznad šuma. Sa 1 niti nema gubitka
  (jednostavnija petlja od `push_back`). Zasićenje od 4 niti; izdvajanje (~0,4 s serijski)
  je ubrzano procijenjeno ~2–2,5× (vrijeme samog izdvajanja nije zasebno mjereno).
- **Nasumični ulaz:** mjerenje je bilo bučno (serijski SA 13,34 s naspram 13,66 s u ranijoj
  sesiji; C tabela sa 2 niti 0,028 s umjesto ~0,017 s), pa su razlike od 0,1–0,2 s
  nepouzdane; jasan je samo dobitak sa 12 niti (~0,5 s, 4 %).
- **SMT pomaže latenciji:** na nasumičnom ulazu je 12 niti najbolje (za razliku od
  sekvencijalnih, propusnošću ograničenih petlji) — dvije logičke niti na jezgri zajedno
  čekaju više promašaja keša; dok jedna čeka RAM, druga radi.
- Relativni dobitak na nasumičnom ulazu je mnogo manji, jer su induce skenovi tamo znatno
  skuplji, pa izdvajanje čini manji dio faze. Potvrđeno uProf profilom (sljedeća sekcija).

### Profil na nasumičnom ulazu i promjena redoslijeda

uProf Hotspots na nasumičnom ulazu (detalji u [baseline.md](baseline.md#profil-na-nasumičnom-ulazu-uprof-hotspots-2026-12-07)):
induce skenovi 55 % CPU vremena (periodični ~37 %), imenovanje LMS podnizova 17 % (~7,5 %),
izdvajanje LMS 6 %, detekcija LMS 6 %, histogram 3 %, L/S klasifikacija 1,4 %. Na osnovu
toga je promijenjen redoslijed: prvo imenovanje (najveći preostali paralelizabilni dio),
zatim detekcija LMS + histogram, a **L/S klasifikacija se ne paralelizuje** — 1,4 % vremena
uz najsloženije rješenje (rekurencija zdesna nalijevo, chunk + carry fix-up) nije vrijedno
složenosti. Gornja granica za SA fazu bez paralelnog induce-a: 12,7 / 7,66 ≈ 1,65×.

### Korak 3: imenovanje LMS podnizova i mapiranje nazad

Imenovanje dodjeljuje svakom LMS podnizu broj (jednaki podnizovi isto ime) i pravi kraći
niz `rec_s` za rekurziju. Poređenje susjednih podnizova u `sorted_lms` je nezavisno, ali ime
u iteraciji `i` je broj promjena do `i` — **inkluzivna prefiksna suma zastavica „različit od
prethodnog“**. Upis `rec_s[lms_map[v]] = ime` je rasut, bez sudara. Skupi su nasumični
pristupi `lms_map[r]` i `lms[lms_map[r] + 1]` (kraj podniza).

- `lms_substrings_differ`: poređenje izdvojeno u funkciju, logika identična originalu.
- `name_lms_substrings`: isti kostur kao korak 2 — jedan region, prolaz 1 (poređenje,
  brojanje promjena po bloku), `barrier` + `single` (prefiksna suma → početno ime bloka i
  ukupan broj imena), prolaz 2 (upis imena). Između prolaza se odredište i zastavica svakog
  `i` čuvaju u `sa` (`sa[i]`, `sa[m + i]`; dvije LMS pozicije nikad nisu susjedne, pa
  `m ≤ n/2`) — prolaz 2 ne ponavlja nasumične pristupe, a dodatna memorija nije potrebna.
- `schedule(static)`, ne `dynamic`: prefiksna suma traži jedan neprekinut blok po niti
  poznatim redom, a cijenu elementa određuju dva nasumična učitavanja (približno jednaka),
  ne dužina poređenja.
- Mapiranje nazad (`sorted_lms[i] = lms[rec_sa[i]]`): čist map, `parallel for static`.

### Korak 4: detekcija LMS pozicija i histogram bucketa

- **Detekcija LMS** (`find_lms_positions`): kompakcija sa očuvanim redoslijedom kao u koraku 2,
  ali `m` nije poznat unaprijed, a `lms` se ne smije alocirati u regionu (`bad_alloc`). Zato
  dva regiona: brojanje po bloku → prefiksna suma i alokacija `lms(m)` izvan regiona → upis
  `lms_map[i]` i `lms[k]`. Blokovi su fiksirani unaprijed (`blocks = omp_get_max_threads()`,
  petlja preko blokova sa `schedule(static)`), jer OpenMP ne garantuje da će dva regiona
  dobiti isti broj niti — offset bloka tako uvijek odgovara istom komadu niza. Dvije stare
  petlje (`lms_map[i] = m++` i `push_back`) su spojene u jedan prolaz upisa.
  `lms_map(n + 1, -1)` ostaje serijski `memset` (pouka iz koraka 1).
- **Histogram** (`count_bucket_sizes`): obrazac C tabele (privatni histogram po niti +
  serijski merge). Veličina abecede je poznata tek u toku rada, pa su histogrami komadi
  jednog vektora (`stride = 2·(upper+1) + 16`), razdvojeni razmakom od 16 brojača (64 B) —
  nijedna linija keša nema brojače dvije niti (ekvivalent `alignas(64)` za niz promjenljive
  veličine). Paralelno samo za abecedu ≤ 65536 simbola: u rekurziji na nasumičnom tekstu
  abeceda (broj imena) doseže desetine miliona, pa bi privatni histogrami koštali više
  memorije i vremena od samog brojanja — tamo ostaje serijski (time–memory kompromis).

#### Mjerenje (koraci 3 i 4)

Svaki korak je mjeren posebno, u svojoj sesiji (`release` i `omp-release` jedan za drugim).
Nasumični ulaz — faza sufiksnog niza [s]:

| Nakon koraka | `release` | 1 | 2 | 4 | 6 | 12 |
|---|---|---|---|---|---|---|
| 3 (imenovanje) | 13,269 | 13,231 | 11,733 | 11,179 | 11,021 | 11,091 |
| 4 (detekcija + histogram) | 13,356 | 13,080 | 11,191 | 10,390 | 10,144 | **10,049** |

Periodični ulaz — faza sufiksnog niza [s]:

| Nakon koraka | `release` | 1 | 2 | 4 | 6 | 12 |
|---|---|---|---|---|---|---|
| 3 (imenovanje) | 2,533 | 2,509 | 2,342 | 2,266 | 2,180 | 2,169 |
| 4 (detekcija + histogram) | 2,519 | 2,525 | 2,285 | 2,203 | 2,091 | **2,074** |

Stanje nakon koraka 4 (S(p) prema `release` iz iste sesije):

| Build / niti | SA nasumični [s] | S(p) | E(p) | Ukupno nasumični [s] | S(p) | SA periodični [s] | S(p) | Ukupno periodični [s] | S(p) |
|---|---|---|---|---|---|---|---|---|---|
| `release` | 13,356 | 1,00 | — | 14,314 | 1,00 | 2,519 | 1,00 | 2,894 | 1,00 |
| `omp-release`, 1 | 13,080 | 1,02 | 1,02 | 14,081 | 1,02 | 2,525 | 1,00 | 2,886 | 1,00 |
| `omp-release`, 2 | 11,191 | 1,19 | 0,60 | 11,922 | 1,20 | 2,285 | 1,10 | 2,586 | 1,12 |
| `omp-release`, 4 | 10,390 | 1,29 | 0,32 | 11,013 | 1,30 | 2,203 | 1,14 | 2,515 | 1,15 |
| `omp-release`, 6 | 10,144 | 1,32 | 0,22 | 10,747 | 1,33 | 2,091 | 1,20 | 2,425 | 1,19 |
| `omp-release`, 12 | 10,049 | 1,33 | 0,11 | 10,661 | 1,34 | 2,074 | 1,21 | 2,410 | 1,20 |

#### Analiza

- **Korak 3 (nasumični):** faza −2,25 s u odnosu na serijsku verziju (zajedno s korakom 2).
  Paralelizovani dijelovi (izdvajanje + imenovanje + mapiranje nazad, ~3,5 s CPU u profilu)
  traju ~1,2 s → ubrzani ~2,8×. Najveći skok je već sa 2 niti — tipično za posao ograničen
  latencijom (druga nit udvostruči broj istovremeno čekanih promašaja keša).
- **Korak 4 (nasumični):** još −0,88 s sa 6 niti. Dio dobitka nije od paralelizacije: sa
  1 niti je faza ~0,28 s brža od `release` jer je detekcija LMS prepisana iz dva prolaza
  sa `push_back` u jedan prolaz brojanja i jedan upisa na tačno mjesto.
- **Periodični ulaz:** koraci 3 i 4 donose po ~0,1 s (manji udio tih dijelova); ukupno 1,20×.
- **Amdahl nakon koraka 4 (nasumični, 6 niti, SA ≈ 10,1 s):** induce skenovi (~7,7 s) su
  ~76 % preostalog vremena faze. Laki dijelovi su iscrpljeni — i beskonačno brzi ne bi
  spustili fazu ispod ~7,9 s. Dalji napredak zahtijeva paralelizaciju induce skenova.

### Eksperiment: paralelni induce sa blokovima (odloženo)

Induce sken čita vlastite upise (`sa[i]` je možda upisan ranije u istom skenu), a redoslijed
upisa u bucket (`buf[c]++`) određuje rezultat, pa se ne može podijeliti na niti po indeksu.
Isprobana je ideja iz literature (*block-buffered induce*) kao zaseban dijagnostički program
(van repozitorija; serijski SA-IS, svaki sken urađen originalno i novim načinom, rezultat
uvijek identičan): sken se dijeli na blokove; **priprema** (paralelno) za svako mjesto bloka
čita `v = sa[j]` i nasumično `s[v-1]`/`ls[v-1]`, **smještanje** (sekvencijalno, redom skena)
upisuje u `sa` pomoću pripremljenih podataka; mjesta upisana nakon pripreme se obrađuju
direktno („živa“). Mjereno je vrijeme samih skenova u odnosu na originalne iz istog pokretanja:

| Varijanta (6 niti) | Nasumični | Periodični |
|---|---|---|
| priprema pa smještanje, blok 256K | 1,27× | 0,44× |
| preklapanje faza (`task depend` + `taskloop`), prsten od 12 blokova | 1,33× | 0,62× |
| preklapanje, prsten od 3 bloka, blok 128K | **1,87×** | **0,79×** |

- „Živih“ mjesta je 0,1–3 % — redoslijed skena nije problem. Problem je što je i
  **smještanje** skupo (nasumični upisi u `sa`, *read-for-ownership*), pa postaje novi
  sekvencijalni dio; preklapanje faza ga sakriva samo djelimično. Veći prsten je gori:
  priprema daleko unaprijed zastari (15–26 % živih mjesta).
- Na periodičnom ulazu originalni sken već pogađa keš, pa dodatni posao (pripremljeni podaci
  iz keša druge jezgre, oznake) uvijek gubi; sa 1 niti 0,51×.
- Odluka: **odloženo**. Prije toga je isprobana jeftinija, serijska ideja (korak 5), koja
  pomaže na oba ulaza i smanjuje upravo ona nasumična čitanja koja bi priprema skrivala.

### Korak 5: serijska optimizacija induce-a (tip iz susjednih slova)

Svaki induce korak za element `v` čita **dva** nasumična mjesta: tip `ls[v-1]` i slovo
`s[v-1]`. Tip se može izračunati iz slova: `v-1` je S ako je `s[v-1] < s[v]`, L ako je
`s[v-1] > s[v]`, a ako su jednaka, ima tip od `v`. Tip od `v` je poznat iz mjesta `i` na kojem
je `v` pročitan: mjesta ispod `sum_s[c0]` su L-dio bucketa slova `c0 = s[v]`, ostala S-dio.
`s[v-1]` i `s[v]` su susjedni bajtovi (isto učitavanje iz memorije), a `sum_s` na glavnom nivou
ima 256 elemenata (uvijek u kešu). Nema dodatne memorije; `ls` ostaje (trebaju ga klasifikacija,
histogram, detekcija LMS), samo ga induce više ne čita.

**Ovo nije paralelizacija** — ubrzava i serijski `release` build. Zato je od ovog koraka
serijska referenca nova (vidi [baseline.md](baseline.md#nova-serijska-referenca-tip-sufiksa-iz-susjednih-slova-2026-12-07)),
a ubrzanje od niti se računa prema njoj; ranije tabele ove sekcije su računate prema staroj.

- Dijagnostika (zaseban program, samo skenovi, serijski): nasumični 1,66×, periodični 1,13×.
- U pravom programu (serijski SA): nasumični 13,356 → 11,502 s (**−1,85 s, 1,16×**), periodični
  2,519 → 2,460 s (−0,06 s, 1,02×). Induce na nasumičnom ulazu je tako ~7,7 → ~5,9 s (~1,3×).
  Dobitak je manji od dijagnostike, jer su tamo skenovi trajali 11,4 s naspram ~7,7 s u pravom
  programu (drugačiji program, druga kopija SA u memoriji) — dijagnostika je dobro pokazala
  **da li** ideja pomaže, ali iznos se mora izmjeriti u pravom programu.

#### Mjerenje (stanje nakon koraka 5)

Nasumični ulaz (medijan od 3; 12 niti ponovljeno u drugoj sesiji jer je u prvoj računar bio
opterećen — učitavanje i Rank, koji ne zavise od broja niti, bili su ~2× sporiji; 6 niti u
istoj ponovljenoj sesiji: 8,570 s, potvrđeno):

| Build / niti | SA [s] | S(p) | E(p) | Ukupno [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` (nova ref.) | 11,502 | 1,00 | — | 12,465 | 1,00 |
| `omp-release`, 1 | 11,726 | 0,98 | 0,98 | 12,744 | 0,98 |
| `omp-release`, 2 | 9,606 | 1,20 | 0,60 | 10,340 | 1,21 |
| `omp-release`, 4 | 8,724 | 1,32 | 0,33 | 9,347 | 1,33 |
| `omp-release`, 6 | 8,554 | 1,34 | 0,22 | 9,179 | **1,36** |
| `omp-release`, 12 | 8,532 | 1,35 | 0,11 | 9,145 | **1,36** |

Periodični ulaz (medijan od 5). Prvi `release` iz sesije je odbačen (SA 2,616 s, sporije nego
prije koraka 5, dok je isti kod u `omp-release` sa 1 niti bio brži — šum); ponovljen je zajedno
sa `omp-release`, 1 nit (2,460 s naspram 2,465 s — slaganje kao u ranijim sesijama). Redovi za
2–12 niti su iz prve sesije:

| Build / niti | SA [s] | S(p) | E(p) | Ukupno [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` (nova ref.) | 2,460 | 1,00 | — | 2,832 | 1,00 |
| `omp-release`, 1 | 2,465 | 1,00 | 1,00 | 2,825 | 1,00 |
| `omp-release`, 2 | 2,252 | 1,09 | 0,55 | 2,568 | 1,10 |
| `omp-release`, 4 | 2,137 | 1,15 | 0,29 | 2,443 | 1,16 |
| `omp-release`, 6 | 2,023 | 1,22 | 0,20 | 2,321 | **1,22** |
| `omp-release`, 12 | 2,012 | 1,22 | 0,10 | 2,338 | 1,21 |

#### Analiza

- **Ukupni napredak od originalne serijske verzije** (`release` prije koraka 5) do 12 niti:
  nasumični 14,314 → 9,145 s = **1,57×** (trik ~1,15× × niti ~1,36×), periodični
  2,894 → 2,321 s (6 niti) = **1,25×**.
- Ubrzanje od niti prema novoj referenci je približno isto kao prije koraka 5 (nasumični
  1,34× → 1,36×, periodični 1,20× → 1,22×): trik je skratio upravo serijski dio (induce), i to
  za približno isto apsolutno vrijeme u serijskoj i paralelnoj verziji (~1,6–1,85 s).
- **Amdahl (nasumični, 6 niti, SA ≈ 8,55 s):** induce skenovi (~5,9 s) su i dalje ~69 %
  faze. Sljedeći mogući korak je paralelni induce (eksperiment iznad), koji bi se sada
  nadogradio na korak 5 — njegov potencijal je manji nego prije, jer je dio nasumičnih
  čitanja koja bi priprema skrivala već uklonjen.

### Korak 6: paralelni induce (protočna obrada blokova, OpenMP taskovi)

Eksperiment iznad je ponovljen na vrh koraka 5 (dijagnostika, samo skenovi, 6 niti, blok 64K,
prsten 3): nasumični 5,94 → 4,33 s (1,37×), periodični 0,92×, 1 nit 0,50–0,54×. Manje nego
prije koraka 5 (1,87×), jer je trik već uklonio dio čekanja koje priprema skriva. Ugrađeno:

- **`induced_symbol`** — pravilo koraka 5 u jednoj funkciji; koriste ga i serijski
  (`induce_scan_serial`) i paralelni sken, pa ne mogu računati različito.
- **`induce_scan_parallel`** — sken podijeljen na blokove od 65 536 mjesta (L-sken s lijeva,
  S-sken s desna); za blok `k` dva taska:
  - **priprema** `task depend(out: dep[slot])` sa `taskloop num_tasks(team)` unutra — cijeli
    tim računa `induced_symbol` za sva mjesta bloka u prstenasti bafer (nasumična čitanja
    `s[v-1]`, `s[v]` — to je skupi dio);
  - **smještanje** `task depend(in: dep[slot]) depend(inout: order)` — jedna nit, redom skena,
    upisuje `v-1` pomoću pripremljenog simbola (`buf[c]++` ostaje sekvencijalan).
  - Zavisnosti: smještanje(k) čeka pripremu(k) i smještanje(k−1); priprema(k+3) čeka
    smještanje(k) (isti bafer). Dok jedna nit smješta blok `k`, ostale pripremaju `k+1`, `k+2`.
  - Mjesto koje smještanje upiše u blok koji je možda već pripremljen dobija „prljavu“ oznaku i
    računa se ponovo (~1,5–2,6 % mjesta) → rezultat identičan serijskom.
  - Priprema čita `sa` dok smještanje piše: `#pragma omp atomic read/write` (na x86 obične
    instrukcije, ali bez data race-a u smislu C++ standarda).
  - Mali prsten je namjeran: priprema 12–24 bloka unaprijed zastari (15–26 % prljavih mjesta).
- Uključuje se samo u OpenMP buildu, za **≥ 4 niti** i nivo SA-IS-a sa ≥ 4 bloka; baferi
  (~1 MB) se alociraju prije regiona. Sa 2 niti (jedan pomoćnik) je bilo sporije od serijskog
  skena na oba ulaza (nasumični SA 11,37 s naspram 9,61 s).
- **Usporenje serijskog puta bez promjene serijskog koda:** prva verzija je sa 1 niti bila
  ~0,2 s (≈ 7 %) sporija od `release` na periodičnom ulazu. Uzrok: lambda `induce` je zbog
  paralelne grane postala veća i GCC je više nije ugrađivao (*inline*) u `sa_is` (u objektnom
  fajlu postoji zaseban `operator()`), pa su zarobljene promjenljive dohvatane preko
  reference. Rješenje: `__attribute__((always_inline))` na lambdi; isprobano bez efekta i
  vraćeno: `noinline` na paralelnoj funkciji, `always_inline` na `induced_symbol`. Pouka:
  dodavanje paralelnog koda može usporiti serijski put — mjeriti i sa 1 niti.

#### Mjerenje (stanje nakon koraka 6)

Nasumični ulaz (medijan od 3; `release` mjeren dvaput: 11,628 / 11,698 s, koristi se prvi):

| Build / niti | SA [s] | S(p) | E(p) | Ukupno [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` | 11,628 | 1,00 | — | 12,594 | 1,00 |
| `omp-release`, 1 | 12,312 | 0,94 | 0,94 | 13,329 | 0,94 |
| `omp-release`, 2 | 10,530 | 1,10 | 0,55 | 11,265 | 1,12 |
| `omp-release`, 4 | 6,800 | 1,71 | 0,43 | 7,420 | 1,70 |
| `omp-release`, 6 | 6,205 | 1,87 | 0,31 | 6,811 | **1,85** |
| `omp-release`, 12 | 6,244 | 1,86 | 0,16 | 6,858 | 1,84 |

Periodični ulaz (medijan od 5). `release` iz ove sesije (2,691 s) je odbačen kao šum — isti
serijski kod je u prethodnoj sesiji dao 2,460 s, `omp-release` sa 1 niti ovdje 2,483 s, a
kontrolna pokretanja nakon izmjene 2,50–2,56 s; S(p) je računat prema 2,460 / 2,832 s
(korak 5):

| Build / niti | SA [s] | S(p) | E(p) | Ukupno [s] | S(p) ukupno |
|---|---|---|---|---|---|
| `release` (korak 5) | 2,460 | 1,00 | — | 2,832 | 1,00 |
| `omp-release`, 1 | 2,483 | 0,99 | 0,99 | 2,843 | 1,00 |
| `omp-release`, 2 | 2,244 | 1,10 | 0,55 | 2,548 | 1,11 |
| `omp-release`, 4 | 1,975 | 1,25 | 0,31 | 2,277 | 1,24 |
| `omp-release`, 6 | 1,891 | 1,30 | 0,22 | 2,209 | **1,28** |
| `omp-release`, 12 | 2,061 | 1,19 | 0,10 | 2,393 | 1,18 |

#### Analiza

- **Najveći pojedinačni dobitak u projektu:** nasumični SA sa 6 niti 8,554 → 6,205 s (−2,35 s),
  ubrzanje od niti 1,36× → **1,85×**. Od originalne serijske verzije (14,314 s) do 6 niti
  (6,811 s) izgradnja je **2,10× brža**; periodični 2,894 → 2,209 s = **1,31×**.
- Dobitak je veći od procjene iz dijagnostike (~1,6 s): dio dolazi od ispravke ugradnje
  lambde, koja je u prvoj verziji usporavala i paralelni put (prva verzija: SA 7,70 s sa 6 niti).
- **Od 4 niti** je skok najveći (2 → 4 niti: 10,53 → 6,80 s): tek tada pomoćnici rade
  (pravilo ≥ 4), a priprema je latencijom ograničena pa joj više niti pomaže.
- **12 niti nije bolje od 6**; na periodičnom je čak gore (1,891 → 2,061 s, a sa korakom 5 je
  12 niti bilo 2,012 s). Vjerovatan uzrok (nije izmjeren): sa SMT-om nit koja smješta dijeli
  jezgru sa pomoćnikom, a smještanje je sekvencijalni dio — svako njegovo usporenje direktno
  produžava sken. Ograničenje: OpenMP ne daje prenosiv način da se smještanje „zaštiti“
  (logičke niti se ne razlikuju od fizičkih jezgara), pa je ostavljeno.
- **1 i 2 niti:** sa 1 niti kontrolna pokretanja (`release` 11,69–11,97 s, `omp-release`
  11,62–11,68 s) pokazuju da nema razlike; 12,312 s u tabeli je vjerovatno šum. Sa 2 niti
  (10,53 s; kontrolno 9,91–10,44 s) je ~0,3–0,9 s sporije nego u koraku 5 (9,61 s), iako se
  izvršava isti serijski induce — razlika između sesija, nije razjašnjena.
- **Amdahl:** sekvencijalno smještanje (nasumični upisi u `sa`, *read-for-ownership*) je
  granica ovog pristupa — pomoćnici mogu donijeti podatke, ali upis mora ići strogo redom
  skena. Zato su induce skenovi u dijagnostici bili ~1,4×, a ne ~p× brži.

## 7. Završno stanje

### 7.1 Ukupno po fazama (100 MB, 6 niti)

„Prije“ je serijski baseline prije OpenMP faze ([baseline.md](baseline.md#dopuna-nasumični-ulaz-2026-12-06),
`release`, isti računar). „Poslije“: periodični iz sesije nakon spajanja kolegičinog dijela
(sve komponente paralelizovane); nasumični iz sesije koraka 6 — tada je Rank (Occ) još bio
serijski, pa je ukupno na nasumičnom ulazu konzervativno (~0,1 s više nego sada).

| Faza | Periodični prije [s] | Poslije, 6 niti [s] | Ubrzanje | Nasumični prije [s] | Poslije, 6 niti [s] | Ubrzanje |
|---|---|---|---|---|---|---|
| Učitavanje | 0,106 | 0,110 | — (serijsko) | 0,104 | 0,106 | — (serijsko) |
| Sufiksni niz | 2,547 | 1,862 | 1,37× | 13,663 | 6,205 | **2,20×** |
| BWT | 0,172 | 0,142 | 1,21× | 0,782 | 0,438 | 1,79× |
| C tabela | 0,027 | 0,006 | 4,5× | 0,030 | 0,007 | 4,3× |
| Rank (Occ) | 0,155 | 0,049 | 3,2× | 0,157 | 0,158 ¹ | — |
| **Ukupno izgradnja** | **2,900** | **2,079** | **1,39×** | **14,633** | **6,811** | **2,15×** |

¹ Mjereno prije spajanja paralelnog Rank-a (sekcija 3).

Dio dobitka na nasumičnom ulazu je serijska optimizacija (korak 5, ~1,15×); ubrzanje samo
od niti prema serijskoj verziji sa korakom 5 je 1,85× (sekcija 6, korak 6).

### 7.2 Profil: serijski naspram 6 niti (uProf, nasumični 100 MB)

Sesije `build/uprof/final-serial-random-100MB` (`profile`) i `build/uprof/final-omp6-random-100MB`
(`omp-profile`, `OMP_NUM_THREADS=6`), komanda kao u [baseline.md](baseline.md):

| | Serijski | 6 niti |
|---|---|---|
| Izgradnja (`--timing`, pod profilerom) | 13,00 s | 7,08 s (1,84×) |
| Trajanje sesije | 13,97 s | 8,00 s |
| CPU vrijeme procesa | 11,99 s (jedna nit) | 24,70 s (niti: 5,62 / 4,13 / 4,13 / 3,90 / 3,77 / 3,16 s) |
| Najskuplje funkcije | `sa_is` (induce skenovi inline) 5,76 s; rekurzija 2,13 s; `induce_scan_serial` 1,16 s; izdvajanje LMS 0,86 s; BWT 0,79 s | `induce_scan_parallel` (glavni nivo, priprema) 4,95 s; imenovanje 3,64 s; `induce_scan_parallel` (rekurzija) 2,81 s; BWT 2,80 s; izdvajanje LMS 2,54 s |

- CPU vrijeme se udvostručilo (12 → 25 s), a trajanje skoro prepolovilo: niti rade paralelno,
  ali svaka sporije, jer dijele propusnost memorije i čekaju nasumične pristupe.
- Nit koja kreira taskove i smješta (sekvencijalni dio induce-a) ima najviše CPU vremena
  (5,62 s); ostale su ujednačene (3,2–4,1 s) — opterećenje je dobro raspoređeno.

### 7.3 Veći ulaz: 500 MB (periodični) — granica memorije

Mjereno 2026-12-07, na punjaču, sve druge aplikacije zatvorene (dostupno 10,3 GB RAM-a),
medijan od 3 nakon zagrijavanja. Bez swapa (čitanje sa diska ~350 stranica/s, najmanje
dostupne memorije tokom izgradnje 2 GB, vršni working set 8,58 GB) i bez pada takta (stabilno
~4,2 GHz tokom 6-nitnog pokretanja).

| Build / niti | Učitavanje | SA [s] | BWT | C tabela | Rank | Ukupno [s] | S(p) |
|---|---|---|---|---|---|---|---|
| `release` | 0,592 | 13,045 | 0,867 | 0,143 | 0,794 | 14,839 | 1,00 |
| `omp-release`, 1 | 0,532 | 12,325 | 0,889 | 0,139 | 0,795 | 14,148 | 1,05 |
| `omp-release`, 2 | 0,555 | 10,982 | 0,660 | 0,075 | 0,452 | 12,168 | 1,22 |
| `omp-release`, 4 | 0,542 | 11,078 | 0,698 | 0,039 | 0,280 | 12,095 | 1,23 |
| `omp-release`, 6 | 0,579 | 13,889 | 0,837 | 0,047 | 0,307 | 15,076 ² | 0,98 |
| `omp-release`, 12 | 0,612 | 11,977 | 0,891 | 0,035 | 0,219 | 13,119 | 1,13 |

² Nepouzdano: tri pojedinačna 6-nitna pokretanja poslije serije dala su 13,02 / 12,38 / 12,42 s
(SA 11,35–11,92 s), tj. ~1,2×. Rasipanje između pokretanja na 500 MB je mnogo veće nego na 100 MB.

**Ponovljeno 2026-12-08** (`omp-release`, 6 niti, medijan od 3 nakon zagrijavanja, na punjaču):

| Build / niti | Učitavanje | SA [s] | BWT | C tabela | Rank | Ukupno [s] | S(p) |
|---|---|---|---|---|---|---|---|
| `omp-release`, 6 | 0,589 | 10,906 | 0,803 | 0,033 | 0,232 | **11,915** | **1,25** |

Ovaj red zamjenjuje poremećeni 6-nitni red iz serije iznad (i u PDF izvještaju).

uProf (sesije `build/uprof/final-serial-500MB` i `build/uprof/final-omp6-500MB`), CPU vrijeme
istih funkcija:

| Funkcija | Serijski | 6 niti (zbir svih niti) |
|---|---|---|
| izdvajanje LMS | 1,77 s | 5,79 s |
| BWT | 0,76 s | 3,94 s |
| detekcija LMS | 0,77 s | 2,37 s |
| proširenje SA (`build_with_index`) | ~0,40 s | 2,61 s |
| **cijeli proces** | **13,0 s** (trajanje 16,0 s) | **34,5 s** (trajanje 14,1 s) |

- Isti posao sa 6 niti troši **3–6× više CPU vremena**: niti uglavnom čekaju memoriju, pa
  zajedno jedva stignu jednu nit. Na 100 MB su nizovi ~1,7 GB, na 500 MB ~9 GB.
- Vjerovatni uzroci (nisu izmjereni — Hyper-V onemogućava hardverske brojače): zasićena
  propusnost memorije i promašaji TLB-a na višegigabajtnim nizovima, koji su pod Hyper-V-om
  skuplji (dvostruko prevođenje adresa). Ubrzanje zato ne raste s veličinom ulaza nego pada —
  memorija je granica skaliranja ovih faza, a ne broj jezgara.
- **Veličina se poredi na istoj vrsti ulaza** (nasumični 100 MB naspram periodičnog 500 MB bi
  miješao uticaj vrste ulaza i veličine). Periodični, 6 niti, ukupno izgradnja:

  | Periodični | Serijski [s] | 6 niti [s] | Ubrzanje |
  |---|---|---|---|
  | 100 MB | 2,900 | 2,079 | 1,39× |
  | 500 MB | 14,839 | 11,915 | 1,25× |

  uProf parovi za snimke: `final-serial-periodic-100MB` / `final-omp6-periodic-100MB`
  (pod profilerom 3,34 / 2,37 s, 1,41×; profiler sa call stackovima usporava program
  ~10–15 %, pa brojke u tabelama potiču iz mjerenja bez profilera) i `final-serial-500MB` /
  `final-omp6-500MB`. Thread Concurrency Graph: na 500 MB radi samo jedna nit ~3,9 s od 14,1 s
  (na nasumičnom 100 MB ~1,2 s od 8,0 s) — serijski dio raste s veličinom (učitavanje,
  popunjavanje i prvi dodir ~9 GB memorije), pa po Amdahlu granica pada na ~3,5×.
- Nasumični 500 MB nije mjeren (dovoljan je jedan ulaz od 500 MB; periodični je postojao).
- **1 GB nije mjeren:** izgradnja treba ~17 B RAM-a po bajtu ulaza (~17 GB > 15,3 GB), pa ide u
  swap (vidi baseline.md); paralelizacija ne mijenja potrošnju memorije (dodaje ~1 MB bafera za
  induce i `k` elemenata za Locate). Za 1 GB bi trebalo promijeniti format indeksa (npr. 32-bitni
  SA) — zasebna odluka, van ove faze.

### 7.4 Preostali serijski dijelovi

- Učitavanje dokumenta (čitanje fajla + normalizacija, ~5 % izgradnje sa 6 niti na periodičnom
  ulazu) — van jezgra FM-indeksa.
- U SA-IS-u: smještanje u induce skenovima (inherentno sekvencijalno), L/S klasifikacija (~1,4 %),
  popunjavanje velikih nizova (`memset`, paralelna verzija sporija — sekcija 6, korak 1) i nivoi
  rekurzije ispod praga.
- Pojedinačni upit (backward search) — svaki korak zavisi od prethodnog intervala; paralelizovani
  su batch upiti (`count_many`/`locate_many`, `schedule(dynamic, 64)`, kolegičin dio).
