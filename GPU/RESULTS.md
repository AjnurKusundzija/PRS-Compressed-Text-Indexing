# Završni rezultati: PC naspram laptopa

## 1. Uvod i cilj eksperimenta

Cilj eksperimenta je ponoviti na desktop računaru mjerenja konstrukcije FM-indeksa izvršena na laptopu, provjeriti jednakost stvarnih ulaznih datoteka i objediniti rezultate bez izmjena algoritama ili benchmark implementacija. Porede se serijska CPU implementacija, OpenMP, GPU V1, V2 i V3, uz izdvojeno prikazivanje vremena konstrukcije, GPU vremena, faza indeksa i upita. Primarni zaključci koriste svježe desktop rezultate `pc-*.csv`; raniji desktop CSV-ovi ostaju neizmijenjeni i označeni su kao historijski.

Sva vremena konstrukcije u glavnim tabelama su ukupna wall-vremena u ms. GPU kernel-vrijeme nije zamjena za wall-vrijeme i prikazuje se zasebno u CSV-u i faznoj analizi. Nedostupna mjerenja označena su crtom ili statusom, nikada nulom.

## 2. Poređenje hardverskih arhitektura

Specifikacije desktopa su očitane iz Windows CIM/WMI i `vulkaninfo` na testiranom računaru. Laptopovi sistemski podaci preuzeti su iz njegovog izvornog environment CSV-a. Vrijednosti Vulkan heapova predstavljaju izvještaj drajvera, a ne nezavisno izmjerenu količinu fizičke VRAM memorije.

| Stavka | Desktop PC | Laptop |
| --- | --- | --- |
| Operativni sistem | Windows 11 Pro 10.0.26300 | Windows 11 Pro 10.0.26300 |
| Procesor | AMD Ryzen 5 2600 (Zen+, desktop) | Intel Core i7-1355U (13. generacija, Raptor Lake-U) |
| Jezgre / niti | 6 fizičkih / 12 logičkih | 10 fizičkih / 12 logičkih (hibridna P/E arhitektura) |
| CPU paralelizam | 6 jezgri istog tipa; SMT daje 12 logičkih niti | 2 P-jezgre + 8 E-jezgri; 12 logičkih niti |
| Prijavljena frekvencija CPU-a | 3.400 MHz (Win32 max-clock polje; dinamički takt nije mjeren) | 1.700 MHz (Win32 max-clock polje; dinamički takt nije mjeren) |
| RAM | 17.088.757.760 B; 2 × 8 GiB DDR4-2666 | 16.852.705.280 B prijavljeno fizičke memorije |
| GPU | Radeon RX 570 Series (Polaris/GCN); diskretni AMD GPU | Intel Iris Xe Graphics (Xe-LP); integrisani GPU |
| Grafička memorija | Win32 `AdapterRAM` = 4.293.918.720 B, blizu granice polja i nije pouzdan podatak o tačnom kapacitetu VRAM-a. Vulkan heap 0 prijavljuje 8.321.499.136 B kao heap veličinu. | Dijeljena sistemska memorija (UMA); prijavljeni Vulkan heap 8.426.352.640 B; nema odvojene fizičke VRAM. |
| UMA / memorijski put | Diskretna memorija GPU-a i odvojena sistemska RAM; kopije/staging preko Vulkan memorijskih heapova | Integrisani GPU koristi zajednički sistemski RAM; stvarna dostupnost zavisi od OS-a i drajvera |
| Memorijska propusnost | Nije pouzdano izmjerena niti zaključena iz adapter identifikatora | Nije pouzdano izmjerena; nije zaključena iz teorijskih maksimuma |
| Vulkan | SDK/instanca 1.4.370; uređaj API 1.3.260; AMD driverInfo 26.5.2; `maxStorageBufferRange` 4.294.967.295 B; `maxMemoryAllocationSize` 2.147.483.648 B | SDK/instanca 1.4.370; uređaj API 1.4.323; Intel driver 32.0.101.7088; `maxStorageBufferRange` 1.073.741.820 B; `maxMemoryAllocationSize` 4.294.901.760 B |
| Razvojni alati | CMake 3.29.2, Ninja 1.12.0, GCC 13.2.0, Node 26.3.0, Git 2.54.0 | CMake 4.5.2, Ninja 1.13.2, GCC 14.2.0, Node 26.15.1, Git 2.49.0 |

Ryzen 5 2600 izvršava OpenMP na šest homogenih fizičkih jezgri uz SMT. i7-1355U kombinuje P- i E-jezgre, pa raspoređivanje šest OpenMP niti ne predstavlja isti tip paralelizma. RX 570 je diskretan GPU; Iris Xe dijeli RAM sa CPU-om. Stoga eHost/eDevice i trošak kopiranja nemaju identičnu fizičku interpretaciju na oba sistema. Vulkan heap veličine ne koristimo kao dokaz tačnog VRAM kapaciteta. Nije izvršeno mjerenje propusnosti memorije, pa se takva propusnost ne navodi kao činjenica.

Detaljniji lokalno očitani podaci i Vulkan limiti su u [pc-environment.csv](results/pc-environment.csv) i [laptop-environment.csv](results/laptop-environment.csv).

## 3. Metodologija testiranja

- Implementacije: CPU Serial, CPU OpenMP, GPU V1, GPU V2 i GPU V3. Primarni GPU režim je eDevice/256; B (checkpoint spacing) = 256.
- OpenMP je pokrenut sa 6 niti i `OMP_DYNAMIC=FALSE` na oba računara.
- Glavni sintetički skupovi: Random, Natural i Repetitive; veličine 1, 10 i 100 MiB. Desktop `main` profil uključio je i dodatne `corpus` i `almost` skupove od 1 i 10 MiB.
- Random ulaz koristi determinističko sjeme `0x9e3779b97f4a7c15 XOR broj_bajtova`; Natural i Repetitive nastaju ponavljanjem istih fiksnih nizova u oba benchmarka. Natural ima period 221 B, a Repetitive osnovni period 12 B.
- Za konstrukciju: jedno zagrijavanje (`rep=0`) i tri mjerena prolaza (`rep=1..3`); prikazana vrijednost je medijana. Profil resetuje / mjeri upite nad uzorkom od prvih 12 bajtova i upitom od 12 bajtova `0xFF`; `count_many` koristi 512 naizmjeničnih upita.
- Wall vrijeme konstrukcije obuhvata konstrukciju indeksa i njene potrebne prenose/sinhronizaciju, ali ne uključuje inicijalizaciju Vulkan konteksta ni učitavanje/pripremu inputa. `gpu_ms` su timestampovi GPU rada i nisu direktno zamjenjivi s ukupnim wall-vremenom.
- Propusnost: `MiB/s = (ulazni_bajtovi / 1.048.576) / (wall_ms / 1.000)`. Ubrzanje: `S(A prema B) = vrijeme(A) / vrijeme(B)`; vrijednost veća od 1× znači da je B brži. Efikasnost šest OpenMP niti: `E_OMP = T_serial / (6 × T_OpenMP)`.
- Rezultati su poredivi samo za isti dataset, veličinu, B, režim memorije, workgroup i granice mjerenja. Uporedni PC–laptop dio koristi iste ulaze i eDevice/256, a razlike toolchaina, drajvera i OS raspoređivanja ostaju mogući uticaji.

## 4. Rezultati testova ispravnosti

| Uređaj | Preset | Configure | Build | Prošlo | Neuspjelo | Ukupno | Preskočeno | Trajanje CTest (s) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| PC | release | 0 | 0 | 11 | 0 | 11 | 0 | 20,75 |
| PC | omp-release | 0 | 0 | 41 | 0 | 41 | 0 | 102,08 |
| PC | vulkan-debug | 0 | 0 | 15 | 0 | 15 | 0 | 168,61 |
| PC | vulkan-release | 0 | 0 | 15 | 0 | 15 | 0 | 48,58 |
| Laptop | release | 0 | 0 | 11 | 0 | 11 | 0 | 16,18 |
| Laptop | omp-release | 0 | 0 | 41 | 0 | 41 | 0 | 78,57 |
| Laptop | vulkan-debug | 0 | 0 | 15 | 0 | 15 | 0 | 131,59 |
| Laptop | vulkan-release | 0 | 0 | 15 | 0 | 15 | 0 | 37,63 |

PC: **82 prošla, 0 neuspjelih i 0 preskočenih**; ukupno 340,02 s. Laptop: **82/82 prošla**, 0 neuspjelih i 0 preskočenih; ukupno 263,97 s prema laptop-test CSV-u. Oba uređaja su uspješno konfigurisala i izgradila sva četiri preseta.

Detaljni PC status je u [pc-tests.csv](results/pc-tests.csv), a izvorni laptop sažetak u [laptop-tests.csv](results/laptop-tests.csv).

## 5. Rezultati konstrukcije indeksa na PC-u

Vrijednosti su medijane ukupnog wall-vremena konstrukcije u ms. Najbrže izmjereno vrijeme u svakom redu je podebljano.

### 1 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 93,71 | 67,85 | 36,68 | **27,51** | 28,30 | 2,40× |
| Natural | 56,02 | 41,91 | 168,21 | **3,30** | 4,53 | 9,24× |
| Repetitive | 46,48 | 44,11 | 125,58 | 3,04 | **2,09** | 21,07× |

### 10 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 2.474,38 | 1.220,59 | 574,62 | 320,71 | **319,86** | 3,82× |
| Natural | 1.346,52 | 642,33 | 3.581,22 | 42,28 | **10,65** | 60,32× |
| Repetitive | 794,92 | 640,14 | 2.482,78 | 25,07 | **4,92** | 130,05× |

### 100 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 37.845,68 | 14.265,50 | 5.567,41 | 3.170,78 | **3.156,76** | 4,52× |
| Natural | 20.395,22 | 6.992,30 | 42.167,95 | 207,79 | **49,24** | 142,01× |
| Repetitive | 6.249,19 | 4.769,28 | 30.196,05 | 151,67 | **40,93** | 116,53× |

## 6. Rezultati konstrukcije indeksa na laptopu

Vrijednosti su medijane ukupnog wall-vremena konstrukcije u ms. Najbrže izmjereno vrijeme u svakom redu je podebljano.

### 1 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 62,10 | 54,44 | 46,93 | 47,92 | **31,78** | 1,71× |
| Natural | 37,44 | 33,83 | 127,65 | **8,70** | 9,38 | 3,60× |
| Repetitive | 30,15 | 31,95 | 123,44 | **5,54** | 5,66 | 5,65× |

### 10 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 1.094,89 | 631,98 | 642,20 | 441,75 | **415,74** | 1,52× |
| Natural | 647,60 | 359,46 | 4.095,91 | 26,56 | **5,12** | 70,25× |
| Repetitive | 333,96 | 265,00 | 3.132,19 | 24,17 | **6,16** | 43,01× |

### 100 MiB

| Dataset | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- | --- |
| Random | 16.150,59 | **6.855,52** | 28.476,87 | 19.124,09 | 19.186,51 | 0,36× |
| Natural | 9.003,04 | 4.186,62 | 93.414,83 | 309,74 | **47,01** | 89,07× |
| Repetitive | 3.419,09 | 2.788,71 | 43.419,32 | 194,47 | **46,16** | 60,42× |

### Dodatni desktop skupovi iz profila `main`

Ovi skupovi nisu dio laptop primarnog CSV-a, pa se ne uključuju u PC–laptop poređenje. Zadržani su kao stvarno izmjereni desktop rezultati.

| Dataset | Veličina | Implementacija | Historijski PC wall (ms) |
| --- | --- | --- | --- |
| Almost-repetitive (dodatni) | 1 MiB | OpenMP | 43,10 |
| Almost-repetitive (dodatni) | 1 MiB | Serial | 43,57 |
| Almost-repetitive (dodatni) | 1 MiB | GPU V1 | 115,49 |
| Almost-repetitive (dodatni) | 1 MiB | GPU V2 | 76,89 |
| Almost-repetitive (dodatni) | 1 MiB | GPU V3 | 72,43 |
| Almost-repetitive (dodatni) | 10 MiB | OpenMP | 429,51 |
| Almost-repetitive (dodatni) | 10 MiB | Serial | 592,66 |
| Almost-repetitive (dodatni) | 10 MiB | GPU V1 | 2.446,12 |
| Almost-repetitive (dodatni) | 10 MiB | GPU V2 | 1.405,93 |
| Almost-repetitive (dodatni) | 10 MiB | GPU V3 | 1.394,30 |
| Corpus (dodatni) | 1 MiB | OpenMP | 57,89 |
| Corpus (dodatni) | 1 MiB | Serial | 68,36 |
| Corpus (dodatni) | 1 MiB | GPU V1 | 52,06 |
| Corpus (dodatni) | 1 MiB | GPU V2 | 35,11 |
| Corpus (dodatni) | 1 MiB | GPU V3 | 35,68 |
| Corpus (dodatni) | 10 MiB | OpenMP | 963,88 |
| Corpus (dodatni) | 10 MiB | Serial | 2.657,40 |
| Corpus (dodatni) | 10 MiB | GPU V1 | 1.137,71 |
| Corpus (dodatni) | 10 MiB | GPU V2 | 500,35 |
| Corpus (dodatni) | 10 MiB | GPU V3 | 481,91 |

## 7. Direktno poređenje PC vs Laptop

Svaka podtabela prikazuje isti backend; faktor je odnos sporijeg i bržeg uređaja, pa je uvijek ≥ 1× kada su oba vremena izmjerena.

### Serial

| Dataset | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 93,71 | **62,10** | Laptop | 1,51× |
| Natural | 1 MiB | 56,02 | **37,44** | Laptop | 1,50× |
| Repetitive | 1 MiB | 46,48 | **30,15** | Laptop | 1,54× |
| Random | 10 MiB | 2.474,38 | **1.094,89** | Laptop | 2,26× |
| Natural | 10 MiB | 1.346,52 | **647,60** | Laptop | 2,08× |
| Repetitive | 10 MiB | 794,92 | **333,96** | Laptop | 2,38× |
| Random | 100 MiB | 37.845,68 | **16.150,59** | Laptop | 2,34× |
| Natural | 100 MiB | 20.395,22 | **9.003,04** | Laptop | 2,27× |
| Repetitive | 100 MiB | 6.249,19 | **3.419,09** | Laptop | 1,83× |

### OpenMP

| Dataset | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 67,85 | **54,44** | Laptop | 1,25× |
| Natural | 1 MiB | 41,91 | **33,83** | Laptop | 1,24× |
| Repetitive | 1 MiB | 44,11 | **31,95** | Laptop | 1,38× |
| Random | 10 MiB | 1.220,59 | **631,98** | Laptop | 1,93× |
| Natural | 10 MiB | 642,33 | **359,46** | Laptop | 1,79× |
| Repetitive | 10 MiB | 640,14 | **265,00** | Laptop | 2,42× |
| Random | 100 MiB | 14.265,50 | **6.855,52** | Laptop | 2,08× |
| Natural | 100 MiB | 6.992,30 | **4.186,62** | Laptop | 1,67× |
| Repetitive | 100 MiB | 4.769,28 | **2.788,71** | Laptop | 1,71× |

### GPU V1

| Dataset | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | **36,68** | 46,93 | PC | 1,28× |
| Natural | 1 MiB | 168,21 | **127,65** | Laptop | 1,32× |
| Repetitive | 1 MiB | 125,58 | **123,44** | Laptop | 1,02× |
| Random | 10 MiB | **574,62** | 642,20 | PC | 1,12× |
| Natural | 10 MiB | **3.581,22** | 4.095,91 | PC | 1,14× |
| Repetitive | 10 MiB | **2.482,78** | 3.132,19 | PC | 1,26× |
| Random | 100 MiB | **5.567,41** | 28.476,87 | PC | 5,11× |
| Natural | 100 MiB | **42.167,95** | 93.414,83 | PC | 2,22× |
| Repetitive | 100 MiB | **30.196,05** | 43.419,32 | PC | 1,44× |

### GPU V2

| Dataset | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | **27,51** | 47,92 | PC | 1,74× |
| Natural | 1 MiB | **3,30** | 8,70 | PC | 2,64× |
| Repetitive | 1 MiB | **3,04** | 5,54 | PC | 1,82× |
| Random | 10 MiB | **320,71** | 441,75 | PC | 1,38× |
| Natural | 10 MiB | 42,28 | **26,56** | Laptop | 1,59× |
| Repetitive | 10 MiB | 25,07 | **24,17** | Laptop | 1,04× |
| Random | 100 MiB | **3.170,78** | 19.124,09 | PC | 6,03× |
| Natural | 100 MiB | **207,79** | 309,74 | PC | 1,49× |
| Repetitive | 100 MiB | **151,67** | 194,47 | PC | 1,28× |

### GPU V3

| Dataset | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | **28,30** | 31,78 | PC | 1,12× |
| Natural | 1 MiB | **4,53** | 9,38 | PC | 2,07× |
| Repetitive | 1 MiB | **2,09** | 5,66 | PC | 2,70× |
| Random | 10 MiB | **319,86** | 415,74 | PC | 1,30× |
| Natural | 10 MiB | 10,65 | **5,12** | Laptop | 2,08× |
| Repetitive | 10 MiB | **4,92** | 6,16 | PC | 1,25× |
| Random | 100 MiB | **3.156,76** | 19.186,51 | PC | 6,08× |
| Natural | 100 MiB | 49,24 | **47,01** | Laptop | 1,05× |
| Repetitive | 100 MiB | **40,93** | 46,16 | PC | 1,13× |

## 8. Ubrzanje GPU V1, V2 i V3 prema Serial i OpenMP

Odnos računa se kao CPU wall-vrijeme / GPU wall-vrijeme; iznad 1× GPU je brži, ispod 1× CPU je brži. Vrijednosti su izvedene iz nezaokruženih `build_ms` polja.

### PC

| Dataset | Veličina | V1 / Serial | V1 / OpenMP | V2 / Serial | V2 / OpenMP | V3 / Serial | V3 / OpenMP |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 2,56× | 1,85× | **3,41×** | 2,47× | 3,31× | 2,40× |
| Natural | 1 MiB | 0,33× | 0,25× | **17,00×** | 12,72× | 12,36× | 9,24× |
| Repetitive | 1 MiB | 0,37× | 0,35× | 15,28× | 14,50× | **22,20×** | 21,07× |
| Random | 10 MiB | 4,31× | 2,12× | 7,72× | 3,81× | **7,74×** | 3,82× |
| Natural | 10 MiB | 0,38× | 0,18× | 31,85× | 15,19× | **126,45×** | 60,32× |
| Repetitive | 10 MiB | 0,32× | 0,26× | 31,71× | 25,53× | **161,50×** | 130,05× |
| Random | 100 MiB | 6,80× | 2,56× | 11,94× | 4,50× | **11,99×** | 4,52× |
| Natural | 100 MiB | 0,48× | 0,17× | 98,15× | 33,65× | **414,21×** | 142,01× |
| Repetitive | 100 MiB | 0,21× | 0,16× | 41,20× | 31,44× | **152,69×** | 116,53× |

### Laptop

| Dataset | Veličina | V1 / Serial | V1 / OpenMP | V2 / Serial | V2 / OpenMP | V3 / Serial | V3 / OpenMP |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 1,32× | 1,16× | 1,30× | 1,14× | **1,95×** | 1,71× |
| Natural | 1 MiB | 0,29× | 0,27× | **4,31×** | 3,89× | 3,99× | 3,60× |
| Repetitive | 1 MiB | 0,24× | 0,26× | 5,44× | **5,77×** | 5,33× | 5,65× |
| Random | 10 MiB | 1,70× | 0,98× | 2,48× | 1,43× | **2,63×** | 1,52× |
| Natural | 10 MiB | 0,16× | 0,09× | 24,38× | 13,53× | **126,56×** | 70,25× |
| Repetitive | 10 MiB | 0,11× | 0,08× | 13,82× | 10,97× | **54,21×** | 43,01× |
| Random | 100 MiB | 0,57× | 0,24× | **0,84×** | 0,36× | 0,84× | 0,36× |
| Natural | 100 MiB | 0,10× | 0,04× | 29,07× | 13,52× | **191,53×** | 89,07× |
| Repetitive | 100 MiB | 0,08× | 0,06× | 17,58× | 14,34× | **74,08×** | 60,42× |

## 9. Ubrzanje V3 prema V1 i V2

Smjer je `vrijeme(V1 ili V2) / vrijeme(V3)`; veće od 1× znači da je V3 brža. Vrijednost ispod 1× bilježi slučaj u kojem je starija verzija brža.

### PC

| Dataset | Veličina | V3 prema V1 | V3 prema V2 | V3 prema Serial | V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 1,30× | 0,97× | **3,31×** | 2,40× |
| Natural | 1 MiB | **37,10×** | 0,73× | 12,36× | 9,24× |
| Repetitive | 1 MiB | **59,98×** | 1,45× | 22,20× | 21,07× |
| Random | 10 MiB | 1,80× | 1,00× | **7,74×** | 3,82× |
| Natural | 10 MiB | **336,30×** | 3,97× | 126,45× | 60,32× |
| Repetitive | 10 MiB | **504,40×** | 5,09× | 161,50× | 130,05× |
| Random | 100 MiB | 1,76× | 1,00× | **11,99×** | 4,52× |
| Natural | 100 MiB | **856,40×** | 4,22× | 414,21× | 142,01× |
| Repetitive | 100 MiB | **737,78×** | 3,71× | 152,69× | 116,53× |

### Laptop

| Dataset | Veličina | V3 prema V1 | V3 prema V2 | V3 prema Serial | V3 prema OpenMP |
| --- | --- | --- | --- | --- | --- |
| Random | 1 MiB | 1,48× | 1,51× | **1,95×** | 1,71× |
| Natural | 1 MiB | **13,60×** | 0,93× | 3,99× | 3,60× |
| Repetitive | 1 MiB | **21,83×** | 0,98× | 5,33× | 5,65× |
| Random | 10 MiB | 1,54× | 1,06× | **2,63×** | 1,52× |
| Natural | 10 MiB | **800,44×** | 5,19× | 126,56× | 70,25× |
| Repetitive | 10 MiB | **508,39×** | 3,92× | 54,21× | 43,01× |
| Random | 100 MiB | **1,48×** | 1,00× | 0,84× | 0,36× |
| Natural | 100 MiB | **1.987,30×** | 6,59× | 191,53× | 89,07× |
| Repetitive | 100 MiB | **940,71×** | 4,21× | 74,08× | 60,42× |

### Zbirna tabela najbržih implementacija

Za svaki uređaj, skup i veličinu odabrana je najniža izmjerena medijana wall-vremena. Propusnost je izračunata iz ulaznih MiB i te medijane; za velike datoteke koristi tačnu decimalnu veličinu datoteke pretvorenu u MiB.

| Uređaj | Dataset/datoteka | Veličina | Najbrža implementacija | Wall (ms) | Propusnost |
| --- | --- | --- | --- | --- | --- |
| PC | Random | 1 MiB | GPU V2 | 27,51 | 36,35 MiB/s |
| PC | Natural | 1 MiB | GPU V2 | 3,30 | 303,39 MiB/s |
| PC | Repetitive | 1 MiB | GPU V3 | 2,09 | 477,60 MiB/s |
| PC | Random | 10 MiB | GPU V3 | 319,86 | 31,26 MiB/s |
| PC | Natural | 10 MiB | GPU V3 | 10,65 | 939,06 MiB/s |
| PC | Repetitive | 10 MiB | GPU V3 | 4,92 | 2.031,61 MiB/s |
| PC | Random | 100 MiB | GPU V3 | 3.156,76 | 31,68 MiB/s |
| PC | Natural | 100 MiB | GPU V3 | 49,24 | 2.030,93 MiB/s |
| PC | Repetitive | 100 MiB | GPU V3 | 40,93 | 2.443,31 MiB/s |
| Laptop | Random | 1 MiB | GPU V3 | 31,78 | 31,47 MiB/s |
| Laptop | Natural | 1 MiB | GPU V2 | 8,70 | 114,98 MiB/s |
| Laptop | Repetitive | 1 MiB | GPU V2 | 5,54 | 180,52 MiB/s |
| Laptop | Random | 10 MiB | GPU V3 | 415,74 | 24,05 MiB/s |
| Laptop | Natural | 10 MiB | GPU V3 | 5,12 | 1.954,23 MiB/s |
| Laptop | Repetitive | 10 MiB | GPU V3 | 6,16 | 1.623,11 MiB/s |
| Laptop | Random | 100 MiB | OpenMP | 6.855,52 | 14,59 MiB/s |
| Laptop | Natural | 100 MiB | GPU V3 | 47,01 | 2.127,39 MiB/s |
| Laptop | Repetitive | 100 MiB | GPU V3 | 46,16 | 2.166,57 MiB/s |
| PC | test-500MB.txt | 500 MB | GPU V3 | 116,93 | 4.078,13 MiB/s |
| PC | test-1GB.txt | 1 GB | GPU V3 | 223,87 | 4.259,97 MiB/s |
| Laptop | test-500MB.txt | 500 MB | GPU V3 | 198,68 | 2.399,98 MiB/s |
| Laptop | test-1GB.txt | 1 GB | GPU V3 | 410,49 | 2.323,27 MiB/s |

## 10. Analiza eHost i eDevice memorijskih režima

Za svaki uređaj, verziju i skup prikazana je medijana ukupnog wall-vremena konstrukcije na 1 MiB. Najbrži režim u redu je podebljan; režimi nisu zamjenjivi između različitih Vulkan uređaja.

| Uređaj | Verzija | Dataset | eHost 128 | eHost 256 | eDevice 128 | eDevice 256 | Najbrža konfiguracija |
| --- | --- | --- | --- | --- | --- | --- | --- |
| PC | V1 | Random | 92,75 | 69,29 | 71,36 | **45,12** | eDevice/256 |
| PC | V1 | Natural | 317,90 | 193,74 | 290,37 | **170,29** | eDevice/256 |
| PC | V1 | Repetitive | 272,41 | 166,62 | 210,28 | **125,25** | eDevice/256 |
| PC | V2 | Random | 76,99 | 71,44 | 74,99 | **63,79** | eDevice/256 |
| PC | V2 | Natural | **34,26** | 34,34 | 37,10 | 34,91 | eHost/128 |
| PC | V2 | Repetitive | **30,78** | 31,82 | 31,31 | 31,58 | eHost/128 |
| PC | V3 | Random | **26,21** | 27,72 | 27,55 | 28,30 | eHost/128 |
| PC | V3 | Natural | 5,25 | 6,90 | 5,90 | **4,53** | eDevice/256 |
| PC | V3 | Repetitive | 1,59 | **1,32** | 3,15 | 2,09 | eHost/256 |
| Laptop | V1 | Random | 37,44 | **29,54** | 41,09 | 44,18 | eHost/256 |
| Laptop | V1 | Natural | 164,99 | 137,04 | 182,37 | **135,90** | eDevice/256 |
| Laptop | V1 | Repetitive | 308,44 | **123,41** | 193,34 | 130,13 | eHost/256 |
| Laptop | V2 | Random | **27,68** | 30,89 | 31,80 | 31,54 | eHost/128 |
| Laptop | V2 | Natural | 6,20 | **6,01** | 9,02 | 10,33 | eHost/256 |
| Laptop | V2 | Repetitive | 7,43 | **7,05** | 8,93 | 8,85 | eHost/256 |
| Laptop | V3 | Random | 39,08 | **20,42** | 29,15 | 33,46 | eHost/256 |
| Laptop | V3 | Natural | 8,62 | **7,51** | 11,18 | 9,85 | eHost/256 |
| Laptop | V3 | Repetitive | **2,92** | 3,21 | 4,48 | 5,62 | eHost/128 |

Sažetak preporučenog V3 režima koristi aritmetičku sredinu tri dataset medijane, bez zaokruživanja prije izbora. To je agregat samo tuning skupa od 1 MiB; ne dokazuje da je ista konfiguracija optimalna za svaki ulaz ili veličinu.

## 11. Analiza workgroup veličina 128 i 256

### PC: razlika `256 - 128` (ms; negativno znači da je 256 brža)

| Verzija | Dataset | eHost: 256 − 128 | eDevice: 256 − 128 |
| --- | --- | --- | --- |
| V1 | Random | -23,46 | -26,24 |
| V1 | Natural | -124,16 | -120,08 |
| V1 | Repetitive | -105,79 | -85,03 |
| V2 | Random | -5,55 | -11,19 |
| V2 | Natural | 0,08 | -2,19 |
| V2 | Repetitive | 1,04 | 0,28 |
| V3 | Random | 1,51 | 0,75 |
| V3 | Natural | 1,65 | -1,37 |
| V3 | Repetitive | -0,27 | -1,05 |

### Laptop: razlika `256 - 128` (ms; negativno znači da je 256 brža)

| Verzija | Dataset | eHost: 256 − 128 | eDevice: 256 − 128 |
| --- | --- | --- | --- |
| V1 | Random | -7,90 | 3,09 |
| V1 | Natural | -27,95 | -46,47 |
| V1 | Repetitive | -185,02 | -63,21 |
| V2 | Random | 3,21 | -0,26 |
| V2 | Natural | -0,19 | 1,30 |
| V2 | Repetitive | -0,39 | -0,08 |
| V3 | Random | -18,66 | 4,31 |
| V3 | Natural | -1,11 | -1,33 |
| V3 | Repetitive | 0,29 | 1,14 |

## 12. Rezultati velikih datoteka 500 MB i 1 GB

Ulazi su binarni ZIP članovi. Desktop i laptop SHA-256 vrijednosti su jednake: `test-500MB.txt` = `F0BA170D5D1FBA613DF7A6CFA77984CC401CD63B4918F83DEB9F126EAA0651D6`; `test-1GB.txt` = `B6A1C299063ACE128B00FFB2FCEF28BF871CC4171551B5096A79C259C8F02C6D`.

| Uređaj | Datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Speedup V3 / OpenMP |
| --- | --- | --- | --- | --- | --- | --- | --- |
| PC | test-500MB.txt | SKIP | SKIP | SKIP | SKIP | **116,93** | — |
| PC | test-1GB.txt | SKIP | SKIP | SKIP | SKIP | **223,87** | — |
| Laptop | test-500MB.txt | SKIP | SKIP | SKIP | SKIP | **198,68** | — |
| Laptop | test-1GB.txt | SKIP | SKIP | SKIP | SKIP | **410,49** | — |

Zasebna GPU kernel-vremena (ms), gdje postoje:

| Uređaj | Datoteka | GPU V1 kernel | GPU V2 kernel | GPU V3 kernel |
| --- | --- | --- | --- | --- |
| PC | test-500MB.txt | SKIP | SKIP | 56,29 |
| PC | test-1GB.txt | SKIP | SKIP | 112,32 |
| Laptop | test-500MB.txt | SKIP | SKIP | 113,51 |
| Laptop | test-1GB.txt | SKIP | SKIP | 230,16 |

### Direktno poređenje velikih datoteka

| Datoteka | Veličina | PC (ms) | Laptop (ms) | Brži uređaj | Faktor ubrzanja |
| --- | --- | --- | --- | --- | --- |
| test-500MB.txt | 500 MB | **116,93** | 198,68 | PC | 1,70× |
| test-1GB.txt | 1 GB | **223,87** | 410,49 | PC | 1,83× |

CSV putanja V3 potvrđuje period 25 B za obje datoteke. CPU SKIP je posljedica procjene SA-IS od 22 B po ulaznom bajtu koja prelazi 75% trenutno raspoložive RAM memorije; V1/V2 SKIP proizlazi iz ograničenja scratch/bafera. V3 ne materijalizuje puni SA za periodičan ulaz i uspješno završava uz znatno manji izmjereni pool. Konkretni statusi i razlozi nalaze se u [pc-large.csv](results/pc-large.csv) i [laptop-large.csv](results/laptop-large.csv).

## 13. Analiza pojedinačnih faza algoritma

Fazna vremena su medijane operacija iz profiler CSV-a; prazno polje je n.m. (faza nije zasebno emitovana), a nije nula. `setup` je inicijalizacija konteksta; alokacije i upload/download su CPU wall-vremena; GPU faze koriste timestampove kada ih drajver podržava. Za V3 implicitni periodični put izbjegava materijalizaciju punog SA/BWT/RLE niza, zato odgovarajuće kolone mogu biti n.m. Izvoz i čitanje RLE-a u profileru predstavljaju zasebne validacijske operacije.

| Uređaj | Dataset | Veličina | Verzija | Setup | Priprema ulaza | Alok. | Upload | Download | Period | Suffix Array | BWT | CheckpointRank | RLE | Read runs | Izvoz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| PC | Random | 1 MiB | V1 | 124,533 | 1,592 | 0,000 | 0,478 | 2,307 | n.m. | 33,289 | 0,284 | 0,609 | 4,604 | n.m. | n.m. |
| PC | Random | 1 MiB | V2 | 95,636 | 1,544 | 0,000 | 0,375 | 1,576 | n.m. | 25,175 | 0,365 | 0,677 | 4,663 | n.m. | n.m. |
| PC | Random | 1 MiB | V3 | 100,401 | 1,464 | 0,000 | 1,076 | 2,320 | 0,916 | 24,430 | 0,301 | 1,053 | 4,650 | n.m. | n.m. |
| PC | Natural | 1 MiB | V1 | 103,365 | 5,773 | 0,000 | 0,530 | 7,568 | n.m. | 164,245 | 0,322 | 1,013 | 0,707 | n.m. | n.m. |
| PC | Natural | 1 MiB | V2 | 106,864 | 5,862 | 0,000 | 0,218 | 0,241 | n.m. | 1,110 | 0,267 | 0,664 | 0,976 | n.m. | n.m. |
| PC | Natural | 1 MiB | V3 | 102,563 | 5,764 | 0,000 | 0,647 | 0,551 | 4,531 | n.m. | n.m. | n.m. | n.m. | 0,372 | 5,811 |
| PC | Repetitive | 1 MiB | V1 | 117,617 | 6,367 | 0,000 | 0,397 | 7,143 | n.m. | 121,616 | 0,211 | 0,779 | 0,795 | n.m. | n.m. |
| PC | Repetitive | 1 MiB | V2 | 102,651 | 6,258 | 0,000 | 0,314 | 0,318 | n.m. | 0,690 | 0,245 | 0,771 | 0,972 | n.m. | n.m. |
| PC | Repetitive | 1 MiB | V3 | 107,308 | 6,369 | 0,000 | 0,583 | 0,400 | 2,091 | n.m. | n.m. | n.m. | n.m. | 0,354 | 8,825 |
| PC | Random | 10 MiB | V1 | 126,599 | 19,267 | 0,000 | 1,356 | 12,483 | n.m. | 541,761 | 6,953 | 1,439 | 40,645 | n.m. | n.m. |
| PC | Random | 10 MiB | V2 | 92,478 | 14,639 | 0,000 | 1,132 | 1,557 | n.m. | 300,967 | 6,981 | 1,600 | 38,062 | n.m. | n.m. |
| PC | Random | 10 MiB | V3 | 100,290 | 14,772 | 0,000 | 1,655 | 1,519 | 0,845 | 300,168 | 6,950 | 1,464 | 37,621 | n.m. | n.m. |
| PC | Natural | 10 MiB | V1 | 97,886 | 62,556 | 0,000 | 1,335 | 22,378 | n.m. | 3.545,643 | 7,433 | 2,370 | 3,042 | n.m. | n.m. |
| PC | Natural | 10 MiB | V2 | 141,613 | 88,046 | 0,000 | 4,823 | 1,034 | n.m. | 7,443 | 7,681 | 4,691 | 8,875 | n.m. | n.m. |
| PC | Natural | 10 MiB | V3 | 171,886 | 84,636 | 0,000 | 3,120 | 1,149 | 10,642 | n.m. | n.m. | n.m. | n.m. | 0,553 | 106,000 |
| PC | Repetitive | 10 MiB | V1 | 141,819 | 79,739 | 0,000 | 1,339 | 16,954 | n.m. | 2.454,648 | 1,329 | 1,956 | 2,594 | n.m. | n.m. |
| PC | Repetitive | 10 MiB | V2 | 95,842 | 66,625 | 0,000 | 3,880 | 0,419 | n.m. | 4,238 | 3,556 | 3,896 | 3,140 | n.m. | n.m. |
| PC | Repetitive | 10 MiB | V3 | 93,830 | 66,301 | 0,000 | 1,660 | 0,426 | 4,919 | n.m. | n.m. | n.m. | n.m. | 0,427 | 64,467 |
| PC | Random | 100 MiB | V1 | 100,298 | 137,370 | 0,000 | 9,774 | 104,676 | n.m. | 5.271,302 | 75,144 | 8,869 | n.m. | n.m. | n.m. |
| PC | Random | 100 MiB | V2 | 149,946 | 180,440 | 0,000 | 10,571 | 1,696 | n.m. | 2.947,119 | 75,053 | 8,809 | n.m. | n.m. | n.m. |
| PC | Random | 100 MiB | V3 | 188,887 | 213,304 | 0,000 | 10,073 | 1,750 | 0,416 | 2.940,916 | 75,373 | 8,970 | n.m. | n.m. | n.m. |
| PC | Natural | 100 MiB | V1 | 97,452 | 658,639 | 0,000 | 10,020 | 116,841 | n.m. | 41.860,248 | 68,233 | 17,131 | n.m. | n.m. | n.m. |
| PC | Natural | 100 MiB | V2 | 92,392 | 657,946 | 0,000 | 10,094 | 0,469 | n.m. | 16,114 | 68,382 | 17,049 | n.m. | n.m. | n.m. |
| PC | Natural | 100 MiB | V3 | 92,480 | 662,571 | 0,000 | 18,057 | 0,478 | 49,236 | n.m. | n.m. | n.m. | n.m. | 0,439 | 627,268 |
| PC | Repetitive | 100 MiB | V1 | 112,954 | 752,003 | 0,000 | 10,309 | 114,884 | n.m. | 29.943,974 | 12,540 | 15,329 | n.m. | n.m. | n.m. |
| PC | Repetitive | 100 MiB | V2 | 116,073 | 703,407 | 0,000 | 19,300 | 0,400 | n.m. | 9,903 | 11,727 | 16,985 | n.m. | n.m. | n.m. |
| PC | Repetitive | 100 MiB | V3 | 135,389 | 786,412 | 0,000 | 18,108 | 0,632 | 40,924 | n.m. | n.m. | n.m. | n.m. | 0,566 | 780,798 |
| Laptop | Random | 1 MiB | V1 | 50,968 | 1,280 | 0,000 | 0,716 | 2,804 | n.m. | 42,557 | 0,689 | 1,444 | 4,976 | n.m. | n.m. |
| Laptop | Random | 1 MiB | V2 | 50,125 | 1,266 | 0,000 | 0,521 | 2,953 | n.m. | 44,645 | 0,737 | 1,257 | 4,226 | n.m. | n.m. |
| Laptop | Random | 1 MiB | V3 | 47,744 | 1,164 | 0,000 | 0,852 | 2,661 | 1,115 | 27,270 | 0,733 | 1,386 | 5,811 | n.m. | n.m. |
| Laptop | Natural | 1 MiB | V1 | 59,241 | 3,321 | 0,000 | 0,433 | 6,519 | n.m. | 124,089 | 0,463 | 1,419 | 1,215 | n.m. | n.m. |
| Laptop | Natural | 1 MiB | V2 | 51,398 | 2,766 | 0,000 | 0,694 | 0,603 | n.m. | 4,081 | 0,933 | 2,206 | 2,941 | n.m. | n.m. |
| Laptop | Natural | 1 MiB | V3 | 55,379 | 2,976 | 0,000 | 1,177 | 1,137 | 9,382 | n.m. | n.m. | n.m. | n.m. | 0,600 | 7,345 |
| Laptop | Repetitive | 1 MiB | V1 | 56,916 | 3,003 | 0,000 | 0,307 | 5,639 | n.m. | 120,819 | 0,331 | 0,919 | 1,130 | n.m. | n.m. |
| Laptop | Repetitive | 1 MiB | V2 | 56,603 | 2,970 | 0,000 | 0,313 | 0,542 | n.m. | 2,043 | 0,569 | 1,866 | 2,120 | n.m. | n.m. |
| Laptop | Repetitive | 1 MiB | V3 | 54,483 | 3,002 | 0,000 | 1,178 | 1,296 | 5,653 | n.m. | n.m. | n.m. | n.m. | 0,628 | 7,176 |
| Laptop | Random | 10 MiB | V1 | 57,246 | 13,319 | 0,000 | 1,132 | 5,389 | n.m. | 622,045 | 5,595 | 3,103 | 39,829 | n.m. | n.m. |
| Laptop | Random | 10 MiB | V2 | 50,395 | 11,391 | 0,000 | 0,903 | 1,884 | n.m. | 416,293 | 5,952 | 3,052 | 47,010 | n.m. | n.m. |
| Laptop | Random | 10 MiB | V3 | 60,894 | 13,309 | 0,000 | 1,196 | 2,070 | 0,913 | 397,595 | 5,859 | 3,096 | 37,351 | n.m. | n.m. |
| Laptop | Natural | 10 MiB | V1 | 60,817 | 30,391 | 0,000 | 1,006 | 12,252 | n.m. | 4.071,684 | 6,762 | 5,397 | 6,904 | n.m. | n.m. |
| Laptop | Natural | 10 MiB | V2 | 147,266 | 24,770 | 0,000 | 0,799 | 0,514 | n.m. | 6,961 | 7,020 | 5,635 | 6,594 | n.m. | n.m. |
| Laptop | Natural | 10 MiB | V3 | 49,623 | 24,534 | 0,000 | 0,904 | 0,468 | 5,114 | n.m. | n.m. | n.m. | n.m. | 0,334 | 41,230 |
| Laptop | Repetitive | 10 MiB | V1 | 48,395 | 24,903 | 0,000 | 0,996 | 12,441 | n.m. | 3.112,299 | 3,322 | 5,252 | 7,219 | n.m. | n.m. |
| Laptop | Repetitive | 10 MiB | V2 | 49,508 | 24,953 | 0,000 | 0,773 | 0,483 | n.m. | 6,404 | 3,418 | 5,991 | 7,809 | n.m. | n.m. |
| Laptop | Repetitive | 10 MiB | V3 | 50,964 | 25,757 | 0,000 | 1,256 | 0,766 | 6,157 | n.m. | n.m. | n.m. | n.m. | 0,620 | 47,471 |
| Laptop | Random | 100 MiB | V1 | 49,383 | 108,144 | 0,000 | 5,129 | 38,739 | n.m. | 27.651,570 | 698,431 | 20,568 | n.m. | n.m. | n.m. |
| Laptop | Random | 100 MiB | V2 | 103,021 | 111,529 | 0,000 | 4,997 | 2,864 | n.m. | 18.357,889 | 679,051 | 21,475 | n.m. | n.m. | n.m. |
| Laptop | Random | 100 MiB | V3 | 55,195 | 130,146 | 0,000 | 4,806 | 2,284 | 0,343 | 18.483,263 | 614,635 | 20,505 | n.m. | n.m. | n.m. |
| Laptop | Natural | 100 MiB | V1 | 59,388 | 240,072 | 0,000 | 5,393 | 50,724 | n.m. | 93.109,197 | 133,291 | 41,997 | n.m. | n.m. | n.m. |
| Laptop | Natural | 100 MiB | V2 | 49,074 | 247,607 | 0,000 | 4,887 | 0,646 | n.m. | 62,194 | 138,288 | 41,388 | n.m. | n.m. | n.m. |
| Laptop | Natural | 100 MiB | V3 | 67,618 | 259,966 | 0,000 | 11,131 | 0,896 | 47,003 | n.m. | n.m. | n.m. | n.m. | 0,868 | 635,564 |
| Laptop | Repetitive | 100 MiB | V1 | 64,277 | 236,515 | 0,000 | 5,286 | 47,837 | n.m. | 43.241,512 | 37,068 | 37,873 | n.m. | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | V2 | 54,153 | 252,880 | 0,000 | 4,897 | 0,637 | n.m. | 50,750 | 38,020 | 37,201 | n.m. | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | V3 | 48,100 | 250,682 | 0,000 | 11,126 | 1,288 | 46,153 | n.m. | n.m. | n.m. | n.m. | 0,724 | 615,828 |

## 14. Performanse upita

Vrijednosti su medijane ms za `count`, `locate`, `count_many` i `locate_many`; dodatna `slice` vrijednost je prikazana gdje postoji. Kod ulaza s više od 2.000.000 pogodaka profiler ne materijalizuje kompletan `locate`/`locate_many`, pa `n.m.` označava izostanak mjerenja prema protokolu.

| Uređaj | Dataset | Veličina | Implementacija | count (ms) | locate (ms) | count_many (ms) | locate_many (ms) | slice (ms) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| PC | Random | 1 MiB | Serial | 0,0013 | 0,0011 | 0,0671 | 0,0027 | n.m. |
| PC | Random | 1 MiB | OpenMP | 0,0019 | 0,0017 | 0,1013 | 0,0017 | n.m. |
| PC | Random | 1 MiB | GPU V1 | 0,0084 | 0,0071 | 0,9693 | 0,8488 | n.m. |
| PC | Random | 1 MiB | GPU V2 | 0,3926 | 1,0210 | 0,5667 | 0,8545 | n.m. |
| PC | Random | 1 MiB | GPU V3 | 0,4390 | 0,9982 | 0,5656 | 0,7691 | n.m. |
| PC | Natural | 1 MiB | Serial | 0,0039 | 0,0581 | 0,1019 | 0,0642 | n.m. |
| PC | Natural | 1 MiB | OpenMP | 0,0037 | 0,0587 | 0,0880 | 0,0478 | n.m. |
| PC | Natural | 1 MiB | GPU V1 | 0,0080 | 0,0362 | 0,8794 | 0,8293 | n.m. |
| PC | Natural | 1 MiB | GPU V2 | 0,3466 | 1,1619 | 0,5643 | 0,8221 | n.m. |
| PC | Natural | 1 MiB | GPU V3 | 0,4815 | 0,9159 | 0,4712 | 1,0750 | n.m. |
| PC | Repetitive | 1 MiB | Serial | 0,0017 | 0,9067 | 0,0782 | 0,8203 | n.m. |
| PC | Repetitive | 1 MiB | OpenMP | 0,0019 | 1,1975 | 0,0694 | 0,9119 | n.m. |
| PC | Repetitive | 1 MiB | GPU V1 | 0,0058 | 0,8808 | 0,8683 | 2,0866 | n.m. |
| PC | Repetitive | 1 MiB | GPU V2 | 0,3883 | 1,3797 | 0,6279 | 1,1918 | n.m. |
| PC | Repetitive | 1 MiB | GPU V3 | 0,5398 | 1,8000 | 0,7411 | 1,6060 | n.m. |
| PC | Random | 10 MiB | Serial | 0,0048 | 0,0015 | 0,0949 | 0,0016 | n.m. |
| PC | Random | 10 MiB | OpenMP | 0,0045 | 0,0024 | 0,1181 | 0,0030 | n.m. |
| PC | Random | 10 MiB | GPU V1 | 0,0099 | 0,0041 | 1,0226 | 1,0345 | n.m. |
| PC | Random | 10 MiB | GPU V2 | 0,4195 | 1,0907 | 0,4441 | 0,6341 | n.m. |
| PC | Random | 10 MiB | GPU V3 | 0,3253 | 1,0838 | 0,4868 | 0,6875 | n.m. |
| PC | Natural | 10 MiB | Serial | 0,0041 | 0,4791 | 0,0863 | 0,4169 | n.m. |
| PC | Natural | 10 MiB | OpenMP | 0,0061 | 0,5066 | 0,1243 | 0,3376 | n.m. |
| PC | Natural | 10 MiB | GPU V1 | 0,0143 | 0,4321 | 1,3385 | 1,6302 | n.m. |
| PC | Natural | 10 MiB | GPU V2 | 1,1188 | 1,7124 | 3,3935 | 4,2583 | n.m. |
| PC | Natural | 10 MiB | GPU V3 | 0,5987 | 1,1780 | 0,5650 | 3,1746 | n.m. |
| PC | Repetitive | 10 MiB | Serial | 0,0036 | 17,2409 | 0,1187 | 17,8609 | n.m. |
| PC | Repetitive | 10 MiB | OpenMP | 0,0059 | 15,7167 | 0,7464 | 13,8093 | n.m. |
| PC | Repetitive | 10 MiB | GPU V1 | 0,0072 | 9,2266 | 0,8471 | 11,1940 | n.m. |
| PC | Repetitive | 10 MiB | GPU V2 | 0,5000 | 6,3193 | 1,3014 | 4,9305 | n.m. |
| PC | Repetitive | 10 MiB | GPU V3 | 0,7343 | 6,3690 | 0,5449 | 5,1490 | n.m. |
| PC | Random | 100 MiB | Serial | 0,0031 | 0,0012 | 0,0734 | 0,0015 | n.m. |
| PC | Random | 100 MiB | OpenMP | 0,0053 | 0,0020 | 0,0748 | 0,0028 | n.m. |
| PC | Random | 100 MiB | GPU V1 | 0,0124 | 0,0089 | 1,2111 | 0,8757 | n.m. |
| PC | Random | 100 MiB | GPU V2 | 0,9515 | 0,6551 | 0,5091 | 0,6138 | n.m. |
| PC | Random | 100 MiB | GPU V3 | 0,7043 | 0,6031 | 0,4809 | 0,5910 | n.m. |
| PC | Natural | 100 MiB | Serial | 0,0093 | 6,2157 | 0,1208 | 6,7793 | n.m. |
| PC | Natural | 100 MiB | OpenMP | 0,0062 | 4,7563 | 0,0798 | 4,1663 | n.m. |
| PC | Natural | 100 MiB | GPU V1 | 0,0157 | 4,5207 | 1,3247 | 6,0223 | n.m. |
| PC | Natural | 100 MiB | GPU V2 | 0,5471 | 2,7058 | 0,8137 | 2,6295 | n.m. |
| PC | Natural | 100 MiB | GPU V3 | 0,7062 | 3,2161 | 0,5486 | 3,5008 | n.m. |
| PC | Repetitive | 100 MiB | Serial | 0,0032 | n.m. | 0,0840 | n.m. | n.m. |
| PC | Repetitive | 100 MiB | OpenMP | 0,0048 | n.m. | 0,1043 | n.m. | n.m. |
| PC | Repetitive | 100 MiB | GPU V1 | 0,0105 | n.m. | 0,8292 | n.m. | n.m. |
| PC | Repetitive | 100 MiB | GPU V2 | 0,5750 | n.m. | 0,4866 | n.m. | n.m. |
| PC | Repetitive | 100 MiB | GPU V3 | 0,6382 | n.m. | 0,8887 | n.m. | 1,3156 |
| Laptop | Random | 1 MiB | Serial | 0,0014 | 0,0015 | 0,0710 | 0,0019 | n.m. |
| Laptop | Random | 1 MiB | OpenMP | 0,0013 | 0,0015 | 0,0633 | 0,0009 | n.m. |
| Laptop | Random | 1 MiB | GPU V1 | 0,0053 | 0,0048 | 1,5328 | 1,4697 | n.m. |
| Laptop | Random | 1 MiB | GPU V2 | 0,7543 | 1,2014 | 0,7430 | 0,8444 | n.m. |
| Laptop | Random | 1 MiB | GPU V3 | 1,2716 | 1,7419 | 1,0132 | 1,8422 | n.m. |
| Laptop | Natural | 1 MiB | Serial | 0,0018 | 0,0338 | 0,0603 | 0,0370 | n.m. |
| Laptop | Natural | 1 MiB | OpenMP | 0,0015 | 0,0363 | 0,0896 | 0,0289 | n.m. |
| Laptop | Natural | 1 MiB | GPU V1 | 0,0062 | 0,0403 | 1,2714 | 1,1803 | n.m. |
| Laptop | Natural | 1 MiB | GPU V2 | 1,0293 | 1,9102 | 1,0744 | 2,0744 | n.m. |
| Laptop | Natural | 1 MiB | GPU V3 | 1,3908 | 2,6166 | 1,3225 | 2,2955 | n.m. |
| Laptop | Repetitive | 1 MiB | Serial | 0,0011 | 0,4627 | 0,0504 | 0,3786 | n.m. |
| Laptop | Repetitive | 1 MiB | OpenMP | 0,0010 | 0,9060 | 0,0685 | 0,7688 | n.m. |
| Laptop | Repetitive | 1 MiB | GPU V1 | 0,0043 | 0,6550 | 0,9748 | 1,6472 | n.m. |
| Laptop | Repetitive | 1 MiB | GPU V2 | 0,7496 | 2,6890 | 0,9472 | 3,1086 | n.m. |
| Laptop | Repetitive | 1 MiB | GPU V3 | 1,3804 | 3,5391 | 1,6245 | 3,4692 | n.m. |
| Laptop | Random | 10 MiB | Serial | 0,0026 | 0,0008 | 0,0456 | 0,0019 | n.m. |
| Laptop | Random | 10 MiB | OpenMP | 0,0029 | 0,0013 | 0,0733 | 0,0015 | n.m. |
| Laptop | Random | 10 MiB | GPU V1 | 0,0079 | 0,0069 | 1,5063 | 1,1872 | n.m. |
| Laptop | Random | 10 MiB | GPU V2 | 0,8212 | 1,1117 | 0,7248 | 1,0170 | n.m. |
| Laptop | Random | 10 MiB | GPU V3 | 0,9648 | 0,8839 | 0,6654 | 0,6513 | n.m. |
| Laptop | Natural | 10 MiB | Serial | 0,0038 | 0,3378 | 0,0508 | 0,2180 | n.m. |
| Laptop | Natural | 10 MiB | OpenMP | 0,0038 | 0,3039 | 0,0890 | 0,2353 | n.m. |
| Laptop | Natural | 10 MiB | GPU V1 | 0,0096 | 0,2836 | 1,3401 | 1,3767 | n.m. |
| Laptop | Natural | 10 MiB | GPU V2 | 0,7762 | 1,1057 | 0,6251 | 1,1245 | n.m. |
| Laptop | Natural | 10 MiB | GPU V3 | 0,4663 | 1,1742 | 0,4586 | 1,3276 | n.m. |
| Laptop | Repetitive | 10 MiB | Serial | 0,0028 | 5,4333 | 0,0494 | 5,8308 | n.m. |
| Laptop | Repetitive | 10 MiB | OpenMP | 0,0015 | 6,0934 | 0,0805 | 6,8770 | n.m. |
| Laptop | Repetitive | 10 MiB | GPU V1 | 0,0062 | 6,2533 | 1,6258 | 9,1245 | n.m. |
| Laptop | Repetitive | 10 MiB | GPU V2 | 0,7424 | 9,3714 | 0,6146 | 9,6797 | n.m. |
| Laptop | Repetitive | 10 MiB | GPU V3 | 0,8414 | 13,1630 | 0,7150 | 13,5580 | n.m. |
| Laptop | Random | 100 MiB | Serial | 0,0039 | 0,0032 | 0,0499 | 0,0019 | n.m. |
| Laptop | Random | 100 MiB | OpenMP | 0,0040 | 0,0014 | 0,1277 | 0,0020 | n.m. |
| Laptop | Random | 100 MiB | GPU V1 | 0,0086 | 0,0063 | 1,3665 | 1,3607 | n.m. |
| Laptop | Random | 100 MiB | GPU V2 | 1,4406 | 1,4778 | 1,3765 | 1,0923 | n.m. |
| Laptop | Random | 100 MiB | GPU V3 | 0,9279 | 0,9154 | 0,8133 | 0,6359 | n.m. |
| Laptop | Natural | 100 MiB | Serial | 0,0040 | 3,1066 | 0,0569 | 3,1034 | n.m. |
| Laptop | Natural | 100 MiB | OpenMP | 0,0045 | 3,6657 | 0,1537 | 3,6252 | n.m. |
| Laptop | Natural | 100 MiB | GPU V1 | 0,0157 | 3,3428 | 1,7005 | 5,2805 | n.m. |
| Laptop | Natural | 100 MiB | GPU V2 | 1,2090 | 5,4870 | 0,9982 | 4,4564 | n.m. |
| Laptop | Natural | 100 MiB | GPU V3 | 1,0506 | 13,9592 | 1,0122 | 14,2134 | n.m. |
| Laptop | Repetitive | 100 MiB | Serial | 0,0027 | n.m. | 0,0405 | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | OpenMP | 0,0026 | n.m. | 0,1806 | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | GPU V1 | 0,0066 | n.m. | 1,3319 | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | GPU V2 | 1,0824 | n.m. | 1,2757 | n.m. | n.m. |
| Laptop | Repetitive | 100 MiB | GPU V3 | 1,4201 | n.m. | 1,4505 | n.m. | 3,3023 |

## 15. Potrošnja memorije i hardverska ograničenja

`pool_or_estimate_bytes` je GPU pool maksimum za GPU mjerenje, a CPU redovima odgovara profilerova procjena SA-IS memorije; te dvije kategorije nisu izjednačene niti predstavljaju puni procesni RSS. Laptop je prijavio Vulkan heap 8,43 GB i maksimum alokacije 4,295 GB; desktop prijavljuje heapove koje drajver može virtualizovati/rezervisati i maksimum pojedinačne Vulkan alokacije 2 GiB. Win32 GPU AdapterRAM na desktopu je blizu granice polja, pa fizički VRAM nije pouzdano utvrđen.

| Uređaj | Dataset | Veličina | Implementacija | Status | Pool/procjena (B) | Putanja |
| --- | --- | --- | --- | --- | --- | --- |
| PC | Random | 1 MiB | Serial | OK | 23068672 | serial |
| PC | Random | 1 MiB | OpenMP | OK | 23068672 | omp |
| PC | Random | 1 MiB | GPU V1 | OK | 59066836 | v1 doubling |
| PC | Random | 1 MiB | GPU V2 | OK | 51054092 | v2 segmented |
| PC | Random | 1 MiB | GPU V3 | OK | 51582500 | v3 segmented |
| PC | Natural | 1 MiB | Serial | OK | 23068672 | serial |
| PC | Natural | 1 MiB | OpenMP | OK | 23068672 | omp |
| PC | Natural | 1 MiB | GPU V1 | OK | 45176212 | v1 doubling |
| PC | Natural | 1 MiB | GPU V2 | OK | 27935672 | v2 periodic 221 |
| PC | Natural | 1 MiB | GPU V3 | OK | 19047632 | v3 implicit 221 |
| PC | Repetitive | 1 MiB | Serial | OK | 23068672 | serial |
| PC | Repetitive | 1 MiB | OpenMP | OK | 23068672 | omp |
| PC | Repetitive | 1 MiB | GPU V1 | OK | 45020188 | v1 doubling |
| PC | Repetitive | 1 MiB | GPU V2 | OK | 28825520 | v2 periodic 12 |
| PC | Repetitive | 1 MiB | GPU V3 | OK | 21009740 | v3 implicit 12 |
| PC | Random | 10 MiB | Serial | OK | 230686720 | serial |
| PC | Random | 10 MiB | OpenMP | OK | 230686720 | omp |
| PC | Random | 10 MiB | GPU V1 | OK | 590386900 | v1 doubling |
| PC | Random | 10 MiB | GPU V2 | OK | 510268172 | v2 shifted |
| PC | Random | 10 MiB | GPU V3 | OK | 515515172 | v3 shifted |
| PC | Natural | 10 MiB | Serial | OK | 230686720 | serial |
| PC | Natural | 10 MiB | OpenMP | OK | 230686720 | omp |
| PC | Natural | 10 MiB | GPU V1 | OK | 451418084 | v1 doubling |
| PC | Natural | 10 MiB | GPU V2 | OK | 278999784 | v2 periodic 221 |
| PC | Natural | 10 MiB | GPU V3 | OK | 38946884 | v3 implicit 221 |
| PC | Repetitive | 10 MiB | Serial | OK | 230686720 | serial |
| PC | Repetitive | 10 MiB | OpenMP | OK | 230686720 | omp |
| PC | Repetitive | 10 MiB | GPU V1 | OK | 449885788 | v1 doubling |
| PC | Repetitive | 10 MiB | GPU V2 | OK | 287955440 | v2 periodic 12 |
| PC | Repetitive | 10 MiB | GPU V3 | OK | 58758476 | v3 implicit 12 |
| PC | Random | 100 MiB | Serial | OK | 2306867200 | serial |
| PC | Random | 100 MiB | OpenMP | OK | 2306867200 | omp |
| PC | Random | 100 MiB | GPU V1 | OK | 4435190192 | v1 doubling |
| PC | Random | 100 MiB | GPU V2 | OK | 3634011616 | v2 shifted |
| PC | Random | 100 MiB | GPU V3 | OK | 3686444536 | v3 shifted |
| PC | Natural | 100 MiB | Serial | OK | 2306867200 | serial |
| PC | Natural | 100 MiB | OpenMP | OK | 2306867200 | omp |
| PC | Natural | 100 MiB | GPU V1 | OK | 4517629336 | v1 doubling |
| PC | Natural | 100 MiB | GPU V2 | OK | 1114279040 | v2 periodic 221 |
| PC | Natural | 100 MiB | GPU V3 | OK | 61778288 | v3 implicit 221 |
| PC | Repetitive | 100 MiB | Serial | OK | 2306867200 | serial |
| PC | Repetitive | 100 MiB | OpenMP | OK | 2306867200 | omp |
| PC | Repetitive | 100 MiB | GPU V1 | OK | 4428636576 | v1 doubling |
| PC | Repetitive | 100 MiB | GPU V2 | OK | 1060122876 | v2 periodic 12 |
| PC | Repetitive | 100 MiB | GPU V3 | OK | 50370380 | v3 implicit 12 |
| Laptop | Random | 1 MiB | Serial | OK | 23068672 | serial |
| Laptop | Random | 1 MiB | OpenMP | OK | 23068672 | omp |
| Laptop | Random | 1 MiB | GPU V1 | OK | 59066836 | v1 doubling |
| Laptop | Random | 1 MiB | GPU V2 | OK | 51054092 | v2 segmented |
| Laptop | Random | 1 MiB | GPU V3 | OK | 51582500 | v3 segmented |
| Laptop | Natural | 1 MiB | Serial | OK | 23068672 | serial |
| Laptop | Natural | 1 MiB | OpenMP | OK | 23068672 | omp |
| Laptop | Natural | 1 MiB | GPU V1 | OK | 45176212 | v1 doubling |
| Laptop | Natural | 1 MiB | GPU V2 | OK | 27935672 | v2 periodic 221 |
| Laptop | Natural | 1 MiB | GPU V3 | OK | 19047632 | v3 implicit 221 |
| Laptop | Repetitive | 1 MiB | Serial | OK | 23068672 | serial |
| Laptop | Repetitive | 1 MiB | OpenMP | OK | 23068672 | omp |
| Laptop | Repetitive | 1 MiB | GPU V1 | OK | 45020188 | v1 doubling |
| Laptop | Repetitive | 1 MiB | GPU V2 | OK | 28825520 | v2 periodic 12 |
| Laptop | Repetitive | 1 MiB | GPU V3 | OK | 21009740 | v3 implicit 12 |
| Laptop | Random | 10 MiB | Serial | OK | 230686720 | serial |
| Laptop | Random | 10 MiB | OpenMP | OK | 230686720 | omp |
| Laptop | Random | 10 MiB | GPU V1 | OK | 590386900 | v1 doubling |
| Laptop | Random | 10 MiB | GPU V2 | OK | 510268172 | v2 shifted |
| Laptop | Random | 10 MiB | GPU V3 | OK | 515515172 | v3 shifted |
| Laptop | Natural | 10 MiB | Serial | OK | 230686720 | serial |
| Laptop | Natural | 10 MiB | OpenMP | OK | 230686720 | omp |
| Laptop | Natural | 10 MiB | GPU V1 | OK | 451418084 | v1 doubling |
| Laptop | Natural | 10 MiB | GPU V2 | OK | 278999784 | v2 periodic 221 |
| Laptop | Natural | 10 MiB | GPU V3 | OK | 38946884 | v3 implicit 221 |
| Laptop | Repetitive | 10 MiB | Serial | OK | 230686720 | serial |
| Laptop | Repetitive | 10 MiB | OpenMP | OK | 230686720 | omp |
| Laptop | Repetitive | 10 MiB | GPU V1 | OK | 449885788 | v1 doubling |
| Laptop | Repetitive | 10 MiB | GPU V2 | OK | 287955440 | v2 periodic 12 |
| Laptop | Repetitive | 10 MiB | GPU V3 | OK | 58758476 | v3 implicit 12 |
| Laptop | Random | 100 MiB | Serial | OK | 2306867200 | serial |
| Laptop | Random | 100 MiB | OpenMP | OK | 2306867200 | omp |
| Laptop | Random | 100 MiB | GPU V1 | OK | 4435190192 | v1 doubling |
| Laptop | Random | 100 MiB | GPU V2 | OK | 3634011616 | v2 shifted |
| Laptop | Random | 100 MiB | GPU V3 | OK | 3686444536 | v3 shifted |
| Laptop | Natural | 100 MiB | Serial | OK | 2306867200 | serial |
| Laptop | Natural | 100 MiB | OpenMP | OK | 2306867200 | omp |
| Laptop | Natural | 100 MiB | GPU V1 | OK | 4517629336 | v1 doubling |
| Laptop | Natural | 100 MiB | GPU V2 | OK | 1114279040 | v2 periodic 221 |
| Laptop | Natural | 100 MiB | GPU V3 | OK | 61778288 | v3 implicit 221 |
| Laptop | Repetitive | 100 MiB | Serial | OK | 2306867200 | serial |
| Laptop | Repetitive | 100 MiB | OpenMP | OK | 2306867200 | omp |
| Laptop | Repetitive | 100 MiB | GPU V1 | OK | 4428636576 | v1 doubling |
| Laptop | Repetitive | 100 MiB | GPU V2 | OK | 1060122876 | v2 periodic 12 |
| Laptop | Repetitive | 100 MiB | GPU V3 | OK | 50370380 | v3 implicit 12 |

Za CPU i GPU verzije velikih inputa korištene su postojeće zaštite profila. V1/V2 baferi SA sa 32-bitnim indeksima i CPU SA-IS procjena mogu premašiti raspoloživi budžet; takvi testovi su SKIP sa razlogom u CSV-u, ne prikazani kao nula.

## 16. Analiza skalabilnosti i uskih grla

- Random ulazi ne aktiviraju periodičnu putanju. Na 100 MiB dominantna je konstrukcija suffix niza; GPU kernel može biti sporiji od OpenMP i V3 ne garantuje ubrzanje nad CPU-om.
- Natural i Repetitive su periodični kontrolisani nizovi. V2/V3 mogu iskoristiti strukturu; V3 implicitna putanja smanjuje količinu materijalizovanog stanja. Ovo objašnjava velike razlike u tim slučajevima, ali ne dokazuje univerzalnu prednost nad neperiodičnim tekstom.
- Wall vrijeme uključuje prenose i sinhronizaciju; razlika wall–GPU vremena pokazuje da inicijalizacija konteksta, alokacije, input i transfers mogu biti značajan fiksni trošak pri 1 MiB.
- RX 570 ima diskretni compute i odvojene memorijske putanje, dok Iris Xe koristi UMA. Bolji desktop rezultat u pojedinim GPU testovima može biti povezan s arhitekturom ili drajverom, ali frekvencije, bandwidth i konkurentno opterećenje nisu mjerene.
- Workgroup 256 nije uvijek brži od 128: odluka zavisi od verzije, dataset-a i režima memorije; zato preporuka se zasniva na izmjerenom tuning skupu, a ne pretpostavljenoj GPU teoriji.
- Konkretni izuzeci potvrđuju da GPU nije uvijek brži: na laptopu je Serial za Repetitive 1 MiB brži od OpenMP (30,15 prema 31,95 ms), a za Random 100 MiB OpenMP je 6.855,52 ms naspram V3 19.186,51 ms. Na PC-u je V2 za Natural 1 MiB brži od V3 (3,30 prema 4,53 ms); na laptopu je V2 za Natural 1 MiB brži od V3 (8,70 prema 9,38 ms).

## 17. Diskusija rezultata i uticaj arhitekture

Poređenje pokazuje da se rang implementacija mijenja s ulazom. Za periodične skupove V3 može izbjeći trošak potpunog suffix niza; za random skupove dominira opći suffix-array posao i CPU/OpenMP može biti konkurentan ili brži. Integrisana Iris Xe i diskretna RX 570 imaju različite memorijske i drajverske putanje, ali eDevice/256 wall-vrijeme obuhvata i prijenos podataka. Razlike u CMake/GCC verzijama i Vulkan drajverima su dodatni mogući uzroci i ne mogu se odvojiti bez kontrolisanog zajedničkog toolchaina.

U direktnim tabelama su namjerno zadržani slučajevi gdje je laptop CPU, desktop CPU ili starija GPU verzija brža. Speedup manji od 1× označava da kandidat iz nazivnika nije brži od reference.

## 18. Preporučena konfiguracija za svaki uređaj

| Uređaj | Verzija | Konfiguracija | Prosjek (ms) | Osnova izbora |
| --- | --- | --- | --- | --- |
| PC | V3 | eHost/128 | 11,02 | Aritmetička sredina medijana 1 MiB (3 skupa) |
| Laptop | V3 | eHost/256 | 10,38 | Aritmetička sredina medijana 1 MiB (3 skupa) |

Ova preporuka je tuning-uzorka opće namjene. Za pojedinačan dataset koristiti tabelu odjeljka 10; za velike periodične datoteke V3/eDevice/256 je direktno izmjerena konfiguracija. Ne preporučuje se ekstrapolacija 1 MiB tuninga na 100 MiB random bez provjere.

## 19. Ograničenja eksperimenta

- Laptop i desktop nisu testirani istovremeno niti u identičnom termalnom i pozadinskom stanju. Rezultati su pojedinačni sistemi, a ne statistički uzorak više uređaja.
- Medijana tri prolaza smanjuje osjetljivost na pojedinačne oscilacije, ali ne daje interval pouzdanosti.
- Vulkan heap i pool nisu mjera ukupnog RSS-a ni pouzdana fizička VRAM kapaciteta. Memorijska bandwidth vrijednost nije mjerena.
- `count/locate` koriste fiksne upite izvedene iz ulaza; ne predstavljaju raznovrsnu produkcijsku kolekciju upita.
- V3 implicitna periodična putanja ne proizvodi iste materijalizovane artefakte kao puni SA; poređenje konstrukcije je validno za wall vrijeme, ali faze koje nisu izvršene ostaju n.m.
- Izostanak `locate` mjerenja pri više od 2 miliona pogodaka je ograničenje profilerovog protokola, ne neuspjeh testa.
- Desktop testovi `corpus` i `almost` nemaju odgovarajuće laptop redove; prikazani su odvojeno, bez nekompatibilnog poređenja.

## 20. Zaključak

Sva četiri desktop preseta uspješno su konfigurisana, izgrađena i provjerena CTest-om. Primarni benchmark, tuning i stvarne ZIP datoteke izvedeni su odvojeno od historijskih rezultata. Hash-provjera potvrđuje da su veliki ulazi identični laptop ulazima. Rezultati pokazuju da performanse zavise od periodičnosti podataka, implementacije i memorijskog režima: V3 je posebno pogodna za periodične velike tekstove, dok se za random ulaze mora direktno porediti sa OpenMP/Serial vremenima. Zaključke o propusnosti i fizičkoj VRAM memoriji nismo izvodili bez pouzdanih mjerenja.

## 21. Upute za reprodukciju mjerenja i CSV datoteke

Iz korijena repozitorija, uz isti CMake preset i dostupne Vulkan/GCC alate:

```powershell
$env:OMP_NUM_THREADS = '6'
$env:OMP_DYNAMIC = 'FALSE'
$env:V3_TIMEOUT_SECONDS = '1800'
$env:V3_REPEAT = '1'
foreach ($preset in 'release','omp-release','vulkan-debug','vulkan-release') {
  cmake --preset $preset
  cmake --build --preset $preset -j 4
  ctest --preset $preset --output-on-failure
}
node GPU/benchmarks/v3.mjs main pc-final -1
node GPU/benchmarks/v3.mjs 100 pc-final -1
node GPU/benchmarks/v3.mjs tuning pc-final -1
powershell -NoProfile -ExecutionPolicy Bypass -File GPU/benchmarks/files.ps1 -Size both
node GPU/benchmarks/v3.mjs files pc-final -1
```

Profil `main` na desktopu dodatno testira `corpus` i `almost`; poređenja s laptopom koriste samo zajedničke skupove. Tuning profil skripte obuhvata V3; sačuvani `pc-tuning.csv` sadrži i V1/V2 mjerenja iz istog GPU profilera za sva četiri režima, bez izmjene benchmark skripti.

| CSV rezultat | Sadržaj |
| --- | --- |
| [pc-environment.csv](results/pc-environment.csv) | Očitane desktop specifikacije, Vulkan limiti i alati |
| [pc-tests.csv](results/pc-tests.csv) | Desktop configure/build/CTest rezultati |
| [pc-main.csv](results/pc-main.csv) | Desktop 1 i 10 MiB: svi backendi, uključujući dodatne dataset-e |
| [pc-100mib.csv](results/pc-100mib.csv) | Desktop 100 MiB: svi backendi |
| [pc-tuning.csv](results/pc-tuning.csv) | Desktop V1/V2/V3, eHost/eDevice, workgroup 128/256 |
| [pc-large.csv](results/pc-large.csv) | Desktop stvarne datoteke 500 MB i 1 GB |
| [pc-files.csv](results/pc-files.csv) | Desktop ulazni SHA-256 i ekstrakcija |
| [laptop-environment.csv](results/laptop-environment.csv) | Laptop specifikacije i Vulkan limiti |
| [laptop-tests.csv](results/laptop-tests.csv) | Laptop configure/build/CTest |
| [laptop-primary.csv](results/laptop-primary.csv) | Laptop 1/10 MiB |
| [laptop-100mib.csv](results/laptop-100mib.csv) | Laptop 100 MiB |
| [laptop-tuning.csv](results/laptop-tuning.csv) | Laptop tuning svih GPU verzija |
| [laptop-large.csv](results/laptop-large.csv) | Laptop 500 MB/1 GB |
| [laptop-files.csv](results/laptop-files.csv) | Laptop SHA-256 i ekstrakcija |
| [primary.csv](results/primary.csv) | Neizmijenjeni historijski desktop primarni CSV |
| [100mib.csv](results/100mib.csv) | Neizmijenjeni historijski desktop 100 MiB CSV |
| [tuning.csv](results/tuning.csv) | Neizmijenjeni historijski desktop tuning CSV |
| [large.csv](results/large.csv) | Neizmijenjeni historijski desktop veliki ulazi |
| [files.csv](results/files.csv) | Neizmijenjeni historijski desktop manifest ulaza |

### Neuspjeli ili preskočeni benchmarki

| Uređaj | Ulaz | Backend | Status | Konkretan razlog iz CSV-a |
| --- | --- | --- | --- | --- |
| PC | test-1GB.txt | omp | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| PC | test-1GB.txt | serial | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| PC | test-1GB.txt | v1 | SKIP | SKIP Buffer exceeds uint32 or Vulkan storage/allocation range |
| PC | test-1GB.txt | v2 | SKIP | SKIP Buffer exceeds uint32 or Vulkan storage/allocation range |
| PC | test-500MB.txt | omp | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| PC | test-500MB.txt | serial | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| PC | test-500MB.txt | v1 | SKIP | SKIP Suffix construction exceeds memory budget |
| PC | test-500MB.txt | v2 | SKIP | SKIP Suffix construction exceeds memory budget |
| Laptop | test-1GB.txt | omp | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| Laptop | test-1GB.txt | serial | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| Laptop | test-1GB.txt | v1 | SKIP | Sa uint32 punog indeksa prelazi Vulkan maxStorageBufferRange 1.073.741.820 B; 500 MB zahtijeva 2.000.000.004 B, 1 GB 4.000.000.004 B. |
| Laptop | test-1GB.txt | v2 | SKIP | Sa uint32 punog indeksa prelazi Vulkan maxStorageBufferRange 1.073.741.820 B; 500 MB zahtijeva 2.000.000.004 B, 1 GB 4.000.000.004 B. |
| Laptop | test-500MB.txt | omp | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| Laptop | test-500MB.txt | serial | SKIP | SKIP SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM |
| Laptop | test-500MB.txt | v1 | SKIP | Sa uint32 punog indeksa prelazi Vulkan maxStorageBufferRange 1.073.741.820 B; 500 MB zahtijeva 2.000.000.004 B, 1 GB 4.000.000.004 B. |
| Laptop | test-500MB.txt | v2 | SKIP | Sa uint32 punog indeksa prelazi Vulkan maxStorageBufferRange 1.073.741.820 B; 500 MB zahtijeva 2.000.000.004 B, 1 GB 4.000.000.004 B. |

### Raniji desktop TIMEOUT statusi i ponovljeni testovi

Historijski [100mib.csv](results/100mib.csv) sadrži ranije timeout-e. Oni su ostavljeni netaknuti; odgovarajući novi 100 MiB testovi su ponovljeni uz `V3_TIMEOUT_SECONDS=1800` i svih 15/15 kombinacija završilo je statusom OK.

| Historijski ulaz | Backend | Status | Razlog iz sačuvanog CSV-a |
| --- | --- | --- | --- |
| natural | v1 | TIMEOUT | spawnSync build/vulkan-release/GPU/gpu_profile.exe ETIMEDOUT |
| random | serial | TIMEOUT | spawnSync build/v3/final/serial.exe ETIMEDOUT |
| repetitive | v1 | TIMEOUT | spawnSync build/vulkan-release/GPU/gpu_profile.exe ETIMEDOUT |

## Provjera CSV pokrivenosti i linkova

Primarni skupovi: PC 65 redova, laptop 45 redova; tuning: PC 36, laptop 36; veliki ulazi: PC 10, laptop 10. Ovaj dokument automatski izračunava speedup iz CSV `build_ms` vrijednosti prije prikaza i posebno čita decimalni zarez u laptop tuning CSV-u.

