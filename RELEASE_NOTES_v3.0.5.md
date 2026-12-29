# FraBrowser v3.0.5

## Correzioni: niente scie, menu/pannelli cliccabili, updater affidabile

Nella 3.0.3/3.0.4 il pannello Preferiti lasciava scie/ghosting multipli durante l'animazione, l'interfaccia nativa (Impostazioni incluse) era lentissima, le voci dei menu aperti non funzionavano e l'updater sembrava non trovare la nuova versione.

Cause e correzioni:

- **Scie/ghosting**: l'animazione slide invalidava solo la posizione nuova del pannello, non quella vecchia. Ora pannelli/menu/modali/toast sono **istantanei, senza slide**, con invalidazione vecchia+nuova area. Niente più paint overlay a 60 fps mentre un pannello è semplicemente aperto.
- **Voci menu/pannelli morte**: gli hit delle voci erano ricostruiti solo durante un paint quasi completo; con paint parziali il menu era visibile ma le voci non ricevevano click/hover. Ora hit **deterministici dalla geometria corrente** per voci menu, zoom, righe Cronologia/Preferiti, elimina preferito, Svuota e interruttori Shields, indipendenti da paint/resize/DPI. Apertura con paint completo una volta, focus overlay per **Esc**, chiusura con click fuori (anche sulla pagina).
- **Impostazioni/UI lente**: niente animazione d'ingresso Impostazioni/Nuova scheda, niente repaint overlay per tick, paint Impostazioni mirato all'area sporca.
- **Updater**: lo stato aggiornamenti cambiava ma in Impostazioni non veniva ridisegnato, quindi sembrava non trovare la nuova versione. Ora repaint immediato, controllo manuale mai ignorato in silenzio, fallback alla lista release GitHub se `latest` fallisce, cache-bust, log con status/tag/asset ed errori chiari con alternativa zip.

RAM, funzioni e pulsanti toolbar destra invariati: Nuova scheda leggera, modalità leggera, Shields EasyList/EasyPrivacy con gestione annunci YouTube, updater GitHub con conferma, schede nella titlebar stile Chrome, fullscreen vero e frecce volume/seek libere per il player.

## Download

`FraBrowser-Windows.zip` (2.398.614 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**. Se la versione precedente non trova l'aggiornamento, scarica questo zip una volta a mano.

SHA-256 zip: `0ebb716c55c67980fbe1e92a0fcf0723f674a239d5d9ccb28a5ab53ed89f9fde`
