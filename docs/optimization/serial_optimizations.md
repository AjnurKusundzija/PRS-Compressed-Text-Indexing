# Serijske optimizacije FM-indexa (ulazi 1–4 MiB)

Ovaj dokument opisuje dvije optimizacije serijske implementacije, šta je bilo prije, šta je sada i kako se to vidi u Intel VTune profilima. Verzija je zvanično mjerena i potvrđena za ulaze od **1 do 4 MiB**. Za veće ulaze vidi odjeljak 7.

## 1. Sažetak

| | Prije | Poslije | Efekat (1–4 MiB) |
|---|---|---|---|
| **1. Suffix array** | Prefix doubling: oko log(n) prolaza kroz cijeli niz, uz nasumične pristupe memoriji | SA-IS (linearni algoritam), interni 32-bitni indeksi | `build_suffix_array` više nije vrh profila. Memory Bound programa 59,8% → 16,3%, DRAM Bound 45,5% → 4,7% |
| **2. Rank i pretraga** | `rank` skenira do 255 dvobajtnih simbola; backward search zove `rank` dvaput po koraku; C tabela jednim histogramom | Bajtni BWT i SSE2 brojanje, nova metoda `rank_pair`, četiri histograma | Rank putanja oko 2× manje CPU vremena i 1,7× manje instrukcija; `build_c_table` 98 ms → 43 ms |

## 2. Ishodišna tačka

Početni VTune profil serijske verzije (prefix doubling):

- `build_suffix_array`: 39,168 s CPU vremena, 109,9 milijardi instrukcija, glavno usko grlo.
- Memory Bound 59,8%, od toga DRAM Bound 45,5%.
- Najskuplja linija (poređenje parova rangova u glavnoj petlji): 18,212 s.

## 3. Optimizacija 1: SA-IS

**Šta je promijenjeno** (`src/suffix_array.cpp`): izgradnja suffix arraya radi SA-IS algoritmom (induced sorting), koji je linearan. Unutra se koriste 32-bitni indeksi, a rezultat se na kraju kopira u `std::vector<std::size_t>`, pa se potpis funkcije ne mijenja. Prefix doubling je zadržan samo kao rezervna varijanta za tekstove veće od oko 2 GiB.

**Ispravnost:** rezultat je identičan staroj implementaciji i naivnom sortiranju sufiksa (provjereno na desetinama hiljada nasumičnih i periodičnih kratkih tekstova, uz sve veličine abecede 1–256, prazan tekst i bajt `\0`). `ctest` na Release buildu prolazi.

**Efekat u VTune-u:**

- `build_suffix_array` se više ne pojavljuje među glavnim hotspotima. Umjesto njega vide se `sa_is<unsigned char>`, `sa_is<int>` (rekurzivni nivoi) i lambda `operator()` iz `suffix_array.cpp` (induced sorting).
- Memory Bound programa 59,8% → 16,3%, DRAM Bound 45,5% → 4,7%. To je u skladu s promjenom, ali profili nisu rađeni s istim parametrima, pa ovo nije mjerenje jedan prema jedan.
- SA-IS je sada izbalansiran: `sa_is<unsigned char>` ima CPI 0,693, Retiring 24,4%, Back-End Bound 42,2%, Front-End 17,2%, Bad Speculation 16,1%.

## 4. Optimizacija 2: rank, backward search i C tabela

**Šta je promijenjeno:**

- `include/fm_index/checkpoint_rank.hpp` i `src/checkpoint_rank.cpp`: BWT se interno čuva kao jedan bajt po simbolu umjesto dva (jedini simbol koji ne staje, sentinel, čuva se kao pozicija). Brojanje u bloku radi SSE2 (16 bajtova po instrukciji) umjesto petlje. Dodana je metoda `rank_pair(simbol, početak, kraj)` koja računa oba kraja intervala odjednom i preskače dupli posao kad su oba u istom bloku.
- `src/backward_search.cpp`: koristi `rank_pair` umjesto dva poziva `rank`.
- `src/c_table.cpp` i konstruktor `CheckpointRank`: četiri nezavisna histograma umjesto jednog, da se izbjegne lanac zavisnosti kad se isti simbol ponavlja.

Javni potpisi ostaju isti, dodana je samo `rank_pair`.

**Ispravnost:** identični rezultati kao stara implementacija za sve simbole i sve parove granica na malim BWT-ovima, i za slučajne parove na većim (uz ASan/UBSan). Ispravne greške za neispravne ulaze. `backward_search` se poklapa s naivnim brojanjem pojavljivanja. Provjerena je i putanja bez SSE2. `ctest` na Release buildu prolazi.

**Efekat u VTune-u:**

| | Prije | Poslije |
|---|---|---|
| Rank putanja, CPU vrijeme | 5,344 s (`rank`) | 2,63 s (`rank_pair` 1,361 + `count_equal` 0,614 + `_mm_loadu_si128` 0,653) |
| Rank putanja, instrukcije | 92,5 G | 54,6 G |
| `build_c_table` | 98 ms | 43 ms |
| `CheckpointRank` konstruktor | 108 ms | 94 ms |
| `build_bwt` (nije mijenjan) | 103 ms | 99 ms |
| Memory Bound / DRAM Bound | 16,3% / 4,7% | 15,2% / 4,5% |

- Stari `rank` imao je CPI 0,240 i Retiring 84,7%, dakle bio je ograničen brojem instrukcija, ne memorijom. Zato je poboljšanje došlo od smanjenja posla, a ne od prefetcha.
- Stavke konstrukcije su iz jednog dijela stabla poziva (stekovi su nepotpuni), pa služe za poređenje, a ne kao ukupna raspodjela konstrukcije.

## 5. Tok VTune profila

Isti argumenti u oba pokretanja.

| Funkcija | Poslije SA-IS | Poslije rank optimizacije |
|---|---|---|
| `CheckpointRank::rank` / `rank_pair` | 5,344 s (23,7%) | 1,361 s (7,0%) (uz inline redove ukupno 2,63 s) |
| `sa_is<unsigned char>` | 2,962 s (13,1%) | 2,578 s (13,2%) |
| `operator()` | 1,105 s (4,9%) | 0,990 s (5,1%) |
| `sa_is<int>` | 1,036 s (4,6%) | 0,884 s (4,5%) |
| `string_view::find` (okvir benchmarka) | 0,897 s (4,0%) | 0,765 s (3,9%) |
| Ostalo | 11,238 s (49,8%) | 12,890 s (66,2%) |
| Ukupno CPU vrijeme (izračunato) | oko 22,5 s | oko 19,5 s |

Nakon oba koraka SA-IS je jedina značajna stavka biblioteke. Redovi `operator()` iz `suffix_array.cpp` pripadaju SA-IS-u, pa je SA-IS zajedno oko 6 s (oko 32% profila). Odlučeno je da se dalje ne optimizuje jer naredne potencijalne optimizacije ne bi uticale na performanse.

## 6. Veći ulazi, bez formula

Službeno je ova verzija potvrđena samo za 1–4 MiB. Za veće ulaze postoje mjerenja iz zasebnog okruženja (do 128 MiB), koja nisu rađena na ciljnoj mašini ni u VTune-u, pa ih treba čitati kao smjer.

- **Nova izgradnja suffix arraya i dalje pomaže, a na ponavljanom tekstu pomaže sve više.** Stara metoda mora iznova prolaziti kroz cijeli tekst, a što je tekst veći i ponavljaniji, to joj treba više krugova. Nova obradi tekst otprilike jednom. Zato je prednost na periodičnom tekstu rasla (oko 8× na malim ulazima, oko 13× na 64 MiB). Na nasumičnom tekstu prednost je skromna (oko 2×) i ne raste.
- **Brži `rank` i pretraga i dalje pomažu.** Svaki upit radi manje posla i dira manje memorije, pa je prednost ostala i na većim ulazima (do 128 MiB pretraga je bila 2–4× brža od stare).
- **Jedan izuzetak:** izgradnja tablice za rank na velikom nasumičnom tekstu (128 MiB) bila je oko dva puta sporija nego prije, što je oko 0,3 s u poređenju s desecima sekundi izgradnje suffix arraya. Na ulazima do 32 MiB nije bilo razlike.
- **Veliki ulazi ne padaju na brzini nego na memoriji.** Izgradnja suffix arraya troši oko 30 bajtova po bajtu teksta (stara metoda oko 41), pa 1 GiB traži oko 30 GiB. Nijedna od ove dvije optimizacije to ne rješava.

## 7. Izmijenjeni fajlovi

| Fajl | Izmjena |
|---|---|
| `src/suffix_array.cpp` | SA-IS, prefix doubling zadržan kao rezerva |
| `include/fm_index/checkpoint_rank.hpp` | bajtni BWT, nova metoda `rank_pair` |
| `src/checkpoint_rank.cpp` | SSE2 brojanje, `rank_pair`, četiri histograma u konstruktoru |
| `src/c_table.cpp` | četiri histograma |
| `src/backward_search.cpp` | koristi `rank_pair` |