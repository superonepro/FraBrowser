# FraBrowser v2.1.0

## Novità: aggiornamenti integrati da GitHub

Niente più zip da scaricare a mano a ogni versione:

- **Impostazioni → Informazioni e aggiornamenti**: versione attuale, pulsante **Controlla aggiornamenti**, stato (aggiornato / disponibile / scaricamento con percentuale / pronto) e pulsante **Scarica e installa**.
- FraBrowser controlla l'ultima release pubblica di questo repo, scarica `FraBrowser-Windows.zip`, estrae `FraBrowser.exe`, sostituisce l'exe corrente in sicurezza (backup `.old` rimosso al riavvio successivo) e si riavvia da solo.
- **Controllo automatico all'avvio** opzionale, con notifica discreta e badge sul menu se c'è una nuova versione. Non installa mai senza la tua conferma.
- Errori di rete o permessi mostrati in chiaro, con log diagnostico in `%LOCALAPPDATA%\FraBrowser\log.txt`.

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai tutto e apri `FraBrowser.exe`. Se manca il runtime WebView2, FraBrowser lo installa da solo al primo avvio.

SHA-256 zip: `3e6bd8532f03a34bd440ff894cd94ac52d26bb779264b166276271c5bd3203e4`
