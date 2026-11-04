# PRS — Compressed Text Indexing

Sekvencijalna implementacija FM-indexa u C++17. Trenutno je implementiran
Suffix Array; BWT, C tabela, rank, backward search i locate slijede nakon pregleda
ove komponente. Nema vanjskih biblioteka ni paralelizacije u algoritmu.

## Struktura

- `include/fm_index/`: javni interfejs biblioteke, nezavisan od ulaza/izlaza.
- `src/`: implementacije algoritama.
- `tests/`: samostalni testni program pokrenut putem CTest-a.
- `docs/`: postojeća literatura.

Buduća konzolna aplikacija pozivat će biblioteku. Učitavanje dokumenata neće biti
dio indeksnih algoritama. Plan je iz SA konstruisati BWT, zatim C tabelu i rank
strukturu te dodati backward search i locate. Konačan izbor rank strukture i
zadržavanja ili uzorkovanja SA razmotrit ćemo u odgovarajućoj fazi zbog odnosa
memorije i brzine upita.

## Kompajliranje i provjera

Potrebni su GCC s podrškom za C++17, CMake >= 3.20 i Ninja. Na Windowsu koristimo
MSYS2 UCRT64. U PowerShell sesiji prvo postaviti odgovarajuće alate ispred ostalih
instalacija (prilagoditi putanju ako je MSYS2 instaliran drugdje):

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
cmake --preset release
cmake --build --preset release
ctest --preset release
```

Preseti ne sadrže apsolutne putanje do lokalne instalacije alata. Debug i Release
koriste odvojene build direktorije. Build sistem može paralelno kompajlirati
datoteke; sam algoritam ostaje strogo sekvencijalan.

## Suffix Array

```cpp
#include "fm_index/suffix_array.hpp"

const auto sa = fm_index::build_suffix_array("BANANA");
// {6, 5, 3, 1, 0, 4, 2}
```

Ulaz je `std::string_view` i ne kopira se niti zadržava nakon poziva. Tekst se
posmatra kao niz neoznačenih bajtova, bez Unicode normalizacije ili jezičkog
sortiranja. Pozicije su nulti bajtni indeksi, a ne indeksi Unicode znakova.

Funkcija logički dodaje jedinstven završni simbol manji od svih bajtova. On nema
rezervisanu vrijednost u ulazu: bajtovi se pri početnom sortiranju preslikavaju na
1–256, a završni simbol na 0. Za tekst dužine `m`, rezultat ima `m + 1` pozicija;
prva je uvijek `m` (završni simbol). Prazan ulaz daje `{0}`. Prilikom buduće BWT
konstrukcije mora se očuvati ovo razlikovanje završnog simbola i svih 256 bajtova.

Konstrukcija koristi prefix doubling: rangirani blokovi dužine `k` postaju
blokovi dužine `2k`. Cikličnim pomjeranjem već sortiranih pozicija dobija se
redoslijed po drugoj polovini, a stabilni counting sort po prvoj polovini daje
redoslijed parova. Jedinstven minimalni završni simbol osigurava da je redoslijed
cikličnih rotacija jednak redoslijedu sufiksa. Konstrukcija završava ranije kada
su svi rangovi različiti.

Za `n = m + 1`, vrijeme je O(n log n), a pomoćna memorija O(n). Na najvećoj fazi
živi pet vektora: rezultat, pomjerene pozicije, dva niza rangova i brojači.
Njihov ukupni podatkovni prostor je
`sizeof(std::size_t) * (4*n + max(n, 257))`, približno 40n bajtova na 64-bitnoj
platformi za `n >= 257`, bez ulaznog teksta i alokatorskih metapodataka. Od toga
rezultat zadržava približno 8n bajtova nakon povratka. Ovo je konstrukcijska faza,
još nije kompresovan indeks. Veliki ulazi mogu iscrpiti raspoloživu memoriju;
greške alokacije prenose se pozivaocu kao standardni izuzeci.

Nizovi su kontinualni, radni baferi se ponovo koriste u svakoj iteraciji i nema
alokacija unutar doubling petlje. Histogram i sortiranje koriste linearne
prolaze; indirektni pristupi rangovima i dalje mogu imati slabiju lokalnost.
`std::size_t` izbjegava fiksno ograničenje od 32 bita, ali troši više memorije od
32-bitnih pozicija na 64-bitnom sistemu. Nisu rađena poređenja performansi;
navedene su algoritamske granice i struktura pristupa memoriji.

Testovi provjeravaju poznate primjere, prazan tekst, ponavljanja, periodični
tekst, NUL i sve vrijednosti bajtova. Rezultati se porede s nezavisnim jednostavnim
sortiranjem sufiksa za sve tekstove nad tri znaka do dužine 7 i 1.000 nasumičnih
ulaza s fiksnim sjemenom. Dodatni tekst od 65.536 istih bajtova provjerava više
doubling koraka bez skupog referentnog sortiranja. Testovi ne koriste `assert`,
pa provjere ostaju aktivne i u Release konfiguraciji.
