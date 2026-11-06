# Od kloniranja do pokrenute aplikacije

Uputstvo je za Windows, MSYS2 UCRT64 i PowerShell. Možete pokretati aplikaciju
iz VS Code-a dugmetom ili direktno komandama; oba načina koriste isti CMake
projekat. Zajedničke postavke pretpostavljaju MSYS2 u `C:\msys64`.

## 1. Instalirajte potrebne alate

Instalirajte [Git](https://git-scm.com/downloads/win) i
[MSYS2](https://www.msys2.org/). Za rad iz editora instalirajte i
[Visual Studio Code](https://code.visualstudio.com/).

Otvorite **MSYS2 UCRT64** terminal, pratite upute instalera za ažuriranje,
pa u tom terminalu izvršite:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-gdb
```

Time dobijate GCC (`g++`) za C++17, CMake (potreban je >= 3.20), Ninja za
build i GDB za postojeću VS Code launch konfiguraciju. CTest dolazi uz CMake.
MSYS2 terminal možete zatvoriti nakon instalacije; naredni koraci su u PowerShellu.

## 2. Klonirajte repozitorij

Otvorite PowerShell u direktoriju gdje želite projekat, pa izvršite:

```powershell
git clone https://github.com/AjnurKusundzija/PRS-Compressed-Text-Indexing.git
cd PRS-Compressed-Text-Indexing
```

Obično kloniranje preuzima podrazumijevanu granu repozitorija (`main`). U njoj
nakon mergea trebaju biti i izvorni kod i `.vscode` postavke. `build/` ne dolazi
iz Gita: svaki računar ga pravi lokalno. Sve naredbe ispod polaze iz ovog
direktorija, u kojem su `CMakeLists.txt` i `CMakePresets.json`.

## 3. Izaberite način pokretanja

### A. Dugmetom u VS Code-u

1. U VS Code-u izaberite **File > Open Folder** i otvorite cijeli
   `PRS-Compressed-Text-Indexing` direktorij.
2. U **Extensions** instalirajte Microsoft ekstenzije **C/C++**
   (`ms-vscode.cpptools`) i **CMake Tools** (`ms-vscode.cmake-tools`).
   Projekat ih već navodi kao preporučene. Ako su instalirane, nastavite dalje.
3. Ako MSYS2 nije u `C:\msys64`, u `.vscode/tasks.json`, `.vscode/launch.json`
   i `.vscode/settings.json` prilagodite putanje tako da pokazuju na vaš
   `ucrt64/bin` direktorij. Pri standardnoj instalaciji ništa ne mijenjate.
4. Ako CMake Tools pita za configure preset, izaberite **debug / Sequential Debug**.
5. Otvorite `app/main.cpp`. Kliknite Run/Debug dugme gore desno. Ako se pojavi
   izbor konfiguracije, izaberite **PRS: FM-index (Debug)**.
6. Ako želite obično pokretanje, u meniju uz dugme izaberite **Run C/C++ File**.
   **Debug C/C++ File** pokreće isti program uz debugger, za breakpointe i
   praćenje varijabli. Oba načina koriste odabranu projektnu konfiguraciju.
7. Kada se pojavi panel **Terminal** s upitom `Tekst:`, unesite tekst. Nakon
   izgradnje indeksa unosite obrasce na upit `Obrazac:`.

Za povezivanje nije potrebno ručno dodavati `.cpp` datoteke ili include putanje:
`.vscode/tasks.json` prije pokretanja izvršava CMake configure i build,
`.vscode/launch.json` bira nastali `build/debug/fm_index_cli.exe`, a
`.vscode/settings.json` bira UCRT64 alate i povezuje IntelliSense s CMake-om.
Zato su te datoteke dio repozitorija. Ekstenzije same ne instaliraju kompajler.

**Ne birajte `g++.exe build and debug active file`.** To pokušava izgraditi
samo otvoreni `main.cpp`, bez ostatka projekta, i može prijaviti nedostajući
header ili implementacije funkcija.

Prečice, uz odabranu konfiguraciju **PRS: FM-index (Debug)**:

| Prečica | Radnja |
|---|---|
| Ctrl+F5 | Pokretanje bez debuggera |
| F5 | Pokretanje s debuggerom |
| Ctrl+Shift+B | Samo CMake Debug build |
| Shift+F5 | Zaustavljanje debug sesije |

Prvi klik sam konfiguriše i kompajlira projekat. Nije potrebno prethodno
praviti `build/` direktorij ili izvršavati naredbe iz opcije B.
Ako unos ne radi, provjerite da pišete u **Terminal**, a ne u **Debug Console**.

### B. Komandama u PowerShellu

Iz korijena kloniranog repozitorija izvršite naredbe redom:

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
cmake --preset debug
cmake --build --preset debug
.\build\debug\fm_index_cli.exe
```

Prva naredba postavlja putanju do alata i runtime DLL biblioteka za tu sesiju.
Druga priprema build, treća kompajlira i povezuje biblioteku i aplikaciju, a
četvrta pokreće konzolu. Ako neka naredba prijavi grešku, riješite je prije
prelaska na narednu. U novoj PowerShell sesiji ponovite PATH naredbu.

Za provjeru alata možete izvršiti:

```powershell
Get-Command g++, cmake, ninja, gdb | Select-Object Name, Source
```

Putanje trebaju pokazivati na vašu UCRT64 instalaciju. Ako pokazuju na drugu
GCC instalaciju, provjerite PATH i ponovo konfigurišite build odgovarajućim alatima.

## 4. Unesite tekst i pretražujte

Prvo unesite jedan red teksta, npr. `BANANA`, pa Enter. Zatim unesite `ANA`
i Enter. Aplikacija treba ispisati dva pojavljivanja i pozicije `[1, 3]`.
Za isti tekst možete unijeti još obrazaca bez ponovne izgradnje indeksa.
Za drugi tekst ponovo pokrenite aplikaciju.

Prazan obrazac (samo Enter) dobija poruku i omogućava novi unos; jedan razmak
je validan obrazac. Prazan tekst je dozvoljen. Velika i mala slova razlikuju se.
Na Windowsu se ulaz završava pomoću **Ctrl+Z pa Enter** na početku novog reda.
Riječ `exit` nije naredba za izlaz, nego običan obrazac.

Za direktan UTF-8 unos naših slova terminal treba koristiti UTF-8 kodnu
stranicu (`chcp 65001` prije pokretanja). Kod pipelinea kodiranje zavisi i od
PowerShell postavki. Tekst i obrasci moraju koristiti isto kodiranje. Rezultati
su **bajtne pozicije**, pa nisu nužno indeksi vidljivih slova.

## 5. Šta su Debug i Release i kada nastaju?

To su dvije varijante kompajliranja **istog izvornog koda**:

| Varijanta | Namjena | Šta koristi naš GCC build |
|---|---|---|
| Debug | Razvoj, breakpointi, praćenje toka i varijabli | `-g`, informacije za debugger |
| Release | Mjerenje performansi i optimizovano izvršavanje | `-O3 -DNDEBUG`, optimizacije kompajlera |

Nije obavezno izgraditi obje da biste koristili aplikaciju. Zadržavamo ih jer
nam Debug pomaže pri razvoju, a Release će služiti za realna mjerenja brzine.
Pokretanje **bez debuggera** i dalje može koristiti **Debug build** — Ctrl+F5
ne pretvara automatski program u Release.

Definicije `debug` i `release` dolaze s repozitorijem u `CMakePresets.json` i
CMake Tools ih može ponuditi u svom izboru. Generisane datoteke ne kloniraju se:

- Pokretanje našim VS Code dugmetom pravi samo `build/debug/` i Debug program.
- `cmake --preset debug` pravi Debug build konfiguraciju; tek build naredba
  pravi izvršni program.
- `build/release/` i Release program nastaju kada posebno pokrenete:

```powershell
cmake --preset release
cmake --build --preset release
.\build\release\fm_index_cli.exe
```

Ove naredbe pretpostavljaju da je UCRT64 PATH već postavljen kao u opciji B.
Debug i Release mogu postojati istovremeno u odvojenim direktorijima.

## 6. Pokrenite automatizovane provjere

Nakon odgovarajućeg builda, iz korijena projekta:

```powershell
ctest --preset debug
```

Ako ste izgradili i Release, provjerite ga s `ctest --preset release`.
Testovi provjeravaju komponente, javni `FMIndex` i stvarni konzolni program.
Provjere ostaju aktivne i u Release varijanti.

Za mjerenje performansi koristite Release izvršni program:

```powershell
.\build\release\fm_index_benchmark.exe
.\build\release\fm_index_memory_benchmark.exe
```

Prvi program mjeri isključivo vrijeme sa standardnim alokatorom, a drugi
isključivo C++ heap memoriju s uključenim praćenjem alokacija. Pokrenite bilo
koji od njih s `--help` za opcije veličine i vrste ulaza, dužine obrazaca,
broja upita, zagrijavanja i ponavljanja. Benchmarki su zasebni od interaktivnog
`fm_index_cli.exe`, pa mjerenje ne mijenja njegov način rada.

## Šta ide u Git?

Izvorni kod, testovi, dokumentacija, `CMakeLists.txt`, `CMakePresets.json` i
zajedničke `.vscode` postavke dijele se kroz Git. `build/`, drugi generisani
build direktoriji, kompajlirani artefakti i lokalni `CMakeUserPresets.json`
ignorišu se. Kolegama ne trebaju vaše lokalne `.exe` ili CMake cache datoteke.
Postojeće pravilo za lokalni `AGENTS.md` ostavljeno je nepromijenjeno; on nije
potreban za kompajliranje ili pokretanje programa.

Zvanična dokumentacija: [MSYS2 priprema](https://www.msys2.org/),
[GCC u VS Code-u](https://code.visualstudio.com/docs/cpp/config-mingw),
[CMake preseti](https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html).

## Osnovni i detaljni benchmark

Za objedinjeni izvještaj koristite `.\benchmark.ps1`. Ta jedna komanda
priprema Release build i prvo prikazuje ukupna mjerenja FM-indexa, a zatim
svaku komponentu s vremenom i memorijom. Brza proba:
`.\benchmark.ps1 --min 1024 --max 4096 --pattern 4`.

Osnovni ispis fokusiran je na cijeli FM-index. Za komponente dodajte `--detailed`.
Podrazumijevani vremenski prolaz koristi 1-16 MiB, 2 zagrijavanja i 10 mjerenja;
za brzu provjeru dodajte `--min 1024 --max 4096 --pattern 4`.
Stvarni korpus se zadaje opcijom `--text-file "C:\podaci\korpus.txt"`.
Pogledajte [metodologiju i znacenje kolona](benchmarking.md).
