## Novità v3.5.12

### Più veloce davvero (misure oneste, niente "100x")

Dal log reale su Windows: avvio caldo con finestra visibile in **152 ms**, paint chrome **~11 ms**, primo paint overlay **78,6 ms**. Profilando codice e log, i colli veri erano:

- **Repaint chrome intera a ogni tick di animazione** (60 fps) anche aprendo solo il menu o passando il mouse: ora la chrome si ridipinge solo se si muove lei (schede, spinner/barra caricamento, pop stella/Shields); menu, pannelli e hover hanno invalidazioni mirate.
- **Paint a tutto contenuto**: sfondo Nuova scheda ricopiato intero (~914k px a 1280×714) sotto menu/pannelli, fill pieni, logo/saluto/ricerca/scorciatoie ridisegnati anche fuori area. Ora tutto è limitato al dirty rect (hover: 42×42 px invece di 1280×86, **62× meno pixel**; sfondo sotto menu **2,56× meno**).
- **GDI+ HighQuality** su GPU software: compositing/interpolazione alleggeriti, anti-aliasing delle forme invariato; ombre con uno strato alpha in meno.
- **Allocazioni stringa su ogni richiesta web** in Shields (dominio registrabile, suffissi `.youtube.com`, whitelist): ora viste senza allocazioni in `native/perf_logic.h`, benchmark logico **2,3×** sul matching host (300k iterazioni, test dedicato con ASan/UBSan).
- **Prewarm WebView2 a 400 ms** invece di 1,2 s (disattivabile come prima), niente enumerazione font Segoe a vuoto quando Poppins incorporato è attivo, frequenza performance counter in cache.

Funzioni, RAM, cookie/login, estensioni, Shields e updater invariati. Nessun test Windows reale dal lato build: la prova è sul tuo PC.

Prova: aggiorna a 3.5.12, apri/chiudi menu e pannelli sopra Nuova scheda, passa il mouse sulla toolbar, carica una pagina pesante. Nel log (`%LOCALAPPDATA%\FraBrowser\log.txt`) i `Perf: paint ... lento` devono sparire o scendere; cookie/login intatti.

## Download

- `FraBrowser-Setup.exe` — installer consigliato (cartella automatica, niente admin, dati/cookie conservati)
- `FraBrowser-Windows.zip` — versione portable

Exe non firmato: se SmartScreen avvisa, **Ulteriori informazioni → Esegui comunque**.
