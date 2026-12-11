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
korake. Mjerenja su dostupna kroz jedan program za vrijeme i memoriju. Serijski
build (`release`) nema niti; OpenMP paralelizacija se uključuje presetom `omp-release`.

## OpenMP paralelizacija

U toku je OpenMP faza (grana `OMP-paralelizacija`). Paralelna verzija se prevodi
presetom `omp-release` (opcija `FM_INDEX_OPENMP=ON`), a vrijeme po fazama izgradnje
mjeri se sa `fm_index_cli --timing PATH` i skriptom `scripts/measure_timing.ps1`.
Uputstvo: [OpenMP faza — build, mjerenje i profilisanje](docs/openmp/README.md).

## Mjerenje vremena i heap memorije

Sve pokrenite jednom PowerShell komandom iz korijena projekta:

```powershell
.\build\release\benchmark.exe
```

Izvještaj prvo prikazuje **FM-index: ukupnu izgradnju,
count i locate**, pa ispod **svaki algoritam zasebno**, s vremenom i memorijom
jedno uz drugo. Za brzu probu:

```powershell
.\build\release\benchmark.exe --min 1024 --max 4096 --pattern 4
```

Rezultati i postavke čuvaju se u zasebnom direktoriju unutar
`build/benchmark-results/`. Podrazumijevano se koriste veličine 1–16 MiB,
2 zagrijavanja i 10 vremenskih mjerenja. Program prihvata i `--text-file`.

### Odvojeno pokretanje programa

Benchmark je odvojen od postojeće konzolne aplikacije i serijske implementacije.
Za realne rezultate izgradite i pokrenite **Release** varijantu:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
cmake --preset release
cmake --build --preset release
.\build\release\benchmark.exe
```

Vrijeme i memorija mjere se uzastopno u istom procesu. Osnovni ispis prikazuje
ukupnu izgradnju FM-indexa i `count()`/`locate()` za vrijeme, a zadrzani heap,
odnos B/B i vrsni dodatni heap za memoriju. Komponente se dodatno mjere samo
uz `--detailed`. Osnovni prikaz ne ponavlja rezultate u zavrsnom pregledu.

Podrazumijevano: **1, 2, 4, 8 i 16 MiB**, obrasci od 4, 16, 32 i 128 bajtova,
**2 zagrijavanja i 10 vremenskih mjerenja**. Puni prolaz moze potrajati.
Za brzu provjeru:

```powershell
.\build\release\benchmark.exe --min 1024 --max 4096 --pattern 4
.\build\release\benchmark.exe --min 1024 --max 4096 --pattern 4 --detailed
```

Za stvarni korpus koristite `--text-file`; program uzima prefikse datoteke
bez ponavljanja. Datoteka mora imati najmanje `--max` bajtova. Ova opcija
zamjenjuje generisane skupove, bez obzira na `--data`.

```powershell
.\build\release\benchmark.exe --text-file "C:\podaci\korpus.txt" --min 1048576 --max 16777216
```

[Metodologija i znacenje kolona](docs/project/benchmarking.md) objasnjavaju
postupak i poredjenje verzija. `--help` prikazuje sve opcije.
