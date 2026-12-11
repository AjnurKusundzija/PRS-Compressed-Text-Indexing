# OpenMP faza — build, mjerenje i profilisanje

Ovaj dokument opisuje infrastrukturu za paralelizaciju FM-indeksa pomoću OpenMP-a:
kako se prevodi serijska i paralelna verzija, kako se mjeri vrijeme po fazama i kako
se računa ubrzanje. Izmjereni serijski rezultati su u [baseline.md](baseline.md).

## Serijska i paralelna verzija

CMake opcija `FM_INDEX_OPENMP` bira da li se kod prevodi sa OpenMP-om:

- **OFF** (podrazumijevano): kompajler ne dobija `-fopenmp`, sve `#pragma omp` linije se
  ignorišu i program je tačno serijska verzija. Ona je referenca za ispravnost
  (rezultat mora biti identičan) i za računanje ubrzanja.
- **ON**: `find_package(OpenMP 4.5)` dodaje `-fopenmp` i biblioteku `libgomp`.

Preseti (folder `build/<preset>`):

| Preset | OpenMP | Namjena |
|---|---|---|
| `debug`, `release` | OFF | serijska referenca (testovi, mjerenje) |
| `omp-debug`, `omp-release` | ON | paralelna verzija (testovi, mjerenje) |
| `profile`, `omp-profile` | OFF / ON | Release + `-g -fno-omit-frame-pointer` za AMD uProf (bez testova) |

```powershell
cmake --preset release;     cmake --build --preset release;     ctest --preset release
cmake --preset omp-release; cmake --build --preset omp-release; ctest --preset omp-release
```

Oba builda moraju proći sve testove. U OpenMP buildu se testovi paralelizovanih komponenti
pokreću i sa `OMP_NUM_THREADS` = 1, 2, 4, 6, 12 (testovi `*_threads_N`), jer rezultat mora
biti identičan za svaki broj niti.

Preseti sami stavljaju `C:/msys64/ucrt64/bin` na početak `PATH`-a, tako da CMake uvijek
koristi MSYS2 GCC, čak i ako je u sistemskom `PATH`-u neki drugi GCC (npr. Strawberry) ispred.

Izmjereni rezultati po komponentama su u [results.md](results.md).

### GCC runtime DLL-ovi

Program pri pokretanju učitava `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`
i (uz OpenMP) `libgomp-1.dll`. Windows ih traži prvo u folderu exe-a, pa tek onda kroz `PATH`.
Ako je u `PATH`-u neki drugi GCC (npr. `C:\Strawberry\c\bin`) ispred MSYS2, učitala bi se
pogrešna verzija biblioteke. Zato CMake nakon svakog builda kopira DLL-ove iz foldera
kompajlera pored exe fajlova (isti pristup kao u CMake-u iz PRS LAB 2). Provjera:
`ldd build\omp-release\fm_index_cli.exe` treba pokazati putanje unutar `build\omp-release\`.

## Mjerenje vremena po fazama: `--timing`

```powershell
.\build\omp-release\fm_index_cli.exe --timing "testing files\test-100MB\test-100MB.txt"
```

Program učita fajl, izgradi indeks fazu po fazu istim redoslijedom kao `FMIndex` i ispiše
stvarno (wall-clock) vrijeme svake faze, pa završi:

```text
Niti (OpenMP): 6
Ucitavanje:           0.109 s
Sufiksni niz:         2.514 s
BWT:                  0.126 s
C tabela:             0.028 s
Rank (Occ):           0.158 s
Ukupno izgradnja:     2.828 s
```

- **Zašto wall-clock, a ne uProf:** ubrzanje je `T(1) / T(p)` stvarnog vremena. Profiler
  prikazuje CPU vrijeme, koje se sabira preko svih niti, pa ne može direktno dati ubrzanje.
- **Broj niti** se zadaje varijablom `OMP_NUM_THREADS`. Ispisana vrijednost je stvarna
  veličina tima, očitana kroz `parallel` + `single`; nju koristimo za računanje efikasnosti.
  Serijski build uvijek ispisuje 1.
- Jezgro biblioteke (`src/`) ne mjeri i ne ispisuje ništa; mjerenje je samo u CLI-ju.
- Potrošnja memorije je ista kao kod normalne izgradnje (BWT se premješta u rank, ne kopira).

S opcionalnim obrascem (`--timing PATH PATTERN`) program dodatno mjeri `Backward search`
i `Locate` za taj obrazac; `scripts/measure_timing.ps1 ... -Pattern A` ih uključuje u medijane.

```powershell
$env:OMP_NUM_THREADS=4; .\build\omp-release\fm_index_cli.exe --timing "testing files\test-100MB\test-100MB.txt"
Remove-Item Env:OMP_NUM_THREADS
```

## Medijan za više broja niti: `scripts/measure_timing.ps1`

Skripta za svaki zadani broj niti pokrene `--timing` `Runs + 1` puta, odbaci prvo
pokretanje (zagrijavanje: fajl još nije u cacheu, procesor tek podiže takt) i ispiše
medijan svake faze.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\measure_timing.ps1 `
    -Exe build\omp-release\fm_index_cli.exe `
    -File "testing files\test-100MB\test-100MB.txt" `
    -Threads 1,2,4,6,12 -Runs 5
```

Serijska referenca se mjeri istom skriptom sa `-Exe build\release\fm_index_cli.exe`
(bez `-Threads`). `-ExecutionPolicy Bypass` je potreban jer Windows podrazumijevano ne
pokreće `.ps1` skripte.

Iz rezultata se računa:

- **ubrzanje** `S(p) = T_serijski / T(p)` — referenca je `release` build, ne `omp-release` sa 1 niti
  (razlika između njih pokazuje trošak OpenMP-a);
- **efikasnost** `E(p) = S(p) / p`, gdje je `p` stvarni broj niti.

## Pravila mjerenja

- Laptop na **punjaču**, isti režim napajanja; na bateriji procesor smanjuje takt i
  vremena rastu za ~10–30 %.
- Zatvoriti veće aplikacije (Chrome i sl.) i provjeriti slobodnu memoriju: 500 MB ulaz
  treba ~8,6 GB. Mjerenje uz swap je nevažeće.
- Serijsku i paralelnu verziju mjeriti **u istoj sesiji**, jednu za drugom, da razlika
  u stanju računara ne uđe u ubrzanje.
- 100 MB ulaz služi za brze iteracije (raspodjela vremena je ista kao kod 500 MB);
  završna mjerenja su na 500 MB.

## Ulazi za mjerenje

| Ulaz | Opis | Izgradnja (serijski, 100 MB) |
|---|---|---|
| `testing files/test-100MB/test-100MB.txt` (i 500 MB, 1 GB iz `.zip`) | jedan red od 24 znaka (`ACGTGCTAGCTAACGTACGTTGCA`) ponovljen → **periodičan** tekst, period 25 | ≈ 2,9 s |
| `testing files/random-100MB/random-100MB.txt` | **nasumični** DNA (A, C, G, T uniformno, bez novih redova) | ≈ 14,6 s |

Periodični tekst je najlakši slučaj za SA-IS i BWT (pravilni pristupi memoriji, malo
različitih LMS podnizova), nasumični je suprotni ekstrem (nasumični pristupi, promašaji
keša); stvarni tekstovi su između. Komponente se mjere na oba ulaza. Nasumični ulaz se
pravi (identično, fiksni seed) skriptom:

```powershell
python scripts\generate_random_dna.py "testing files\random-100MB\random-100MB.txt" 100000000 20261206
```

Na nasumičnom ulazu jedno pokretanje traje ~15 s, pa je dovoljno `-Runs 3`.

## Profilisanje (AMD uProf)

`--timing` daje **koliko** je brže; uProf objašnjava **zašto**: gdje se troši vrijeme,
da li sve niti rade i da li su opterećene jednako. Profiliše se `omp-profile` build
(frame pointeri omogućavaju call stack). Komanda i ograničenja (Hyper-V, 8.3 putanje)
opisani su u [baseline.md](baseline.md).
