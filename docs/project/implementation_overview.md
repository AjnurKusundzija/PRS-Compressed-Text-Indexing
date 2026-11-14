# Šta je implementirano i šta još optimizovati

Implementiran je vlastiti sekvencijalni FM-index u C++17. Indeks se gradi jednom
za tekst, a zatim podržava više obrazaca, broj pojavljivanja i sortirane početne
pozicije, uključujući preklapanja. Klasa `FMIndex` povezuje komponente; konzola
je odvojena od algoritama. Trenutno nema paralelizacije, PDF učitavanja ni GUI-ja.

## Već implementirano i optimizovano

| Dio | Šta imamo sada i šta time izbjegavamo |
|---|---|
| Suffix Array | Od početka koristimo **prefix doubling s rangovima i stabilnim counting sortom**, O(n log n) vremena i O(n) radne memorije. Ne kopiramo sve sufikse niti ih stalno poredimo znak po znak. U odnosu na doubling s `std::sort` nad parovima, izbjegavamo O(n log² n) vremensku granicu. |
| BWT | Gradimo ga jednim prolazom kroz SA, uzimanjem prethodnog simbola. Ne pravimo i ne sortiramo matricu svih rotacija. |
| C tabela | Frekvencije i prefiksni zbir računamo u fiksnom nizu od 257 brojača, bez dodatnog sortiranja. |
| Occ/rank | Čuvamo kontrolne brojače na svakih 256 BWT simbola, uz podesiv razmak. Upit skenira najviše 255 simbola, umjesto cijelog prefiksa. Brojače čuvamo samo za prisutne simbole, umjesto svih 257 na svakoj tački. |
| Backward search | Obrazac obrađujemo zdesna nalijevo pomoću C i rank, bez ponovne pretrage izvornog teksta. Broj dobijamo iz veličine pronađenog SA intervala. |
| Locate | Iz pronađenog intervala čitamo puni SA i sortiramo samo rezultat. Prostor za rezultate rezervišemo unaprijed. |
| Memorija i lokalnost | Koristimo kontinualne vektore/nizove, ponovo upotrebljavamo SA radne bafere i ravno čuvamo checkpoint podatke. Velike ulaze posuđujemo referencom ili `string_view`-om, a BWT bafer premještamo u rank bez kopiranja. |
| Ponovna upotreba | Jedan objekat posjeduje indeks za sve upite. Izvorni tekst se ne zadržava. Konzola poziva locate jednom i broj čita iz veličine rezultata. |

Dakle, polazna implementacija već sadrži navedene optimizacije.
Jednostavno direktno sortiranje sufiksa postoji u testovima kao referenca,
a ne kao algoritam konstrukcije indeksa. Nismo mjerili ubrzanje prema naivnoj
verziji; navedene složenosti i izbjegnuti troškovi nisu benchmark rezultati.

## Trenutni kompromisi

Zadržavamo **puni SA** i checkpoint brojače, pa ovo još nije potpuno
kompresovana reprezentacija. SA koristi `size_t` (8 bajtova po poziciji na našem
64-bitnom sistemu). BWT koristi dva bajta po simbolu radi podrške za svih 256
bajtova i poseban završni simbol. Sam BWT preuređuje podatke, ne kompresuje ih.

Veći razmak kontrolnih tačaka štedi memoriju uz više skeniranja po rank upitu;
manji radi obrnuto. Razmak 256 je početni izbor, ne dokazani optimum.
Indirektni pristupi rangovima i tekstu i dalje mogu imati slabiju lokalnost.
Locate za k pogodaka dodatno sortira pozicije za O(k log k).

Tekst pretražujemo tačno po bajtovima, uz razlikovanje velikih slova. UTF-8
pozicije nisu indeksi vidljivih znakova; normalizacija nije implementirana.
Ispravnost provjeravamo poznatim primjerima, iscrpnim i nasumičnim ulazima,
binarnim podacima i CLI testovima u Debug i Release buildu.

## Prijedlozi za nastavak

1. **Mjerenja koristiti kao baseline:** `fm_index_benchmark` u Release buildu
   odvaja konstrukciju, `count` i `locate` od ispisa. Zasebni program
   `fm_index_memory_benchmark` prati heap memoriju.
   Sljedeće je pokretanje nad stvarnim korpusima i čuvanje rezultata prije svake
   optimizacije.
2. **Uporediti razmake kontrolnih tačaka**, npr. 64, 128, 256 i 512, da se izabere
   odnos memorije i brzine prema stvarnim podacima.
3. **Spojiti dva rank upita** kada su granice pretrage u istom bloku, da se dio
   BWT-a ne skenira dvaput. Dijeljenje histograma pri gradnji C i rank također
   može ukloniti jedan prolaz kroz BWT.
4. **Smanjiti memoriju:** razmotriti 32-bitne indekse samo za ulaze koji sigurno
   stanu u njihov raspon, te bajtni BWT s odvojenom pozicijom završnog simbola.
5. **Uzorkovati SA** i rekonstruisati ostale pozicije LF koracima. To smanjuje
   SA memoriju uz dodatni rad tokom locate operacije.
6. Ako mjerenja opravdaju složenost, razmotriti **wavelet matrix/bitni rank** ili
   napredniju sekvencijalnu SA konstrukciju poput SA-IS. Svaku promjenu provjeriti
   prema postojećim referentnim testovima i izmjeriti prije prihvatanja.
