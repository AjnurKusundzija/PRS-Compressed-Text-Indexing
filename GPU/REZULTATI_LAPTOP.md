# Rezultati benchmarka na laptopu

## Okruženje

| Stavka | Izmjerena vrijednost |
|---|---|
| Laptop | Acer Aspire A515-58M |
| CPU | Intel Core i7-1355U, 10 jezgri / 12 logičkih procesora |
| RAM | 16.85 GB fizičke memorije |
| GPU | Intel Iris Xe Graphics, integrisana grafika i dijeljena sistemska memorija |
| Vulkan | SDK/instanca 1.4.370, uređaj API 1.4.323, drajver 32.0.101.7088 |
| Vulkan heap | 8,426,352,640 B ukupno; 7,736,599,552 B raspoloživo pri pokretanju profila |
| Limiti Vulkan bafera | `maxStorageBufferRange` 1,073,741,820 B; `maxMemoryAllocationSize` 4,294,901,760 B |
| Alati | CMake 4.5.2, Ninja 1.13.2, GCC 14.2.0, Node.js 26.15.1, Git 2.49.0 |
| OpenMP | 6 niti, kao u desktop metodologiji |

Build je koristio GCC iz `C:\msys64\mingw64\bin`; UCRT64 direktorij nije
sadržavao `g++`. Vulkan SDK, `glslc`, Vulkan validacijski sloj, Kompute,
fmt i Vulkan zaglavlja bili su dostupni. Sve četiri konfiguracije su se
uspješno kompajlirale.

## Izgradnja i testovi

| Preset | Build | CTest | Trajanje testova |
|---|---:|---:|---:|
| `release` | uspješan | 11/11 prošlo | 16,18 s |
| `omp-release` | uspješan | 41/41 prošlo | 78,57 s |
| `vulkan-debug` | uspješan | 15/15 prošlo | 131,59 s |
| `vulkan-release` | uspješan | 15/15 prošlo | 37,63 s |
| **Ukupno** | **4/4** | **82/82 prošlo, bez preskakanja** | **263,97 s** |

Benchmarki su koristili jedan zagrijavajući prolaz i tri mjerene konstrukcije.
Prikazana su medijalna ukupna wall-vremena konstrukcije indeksa; uključeni su
nužni prijenosi i sinhronizacija. Setup konteksta i priprema/čitanje ulaza
nisu dio vremena konstrukcije. Primarna poređenja koriste eDevice, workgroup
256, B=256 i 6 OpenMP niti. Rezultati upita i konstrukcije provjereni su
benchmark profilerom; veliki periodični ulazi dodatno su provjereni po
cijelom SA, BWT-u i RLE-u. Skupovi su generisani istim kodom kao desktop
benchmark: random, ponovljeni natural pasus od 221 bajta i repetitive perioda
12 bajtova.

## Primarni rezultati

### 1 MiB — medijana konstrukcije (ms)

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | 62,10 | 54,44 | 46,93 | 47,92 | 31,78 | 1,71× |
| Natural | 37,44 | 33,83 | 127,65 | 8,70 | 9,38 | 3,60× |
| Repetitive | 30,15 | 31,95 | 123,44 | 5,54 | 5,66 | 5,65× |

### 10 MiB — medijana konstrukcije (ms)

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | 1.094,89 | 631,98 | 642,20 | 441,75 | 415,74 | 1,52× |
| Natural | 647,60 | 359,46 | 4.095,91 | 26,56 | 5,12 | 70,25× |
| Repetitive | 333,96 | 265,00 | 3.132,19 | 24,17 | 6,16 | 43,01× |

### 100 MiB — medijana konstrukcije (ms)

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | 16.150,59 | 6.855,52 | 28.476,87 | 19.124,09 | 19.186,51 | 0,36× |
| Natural | 9.003,04 | 4.186,62 | 93.414,83 | 309,74 | 47,01 | 89,07× |
| Repetitive | 3.419,09 | 2.788,71 | 43.419,32 | 194,47 | 46,16 | 60,42× |

Ubrzanje manje od 1× znači da je V3 sporija od OpenMP-a. Na 100 MiB random
ulazu V3 traje oko 2,80 puta duže od OpenMP-a; na periodičnim natural i
repetitive ulazima periodična putanja V3 daje veliko ubrzanje.

### V3 prema GPU V1 i V2

Vrijednosti su odnos vremena V1/V3 i V2/V3; veće od 1× znači da je V3 brža.

| Veličina | Dataset | V1/V3 | V2/V3 |
|---|---|---:|---:|
| 1 MiB | Random | 1,48× | 1,51× |
| 1 MiB | Natural | 13,60× | 0,93× |
| 1 MiB | Repetitive | 21,83× | 0,98× |
| 10 MiB | Random | 1,54× | 1,06× |
| 10 MiB | Natural | 800,44× | 5,19× |
| 10 MiB | Repetitive | 508,39× | 3,92× |
| 100 MiB | Random | 1,48× | 1,00× |
| 100 MiB | Natural | 1.987,30× | 6,59× |
| 100 MiB | Repetitive | 940,71× | 4,21× |

Na 100 MiB random ulazu V3 je 0,32% sporija od V2; odnos zaokružen na
dvije decimale zato izgleda kao 1,00×.

## eHost/eDevice i workgroup 128/256

Svaka vrijednost je medijana wall-vremena konstrukcije u ms na 1 MiB, nakon
zagrijavanja i tri mjerenja. Ovaj tuning je izvršen za sve tri GPU verzije.

### GPU V1

| Dataset | eHost 128 | eHost 256 | eDevice 128 | eDevice 256 |
|---|---:|---:|---:|---:|
| Random | 37,44 | 29,54 | 41,09 | 44,18 |
| Natural | 164,99 | 137,04 | 182,37 | 135,90 |
| Repetitive | 308,44 | 123,41 | 193,34 | 130,13 |

### GPU V2

| Dataset | eHost 128 | eHost 256 | eDevice 128 | eDevice 256 |
|---|---:|---:|---:|---:|
| Random | 27,68 | 30,89 | 31,80 | 31,54 |
| Natural | 6,20 | 6,01 | 9,02 | 10,33 |
| Repetitive | 7,43 | 7,05 | 8,93 | 8,85 |

### GPU V3

| Dataset | eHost 128 | eHost 256 | eDevice 128 | eDevice 256 |
|---|---:|---:|---:|---:|
| Random | 39,08 | 20,42 | 29,15 | 33,46 |
| Natural | 8,62 | 7,51 | 11,18 | 9,85 |
| Repetitive | 2,92 | 3,21 | 4,48 | 5,62 |

Za V3 je eHost 256 imao najmanju medijanu tri dataset-vremena (7,51 ms),
uz najbolje vrijeme na random i natural ulazu. Repetitive ulaz je bio
najbrži na eHost 128. Za velike datoteke je korišten eDevice 256; eHost
na njima nije testiran.

## Stvarne datoteke

Oba ZIP člana su izdvojena i SHA-256 provjeren. V3 je koristio eDevice 256.
Vremena konstrukcije su medijane tri prolaza.

| Datoteka | Veličina | V3 build (ms) | GPU vrijeme (ms) | Pool peak (B) | Provjera |
|---|---:|---:|---:|---:|---|
| `test-500MB.txt` | 500.000.000 B | 198,68 | 113,51 | 50.371.588 | 500.000.001 SA/BWT redova, 166 rank parova, period 25, 20.000.000 pogodaka |
| `test-1GB.txt` | 1.000.000.000 B | 410,49 | 230,16 | 50.371.588 | 1.000.000.001 SA/BWT redova, 166 rank parova, period 25, 40.000.000 pogodaka |

V1/V2 nisu pokrenute nad ovim datotekama: jedan uint32 SA bafer za ulaz od
500 MB traži 2.000.000.004 B, a za 1 GB traži 4.000.000.004 B. Oba prelaze
uređajni `maxStorageBufferRange` od 1.073.741.820 B. CPU Serial/OpenMP su
sigurno odbijeni profilerovom procjenom SA-IS memorije od 22 B po ulaznom
bajtu: 11 GB za 500 MB i 22 GB za 1 GB. Tokom provjere je bilo oko 5,20 GB
odnosno 5,19 GB raspoloživog fizičkog RAM-a; procjene su daleko iznad 75%
raspoloživog RAM budžeta. Ovi slučajevi su zabilježeni kao SKIP, bez rizičnog
pokušaja alokacije.

## Poređenje s desktopom (Radeon RX 570)

Prikazano je GPU V3 ukupno wall-vrijeme. Odnos je desktop/laptop; vrijednost
ispod 1× znači da je desktop brži. Desktop podaci su postojeći rezultati i
nisu mijenjani.

| Ulaz | V3 laptop (ms) | V3 RX 570 (ms) | RX 570 / laptop |
|---|---:|---:|---:|
| Random, 1 MiB | 31,78 | 17,25 | 0,54× |
| Natural, 1 MiB | 9,38 | 2,69 | 0,29× |
| Repetitive, 1 MiB | 5,66 | 1,93 | 0,34× |
| Random, 10 MiB | 415,74 | 314,92 | 0,76× |
| Natural, 10 MiB | 5,12 | 6,25 | 1,22× |
| Repetitive, 10 MiB | 6,16 | 5,46 | 0,89× |
| Random, 100 MiB | 19.186,51 | 3.117,95 | 0,16× |
| Natural, 100 MiB | 47,01 | 35,57 | 0,76× |
| Repetitive, 100 MiB | 46,16 | 32,23 | 0,70× |
| `test-500MB.txt` | 198,68 | 113,41 | 0,57× |
| `test-1GB.txt` | 410,49 | 215,97 | 0,53× |

Desktop RX 570 je uglavnom brži za GPU V3, osim natural ulaza od 10 MiB.
Laptop Serial i OpenMP su brži od svih uporedivih desktop CPU rezultata na
1, 10 i 100 MiB; desktop Serial za random 100 MiB nije završio. Desktop V1
je imao timeout za natural/repetitive na 100 MiB, a desktop Serial za random
100 MiB; te vrijednosti nisu korištene za poređenje.

## Memorija i zaključak

| Mjerenje | Rezultat |
|---|---:|
| Raspoloživi Vulkan heap pri profilu | 7,74 GB od 8,43 GB |
| Raspoloživi fizički RAM prije velikih profila | 5,20 GB (500 MB), 5,19 GB (1 GB) |
| Najveći V3 pool za 500 MB / 1 GB | 50.371.588 B |
| CPU SA-IS procjena za 500 MB / 1 GB | 11 GB / 22 GB — iznad sigurnog budžeta |
| V1/V2 puni SA bafer za 500 MB / 1 GB | 2,00 GB / 4,00 GB — iznad Vulkan storage-buffer limita |

`pool_peak_bytes` broji Vulkan tensor bafere, uključujući staging, ali ne i
host vektore, poravnanje i trošak drajvera. V3 implicitna periodična putanja
je najbolji izbor za ponavljajuće tekstove i omogućila je punu provjeru
datoteka od 500 MB i 1 GB. Na random 100 MiB OpenMP je bio brži od svih GPU
varijanti. Za opću V3 konfiguraciju preporuka je eHost/256 prema 1 MiB
tuningu; za već provjerene velike ulaze preporuka ostaje eDevice/256.

Rezultati su sačuvani odvojeno od desktop mjerenja:

- [Primarni rezultati 1/10 MiB](results/laptop-primary.csv)
- [Rezultati 100 MiB](results/laptop-100mib.csv)
- [Tuning svih GPU verzija](results/laptop-tuning.csv)
- [Stvarne datoteke 500 MB / 1 GB](results/laptop-large.csv)
- [Manifest i SHA-256 datoteka](results/laptop-files.csv)
- [Buildovi, CTest i okruženje](results/laptop-tests.csv), [specifikacije i limiti](results/laptop-environment.csv)

Desktop rezultati ostaju u [primary.csv](results/primary.csv),
[100mib.csv](results/100mib.csv) i [large.csv](results/large.csv).
