# Baseline prije OpenMP paralelizacije

Mjerenje serijske (optimizovane) verzije na računaru na kojem se radi paralelizacija.
Ovo je referenca za sva kasnija poređenja ubrzanja.

## Okruženje

| Stavka | Vrijednost |
|---|---|
| CPU | AMD Ryzen 5 5625U (Zen 3), 6 jezgara / 12 niti |
| RAM | 15,3 GB |
| OS | Windows 11 (25H2), WSL2 uključen → Windows radi iznad Hyper-V hipervizora |
| Kompajler | GCC 16.2.0 (MSYS2 UCRT64) |
| Profiler | AMD uProf 6.0.1520, konfiguracija *Hotspots* (time-based sampling) |
| Build | `build/profile`: Release, `-O3 -g -fno-omit-frame-pointer -DNDEBUG` |
| Program | `fm_index_cli --file <ulaz>`, bez patterna na stdin (samo učitavanje + izgradnja) |
| Ulaz | ponavljajući DNA-tekst (`ACGTGCTAGCTAACGTACGTTGCA\n`), alfabet 5 simbola |

Komanda (ista za GUI i CLI):

```
AMDuProfCLI collect --config hotspots --timer-interval 1 -g --call-graph-interval 1
  --call-graph-depth 128 --call-graph-type user -w <projekat> -o build/uprof/<naziv>
  build\profile\fm_index_cli.exe --file <8.3 kratka putanja do ulaza>
```

Sesije su sačuvane u `build/uprof/baseline-500MB` i `build/uprof/baseline-1GB` (git-ignored) i
mogu se otvoriti u uProf GUI-ju. Sesija za 100 MB je pokrenuta iz GUI-ja.

### Ograničenja mjerenja

- **Hyper-V:** hardverski brojači (IBS, PMC) nisu dostupni → nema *Assess Performance* /
  mikroarhitekturne analize (IPC, cache missovi), samo vrijeme po funkciji.
- **Samo user-mode uzorci:** vrijeme u kernelu (page faultovi pri prvom pristupu velikim nizovima,
  čitanje fajla) se ne uzorkuje. Zato je *CPU_TIME* procesa manji od trajanja.
- uProf ne prosljeđuje navodnike u argumentima → putanje sa razmakom (`testing files`) moraju
  se zadati kao 8.3 kratke putanje (`C:\Users\HP\PRS-CO~1\TESTIN~1\...`).
- Pojedinačna mjerenja (ne medijan) — za orijentaciju i raspodjelu vremena po fazama.

## Rezultati

| Ulaz | Trajanje (uProf) | CPU_TIME procesa | Vršna memorija | Validno |
|---|---|---|---|---|
| 100 MB | ≈ 3,2 s ¹ | 2,81 s | 1,72 GB | da |
| 500 MB | 24,4 s | 17,38 s | 8,57 GB | da |
| 1 GB | 105,3 s | 43,67 s | > RAM (vidi ispod) | **ne — swap** |

¹ Aktivni dio vremenske linije; ukupno trajanje sesije (9,9 s) uključuje obradu call stackova.
Wall-clock bez profilera (medijan 3 pokretanja): release 3,10 s, profile 3,13 s
(cijena frame pointera ≈ 1 %).

Za poređenje, kolegina mjerenja (Intel, VTune, Hotspots elapsed): 100 MB 4,2 s, 500 MB 17,3 s, 1 GB 41,3 s.
Koliko RAM-a ima kolegin računar nije zabilježeno; skoro linearan rast (500 MB → 1 GB: 2,4×) i
CPU vrijeme ≈ 85 % trajanja upućuju da 1 GB kod njega **vjerovatno** nije išao u swap
(kod nas: 4,3× i 41 %).

### Raspodjela CPU vremena po funkcijama

| Funkcija (faza) | 100 MB | 500 MB | 1 GB ² |
|---|---|---|---|
| `sa_is<unsigned char,int>` — SA-IS, glavni nivo | 1,643 s (58,4 %) | 10,139 s (58,3 %) | 24,785 s (56,8 %) |
| `sa_is<int,int>` — SA-IS, rekurzija | 0,489 s (17,4 %) | 2,769 s (15,9 %) | 8,106 s (18,6 %) |
| `build_suffix_array` (self) — proširenje SA na `size_t` | 0,083 s (3,0 %) | 0,532 s (3,1 %) | 1,497 s (3,4 %) |
| `build_bwt` | 0,152 s (5,4 %) | 0,996 s (5,7 %) | 2,957 s (6,8 %) |
| `CheckpointRank` konstruktor | 0,151 s (5,4 %) | 0,990 s (5,7 %) | 2,153 s (4,9 %) |
| `build_c_table` | 0,02 s (0,7 %) | 0,210 s (1,2 %) | 0,391 s (0,9 %) |
| `normalize_utf8_text` (učitavanje) | 0,09 s (3,2 %) | 0,584 s (3,4 %) | 1,190 s (2,7 %) |
| `ucrtbase.dll` (kopiranje/nuliranje memorije) | 0,13 s (4,6 %) | 1,148 s (6,6 %) | ≈ 2,0 s (4,6 %) |
| **Ukupno SA-IS (`build_suffix_array` inclusive)** | **≈ 84 %** | **≈ 77 %** | — |

Procenti su u odnosu na CPU_TIME procesa.
² 1 GB je mjeren uz swap (minimalno 69 MB slobodne memorije, page file do 3,4 GB) — vremena su
napuhana čekanjem na disk i služe samo kao ilustracija, ne kao baseline.

### Raspodjela po linijama izvornog koda (500 MB)

Dobijeno sa `AMDuProfCLI report --detail --disasm --src-path <projekat>`; vremena obuhvataju oba
nivoa SA-IS-a (`sa_is<unsigned char>` i rekurzivni `sa_is<int>` dijele iste linije koda).
Ukupno pripisano: 16,22 s.

| Dio algoritma | Linije (`src/suffix_array.cpp`) | CPU vrijeme | Udio | Priroda zavisnosti |
|---|---|---|---|---|
| **Induce skenovi** (smještanje LMS, L-sken, S-sken) | 62–76 (najviše 70, 75, 64) | ≈ 6,0 s | **≈ 37 %** | sekvencijalno: svaki korak čita `sa[i]` upisan u ranijem koraku istog skena |
| Izdvajanje sortiranih LMS (`lms_map[v]`) | 95–96 | ≈ 2,1 s | ≈ 13 % | nezavisno po elementu (filter → paralelna kompakcija) |
| L/S klasifikacija, histogram, LMS detekcija | 44–52, 81–88 | ≈ 2,3 s | ≈ 14 % | klasifikacija: desno-lijevo rekurencija (chunk + carry); ostalo nezavisno / redukcija |
| Imenovanje LMS podnizova | 101–117 | ≈ 1,2 s | ≈ 7,5 % | poređenje susjeda nezavisno; brojač imena = prefiksna suma |
| Mapiranje rekurzije nazad | 120 | 0,33 s | 2 % | nezavisno po elementu |
| Proširenje SA na `size_t` | 141 | 0,14 s | 0,9 % | nezavisno |
| BWT (`src/bwt.cpp:28`) | | 0,94 s | 5,8 % | nezavisno |
| CheckpointRank (`src/checkpoint_rank.cpp:88–151`) | | ≈ 0,9 s | ≈ 5,5 % | pakovanje nezavisno; checkpointi = prefiksna suma po blokovima |

Najskuplje pojedinačne linije: `suffix_array.cpp:70` (L-sken, 13,7 %), `:96` (filter LMS, 12,8 %),
`:75` (S-sken, 12,1 %), `:64` (smještanje LMS, 6,5 %), `bwt.cpp:28` (5,8 %).
Zajedničko im je nasumično pristupanje velikim nizovima (`sa[buf[...]]`, `lms_map[v]`, `text[sa[i]-1]`)
→ cache missovi, kod je ograničen memorijom (memory-bound).

## Zaključci za paralelizaciju

1. **SA-IS je ~75 % CPU vremena.** Po Amdahlovom zakonu, paralelizacija samo ostalih faza
   (BWT, Occ, C tabela, proširenje SA, normalizacija ≈ 17–20 %) daje najviše ≈ 1,2× ukupno.
   Ozbiljno ubrzanje zahtijeva paralelizaciju samog SA-IS-a.
   Unutar SA-IS-a, induce skenovi (≈ 37 % ukupnog CPU vremena) su inherentno sekvencijalni;
   ostali dijelovi SA-IS-a (≈ 35 %) imaju paralelizabilnu strukturu (map, filter, redukcija, scan).
   Ako induce ostane sekvencijalan, a sve ostalo se ubrza ~5×, Amdahl daje gornju granicu
   ≈ 1 / (0,37 + 0,63/5) ≈ **2×**. Za više od toga treba paralelni induce (block-buffered,
   libsais-stil) — to je glavna arhitektonska odluka ove faze.
2. **Raspodjela je stabilna sa veličinom** (100 MB vs 500 MB) — 100 MB je reprezentativan ulaz
   za brze iteracije, 500 MB za završna mjerenja.
3. **Neuzorkovano (kernel) vrijeme je značajno:** 500 MB traje 24,4 s, a uzorkovano je 17,4 s.
   Dio toga su page faultovi pri prvom dodiru velikih nizova; kod paralelizacije se taj trošak
   može rasporediti na niti ako svaka nit prva dodiruje svoj dio niza.
4. **1 GB ne staje u 15,3 GB RAM-a** (≈ 17 B po bajtu ulaza) — glavni ulaz za mjerenja je 500 MB.

## Dopuna: nasumični ulaz (2026-12-06)

Ulaz iz tabele iznad je **periodičan** (jedan red od 24 znaka ponovljen, period 25) — to je
najlakši slučaj za SA-IS. Zato je dodat nasumični DNA tekst iste veličine i abecede
(`testing files/random-100MB/random-100MB.txt`, `scripts/generate_random_dna.py`, seed
20261206). Mjerenje: `release` build, `--timing`, medijan od 3 pokretanja nakon zagrijavanja,
na punjaču (GCC 16.2.0, isto okruženje kao gore).

| Faza | periodični 100 MB | nasumični 100 MB | Odnos |
|---|---|---|---|
| Učitavanje | 0,106 s | 0,104 s | 1,0× |
| Sufiksni niz | 2,547 s | **13,663 s** | **5,4×** |
| BWT | 0,172 s | 0,782 s | 4,5× |
| C tabela | 0,027 s | 0,030 s | 1,1× |
| Rank (Occ) | 0,155 s | 0,157 s | 1,0× |
| **Ukupno izgradnja** | 2,900 s | **14,633 s** | 5,0× |
| Udio SA u izgradnji | 88 % | **93 %** | |

- Ista veličina i abeceda, a izgradnja je 5× sporija. Faze koje čitaju podatke sekvencijalno
  (C tabela, Rank, učitavanje) se ne mijenjaju; faze sa pristupima zavisnim od sadržaja
  (SA-IS: `sa[buf[...]]`, `lms_map[v]`; BWT: `text[SA[i]-1]`) postaju nasumične. Na
  periodičnom tekstu sufiksi sa istom pozicijom unutar perioda završe jedan do drugog u SA,
  pa su ti pristupi skoro sekvencijalni i pogađaju keš; na nasumičnom (tekst 100 MB, SA 400 MB
  ≫ L3 od 16 MB) skoro svaki pristup čeka RAM.
- **Amdahl:** na nasumičnom ulazu SA je 93 % izgradnje → ubrzanje svih ostalih faza može dati
  najviše 1 / 0,93 ≈ 1,07× ukupno. Paralelizacija SA-IS-a je jedini put do značajnog ubrzanja.
### Profil na nasumičnom ulazu (uProf Hotspots, 2026-12-07)

`build/profile` (serijski, kod nakon SA-IS koraka 2 — jedina razlika od originala je
`extract_sorted_lms` umjesto `push_back` petlje), ista komanda kao gore, sesija u
`build/uprof/random-100MB`. Trajanje 16,1 s, CPU_TIME 13,86 s (razlika: neuzorkovano kernel
vrijeme, page faultovi). Uzorci koje uProf pripisuje `stl_vector.h:1254` (inline
`operator[]`, 2,99 s) raspoređeni su po adresama instrukcija na izvorne linije kojima
pripadaju (svi pripadaju induce skenovima).

| Dio algoritma | Linije (`suffix_array.cpp`, verzija nakon koraka 2) | Glavni nivo | Rekurzija | Ukupno | Udio CPU | Periodični (500 MB) |
|---|---|---|---|---|---|---|
| **Induce skenovi** | 142–155 | 4,50 s | 3,16 s | **7,66 s** | **55,2 %** | ≈ 37 % |
| **Imenovanje LMS podnizova** | 179–195 | 1,68 s | 0,66 s | **2,33 s** | **16,8 %** | ≈ 7,5 % |
| Izdvajanje sortiranih LMS (korak 2) | `extract_sorted_lms` | | | 0,88 s | 6,3 % | ≈ 13 % |
| Detekcija LMS (`lms_map`, `lms`) | 161–167 | 0,58 s | 0,22 s | 0,80 s | 5,8 % | ┐ |
| Histogram (bucket granice) | 127–133 | 0,26 s | 0,18 s | 0,45 s | 3,2 % | ├ ≈ 14 % |
| L/S klasifikacija | 122–123 | 0,18 s | 0,02 s | 0,20 s | 1,4 % | ┘ |
| Mapiranje rekurzije nazad | 198 | 0,20 s | 0,07 s | 0,27 s | 1,9 % | 2 % |
| Proširenje SA | `build_suffix_array` | | | 0,09 s | 0,6 % | 0,9 % |
| BWT | `bwt.cpp` | | | 0,73 s | 5,3 % | 5,8 % |
| Ostalo (Rank, C, normalizacija, `ucrtbase`) | | | | 0,45 s | 3,3 % | |

- **Induce skenovi su 55 % ukupnog CPU vremena (~60 % SA faze)** — na periodičnom ulazu ~37 %.
  Najskuplje instrukcije su čitanja `ls[v-1]` / `s[v-1]` i `buf[...]` za nasumični `v`.
- **Imenovanje je drugi najveći dio (17 %)**: `lms_map[r]` i `lms[lms_map[r] + 1]` su nasumični
  pristupi (uzorci padaju na instrukciju poslije učitavanja koje čeka RAM — „skid“).
- **Amdahl za SA fazu (nasumični ulaz), bez paralelnog induce-a:** serijski ostaje ≥ 7,66 od
  ~12,7 s → gornja granica ubrzanja faze 12,7 / 7,66 ≈ **1,65×**, realno (laki dijelovi ~2–3×)
  ≈ 1,25–1,35×. Uz induce ubrzan ~2× faza bi mogla doći do ≈ 2–2,3×.

## Nova serijska referenca: tip sufiksa iz susjednih slova (2026-12-07)

Tokom rada na SA-IS-u nađena je **serijska** optimizacija induce skenova (opis u
[results.md](results.md#korak-5-serijska-optimizacija-induce-a-tip-iz-susjednih-slova)):
tip od `v-1` se računa iz `s[v-1]` i `s[v]` umjesto drugog nasumičnog čitanja `ls[v-1]`.
Ona mijenja i `release` build, pa je od tada serijska referenca za ubrzanja SA-IS-a:

| Ulaz | SA prije | SA poslije | Ukupno prije | Ukupno poslije |
|---|---|---|---|---|
| periodični 100 MB (medijan od 5) | 2,519 s | **2,460 s** | 2,894 s | **2,832 s** |
| nasumični 100 MB (medijan od 3) | 13,356 s | **11,502 s** | 14,314 s | **12,465 s** |

Vrijednosti „prije“ su `release` iz sesije SA-IS koraka 4 (kod sa paralelizovanim dijelovima,
koji u `release` buildu rade serijski). Sekcije 1 i 2 u results.md (BWT, C tabela) se ne mijenjaju
— trik ne dira te faze.

## Uočeni problem okruženja: pogrešan `libstdc++-6.dll`

`fm_index_cli.exe` dinamički linkuje `libstdc++-6.dll` i `libgcc_s_seh-1.dll`. U sistemskom PATH-u
je `C:\Strawberry\c\bin` **ispred** `C:\msys64\ucrt64\bin`, pa se pri pokretanju učitava
Strawberry Perl verzija biblioteke (uProf je prijavio modul `c:\strawberry\c\bin\libstdc++-6.dll`),
a ne ona sa kojom je program preveden. Trenutno radi, ali isto će važiti za `libgomp-1.dll`
(OpenMP runtime) — potrebno riješiti u koraku OpenMP infrastrukture (statičko linkovanje ili
kopiranje DLL-ova uz exe, kao u CMake-u iz LAB 2).
