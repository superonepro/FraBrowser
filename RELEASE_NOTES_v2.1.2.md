# FraBrowser v2.1.2

## Novità: Shields non rompe più YouTube

Su YouTube sparivano logo, barra di ricerca e icona profilo. Causa trovata: il selettore cosmetic `[id*="ad-container"]` colpiva anche `#masthead-container`, perché "masthead-container" contiene la sottostringa "ad-container". Tutto l'header veniva nascosto come se fosse un annuncio.

- Selettori cosmetic ristretti a classi/id specifici: niente più sottostringhe libere pericolose (`ad-container`, `advert`, `sponsored`, `dfp`, `banner`, `popup`, `paywall`).
- Eccezioni esplicite YouTube: header, logo, ricerca, microfono, avatar, notifiche e menu sempre visibili.
- Annunci YouTube veri nascosti con selettori dedicati (`ytd-ad-slot-renderer`, `ytd-in-feed-ad-layout-renderer`, promossi, `#masthead-ad`, `#player-ads`, overlay player).
- Domini core mai bloccati: `youtube.com`, `ytimg.com`, `googlevideo.com`, `ggpht.com`, `googleusercontent.com`, `gstatic.com`. Gli annunci restano bloccati sui domini ad veri (DoubleClick, Google Syndication, Google Ad Services, ecc.).
- Richieste first-party dello stesso sito mai bloccate: le regole EasyList/EasyPrivacy con opzioni contestuali non possono più rompere parti essenziali della pagina.

Include anche la 2.1.1: meno RAM, GPU in-process, servizi Chromium inutili spenti, obiettivo sotto i 100 MB con una Nuova scheda (2.1.0 misurava 160,7 MB).

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai tutto e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `028c62b540df442f12d0e9210b0513a4aa5bc7a7165aea57aa5620e138a9f815`
