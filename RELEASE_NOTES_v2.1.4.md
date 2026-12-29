# FraBrowser v2.1.4

## Novità: niente più box grigi vuoti degli annunci

Su YouTube gli annunci venivano bloccati, ma restava il contorno grigio vuoto dello slot: nascondere solo l'annuncio lasciava il contenitore con bordo e altezza minima.

- Contenitori YouTube degli annunci collassati (`ytd-rich-item-renderer` con slot annuncio/promossi/display ad), senza toccare header, logo, ricerca e profilo.
- Regole di collasso complete: `display:none`, altezza/min-height/max-height a zero, margini, padding, bordi, outline e ombre rimossi.
- `MutationObserver` per slot caricati dopo: scroll infinito, contenuti dinamici e navigazione interna YouTube (SPA) ripuliscono i nuovi box vuoti.
- Wrapper annuncio generici specifici collassati solo se dentro non resta contenuto reale visibile; contenitori con video/testo veri non vengono nascosti.

Include 2.1.3 (menu/pannelli overlay), 2.1.2 (Shields non rompe YouTube) e 2.1.1 (meno RAM).

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `cf65b7f28fab3c2ed8a61e3e583e3d9b0d905bebc729fcda1d2b37f01cdeb8c7`
