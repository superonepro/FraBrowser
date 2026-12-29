# FraBrowser v2.1.1

## Novità: meno RAM

La 2.1.0 misurava **160,7 MB** con una Nuova scheda, di cui **64,8 MB** solo il processo GPU separato. La 2.1.1 attacca proprio quello:

- **GPU in-process**: con accelerazione hardware attiva la GPU gira nel processo principale, niente più processo GPU separato.
- **Accelerazione hardware disattivata** nelle Impostazioni ora applica davvero `--disable-gpu` al riavvio.
- Servizi Chromium inutili spenti (traduzione, Media Router, suggerimenti, sync, component update, breakpad, estensioni), limiti a cache disco/media e processi renderer, heap JS limitato.
- Schede inattive e UI a **target memoria basso** (oltre allo scarto schede dopo 5 minuti già presente).
- **Avvio sicuro**: se gli argomenti Chromium dessero problemi, FraBrowser riprova da solo senza argomenti, come la 2.1.0.

Obiettivo **sotto i 100 MB** con una Nuova scheda: da verificare su Windows vero, la stima onesta è 90–120 MB.

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai tutto e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti** nella 2.1.0.

SHA-256 zip: `b09006723debcb980f2162607116bc309442aef5a68c8b68021ceeecc09946eb`
