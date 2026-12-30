# GPU FM-indeks za pretragu komprimiranog teksta

Ovo je vodič za zajedničku implementaciju V1, V2 i V3. Cilj je dobiti isti
broj pojava i iste, rastuće bajtne pozicije kao u serijskom FM-indeksu te
izmjeriti cijenu izgradnje, pretrage i izvoza na istim ulazima. V3 je
eksplicitan izbor. Postojeći pozivi bez verzije i dalje biraju V1.

## Sadržaj

1. [Okruženje i izgradnja](#okruzenje)
2. [Pokretanje mjerenja](#mjerenje)
3. [Komponente i tok podataka](#arhitektura)
4. [Princip rada i primjer](#primjer)
5. [Tri GPU verzije](#verzije)
6. [Memorija i veliki ulazi](#memorija)
7. [Provjera i metodologija](#provjera)
8. [Rezultati i zaključak](#rezultati)
9. [Rješavanje problema](#problemi)

<a id="okruzenje"></a>
## 1. Okruženje i izgradnja

Na Windowsu x64 instalirati drajver proizvođača s podrškom za Vulkan
Compute, LunarG Vulkan SDK, MSYS2 UCRT64 s GCC, CMake i Ninja, Git i
Node.js. U terminalu MSYS2 UCRT64 paketi za alatni lanac su
`mingw-w64-ucrt-x86_64-gcc`, `mingw-w64-ucrt-x86_64-cmake` i
`mingw-w64-ucrt-x86_64-ninja`. Nakon instalacije SDK-a otvoriti novi
PowerShell. Za ZIP datoteke koristi se .NET iz Windows PowerShella.
Python, dodatni npm paketi i tuđi build direktorij nisu potrebni.

Lokalno su korišteni PowerShell 5.1, Git 2.54.0, GCC 16.2.0, CMake 4.4.3,
Ninja 1.13.2, Node 26.3.0, SDK 1.4.370.0 i glslc sa shaderc 2026.5-rc1.
CMake projekat traži najmanje 3.20, C++17 i Ninja. Prva konfiguracija
zahtijeva mrežni pristup GitHubu radi preuzimanja Kompute v0.9.0
(revizija f3c7bd02fbe5fcd27b3810ec585176c59083d373), fmt 10.1.1
i Vulkan-Headers 1.3.231. Kompute upravlja Vulkan uređajem, tensorima,
pipelineovima i sekvencama. Build prilagođava kopije izvora zavisnosti
za reset komandi i vremenskih upita, prijavu grešaka, koherentnu memoriju
i oslobađanje push konstanti. Izvor zavisnosti ostaje sačuvan.

Koristiti reviziju koja sadrži direktorij GPU i ovaj vodič. Prije objave
izmjena na udaljenom repozitoriju potrebno je dobiti radnu kopiju s tim
izmjenama. Ako je repozitorij već otvoren, preskočiti kloniranje.

```powershell
git clone "https://github.com/AjnurKusundzija/PRS-Compressed-Text-Indexing.git" "PRS indeks"
Set-Location -LiteralPath ".\PRS indeks"
```

Sve naredne komande pokreću se iz korijena projekta. Ako MSYS2 nije na
disku C, prilagoditi prvu putanju. Redoslijed PATH-a je važan kada postoji
više GCC instalacija.

```powershell
$ErrorActionPreference = 'Stop'
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
$env:OMP_NUM_THREADS = "6"
$env:OMP_DYNAMIC = "FALSE"
$env:VULKAN_SDK
Get-Command cmake,ninja,g++,glslc,vulkaninfo,node,git | Select-Object Name,Source
cmake --version
ninja --version
g++ --version
glslc --version
git --version
node --version
vulkaninfo --summary
Test-Path ".\GPU\src\v3.cpp"

foreach ($p in 'release','omp-release','vulkan-debug','vulkan-release') {
    cmake --preset $p
    if ($LASTEXITCODE) { throw "Configure $p" }
    cmake --build --preset $p -j 4
    if ($LASTEXITCODE) { throw "Build $p" }
    ctest --preset $p --output-on-failure
    if ($LASTEXITCODE) { throw "CTest $p" }
}
```

Samo Vulkan preseti uključuju FM_INDEX_VULKAN. Cilj gpu_shaders kompajlira
GLSL preko glslc za grupe od 128 i 256 niti. SPIR-V se učitava iz apsolutne
putanje u lokalnom direktoriju izgradnje. Nakon premještanja projekta
ponovo konfigurirati. Debug koristi Khronos validaciju kada je dostupna.

<a id="mjerenje"></a>
## 2. Pokretanje mjerenja

Za kratku provjeru konstrukcije i upita odabrati verziju na kraju
poziva gpu_benchmark ili na početku poziva gpu_profile. U prvom alatu
65536 je prag hibridnog izdvajanja za V1. Drugi alat je novi profiler
za Windows. Svaki proces završava nakon jednog ulaza.

```powershell
ctest --preset vulkan-release -R gpu_v3_tests --output-on-failure
$gpu = ".\build\vulkan-release\GPU\gpu_profile.exe"
foreach ($v in 'v1','v2','v3') {
    & $gpu $v --data random 1048576 eDevice 256 -1
}
& ".\build\vulkan-release\GPU\gpu_benchmark.exe" random 1048576 eDevice 256 -1 65536 v3
node GPU/benchmarks/v3.mjs smoke provjera
```

Broj -1 bira uređaj automatski uz prednost za Intel Iris Xe. U ispisu
`compute` pronaći broj uz stvarno ime uređaja i po potrebi zamijeniti -1
sa 0, 1 ili odgovarajućim rednim brojem. Kod skripte je taj broj opcionalni
treći argument nakon profila i naziva pokretanja. eHost koristi mapiranu
koherentnu memoriju za ulaz i izlaz. eDevice koristi staging i eksplicitne
kopije. Ne podrazumijeva se zero-copy. Širina 256 i eDevice koriste se u
primarnom poređenju, dok tuning ispituje i 128 i eHost.

### ZIP ulazi

Skripta koristi tačno ime člana u svakoj arhivi. U većoj arhivi preskače
kopiju manjeg ulaza. Radi binarno, uključujući CR/LF i NUL. Za raspakivanje
oba člana treba najmanje 1,5 GB slobodnog prostora pored builda. Izabrati
pojedinačne naredbe ili zajednički par. Za zasebnu sesiju prvo postaviti
PATH i OpenMP varijable kao gore.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File GPU/benchmarks/files.ps1 -Size 500MB
node GPU/benchmarks/v3.mjs 500MB kolega -1

powershell -NoProfile -ExecutionPolicy Bypass -File GPU/benchmarks/files.ps1 -Size 1GB
node GPU/benchmarks/v3.mjs 1GB kolega -1

powershell -NoProfile -ExecutionPolicy Bypass -File GPU/benchmarks/files.ps1 -Size both
node GPU/benchmarks/v3.mjs files kolega -1
```

Nakon izvršavanja profila files za sve verzije dostupni su i procesi
za direktni unos datoteke. Node kompajlira CPU profiler s UCRT64 opcijama
-O3 i -DNDEBUG i povezuje ga s odgovarajućim libfm_index.a. OpenMP
dodatno koristi -fopenmp. Ako su neophodni resursi nedostupni program
vraća kod 77 i ispisuje razlog.

```powershell
$f = ".\build\v3\files\test-500MB.txt"
& ".\build\v3\kolega\serial.exe" serial --file $f eDevice 256 -1
& ".\build\v3\kolega\omp.exe" omp --file $f eDevice 256 -1
& ".\build\vulkan-release\GPU\gpu_profile.exe" v3 --file $f eDevice 256 -1
```

### Profili, nastavak i izlazi

```powershell
node GPU/benchmarks/v3.mjs main kolega -1
node GPU/benchmarks/v3.mjs tuning kolega -1
$env:V3_TIMEOUT_SECONDS = '120'
node GPU/benchmarks/v3.mjs 100 kolega -1
node GPU/benchmarks/v3.mjs summary kolega
Import-Csv ".\build\v3\kolega\summary.csv" | Group-Object status
```

- `smoke` bira V3 i 1 MiB. `main` obuhvata pet ulaza, pet verzija i
  1 i 10 MiB. `100` bira osnovna tri ulaza od 100 MiB. `tuning` bira tri
  skupa od 1 MiB i četiri GPU konfiguracije za V3.
- Ime pokretanja, npr. kolega, određuje poddirektorij u build/v3.
  U njemu su sirovi redovi procesa, .log, statusi .json i summary.csv.
  Sirovi red je operacija, ponavljanje, wall ms, GPU ms, putanja i
  memorijska procjena u bajtovima. Svaka linija se odmah zapisuje.
- Podrazumijevani timeout je 300 sekundi po procesu. Nastavak istom
  naredbom preskače OK i SKIP, a ponavlja ERROR i TIMEOUT. Za nove ulaze,
  drugi računar ili novi kod koristiti novo ime ili postaviti
  `$env:V3_REPEAT='1'`. Za izbor backenda koristiti npr.
  `$env:V3_ONLY='v3'` ili `$env:V3_ONLY='serial,omp'`. Vratiti
  `$env:V3_REPEAT='0'` i `$env:V3_ONLY=''` za standardni nastavak.
  Profili V3 ne mijenjaju stare quick, full i V2 CSV-ove.

<a id="arhitektura"></a>
## 3. Komponente i tok podataka

Sve putanje u ovoj tabeli su relativne u odnosu na GPU/.

| Datoteka ili direktorij | Uloga |
|---|---|
| [CMakeLists.txt](CMakeLists.txt) | Zavisnosti, shaderi, biblioteka, CLI alati i CTest |
| [include/fm_index_gpu](include/fm_index_gpu) | GpuContext, Options, BufferPool i javni GpuFMIndex |
| [src/gpu_context.cpp](src/gpu_context.cpp) | Izbor uređaja, limiti, Vulkan barijere, timestampovi i sekvence |
| [src/buffer_pool.cpp](src/buffer_pool.cpp) | Ponovna upotreba tensora i uklanjanje slobodnih alokacija pod pritiskom |
| [src/suffix_array.cpp](src/suffix_array.cpp) | V1, zajednički stabilni radix i hijerarhijski scan |
| [src/v2.cpp](src/v2.cpp) | Pomjeranje, redukcija, izbor gustih i aktivnih klasa |
| [src/v3.cpp](src/v3.cpp) | Provjera cijelog ulaza, implicitna konstrukcija, isječci i izvoz |
| [src/fm_index.cpp](src/fm_index.cpp) | Upravljanje fazama izgradnje, C, checkpointi i dijagnostika |
| [src/bwt.cpp](src/bwt.cpp), [src/rle.cpp](src/rle.cpp) | Materijalizovani BWT, izdvajanje i čitanje nizova |
| [src/query.cpp](src/query.cpp), [src/v2_queries.cpp](src/v2_queries.cpp) | Pretraga, brojanje, izdvajanje i sortiranje |
| [shaders](shaders) | Vulkan compute jezgre i zajednički GLSL izrazi |
| [tests](tests) | Primitive i poređenja V1, V2 i V3 s CPU implementacijom |
| [benchmarks](benchmarks) | Izvorni benchmark, generatori, ZIP profil, profiler i pokretači |
| [results](results) | Sažeci izmjereni na lokalnom računaru |

CPU čita datoteku, pakuje bajtove, bira veličinu bafera, šalje naredbe i
preuzima rezultate. Kontrolne vrijednosti određuju sljedeće pokretanje
shadera. Testovi i zasebni CPU procesi mogu koristiti CPU referencu.
V2 i V3 na GPU-u obavljaju algoritamski dio konstrukcije, rank, pretragu,
brojanje, dohvat i sortiranje. CPU iz preuzetih dužina sastavlja izlazne
vektore. V1 ima dodatne poslove na hostu opisane u nastavku.

Kontekst čuva Kompute sekvencu, cache pipelineova i pool. Jedan kontekst
koristi se redom, a više živih indeksa ima odvojene izlazne bafere. Barijere
razdvajaju zavisne prolaze. Fence prethodi čitanju i ponovnoj upotrebi.
Veliki dispatch dijeli se po limitu grupa uz globalni pomak. Vremenske
oznake mjere uređaj do završetka poslanih komandi, uključujući barijere i
kopije. Čekanje cijelog uređaja nije potrebno nakon svakog prolaza.

```cpp
#include "fm_index_gpu/gpu_fm_index.hpp"
using namespace fm_index_gpu;
Options opt;
opt.version = Version::V3;
opt.width = 256;
opt.host = false;
GpuContext ctx(opt);
GpuFMIndex index("banana", 256, ctx);
auto n = index.count("ana");                  // 2
auto hits = index.locate("ana");              // 1, 3
auto batch = index.count_many({"ana", "x"});  // 2, 0
auto rows = index.export_rows(0, 7);
```

<a id="primjer"></a>
## 4. Princip rada i primjer

Neka je n broj bajtova i N = n + 1. Sentinel ima kod 0. Bajt b dobija
kod b + 1, pa su NUL i 0xFF dozvoljeni. SA sadrži početke sufiksa u
leksikografskom poretku. BWT za svaki red sadrži simbol ispred tog
sufiksa ili sentinel ako je pozicija 0.

Za tekst **banana** koristimo znak $ samo za prikaz sentinela.

| Red | SA | Sufiks | BWT |
|---:|---:|---|---|
| 0 | 6 | $ | a |
| 1 | 5 | a$ | n |
| 2 | 3 | ana$ | n |
| 3 | 1 | anana$ | b |
| 4 | 0 | banana$ | $ |
| 5 | 4 | na$ | a |
| 6 | 2 | nana$ | a |

RLE je (a,1), (n,2), (b,1), ($,1), (a,2). C broji strogo manje simbole,
pa je C[a] = 1, C[b] = 4 i C[n] = 5. Rank(s,t) broji pojave s u
poluotvorenom prefiksu [0,t). Obrada uzorka zdesna nalijevo mijenja
svaku granicu t u C[s] + rank(s,t). Za ana intervali idu od [0,7)
preko [1,4) i [5,7) do [2,4). SA redovi daju 3 i 1. Sortirane pozicije
su 1 i 3. Pojave se mogu preklapati. Prazna serija daje prazan rezultat,
prazan uzorak i razmak 0 izazivaju invalid_argument.

<a id="verzije"></a>
## 5. Tri GPU verzije

### V1

`init` kodira tekst, a prefix doubling za k = 1, 2, 4, ... stabilno
sortira parove rangova po drugoj pa prvoj komponenti. Svaka cifra od
osam bitova koristi histogram po grupi, ekskluzivni scan i scatter.
Bitne maske određuju lokalni poredak jednakih ključeva. `scan_block`,
`scan_offsets` i `add_offsets` rekurzivno skeniraju zbirove blokova.
`sa_mark_rank` označava promjene, a `sa_scatter_rank` zapisuje nove
rangove. Za fiksne 32-bitne ključeve rad je O(N log N), prostor O(N).

`bwt_gather` čita prethodne bajtove. `symbols`, scan i `checkpoints`
daju C i brojače prisutnih simbola. Za σ prisutnih simbola i razmak B
ima σ·(⌊N/B⌋+1) brojača. Kolone uključuju pomak C. Brojanje
u nepunom bloku košta O(B). Dodatni RLE koristi `rle_flags`, scan,
`rle_scatter` i `rle_lengths` uz O(N) rada. V1 na CPU-u mapira prisutne
simbole, izvršava pojedinačne upite i sortira pozicije. Batch intervali
nastaju na GPU-u. Dohvat za velike rezultate koristi `gather`.

### V2

Za male ulaze do 1024 bajta `v2_local` koristi bitoničko sortiranje i
scan unutar radne grupe. Za veće opšte ulaze redoslijed druge komponente
dobija se cikličnim pomjeranjem uređenih sufiksa za k. Jedinstveni
sentinel odlučuje poređenje prije nego što prelazak preko kraja može
promijeniti rezultat. `v2_classes` označava grupe. `v2_segment` lokalno
sortira male preostale klase. Oznake i rangovi ponovo se računaju globalno.

Za potvrđen period p V2 sortira samo posljednjih 2p−1 bajtova sa
sentinelom. `v2_weights` i `v2_expand` ipak fizički razvijaju svih N
pozicija, a zatim slijede puni BWT i checkpointi. Zbog toga V2 prije
odabira puta provjerava i prostor za punu konstrukciju. V2 zadržava indeks
na GPU-u. `v2_query` paralelno broji krajeve oba bloka, `v2_gather` sortira
lokalno po uzorku i poziciji, a `v2_merge` spaja blokove za cijelu seriju.

### V3 za potvrđen period

1. Za n ≥ 4096 i uključenu opciju detect_period jezgra `v2_period`
   predlaže najkraći period do 1024 iz prvih 2048 bajtova. Kandidat se
   ne dobija iz imena, veličine, sadržaja manifesta ili SHA-256.
2. `v3_verify` provjerava T[i] = T[i−p] za sve i od p do n−1.
   Segment ima p prethodnih bajtova iz originala. Time se pokrivaju svi
   prijelazi i zadnji nepotpuni period. Jedno odstupanje vodi na opšti
   GPU put. Segmenti nisu nezavisni indeksi.
3. Sortira se završetak dužine 2p−1 i sentinel. Svaki kraći sufiks je
   zasebna grupa. Dužine p do 2p−1 daju po jednu rotaciju najkraćeg
   perioda. Različite rotacije razlikuju se u prvih p bajtova. Unutar
   jedne rotacije kraći sufiks dolazi prvi. Predstavnik x zato opisuje
   pozicije x−j·p za j od 0 do ⌊x/p⌋. Scan težina daje početne redove.
   Binarna pretraga početaka i jedna aritmetička operacija zamjenjuju
   puni SA.
4. `v3_runs` na GPU-u prolazi kroz najviše 2048 predstavnika.
   Unutar grupe prethodni bajt je isti osim pozicije SA = 0, koja dobija
   sentinel. Susjedni jednaki nizovi se spajaju. Provjerava se zbir N.
   `v3_directory` za svaki simbol gradi direktorij s početkom, dužinom i
   brojem prethodnih pojava po nizu. Scan frekvencija daje svih 257
   vrijednosti C. Interni RLE je obavezan dio izgradnje.
5. `occ.glsl` binarnom pretragom direktorija pronalazi posljednji niz
   čiji je početak prije kraja prefiksa. Dodaje prethodne pojave i
   pokriveni dio niza. `v3_rank` i `v3_query` koriste tu vrijednost za
   rank_pair i pretragu. `v3_gather` izvodi SA poziciju iz grupe i dijeli
   globalno spajanje s V2. `v3_slice` za ograničeni isječak računa broj
   pozicija do probne granice preko presjeka aritmetičkih progresija s
   rezultatom pretrage. Binarna pretraga daje traženi redni broj pogotka
   u globalno rastućem poretku bez izdvajanja svih pogodaka.
6. `export_rows(start,count)` vraća SA i BWT samo traženih redova.
   `v3_export` pretražuje početke grupa i nizova pomoću globalnog reda.
   `v3_full` daje isti interfejs za puni indeks. Pozivi suffix_array()
   i bwt() traže cijele host vektore i mogu biti odbijeni zbog RAM-a.
   Za velike ulaze pozivati export_rows više puta. locate_slice je
   dostupan za implicitni SA uz važeći raspon pogodaka.

Provjera cijelog ulaza je O(n) za fiksni prag kandidata. Za R nizova i
P = 1024, dodatni rad je ograničen s O(P² + p log³ p + 257R) uz lokalno
bitoničko sortiranje. Stalna reprezentacija indeksa traži O(p + R + 257)
riječi, uz zasebne privremene bafere. Pristup SA je O(log p), rank je
O(log(R+1)), a brojanje za m bajtova O(m log(R+1)). Izvoz svih redova
traži O(N(log p + log(R+1))) rada i linearan izlazni promet. Za H pogodaka
GPU spajanje binarnom pretragom ima gornju granicu O(H log²(H+1)).
Isječak od q pogodaka košta O(q·p·log N). Koristi se za male isječke.

### V3 za opšti tekst

Početno profiliranje V2 na 1 MiB random izmjerilo je 24,50 ms za SA
od ukupno 26,93 ms. Zato su izmjene usmjerene na sortiranje. `v3_init`
provjerava da li se javlja kod 256 prije izostavljanja više cifre.
Velike klase koriste postojeći radix i scan. Pri najviše N/8 preostalih
veza između jednakih susjeda i klasama koje stanu u radnu grupu dostupan
je lokalni V2 put. U prvoj verziji V3 već je na N/8 korištena aktivna
lista. Na 1 MiB random taj pokušaj je trajao 27,73 ms prema 19,56 ms za
V2. Završni prag liste je zato konzervativniji, N/64. Prag je heuristika
i nije dokazan optimum za druge uređaje.

`v3_classes` u rijetkoj fazi koristi početak globalnog intervala klase
kao rang. `v3_active` sortira samo preostale grupe, izračunava nove
početke unutar starih granica i kompaktira novu listu. Stari rangovi
ostaju nepromijenjeni do barijere. Tek `v3_apply` zapisuje nove rangove
aktivnih pozicija. Razriješene klase više se ne moraju globalno skenirati.
Najgori slučaj zadržava pune prolaze i O(N) memoriju. Velike, skoro
periodične grupe mogu zahtijevati mnogo iteracija. Nije uveden DC3.

<a id="memorija"></a>
## 6. Memorija i veliki ulazi

Testirani uređaj je Radeon RX 570 Series, AMD drajver 26.5.2,
Vulkan driverVersion 8388887, compute porodica 0. Očitani su
maxStorageBufferRange = 4.294.967.295 B, maxMemoryAllocationSize =
2.147.483.648 B, 4096 alokacija i 32 KiB dijeljene memorije. Uređaj
podržava 64-bitne vremenske oznake. Raspoloživi lokalni heap na početku
jednog pokretanja bio je 7.519.752.704 B, uz budžet od 75% odnosno
5.639.814.528 B. Budžet zavisi od ostalih procesa.

| Veličina | test-500MB.txt | test-1GB.txt |
|---|---:|---:|
| Ulaz u bajtovima | 500.000.000 | 1.000.000.000 |
| MiB | 476,84 | 953,67 |
| GiB | 0,466 | 0,931 |
| Broj redova N | 500.000.001 | 1.000.000.001 |
| Jedan puni uint32 SA u B | 2.000.000.004 | 4.000.000.004 |
| Puni SA i uint32 BWT zajedno u B | 4.000.000.008 | 8.000.000.008 |
| Procjena CPU profilera za SA-IS u B | 11.000.000.000 | 22.000.000.000 |
| Potvrđeni period | 25 | 25 |
| Grupe SA / nizovi BWT | 50 / 19 | 50 / 19 |

Za 500 MB stane jedna SA alokacija, ali ne i puna konstrukcija. Pet
privremenih uint32 nizova već traži oko 10 GB. V1 i V2 uključuju još
histograme, SA, zapakovan ulaz, staging i pomoćne sume. Na 1 GB ni
jedna fizička SA alokacija ne stane. CPU procjena 22n je konzervativna
procjena radnih nizova SA-IS s rekurzijom, ulazom i širokim rezultatom.
Profiler odbija iznos preko 75% slobodnog fizičkog RAM-a prije čitanja.
Na lokalnoj mašini bilo je oko 8 GB slobodno. To je sigurnosna procjena,
a ne izmjereni vrh CPU memorije. V3 u memoriji i dalje ima izvorni tekst
na hostu. Provjera s periodom 25 koristi segmente od 16 MiB i prethodnih
25 bajtova. eDevice ima i staging. Izvoz koristi do 1.048.576 redova odjednom.

Podrazumijevani limit za locate je 67.108.864 ukupna pogotka. Obična
obrada dijeli batch na najviše 65.536 obrazaca i cilja do 16 MiB
zapakovanog ulaza po seriji. Pojedinačna serija mora stati u memoriju za
globalno sortiranje. Pri većem broju pogodaka koristiti count i isječke
implicitnog indeksa. V3 ograničava N na najviše 2.147.483.647 zbog
aritmetike u shaderima. Ograničenja deskriptora, alokacija i RAM-a
mogu biti stroža. Dosezanje limita ne aktivira CPU zamjenu.

**SHA-256 provjerenih binarnih članova**

- test-500MB.txt — `F0BA170D5D1FBA613DF7A6CFA77984CC401CD63B4918F83DEB9F126EAA0651D6`
- test-1GB.txt — `B6A1C299063ACE128B00FFB2FCEF28BF871CC4171551B5096A79C259C8F02C6D`

<a id="provjera"></a>
## 7. Provjera i metodologija

- CPU referenca na malim i srednjim ulazima provjerava svaki red SA,
  BWT i dekodiranog RLE-a, svih 257 članova C, odabrane simbole i
  granice za rank i rank_pair i sve varijante upita. Obuhvaćeni su
  prazni nizovi i obrasci, banana, preklapanja, NUL, 0xFF, svih 256
  bajtova, nepotpun kraj, periodi 1, 2, 12, 25, 221, 1024 i 1025,
  promjene na početku, u sredini i na kraju te isključena prečica.
  V3 test ograničava broj grupa na 13 i u jednoj konfiguraciji
  forsira segment od 1021 bajta. Isti kontekst drži i drugi živi indeks.
- Za svaki veliki fajl CPU izvan mjerenja sortira doslovne završne
  sufikse prema bajtovima teksta. Za dobijeni p proširuje grupu po
  grupu u hodu. Poredi svih N pozicija SA, svih N simbola BWT i
  svaki dekodirani RLE simbol. Posebno provjerava ukupan broj redova,
  jedinstven sentinel, frekvencije i cijelu C tabelu. Nema druge
  pune SA kopije u RAM-u. Referenca koristi period koji je GPU
  potvrdio i zasebno određuje redoslijed.
- Na svakom fajlu provjereno je 166 parova rank granica, uključujući
  početke i krajeve grupa, prvi i posljednji red i 64 deterministički
  odabrana reda sa sjemenom 23. Moguće su ponovljene granice.
  Direktna pretraga s preklapanjima određuje stvarne rezultate upita.
  Obrazac prvih 12 bajtova ima 20.000.000 odnosno 40.000.000 pogodaka.
  Provjerava se prvih i posljednjih 64 sortiranih pozicija. Nisu
  ispisani svi pogoci i nisu isprobani svi mogući obrasci niti sve
  kombinacije simbola i granica ranka.
- Prva provjera otkrila je grešku u izvozu pri kojoj se u binarnoj
  pretrazi čitao simbol umjesto početka niza. Nakon ispravke ponovljeni
  su oba velika mjerenja i pune provjere. Prvi pokušaji ostali su u
  build/v3/early-*. Pokušaji s greškom ne ulaze u medijane.
- Primarni profil koristi po jedan proces za svaku kombinaciju.
  Jedno zagrijavanje (red 0) prethodi trima novim konstrukcijama.
  Svaki prolaz kreće od istih bajtova u RAM-u. Novi indeks nastaje
  svaki put, dok se GPU kontekst, kapaciteti bafera i pipelineovi
  mogu ponovo koristiti. Mjerenje završava nakon sinhronizacije.
  Uključeni su pakovanje i nužni transferi. Setup uređaja i učitavanje
  ili generisanje su pojedinačna odvojena mjerenja. Dekompresija je
  zasebno zabilježena u [manifestu](results/files.csv).
- GPU vrijeme u CSV-u sabira Vulkan vremenske intervale, a wall vrijeme
  obuhvata i rad hosta. Procjena vrha poola obuhvata sve faze procesa
  sa stagingom, bez drajvera, poravnanja i host vektora. Nulta
  alokacija u toplom prolazu znači ponovnu upotrebu kapaciteta.
  Upload i download obuhvataju eksplicitne kopije unutar konstrukcije
  i mogu se preklapati s faznim mjerenjima. Period_ms uključuje
  cijelu implicitnu izgradnju kada je kandidat prihvaćen, odnosno
  samo provjeru kada se nastavlja puna konstrukcija. RLE za puni indeks
  mjeri se odvojeno do 10 MiB. Za implicitni indeks read_runs_ms mjeri
  samo preuzimanje već izgrađenog RLE-a. Export_ms mjeri uređivanje
  globalnih redova u pune segmente SA i BWT i njihov prenos u RAM
  bez upisa na disk. Provjera koristi još jedan izvoz izvan mjerenja.
- Random koristi osam slova i sjeme 0x9e3779b97f4a7c15 XOR broj bajtova.
  Natural je **isti pasus od 221 bajta ponovljen do željene veličine**.
  Repetitive ima osnovni period 12. Corpus je deterministički
  neperiodičan sintetički niz riječi iz rječnika od 16 riječi, generator
  MT19937 sa sjemenom 71. Almost mijenja jedan bajt u sredini repetitive.
  Natural nije dokaz ponašanja na slobodnom tekstu jer njegov broj
  različitih rotacija ostaje ograničen i pri rastu ulaza.
- B = 256. Count i locate koriste prvih 12 bajtova. Drugi obrazac je
  12 bajtova 0xFF. Count_many naizmjenično koristi ova dva obrasca
  512 puta ukupno, a locate_many koristi dva obrasca do 2.000.000
  pogodaka prvog uzorka kada drugi nema pogodaka. Veće rezultate na
  implicitnom putu provjerava slice. Stari V1/V2 profili imaju drugačije
  serije upita pa njihovi brojevi nisu preneseni u nove tabele.

<a id="rezultati"></a>
## 8. Rezultati i zaključak

AMD Ryzen 5 2600 sa šest OpenMP niti, Radeon RX 570 Series, eDevice,
256 niti po grupi i B = 256. Ovo su **medijani tri nove izgradnje
nakon zagrijavanja**, od bajtova u RAM-u do upotrebljivog indeksa.
Propusnost koristi veličinu teksta u MiB. Omjeri se računaju prije
zaokruživanja. Vrijednost ispod 1× znači da je V3 sporija. Za implicitni
indeks fizičku isporuku svih redova treba čitati u koloni izvoza.
U tabeli batch upita prvih pet brojčanih kolona označavaju count_many,
a posljednja locate_many za V3.

[Primarna mjerenja](results/primary.csv) · [Velike datoteke](results/large.csv) ·
[Konfiguracije V3](results/tuning.csv) · [100 MiB](results/100mib.csv) ·
[Manifest ulaza](results/files.csv)

CTest je prošao **82/82** bez padova ili preskakanja. Rezultati su
release 11/11, omp-release 41/41, vulkan-debug 15/15 i vulkan-release
15/15. Statusi SKIP i TIMEOUT u mjerenjima nisu CTest testovi.
Za nemjerene vrijednosti koristi se —. Zbog procjene RAM-a za oba ZIP
ulaza preskočeni su CPU backendi. V1 i V2 prelaze GPU budžet za 500 MB
i limit alokacije za 1 GB. Zato za ove datoteke nema omjera prema
drugim backendima. Prazno polje u CSV-u može označavati i neprimjenjivu
fazu, npr. odsustvo eksplicitnog izvoza na punom indeksu.

U završnom zbiru ima 84 različitih kombinacija. Status OK ima
73, SKIP 8, TIMEOUT 3 i ERROR 0. Tuning ponavlja
tri primarne kombinacije na 1 MiB. Za te kombinacije u oba izvještaja
koristi se posljednji kompletni pokušaj. Profil 100 MiB ograničen je
na 120 sekundi po procesu uključujući pripremu, zagrijavanje, mjerenja i provjeru.
Sljedeća tabela navodi koliko je izgradnji završilo poslije zagrijavanja
prije isteka vremena. Ti pokušaji nisu uključeni u medijane ni omjere.

| Ulaz 100 MiB | Verzija | Završene izgradnje od 3 |
|---|---|---:|
| natural | v1 | 1 |
| random | serial | 1 |
| repetitive | v1 | 2 |

Nazivi putanja u tabelama skraćuju oznake iz CSV-a. Broj p je potvrđeni
period u bajtovima. Provjera upita odnosi se na mjerene slučajeve,
uz dodatne testove komponenti u CTest-u.

### 1 MiB, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | 85,19 | 61,94 | 35,50 | 19,56 | 17,25 | 3,59× |
| Natural | 45,76 | 38,65 | 159,55 | 7,12 | 2,69 | 14,36× |
| Repetitive | 45,59 | 42,21 | 116,79 | 4,57 | 1,93 | 21,82× |

### 10 MiB, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | 2298,25 | 904,36 | 549,50 | 318,79 | 314,92 | 2,87× |
| Natural | 1213,63 | 559,20 | 3431,18 | 30,42 | 6,25 | 89,51× |
| Repetitive | 608,08 | 406,35 | 2403,91 | 23,65 | 5,46 | 74,49× |

### Datoteke, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| test-500MB.txt | — | — | — | — | 113,41 | — |
| test-1GB.txt | — | — | — | — | 215,97 | — |

### 100 MiB, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Random | — | 14825,76 | 5543,94 | 3113,34 | 3117,95 | 4,75× |
| Natural | 15289,03 | 6385,07 | — | 194,15 | 35,57 | 179,50× |
| Repetitive | 5998,64 | 4308,46 | — | 180,67 | 32,23 | 133,66× |

### Kontrolni skupovi, 1 MiB, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Corpus | 68,36 | 57,89 | 52,06 | 35,11 | 35,68 | 1,62× |
| Almost | 43,57 | 43,10 | 115,49 | 76,89 | 72,43 | 0,60× |

### Kontrolni skupovi, 10 MiB, ms

| Skup / datoteka | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | Ubrzanje V3 prema OpenMP |
|---|---:|---:|---:|---:|---:|---:|
| Corpus | 2657,40 | 963,88 | 1137,71 | 500,35 | 481,91 | 2,00× |
| Almost | 592,66 | 429,51 | 2446,12 | 1405,93 | 1394,30 | 0,31× |

### Ubrzanja prema V3

| Skup / datoteka | Veličina | V1/V3 | V2/V3 | OpenMP/V3 | Putanja V3 | Provjera |
|---|---:|---:|---:|---:|---:|---:|
| Random | 1 MiB | 2,06× | 1,13× | 3,59× | lokalne grupe | upiti |
| Natural | 1 MiB | 59,27× | 2,65× | 14,36× | implicitni SA, p = 221 | svi redovi i upiti |
| Repetitive | 1 MiB | 60,38× | 2,36× | 21,82× | implicitni SA, p = 12 | svi redovi i upiti |
| Random | 10 MiB | 1,74× | 1,01× | 2,87× | pomjeranje | upiti |
| Natural | 10 MiB | 549,23× | 4,87× | 89,51× | implicitni SA, p = 221 | svi redovi i upiti |
| Repetitive | 10 MiB | 440,64× | 4,33× | 74,49× | implicitni SA, p = 12 | svi redovi i upiti |
| test-500MB.txt | 500 MB | — | — | — | implicitni SA, p = 25 | svi redovi i uzorci |
| test-1GB.txt | 1 GB | — | — | — | implicitni SA, p = 25 | svi redovi i uzorci |
| Random | 100 MiB | 1,78× | 1,00× | 4,75× | pomjeranje | upiti |
| Natural | 100 MiB | — | 5,46× | 179,50× | implicitni SA, p = 221 | svi redovi i upiti |
| Repetitive | 100 MiB | — | 5,61× | 133,66× | implicitni SA, p = 12 | svi redovi i upiti |
| Corpus | 1 MiB | 1,46× | 0,98× | 1,62× | lokalne grupe | upiti |
| Almost | 1 MiB | 1,59× | 1,06× | 0,60× | pomjeranje | upiti |
| Corpus | 10 MiB | 2,36× | 1,04× | 2,00× | aktivne grupe | upiti |
| Almost | 10 MiB | 1,75× | 1,01× | 0,31× | pomjeranje | upiti |

### Izgradnja i potpuni izvoz V3

| Skup | Veličina | Build ms | GPU ms | Izvoz ms | Build MiB/s | Pool MiB |
|---|---:|---:|---:|---:|---:|---:|
| Random | 1 MiB | 17,25 | 13,94 | — | 57,98 | 49,19 |
| Natural | 1 MiB | 2,69 | 1,39 | 5,16 | 371,51 | 18,17 |
| Repetitive | 1 MiB | 1,93 | 0,55 | 5,41 | 517,01 | 20,04 |
| Random | 10 MiB | 314,92 | 294,93 | — | 31,75 | 491,63 |
| Natural | 10 MiB | 6,25 | 3,97 | 52,52 | 1600,69 | 37,14 |
| Repetitive | 10 MiB | 5,46 | 2,72 | 54,76 | 1833,01 | 56,04 |
| test-500MB.txt | 500 MB | 113,41 | 59,05 | 2630,07 | 4204,45 | 48,04 |
| test-1GB.txt | 1 GB | 215,97 | 110,40 | 4899,82 | 4415,87 | 48,04 |

### V3 na 1 MiB, izbor konfiguracije u ms

| Skup | eHost 128 | eHost 256 | eDevice 128 | eDevice 256 |
|---|---:|---:|---:|---:|
| Random | 22,10 | 16,16 | 25,83 | 17,25 |
| Natural | 2,52 | 2,05 | 3,47 | 2,69 |
| Repetitive | 1,17 | 1,26 | 1,96 | 1,93 |

### Count_many za 512 obrazaca i locate_many za dva obrasca na 10 MiB, ms

| Skup | Serial | OpenMP | GPU V1 | GPU V2 | GPU V3 | V3 locate_many |
|---|---:|---:|---:|---:|---:|---:|
| Random | 0,069 | 0,097 | 0,870 | 0,544 | 0,549 | 0,702 |
| Natural | 0,088 | 0,095 | 1,076 | 0,763 | 0,487 | 1,054 |
| Repetitive | 0,074 | 0,093 | 0,800 | 0,635 | 0,466 | 4,918 |

### Šta pokazuju mjerenja

- Najveće uštede su na potpuno periodičnim ulazima. GPU provjerava
  svaki bajt, ali za potvrđeni period zadržava samo predstavnike i
  direktorij nizova. Na oba ZIP ulaza vrh poola s izvozom bio je
  50.371.588 B, približno 48,04 MiB, povrh ulaznog teksta na hostu.
- Na random od 10 MiB izmjerena razlika V2 i V3 je mala. Iz tri
  ponavljanja ne može se zaključiti da će se takav poredak uvijek
  ponoviti. Na Corpus od 1 MiB V3 je malo sporija od V2.
- Jedna promjena u Almost uklanja mogućnost implicitnog SA. Na
  10 MiB OpenMP je završio za 429,51 ms, a V3 za 1.394,30 ms.
  Takav ulaz ima duge zajedničke prefikse i mnogo punih prolaza.
- Brža izgradnja ne garantuje brže upite. Serijska verzija je na
  sva tri osnovna ulaza od 10 MiB brže obradila count_many.
  Za male serije često dominiraju transferi i sinhronizacije.
- eHost je u lokalnom poređenju na 1 MiB imao najniži medijan za
  svaku od tri vrste teksta u barem jednoj konfiguraciji. Primarne
  tabele zadržavaju eDevice 256 za sve verzije. Intel Iris Xe UMA
  nije testiran. Širinu, režim i pragove treba ponovo izmjeriti na
  ciljnom uređaju.

<a id="problemi"></a>
## 9. Rješavanje problema

| Pojava | Postupak |
|---|---|
| CMake pronalazi drugi GCC | Provjeriti `(Get-Command g++).Source`, postaviti UCRT64 na početak PATH-a i ponovo konfigurirati odgovarajući preset s `cmake --fresh --preset vulkan-release` na CMake 3.24 ili novijem |
| Nedostaje glslc ili Vulkan loader | Provjeriti VULKAN_SDK, Bin na PATH-u, instalaciju SDK-a i proizvođački drajver. Pokrenuti vulkaninfo prije CTest-a |
| FetchContent ne može preuzeti izvor | Provjeriti Git, pristup GitHubu i proxy. CPU preseti rade nezavisno od Vulkana |
| CTest ne pronalazi SPIR-V | Ponovo izgraditi lokalni Vulkan preset. Ne kopirati samo exe na drugu lokaciju |
| Nedostaje ZIP član ili hash odstupa | Provjeriti tačno ime člana i ponoviti raspakivanje neizmijenjene arhive. Porediti manifest prije poređenja vremena |
| SKIP zbog memorije | Pogledati razlog i limit u .log. Zatvoriti druge potrošače ili koristiti manji ulaz. Veliki neperiodični ulazi i dalje zahtijevaju puni GPU indeks |
| TIMEOUT | Povećati V3_TIMEOUT_SECONDS i ponoviti isti profil. CSV ne daje vrijeme za nedovršene kombinacije |
| ERROR ili greška validacije | Pregledati log procesa i `build/vulkan-debug/Testing/Temporary/LastTest.log`, ponoviti ciljani CTest. Nepodudaranje nije valjan rezultat |
| Razmak u putanji | Koristiti `Set-Location -LiteralPath`, navodnike i PowerShell operator `&` pri pozivu izvršne datoteke |

Za raniji način mjerenja ostaju dostupni [prvobitni README](README.md)
i [historijski izvještaj V2](V2.md). Za aktuelne rezultate koristiti
ovaj dokument i pripadajuće CSV datoteke.

