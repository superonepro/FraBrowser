# FraBrowser 4.1.4 — animazioni visibili

Feedback reale sulla 4.1.3: “non vedo animazioni”.

Causa: lo stato animazione cambiava, ma il paint delle superfici ignorava la trasformazione; si muoveva solo la regione clip dell’overlay. Sulle card native (Nuova scheda/Impostazioni) menu e pannelli comparivano istantanei, l’entrance contenuto era forzata a fine corsa e find/menu scheda usavano snap.

- Menu, pannelli, Personalizza, toast, modali, find e menu scheda: slide + fade reali nel paint, durate finite 160–280 ms, easing cubic-out, delta time.
- Sidebar compatta/espansa: slide larghezza 280 ms con layout coerente.
- Nuova scheda/Impostazioni: entrance visibile, ricerca/scorciatoie/widget con stagger.
- Hover pulsanti/schede: crescita/lift; indicatore scheda attiva; tab nuova/chiusa e loading esistenti mantenuti.
- Dirty rect mirati, cache aurora, niente repaint totale; reduced motion Windows rispettato (snap immediato).
- Icona Task Manager, resa, default opaco visibile, vero Liquid Glass opt-in con watchdog, funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup invariati.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
