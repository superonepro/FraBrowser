# FraBrowser v3.1.0

## Un botto di funzioni nuove

Menu ridisegnato a due colonne (tasto ⋮ in alto a destra), tutto funzionante, niente demo:

**Schede**
- Duplica, chiudi le altre, chiudi a destra, riapri chiusa (**Ctrl+Shift+T**)
- Fissa scheda (resta anche al riavvio), silenzia audio, gruppi a colori
- **Split view**: due pagine affiancate nella stessa finestra
- **Incognito** (Ctrl+Shift+N): niente cronologia, niente sessione salvata
- **Profilo 2**: cookie e login separati dal profilo principale
- Menu con tasto destro sulla scheda

**Pagina**
- Trova in pagina (**Ctrl+F**) con conteggio risultati
- Stampa (**Ctrl+P**), salva come PDF (**Ctrl+S**), salva pagina HTML, screenshot PNG (in Download)
- Modalità lettura, traduci pagina in italiano, video in miniatura (PiP)
- Copia indirizzo, visualizza sorgente, strumenti sviluppatore (F12), schermo intero (F11)

**Download ed estensioni**
- Gestore download (**Ctrl+J**): progresso, pausa/riprendi, annulla, apri file/cartella
- Estensioni da cartella con `manifest.json` (attiva in Impostazioni → Privacy, riavvio richiesto). Limite onesto: niente installazione dal Chrome Web Store, solo cartelle locali non impacchettate

**Aspetto e ricerca**
- Barra dei preferiti (**Ctrl+Shift+B**)
- Colore accento a scelta, forza tema scuro sui siti chiari
- Motore di ricerca personalizzato (URL con `%s`)

**Privacy e dati**
- DNS sicuro: Cloudflare, Google o Quad9 (riavvio richiesto)
- Prevenzione tracciamento avanzata del motore, oltre a Shields (riavvio richiesto)
- Compilazione automatica moduli e salvataggio password (spenti di default, si attivano in Impostazioni)
- Esporta/importa dati in un file: sincronizzazione senza account (preferiti, cronologia, impostazioni; cookie e profili esclusi, import con backup automatico)

**Scorciatoie**: Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+1…8, Ctrl+J, Ctrl+H, Ctrl+F, Ctrl+P, Ctrl+S, Ctrl+/−/0 zoom, Alt+←/→, F5, F11, F12. Le frecce e i tasti del player restano alla pagina.

Cookie/login, updater con conferma, RAM (Nuova scheda senza motore avviato), velocità UI e Shields come la 3.0.7: nessuna regressione voluta, da verificare sul campo.

## Download

`FraBrowser-Windows.zip` (2.465.209 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `de93ddce7cdff13968e2744705596a5f73cc15a814bbc7edf3337361b0befee4`
