# FraBrowser v3.0.4

## Correzione: pulsanti in alto a destra sempre cliccabili

Nella 3.0.3, con la finestra massimizzata, stella, Shields, cronologia, preferiti e menu in alto a destra potevano non aprirsi proprio.

Causa: gli hit-test della chrome venivano ricostruiti solo durante un paint quasi completo. Dopo massimizzazione, resize o cambio DPI, Windows può ridisegnare solo l'area appena esposta: il paint era parziale, quindi gli hit restavano alle vecchie coordinate mentre i pulsanti visibili erano già nella nuova posizione a destra.

- **Hit deterministici dalla geometria corrente**: schede, X scheda, nuova scheda, navigazione, stella, Shields, cronologia, preferiti e menu sono calcolati dalla larghezza/DPI attuali, indipendenti dal rettangolo ridisegnato.
- **Verifica a paint, hover e click**: una signature numerica rileva cambio dimensione, DPI, schede e geometria toolbar; ricostruzione solo quando serve, niente lavoro ripetuto a ogni mouse-move.
- **Menu e pannelli istantanei** come nella 3.0.3: apertura immediata al click, paint sincrono della sola loro area.
- Coordinate verificate per larghezze 800/1280/1920/2560 e DPI 100%/125%/150%/200%: stella e quattro pulsanti destri restano dentro la finestra e non si sovrappongono alla barra indirizzi.

RAM, velocità e funzioni invariate: Nuova scheda leggera, modalità leggera, Shields EasyList/EasyPrivacy con gestione annunci YouTube, updater GitHub con conferma, schede nella titlebar stile Chrome, fullscreen vero e frecce volume/seek libere per il player.

## Download

`FraBrowser-Windows.zip` (2.393.164 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `c40273e68fe7b1ca79c70bfb857f242b417956295b014b1994ef497a577e156c`
