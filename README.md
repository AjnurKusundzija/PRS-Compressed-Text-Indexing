# PRS — Compressed Text Indexing

Sekvencijalni FM-index u C++17 za projekat iz Paralelnih računarskih sistema.
Podržava više pretraga nad jednim indeksom, brojanje pojavljivanja i vraćanje
sortiranih početnih pozicija, uključujući preklapanja.

## Kako pokrenuti?

Pratiti [uputstvo od kloniranja do pokretanja](docs/project/getting_started.md).
Obuhvata pripremu alata, pokretanje dugmetom u VS Code-u i komandama u
PowerShellu, te objašnjenje Debug i Release varijanti.

Prvi red konzolnog unosa je tekst; svaki naredni red je obrazac za pretragu.
Primjer rezultata:

```text
Tekst: BANANA
Obrazac: ANA
Broj pojavljivanja: 2
Pozicije: [1, 3]
```

## Šta je implementirano?

Suffix Array, BWT, C tabela, checkpoint rank, backward search i locate,
povezani kroz klasu `FMIndex`. Kratak opis već uvedenih optimizacija i
prijedlozi za nastavak nalaze se u [pregledu implementacije](docs/project/implementation_overview.md).

## Struktura projekta

| Direktorij | Sadržaj |
|---|---|
| `include/fm_index/` | Javni interfejs biblioteke |
| `src/` | Implementacije algoritama |
| `app/` | Konzolna aplikacija |
| `tests/` | Automatizovane provjere i CLI testovi |
| [`docs/`](docs/README.md) | Projektna dokumentacija, materijali predmeta i literatura |
| `.vscode/` | Zajedničke Run/Debug i build postavke |

Indeks radi nad bajtovima: pozicije su nulte bajtne pozicije, a UTF-8 se
pretražuje bez normalizacije i zanemarivanja velikih slova. Prazan obrazac
se odbija. Konzola trenutno prima jedan red teksta i jedan red po obrascu.
Zadržava se puni SA; potpuno kompresovana reprezentacija ostaje za naredne
korake. Mjerenja su dostupna kroz odvojene programe za vrijeme i memoriju. Nema
OpenMP-a, CUDA-e niti drugih niti.

## Mjerenje vremena i heap memorije

Benchmark je odvojen od postojeće konzolne aplikacije i serijske implementacije.
Za realne rezultate izgradite i pokrenite **Release** varijantu:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
cmake --preset release
cmake --build --preset release
.\build\release\fm_index_benchmark.exe
.\build\release\fm_index_memory_benchmark.exe
```

Vrijeme i memorija namjerno se mjere u odvojenim procesima. Program
`fm_index_benchmark` koristi standardni alokator i `std::chrono::steady_clock`,
dok `fm_index_memory_benchmark` uključuje praćenje alokacija i ne izvodi
vremenska mjerenja. Oba zadržavaju ukupnu izgradnju javnog `FMIndex` interfejsa,
a dodatno prikazuju SA, BWT, C tabelu, checkpoint rank, backward search i
izdvajanje/sortiranje pozicija.

Podrazumijevani ulazi obuhvataju nasumični, prirodni i repetitivni tekst te
različite postojeće i nepostojeće obrasce dužina 4, 16, 32 i 128 bajtova.
Upiti se prikazuju odvojeno za 0, 1, 2–16 i više od 16 pogodaka, pa trošak
`locate()` s velikim rezultatom nije pomiješan s neuspješnim pretragama. Kratki
upiti se mjere u iterativno kalibrisanim serijama i prikazuju u µs/upit, uz
medijan, minimum i maksimum. Memorijski izlaz razlikuje zadržani rezultat,
privremeni heap i vršni dodatni heap; ne predstavlja ukupan RAM procesa.
Na kraju oba programa ispisuje se konsolidovani pregled za svaku ulaznu klasu
(`random`, `natural` i `repetitive`). Redovi s istom veličinom teksta, obrasca
i klasom pogodaka mogu se direktno koristiti za poređenje verzija i računanje
ubrzanja. Opcija `--help` prikazuje sve postavke.
