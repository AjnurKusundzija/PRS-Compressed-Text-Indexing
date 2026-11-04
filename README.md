# PRS — Compressed Text Indexing

Sekvencijalna implementacija FM-indexa u C++17. Trenutno su implementirani
Suffix Array, BWT, C tabela, checkpoint rank, backward search i locate.
Komponente su povezane klasom `FMIndex`, a konzolna aplikacija podržava više
pretraga nad jednom izgradnjom indeksa.
Nema vanjskih biblioteka ni paralelizacije u algoritmu.

## Struktura

- `include/fm_index/`: javni interfejs biblioteke, nezavisan od ulaza/izlaza.
- `src/`: implementacije algoritama.
- `app/`: konzolni ulaz/izlaz, odvojen od biblioteke.
- `tests/`: samostalni testni program pokrenut putem CTest-a.
- `docs/`: postojeća literatura.

Konzolna aplikacija poziva biblioteku. Učitavanje dokumenata neće biti
dio indeksnih algoritama. Iz SA konstruišemo BWT, zatim C tabelu i checkpoint
rank strukturu; backward search daje SA interval, a locate iz njega vraća
pozicije. Trenutno zadržavamo puni SA. Uzorkovanje SA i druge rank strukture
ostaju moguće kasnije optimizacije zbog odnosa memorije i brzine upita.

## Korištenje biblioteke

```cpp
#include "fm_index/fm_index.hpp"

const fm_index::FMIndex index("BANANA");
const auto count = index.count("ANA");       // 2
const auto positions = index.locate("ANA");  // {1, 3}
const auto missing = index.locate("XYZ");    // {}
const auto other = index.count("NA");        // 2, bez ponovne izgradnje
```

Indeks se gradi jednom za tekst, a podržava više nepraznih obrazaca. Prazan
obrazac `""` izaziva `std::invalid_argument`; razmak `" "` je validan obrazac.
Rezultati su sortirane nulte bajtne pozicije, uključujući preklapanja. UTF-8
se pretražuje tačno po bajtovima, bez jezičke normalizacije. Izvorni tekst
nije potreban nakon konstrukcije. Opcioni drugi argument konstruktora bira
razmak checkpointa, npr. `FMIndex index("BANANA", 3)`; podrazumijevano je 256.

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

## Pokretanje konzolne aplikacije

### Iz VS Code-a

Otvoriti cijeli direktorij repozitorija preko **File > Open Folder**, ne samo
`main.cpp`. Projektne postavke u `.vscode/` koriste postojeće Debug CMake
presete i MSYS2 UCRT64 instalaciju na `C:/msys64/ucrt64`.

- Otvoriti `app/main.cpp` i kliknuti Run/Debug dugme gore desno. Ako se pojavi
  izbor konfiguracije, izabrati **PRS: FM-index (Debug)**. Ne birati automatski
  ponuđenu **build and debug active file** konfiguraciju: ona gradi samo jednu
  datoteku, bez CMake biblioteke.
- Padajući meni uz dugme omogućava **Run C/C++ File** i **Debug C/C++ File**.
  Oba koriste projektnu launch konfiguraciju nakon izbora.
- **F5** pokreće s debuggerom; **Ctrl+F5** bez debuggera. Odabrana konfiguracija
  u Run and Debug panelu treba biti **PRS: FM-index (Debug)**.
- Tekst i obrasce unositi u panel **Terminal**, ne u Debug Console.
- **Ctrl+Shift+B** izvršava podrazumijevani CMake Debug build bez pokretanja.
- Debug sesiju moguće je zaustaviti pomoću **Shift+F5**.

`tasks.json` prvo poziva `cmake --preset debug`, zatim
`cmake --build --preset debug`. `launch.json` pokreće dobijeni
`build/debug/fm_index_cli.exe` uz GDB iz iste UCRT64 instalacije. PATH je
postavljen i za build i za pokretanje, zbog alata i runtime DLL biblioteka.
`settings.json` povezuje IntelliSense s CMake Tools i podešava UCRT64 kompajler.
Preporučene C/C++ i CMake Tools ekstenzije navedene su u `extensions.json`.
Ako je MSYS2 instaliran drugdje, prilagoditi putanje u `.vscode/` datotekama;
zajednički CMake preseti i dalje nemaju apsolutne putanje do alata.

Klik na dugme i naredbe u terminalu koriste isti CMake build sistem. VS Code
samo automatizuje njegovo pozivanje i pokretanje izgrađene aplikacije.

### Iz PowerShella

Nakon Release builda, iz korijena repozitorija u PowerShellu:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
.\build\release\fm_index_cli.exe
```

Putanja do UCRT64 alata potrebna je i za njihove runtime DLL biblioteke; postaviti
je ponovo ako je otvorena nova PowerShell sesija.

Prvi red je tekst za indeksiranje. Svaki naredni red je novi obrazac za isti
indeks. Tekst se indeksira samo jednom. Koristi se `getline`, pa se čuvaju
razmaci, uključujući početne i završne; jedan red ne može sadržavati novi red
kao dio teksta ili obrasca. Prazan tekst je dozvoljen, a prazan obrazac se
odbija jasnom porukom i aplikacija nastavlja čekati naredni. Red koji sadrži
samo jedan razmak nije prazan obrazac.

Primjer sesije:

```text
FM-index: unesite tekst u jednom redu.
Tekst: BANANA
Indeks je izgradjen. Duzina teksta: 6 bajtova.
Unesite obrazac u jednom redu. Za izlaz zavrsite ulaz (EOF).
Obrazac: ANA
Broj pojavljivanja: 2
Pozicije: [1, 3]
Obrazac: NA
Broj pojavljivanja: 2
Pozicije: [2, 4]
Obrazac: XYZ
Broj pojavljivanja: 0
Pozicije: []
```

Za izlaz na Windowsu pritisnuti Ctrl+Z pa Enter na početku novog reda (EOF).
Nema rezervisane riječi za izlaz: `exit` je običan obrazac za pretragu. EOF prije
unosa teksta završava program bez izgradnje indeksa; EOF nakon teksta ili upita
također završava uredno. Posljednji red bez završnog novog reda se obrađuje.
Uspješan završetak vraća izlazni kod 0; greške čitanja ili izuzeci kod 1 i poruku
na standardnom izlazu za greške. Prazan obrazac nije fatalna greška sesije.

Za brzu provjeru kroz PowerShell pipeline:

```powershell
"BANANA", "ANA", "NA", "XYZ" | .\build\release\fm_index_cli.exe
```

Aplikacija radi s bajtovima. Za direktan UTF-8 unos naših slova Windows terminal
treba koristiti UTF-8 kodnu stranicu (`chcp 65001` prije pokretanja aplikacije).
Kod prosljeđivanja sadržaja kroz pipeline, kodiranje zavisi i od verzije i
postavki PowerShella. Tekst i obrasci moraju biti istog kodiranja; biblioteka
ne vrši konverziju niti normalizaciju. Vraćene pozicije su bajtne, pa u UTF-8
tekstu nisu nužno indeksi vidljivih znakova. Poruke aplikacije koriste ASCII.

CLI koristi samo `FMIndex` interfejs. Za upit poziva `locate` jednom i ispisuje
`positions.size()` kao broj pojavljivanja, bez druge backward pretrage kroz
`count`. Nakon izgradnje indeksa oslobađa bafer originalnog teksta. Ponašanje
jezgra i podrazumijevani checkpoint razmak 256 ostaju isti.

CTest pokreće stvarni izvršni program s pripremljenim ulaznim datotekama i
provjerava deset scenarija: referentne primjere, više upita/izgradnju jednom,
preklapanja, razmake, odbijanje praznog obrasca, prazan tekst, EOF prije i nakon
teksta, završni red bez novog reda, UTF-8 i odsustvo rezervisane riječi za izlaz.
Te datoteke nastaju isključivo u build direktoriju. CLI se gradi i kada je
`BUILD_TESTING=OFF`; testiranje nije uslov za postojanje aplikacije.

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
prva je uvijek `m` (završni simbol). Prazan ulaz daje `{0}`. BWT konstrukcija
čuva ovo razlikovanje završnog simbola i svih 256 bajtova.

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

## Burrows–Wheeler Transform (BWT)

```cpp
#include "fm_index/bwt.hpp"
#include "fm_index/suffix_array.hpp"

const auto sa = fm_index::build_suffix_array("banana");
const auto bwt = fm_index::build_bwt("banana", sa);
// {98, 111, 111, 99, 0, 98, 98}, odnosno simbolički "annb$aa".
// '$' ovdje samo prikazuje poseban završni simbol, nije rezervisan ulazni bajt.
```

BWT uzima posljednju kolonu leksikografski sortiranih cikličnih rotacija teksta
sa završnim simbolom. Matricu rotacija ne treba graditi: SA već daje redoslijed
njihovih početaka. Za svaki red `i` koristimo simbol neposredno prije `SA[i]`.
Ako je `SA[i] == 0`, prethodni simbol je završni simbol; inače je to ulazni bajt
na poziciji `SA[i] - 1`.

Za `banana`, SA je `[6, 5, 3, 1, 0, 4, 2]`, pa su prethodni simboli
`[a, n, n, b, $, a, a]`. BWT čuva iste simbole kao izvorni tekst sa završnim
simbolom, samo drugim redoslijedom. Sam po sebi još ne kompresuje podatke.

Rezultat je `std::vector<BwtSymbol>`, gdje je `BwtSymbol` alias za
`std::uint16_t`. Vrijednost `0` predstavlja završni simbol, a svaki ulazni bajt
se kodira kao `bajt + 1` (vrijednosti 1–256). Tako su NUL, bajt 255 i pravi znak
`$` dozvoljeni u ulazu, bez sudaranja sa završnim simbolom. Prazan tekst sa SA
`{0}` daje BWT `{0}`. Za prikaz običnog bajta treba oduzeti 1; završni simbol
mora se prikazati zasebno.

Funkcija prima tekst i njegov već izgrađeni SA putem pogleda odnosno konstantne
reference, bez kopiranja ili zadržavanja ulaza. Pozivalac mora dati ispravan,
sortiran SA baš tog teksta. Provjeravaju se dužina i granice pozicija, uz
`std::invalid_argument` za grešku. Jedinstvenost pozicija, njihov redoslijed i
podudaranje sadržaja teksta nisu ponovo provjereni; provjera tih svojstava nije
dio ove transformacije.

Za `n = text.size() + 1`, konstrukcija traje O(n), uz O(1) dodatnog prostora
izvan rezultata. BWT rezultat zauzima `2*n` bajtova na ciljnoj platformi, pored
postojećeg ulaza i SA. SA se čita, a BWT piše sekvencijalno; čitanja izvornog
teksta zavise od SA i mogu skakati po memoriji. Jedna alokacija rezultata je
dovoljna. Kompaktniji bajtni zapis s odvojenom pozicijom završnog simbola moguć
je kasnije, uz složenije rukovanje tom pozicijom; ovdje biramo jednostavan niz
koji direktno predstavlja svih 257 simbola. Nije rađen benchmark.

BWT testovi provjeravaju poznate rezultate, prazan tekst, ponavljanja, sve
vrijednosti bajtova, literalni `$`, NUL i UTF-8 tekst s našim slovima.
Nezavisna referenca direktno sortira ciklične rotacije malih ulaza, bez pozivanja
SA implementacije. S njom se porede svi tekstovi nad tri znaka do dužine 7 i
1.000 nasumičnih ulaza. Provjeravaju se i frekvencije simbola, veliki ponovljeni
ulaz i prijavljivanje grešaka za pogrešne dužine ili pozicije izvan granica.

## C tabela

```cpp
#include "fm_index/c_table.hpp"

// bwt je rezultat build_bwt za "banana".
const auto c = fm_index::build_c_table(bwt);
// c[0] = 0    (završni simbol)
// c[98] = 1   ('a' je kodirano kao 97 + 1)
// c[99] = 4   ('b')
// c[111] = 5  ('n')
```

`C[s]` je broj simbola strogo manjih od kodiranog simbola `s`, računajući i
završni simbol. Za `banana$` frekvencije su `$:1, a:3, b:1, n:2`, pa je
`C[$]=0, C[a]=1, C[b]=4, C[n]=5`. To su početne pozicije grupa simbola u
sortiranoj prvoj koloni F (`$aaabnn`). C nije broj pojavljivanja samog simbola.
Za odsutan simbol vrijednost je i dalje broj manjih simbola, odnosno mjesto
gdje bi njegova grupa počela. Naprimjer, `C[c]=5` iako slova `c` nema u tekstu.

Tabela se računa iz BWT-a jer BWT čuva frekvencije izvornog teksta sa završnim
simbolom. Prvi prolaz prebrojava simbole. Drugi prolaz mijenja svaki brojač u
zbir prethodnih frekvencija, bez uključivanja vlastite frekvencije. Koristi se
isti niz za obje faze, bez ponovnog sortiranja, kopiranja BWT-a ili gradnje F.

`CTable` je alias za `std::array<std::size_t, 257>`: kontinualan niz fiksne
veličine, bez dinamičke alokacije. Indeksi su kodirani simboli 0–256, a elementi
su brojači tipa `size_t`, jer mogu doseći dužinu ulaza. Na našoj 64-bitnoj
platformi podatkovni prostor tabele je 2.056 bajtova. Konstrukcija traje
O(n + 257), upit `C[s]` O(1). Pristup BWT-u je sekvencijalan, a histogram i
kumulativni prolaz koriste malu tabelu. Nisu rađena mjerenja ubrzanja.

Funkcija odbija vrijednosti izvan 0–256 i ulaz koji nema tačno jedan završni
simbol, uz `std::invalid_argument`. Prazan izvorni tekst ima BWT `{0}`: tada je
`C[0]=0`, a sve ostale vrijednosti su 1. Prazan BWT nije validan ulaz. Ne
provjerava se je li dostavljeni niz zaista BWT nekog teksta.

Testovi porede svih 257 stavki s direktnim prebrojavanjem manjih simbola u
originalnom tekstu, te provjeravaju granice grupa preko SA. Obuhvaćeni su poznati
primjeri, svi tekstovi nad tri znaka do dužine 7, 1.000 nasumičnih ulaza, svi
bajtovi, UTF-8 i neispravni ulazi. Tekst od 70.000 istih bajtova provjerava da
brojači nisu ograničeni na raspon 16-bitnog tipa za simbole.

## Occ/rank s kontrolnim tačkama

`rank(s, end)` broji kodirani simbol `s` u BWT prefiksu `[0, end)`: početak je
uključen, kraj nije. `end=0` označava prazan prefiks, a `end=size()` cijeli BWT.
Ovu konvenciju koristi i backward search implementacija.

```cpp
#include "fm_index/checkpoint_rank.hpp"
#include "fm_index/suffix_array.hpp"
#include <utility>

const auto sa = fm_index::build_suffix_array("banana");
auto bwt = fm_index::build_bwt("banana", sa);
// C tabelu, ako je potrebna, izgraditi prije premještanja bwt-a.
const fm_index::CheckpointRank occ(std::move(bwt), 3);
// occ sada posjeduje BWT bafer; više ne koristimo premješteni bwt kao ulaz.
const auto count = occ.rank(98, 7); // Tri 'a' u svih sedam BWT simbola.
```

`CheckpointRank` je klasa: zajedno čuva BWT, parametre i kontrolne brojače, a
`rank` je njena funkcija članica. Konstruktor prima BWT po vrijednosti: obična
lvalue varijabla kopira se, dok `std::move(bwt)` omogućava preuzimanje njenog
bafera. Tako nema zavisnosti od životnog vijeka vanjskog niza, a u konačnom
indeksu možemo izbjeći dupliranje BWT-a. `std::move` sam ne kopira niti premješta
elemente; omogućava odgovarajućem konstruktoru da preuzme resurse.

Podrazumijevani razmak kontrolnih tačaka je 256 simbola, a konstruktor dozvoljava
drugu pozitivnu vrijednost. Svaka tačka čuva frekvencije prije svoje granice.
Za `annb$aa` i razmak 3, stvarni brojači su:

| Granica prefiksa | Obuhvaćeni prefiks | `$` | `a` | `b` | `n` |
|---|---|---:|---:|---:|---:|
| 0 | prazan | 0 | 0 | 0 | 0 |
| 3 | `ann` | 0 | 1 | 0 | 2 |
| 6 | `annb$a` | 1 | 2 | 1 | 2 |

Za `rank(a, 7)` uzima se tačka `floor(7/3)=2`, koja predstavlja granicu 6.
Njen brojač za `a` je 2. Pregleda se samo BWT `[6,7)`, odnosno posljednje `a`,
pa je rezultat `2+1=3`. Za `rank(a,6)` odgovor je direktno 2, bez skeniranja.
Za `rank(a,5)` uzima se granica 3 i pregleda `[3,5)`, odnosno `b$`, pa ostaje 1.

Prvi konstrukcijski prolaz prebrojava i provjerava kodirane simbole. Svakom
prisutnom simbolu dodjeljuje se kompaktna kolona. Naprimjer, ovdje su kolone
`$ -> 0, a -> 1, b -> 2, n -> 3`, dok BWT i dalje koristi iste kodove 0–256.
Fiksna mapa od 257 elemenata prevodi kod simbola u kolonu. Odsutan validni simbol
odmah daje rank 0. Drugi prolaz puni kumulativne brojače i zapisuje ih na svakoj
potpunoj granici bloka. Postoji i početna tačka za prazan prefiks. Ako je dužina
BWT-a djeljiva razmakom, postoji i tačka na samom kraju.

Kontrolne tačke su jedan ravan `vector<size_t>`, redom po tačkama, bez zasebne
alokacije za svaku tačku. Element se nalazi na
`checkpoints[checkpoint * sigma + column]`, gdje je `sigma` broj prisutnih
simbola. Svaka tačka se piše kontinualno, a ostatak BWT-a čita sekvencijalno.
Brojači su `size_t`, dok BWT ostaje niz 16-bitnih simbola.

Za dužinu BWT-a `n`, razmak `B` i `sigma` prisutnih simbola, broj tačaka je
`q = floor(n/B)+1`. Konstrukcija traje O(n + 257 + q*sigma). Checkpoint podaci
zauzimaju `q*sigma*sizeof(size_t)` bajtova, uz vlastiti BWT od `2*n` bajtova,
fiksnu mapu od 257 indeksa i male metapodatke. Pri konstrukciji se koriste i dva
fiksna niza brojača; nema drugog radnog niza veličine ulaza.

Rank učita jedan kontrolni brojač i pregleda tačno `end % B` BWT simbola za
prisutan simbol: najviše `B-1`. U najgorem slučaju upit je O(B), umjesto O(end)
kod brojanja od početka. Pri B=256 to je najviše 255 pregleda. To je granica
količine rada, ne izmjereno ubrzanje u sekundama. Za male prefikse unutar prvog
bloka nema manje pregledanih simbola nego pri direktnom brojanju. Priprema i
memorija kontrolnih tačaka imaju smisla kada se indeks koristi za više upita.

Za `n=1.000.000` i B=256 postoje 3.907 tačke. Sa svim 257 simbolima to je
8.032.792 bajta brojača; sa samo četiri prisutna simbola 125.024 bajta. U oba
slučaja treba dodati BWT i mapu. Veći razmak štedi brojače uz duže skeniranje,
manji razmak povećava prostor uz kraće skeniranje. Nije urađen benchmark niti je
256 proglašeno optimalnim razmakom. Ovo je uzorkovana rank struktura, još nije
succinct/wavelet reprezentacija konačnog kompresovanog indeksa.

Konstruktor odbija razmak 0, simbole izvan 0–256 i ulaz bez tačno jednog završnog
simbola (`invalid_argument`). `rank` odbija nevalidan simbol ili kraj iza BWT-a
(`out_of_range`), čak i kada validni simbol nije prisutan. BWT `{0}` je validan
za prazan izvorni tekst. Kao ni C tabela, rank ne dokazuje da je ulaz zaista BWT
nekog teksta. Prevelika tabela prijavljuje `length_error`, a nedostatak memorije
može izazvati standardni alokacijski izuzetak.

Testovi porede sve simbole na svim granicama prefiksa s nezavisnim direktnim
brojanjem, za razmake 1, 3, 16 i 256. Uključuju sve tekstove nad tri znaka do
dužine 5, nasumične ulaze, sve bajtove, UTF-8, odsutne simbole, tačne granice,
razmak veći od ulaza, ekstremno velik razmak i neispravne argumente. Posebno se
provjeravaju poznati `banana` upiti, preuzimanje/kopiranje BWT-a i brojači iznad
65.535 na velikom ponovljenom tekstu.

## Backward search

```cpp
#include "fm_index/backward_search.hpp"
#include "fm_index/suffix_array.hpp"
#include <utility>

const auto sa = fm_index::build_suffix_array("BANANA");
auto bwt = fm_index::build_bwt("BANANA", sa);
const auto c = fm_index::build_c_table(bwt);
const fm_index::CheckpointRank occ(std::move(bwt));

const auto matches = fm_index::backward_search("ANA", c, occ);
// matches.begin == 2, matches.end == 4, matches.size() == 2
// [2,4) je raspon redova u SA, ne raspon pozicija u originalnom tekstu.
```

`SearchInterval` je jednostavna struktura s granicama `begin` i `end`, te
funkcijama `size()` i `empty()`. Uspješna pretraga vraća poluotvoreni raspon
redova Suffix Array-a čiji sufiksi počinju obrascem. Broj pojavljivanja je
`end - begin`. Preklapanja su uključena jer svaki odgovarajući početak ima
vlastiti red u SA. Nepostojeći obrazac uvijek vraća `{0,0}`. Ne radi se o
pozicijama u izvornom tekstu: za njih locate komponenta koristi SA.

Prema dogovoru, prazan obrazac `""` se odbija sa `std::invalid_argument`;
ne predstavlja pretragu svih granica teksta. Obrazac `" "` je validan i traži
jedan razmak. Neprazan obrazac u praznom tekstu nema pojavljivanja. Obrazac duži
od originalnog teksta odmah daje prazan rezultat. Bajtovi obrasca kodiraju se
kao `bajt + 1`; NUL i pravi `$` su obični ulazni bajtovi, bez mogućnosti
pretrage našeg posebnog završnog simbola. UTF-8 se traži tačno po bajtovima,
bez normalizacije i zanemarivanja velikih slova.

Krećemo od intervala `[l,r) = [0,n)` koji obuhvata sve SA redove. Obrazac se
obrađuje od posljednjeg prema prvom bajtu. Za kodirani simbol `s`:

```text
new_l = C[s] + rank(s, l)
new_r = C[s] + rank(s, r)
```

Obje nove granice računaju se iz starog intervala. C određuje početak grupe
simbola `s` u sortiranoj prvoj koloni. Rank određuje koliko pojavljivanja `s`
u BWT-u dolazi prije svake granice. Tako izdvajamo redove koji odgovaraju
obrađenom dijelu obrasca proširenom simbolom `s` s lijeve strane. Ako se granice
izjednače, nema odgovarajućih sufiksa i pretraga odmah završava.

Za `BANANA`, BWT je `ANNB$AA`, `C[A]=1`, `C[N]=5`, a obrazac `ANA` daje:

| Novi simbol s lijeve strane | Obrađeni dio obrasca | SA interval |
|---|---|---|
| početak | prazan | `[0,7)` |
| `A` | `A` | `[1,4)` |
| `N` | `NA` | `[5,7)` |
| `A` | `ANA` | `[2,4)` |

Konačan interval pokriva `SA[2]=3` i `SA[3]=1`, odnosno dva pojavljivanja.
Pomjeranje granica kroz korake ne znači da pomjeramo prozor kroz originalni
tekst; granice pripadaju sortiranom SA redoslijedu za sve duži dio obrasca.

Funkcija prima C tabelu i rank po konstantnoj referenci, a obrazac kao
`string_view`. Nema alokacija ni kopiranja ulaza tokom uspješne pretrage.
Izvorni tekst i SA nisu potrebni za pretragu/brojanje. Pozivalac mora dati
C tabelu i rank napravljene za isti validan BWT; to se ne provjerava ponovo
pri svakom upitu. `FMIndex` povezuje vlasništvo i izgradnju ovih struktura za
isti tekst. Postojeće strukture mogu se koristiti za više obrazaca bez obnove.

Za obrazac dužine `m` izvršavaju se najviše `2*m` rank upita. S checkpoint
razmakom `B` to je O(m*B) vremena u najgorem slučaju, uz O(1) dodatnog prostora.
Kod fiksnog B=256 rad po upitu ograničen je razmakom, umjesto dužinom cijelog
teksta. Nisu rađena mjerenja ubrzanja; ovo su granice algoritamskog rada.

Testovi porede broj i tačan skup SA sufiksa s nezavisnom direktnom pretragom
originalnog teksta. Provjeravaju se svi tekstovi nad `a,b` do dužine 6 i svi
neprazni obrasci nad istim alfabetom do dužine 4, uz odsutne i preduge obrasce.
Tu su i poznati primjeri, preklapanja, više pretraga nad istim indeksom,
nasumični binarni ulazi, svi bajtovi, NUL, literalni `$`, razmaci, UTF-8 i
odbijanje praznog obrasca. Isti upiti provjeravaju se pri razmacima 1, 3 i 256.

## Locate s punim Suffix Array-em

```cpp
#include "fm_index/locate.hpp"

// sa, c i occ napravljeni su za isti tekst "BANANA" kao u prethodnom primjeru.
const auto matches = fm_index::backward_search("ANA", c, occ);
const auto positions = fm_index::locate(sa, matches);
// positions == {1, 3}
```

Backward search daje poluotvoreni interval redova u SA, ne pozicije u tekstu.
Locate čita vrijednosti SA u tom intervalu i vraća ih sortirane uzlazno, kao
nulte bajtne pozicije početaka pojavljivanja. Za `BANANA` i `ANA` interval je
`[2,4)`, pa čitamo `SA[2]=3` i `SA[3]=1`. Sortiran rezultat je `[1,3]`.
Za `MUJOIFATA` i `ATA` rezultat je `[6]`. Preklapanja ostaju uključena:
`AAAAA` i `AAA` daju `[0,1,2]`. Prazan interval daje prazan vektor, a broj
vraćenih pozicija jednak je veličini intervala iz pretrage.

Funkcija prima SA po konstantnoj referenci i interval kao mali par granica.
Rezultat rezerviše prostor jednom, kopira samo odabrane pozicije i sortira njih;
originalni SA se ne mijenja. Čitanje odabranog dijela SA je sekvencijalno, a
sortiranje se odvija u kontinualnom izlaznom vektoru. Izvorni tekst, BWT, C i
rank nisu potrebni tokom same locate operacije.

Za `k` pojavljivanja, kopiranje traje O(k), sortiranje O(k log k), a izlazni
prostor je O(k). Nisu rađena mjerenja ubrzanja. Cijena ovog jednostavnog pristupa
je zadržavanje cijelog SA: približno `8*n` bajtova na našoj 64-bitnoj platformi,
gdje je n dužina teksta sa završnim simbolom. Nije uvedeno uzorkovanje SA niti
rekonstrukcija pozicija preko LF koraka; to bi smanjilo memoriju uz dodatni rad
pri lociranju i ostaje zasebna moguća optimizacija.

Pozivalac mora dati ispravan sentinel-inclusive SA i interval dobijen za isti
indeks. Provjeravaju se redoslijed/granice intervala i odabrane SA vrijednosti;
ne provjerava se ponovo cijeli SA. Prazan SA, obrnuti interval, odabrana završna
pozicija ili nevalidna odabrana vrijednost izazivaju `std::invalid_argument`.
Kraj intervala iza SA izaziva `std::out_of_range`. Sentinel nije obična tekstna
pozicija i ne može biti rezultat nepraznog obrasca. Za prazan tekst validni SA
je `{0}`, a backward search nepraznog obrasca vraća prazan interval. Prazan
obrazac se, kao i ranije, odbija u backward search funkciji.

Testovi porede gotove sortirane pozicije s direktnom pretragom teksta. Uključeni
su poznati primjeri, preklapanja, početak i kraj teksta, prazni rezultati, svi
tekstovi nad `a,b` do dužine 6 i neprazni obrasci do dužine 4, nasumični binarni
ulazi, svi bajtovi, UTF-8 i više upita nad istim indeksom. Provjeravaju se i
neispravni intervali, sentinel, nevalidne odabrane SA vrijednosti, veliki broj
pojavljivanja te očuvanje originalnog SA nakon poziva.

## Objedinjeni FMIndex

`FMIndex` posjeduje puni SA, C tabelu i `CheckpointRank` (koji posjeduje BWT i
kontrolne tačke). Članovi su privatni: pozivalac biblioteke ne sastavlja ih
ručno i ne može slučajno upariti strukture različitih tekstova. Ni izvorni tekst
ni pogled na njega ne zadržavaju se nakon konstrukcije. Nema konzolnog
ulaza/izlaza, učitavanja dokumenata ili paralelizacije u klasi.

Konstruktor prvo provjerava pozitivan razmak, pa gradi SA. Nakon toga pravi
jedan lokalni BWT, iz njega C tabelu i premješta BWT bafer u rank strukturu.
Interna pomoćna funkcija vraća `CheckpointRank` direktno u odgovarajući član
uz C++17 garantovanu eliminaciju kopiranja tog povratnog objekta. C tabela je
već inicijalizovana prije rank člana: C++ konstruiše članove redom njihove
deklaracije u klasi. Radni nizovi SA konstrukcije oslobađaju se prije izgradnje
BWT-a; ne ostaju dio objekta. Ako konstrukcija baci izuzetak, već konstruisani
članovi automatski oslobađaju resurse.

`count(pattern)` poziva backward search i vraća samo veličinu intervala, bez
alokacije izlaznih pozicija. `locate(pattern)` izvršava backward search pa
poziva postojeću locate funkciju. Obje metode su `const`: ne mijenjaju indeks.
Poziv i `count` i `locate` za isti obrazac trenutno izvršava dvije pretrage;
za dobijanje i liste i broja dovoljan je `locate`, pa `positions.size()`.
`size()` vraća dužinu originalnog teksta bez završnog simbola, a
`checkpoint_spacing()` konfigurirani razmak. Kopiranje objekta kopira i njegove
vektore; za ponovnu upotrebu istog indeksa proslijediti konstantnu referencu.

Prazan tekst je validan: ima sentinel-inclusive SA/BWT, `size()==0`, a svaki
neprazan obrazac daje count 0 i praznu listu. Prazan obrazac se odbija i za prazan
tekst. Razmak 0 se odbija prije skupe SA konstrukcije. Ostale greške veličine i
alokacije prenose se iz komponenti. Direktni niži interfejsi ostaju dostupni za
učenje i pojedinačne provjere; `FMIndex` je jednostavan interfejs za aplikaciju.

Konstrukcijski trošak ostaje zbir postojećih komponenti: SA O(n log n), BWT i
C O(n + 257), rank O(n + 257 + q*sigma), gdje n uključuje završni simbol,
q=floor(n/B)+1 i sigma predstavlja broj prisutnih simbola. Count traje O(m*B),
a locate O(m*B + k log k), za m bajtova obrasca i k pojavljivanja. Nijedan upit
ne rekonstruiše indeks. Stabilni podatkovni prostor na našoj platformi je
približno `8*n + 2*n + 8*q*sigma` bajtova, uz dvije fiksne tabele od po 257
`size_t` elemenata (C i mapa kolona), metapodatke i alokatorske troškove.
Konstrukcijski vrh memorije dodatno zavisi od radnih nizova opisane SA
konstrukcije. Puni SA i checkpoint brojači još nisu potpuno kompresovana
reprezentacija. Nisu rađena mjerenja performansi.

Integracijski testovi koriste javni `FMIndex` interfejs za ponovljene upite,
poznate rezultate, prazne i binarne tekstove, UTF-8, sve bajtove i velike
ponovljene ulaze. Count i locate porede se s direktnom pretragom pri razmacima
1, 3 i 256. Posebno se provjerava nezavisnost dva indeksa i ispravnost nakon
uništavanja/izmjene ulaznog stringa, konstrukcije iz privremenog stringa ili
izdvojenog string_view-a, te odbijanje praznih obrazaca i razmaka 0.
