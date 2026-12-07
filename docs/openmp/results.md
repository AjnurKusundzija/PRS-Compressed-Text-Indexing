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

<!-- Sekcije 3–5 (CheckpointRank, Locate, batch upiti) radi kolegica na svojoj grani. -->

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
