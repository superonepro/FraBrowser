# FraBrowser 4.1.2 — striscia bianca, icona e testo corretti

Feedback reale sulla 4.1.1: striscia bianca sopra pillole/sidebar, icona foglio generico in Task Manager, testo stretto.

- Highlight speculare morbido e clippato nella forma; rimossa linea bianca dura sul bordo superiore e riempimenti rettangolari sopra/sotto gli input.
- Icona rigenerata: DIB 32-bit 16/20/24/32/40/48/64 px + PNG 128/256, resource ID 1, manifest RT_MANIFEST, classi WNDCLASSEX con icona big/small e WM_SETICON esplicito. Setup e collegamenti usano la stessa icona.
- Testo meno stretto: tracking naturale proporzionale al DPI in paint e misura, centratura ottica invariata.
- Default opaco funzionante, vero Liquid Glass opt-in con watchdog, funzioni/dati/cookie/profili/estensioni/Shields/updater invariati.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
