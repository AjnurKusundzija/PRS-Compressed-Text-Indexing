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

Ukupna izgradnja: `release` 2,900 s, `omp-release` 2,795–2,908 s. Razlike potiču uglavnom od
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

