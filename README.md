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
Zadržava se puni SA; potpuno kompresovana reprezentacija i mjerenja
performansi ostaju za naredne korake. Nema OpenMP-a, CUDA-e niti drugih niti.
