# PRS — Compressed Text Indexing

Sekvencijalni FM-index u C++17 za projekat iz Paralelnih računarskih sistema.
Podržava više pretraga nad jednim indeksom, brojanje pojavljivanja i vraćanje
sortiranih početnih pozicija, uključujući preklapanja.

## Kako pokrenuti?

Za ucitavanje cijelog UTF-8 TXT-a: `fm_index_cli --file "putanja.txt"`.
Primjer i pravila: [TXT ulaz](docs/project/txt_input.md).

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
se odbija. Konzola prima jedan red teksta ili cijeli TXT preko `--file`, i jedan red po obrascu.
Zadržava se puni SA; potpuno kompresovana reprezentacija ostaje za naredne
korake. Mjerenja su dostupna kroz poseban `fm_index_benchmark` program. Nema
OpenMP-a, CUDA-e niti drugih niti.

## Mjerenje vremenske i memorijske složenosti

Benchmark je odvojen od postojeće konzolne aplikacije i serijske implementacije.
Za realne rezultate izgradite i pokrenite **Release** varijantu:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
cmake --preset release
cmake --build --preset release
.\build\release\fm_index_benchmark.exe
```

Program koristi `std::chrono::steady_clock`, jedno zagrijavanje i sedam
ponavljanja, a ispisuje median i minimum za izgradnju indeksa, `count()` i
`locate()`. Rezultat svake operacije se koristi da je optimizator ne ukloni.
Za svaku veličinu teksta ispisuju se i vršna memorija izgradnje, memorija koju
izgrađeni indeks zadržava te dodatne alokacije upita. To su stvarne C++ heap
alokacije; stack, statička memorija i interni overhead sistemskog alokatora nisu
uključeni. Opcija `--help` prikazuje podešavanje raspona i broja ponavljanja.
