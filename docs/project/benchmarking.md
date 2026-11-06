# Mjerenje FM-indexa

Koristite Release build. Vrijeme i heap memorija mjere se u odvojenim
programima da praćenje alokacija ne utiče na vremenske rezultate.

## Jedna komanda i objedinjeni izvještaj

Pokrenite `./benchmark.ps1` iz PowerShella. Skripta priprema Release build,
izvršava oba detaljna mjerenja sekvencijalno i povezuje rezultate prema vrsti
teksta, veličini, operaciji, dužini obrasca i klasi pogodaka.

Redoslijed prikaza je:

1. FM-index: ukupna izgradnja, pa javne operacije `count()` i `locate()`.
2. Suffix array.
3. BWT.
4. C tabela.
5. Checkpoint rank izgradnja i `rank()` upiti.
6. Backward search.
7. Izdvajanje i sortiranje pozicija.

Svaka tabela sadrži vrijeme i heap memoriju; redovi prikazuju različite ulaze.
Ukupna izgradnja sadrži i odnos B/B. Komponente su već uključene u ukupna
mjerenja, pa ih ne treba ponovo sabirati. Za male ulaze vrijednosti u MiB
mogu se zaokružiti na 0.000; tačni bajtovi ostaju u TSV datotekama.

Za brzu provjeru: `./benchmark.ps1 --min 1024 --max 4096 --pattern 4`.
Opcije kao `--text-file`, `--data`, `--warmups` i `--repeats` prosljeđuju se
programima. Ne treba dodavati `--detailed`: skripta automatski traži sve
komponente. Prikaz nastaje nakon oba mjerenja. Izvorni TSV rezultati i logovi
s konfiguracijom ostaju u jedinstvenom direktoriju `build/benchmark-results/`.

Sljedeće sekcije opisuju odvojeno pokretanje pojedinačnih `.exe` programa.

## Osnovni prikaz

`fm_index_benchmark` za svaku veličinu i vrstu teksta jednom prikazuje:

- Ukupnu izgradnju FM-indexa: medijan, minimum i maksimum u ms.
- `count()` i `locate()` jedan uz drugi: medijan, minimum i maksimum u µs/upit.
- Dužinu obrasca, klasu pogodaka, broj pogodaka po obrascu, broj različitih
  obrazaca i veličine mjerenih serija za count/locate.

Ne grade se zasebni indeksi za mjerenje pojedinačnih komponenti u osnovnom
režimu. Za provjeru upita pripremi se javni indeks izvan mjerenja upita.

`fm_index_memory_benchmark` prikazuje jednu tabelu ukupne izgradnje indeksa:

| Kolona | Značenje |
|---|---|
| Text B | Broj bajtova ulaznog teksta |
| Retained MiB | Dodatni heap koji indeks zadržava nakon izgradnje |
| B/B | Zadržani heap podijeljen brojem bajtova teksta |
| Peak MiB | Najveći dodatni heap tokom izgradnje |
| Temporary MiB | Vršni dodatni heap minus zadržani heap |

MiB je 1.048.576 bajtova. B/B nije odnos kompresije datoteke: opisuje heap
reprezentaciju indeksa, koji trenutno zadržava puni suffix array.

## Detaljna analiza

`--detailed` dodatno mjeri SA, BWT, C tabelu i checkpoint rank, kao i dijelove
pretrage. Tada se prikazuju dijagnostičke tabele i završni pregled po vrsti
teksta. Ukupno vrijeme FM-indexa mjeri se direktno; ne dobija se sabiranjem
ostalih redova. Red `locate()` već uključuje backward search i izdvajanje/sortiranje.

## Postupak mjerenja

Vremenska mjerenja koriste `std::chrono::steady_clock`, dva nemjerena
zagrijavanja i deset mjerenih ponavljanja. Brojevi su podesivi opcijama
`--warmups` i `--repeats`; nisu svojstvo algoritma. Medijan deset rezultata
je prosjek dva srednja rezultata u sortiranom nizu.

Kratki upiti mjere se u serijama. Kalibracija povećava broj poziva ciljajući
najmanje 10 ms po seriji, uz najviše osam koraka i automatski limit od deset
miliona poziva. `--queries` zadaje donju granicu serije. Vrijeme serije dijeli
se brojem poziva; uključuje petlju, izbor obrasca i uništavanje rezultata
`locate()`. Medijan/minimum/maksimum su statistike prosječnog vremena po
upitu kroz serije, a ne raspodjela latencija pojedinačnih obrazaca.

Generisanje/učitavanje teksta, priprema i provjera obrazaca, ispis i uništavanje
rezultata izgradnje nisu u mjerenju izgradnje. Mjeri se proteklo vrijeme,
na koje može uticati drugi rad na računaru.

Memorijski program prati C++ `new`/`delete`, oduzima početnu zauzetost i prati
vrh tokom operacije. Ne mjeri ukupan RAM procesa, stack, statičku memoriju ni
troškove alokatora. Zagrijavanja i ponavljanja vremena ne primjenjuju se na
memorijski protokol. Detaljni memorijski upiti prikazuju maksimum po grupi.

## Ulazi i ponovljivost

Podrazumijevane veličine su 1, 2, 4, 8 i 16 MiB. `--min` i `--max` su bajtovi;
između njih veličina se udvostručava, uz završnu tačku `--max`.
Za brzo isprobavanje koristite `--min 1024 --max 4096 --pattern 4`.

Generisani skupovi su deterministički: `random`, `natural` i `repetitive`.
`natural` je ponovljeni kratki odlomak i ne predstavlja stvarni korpus.
`--text-file PATH` umjesto svih generisanih skupova koristi tačne prefikse
datoteke, uključujući nove redove i binarne bajtove. Datoteka se ne normalizuje
i ne ponavlja; prije mjerenja provjerava se da ima najmanje `--max` bajtova.
Naziv datoteke i konfiguracija ispisuju se uz rezultate.

Obrasci se biraju deterministički iz teksta. Pokušava se dodati do dva
nepostojeća obrasca iz stvarne abecede mijenjanjem prvog bajta postojećeg
podniza, čime se zadržava postojeći sufiks za backward search. Dodaje se i
slučaj ranog odbacivanja ako postoji bajt kojeg nema u tekstu. Svaki dodani
nepostojeći obrazac prethodno se provjeri. Neki tekstovi/dužine ne omogućavaju
takve nepostojeće obrasce; program ih tada ne izmišlja. Obje vrste neuspješnih
upita pripadaju grupi 0 pogodaka. Obrasci duži od teksta se preskaču.

Za poređenje verzija sačuvajte isti korpus, komandu, rezultat, commit, podatke
o procesoru/RAM-u i kompajleru. Koristite iste dužine obrazaca, checkpoint
razmak i grupe pogodaka. Ubrzanje računajte kao vrijeme serijske verzije
podijeljeno vremenom paralelne verzije za istu operaciju i isti ulaz.
