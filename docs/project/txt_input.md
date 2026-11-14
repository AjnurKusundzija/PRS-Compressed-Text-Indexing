# Ucitavanje UTF-8 TXT dokumenta

Iz korijena projekta, uz C++ alate na PATH-u:

```powershell
cmake --preset debug
cmake --build --preset debug
.\build\debug\fm_index_cli.exe --file "examples\primjer.txt"
```

Unesite `ANA`: rezultat je `[1, 3, 7]`. Dokument se cita u cijelosti, ukljucujuci
sve redove; sljedeci unos u terminalu je obrazac, a ne novi pocetni tekst.
Za izlaz u Windows konzoli: Ctrl+Z pa Enter.

Bez argumenata ostaje rucni unos jednog reda teksta. `--help` prikazuje opcije.
Putanju s razmacima stavite u navodnike. Relativne putanje polaze od trenutnog
radnog direktorija terminala.

Podrzani su UTF-8 fajlovi s nastavcima `.txt`, `.fa`, `.fasta` i `.fna`,
bez obzira na velika i mala slova. FASTA se cita kao tekst, ukljucujuci zaglavlja.
Nema zadanog limita od 16 MiB. Za datoteke od vise GB koristite 64-bitni build
i dovoljno RAM-a za cijeli tekst. Konstrukcija indeksa koristi dodatnu memoriju.
U VS Code-u koristite Save with Encoding > UTF-8 ako dokument
ima drugo kodiranje.

Pocetni UTF-8 BOM se uklanja; CRLF i CR postaju LF. Razmaci i velika/mala slova
ostaju znacajni. Pozicije su nulti **bajtni** pomaci u tako pripremljenom tekstu,
ne indeksi vidljivih slova ili originalnih bajtova prije obrade. Nema Unicode
normalizacije ili spajanja rijeci preko novih redova. Prazan TXT je dozvoljen.

Windows konzola u file modu prelazi na UTF-8 radi unosa obrazaca. Kod
preusmjerenog ulaza ili PowerShell pipelinea pozivalac treba obezbijediti UTF-8.
Word i PDF podrska dolaze zasebno; trenutni ucitavac odbija druge formate.

`document_input` biblioteka priprema string za `FMIndex`; algoritmi i benchmark
ostaju nezavisni od ucitavanja dokumenta. Testovi se pokrecu sa:

```powershell
ctest --preset debug
```

`document_input` provjerava citanje, UTF-8, nove redove, granice i FMIndex
rezultate. `document_cli` provjerava stvarnu konzolu, Unicode putanju, vise
redova, prazan fajl i greske. Postojeci `cli` provjerava rucni unos.
