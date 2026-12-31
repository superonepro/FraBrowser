# FraBrowser 4.1.3 — veloce e animazioni fluide

Feedback reale sulla 4.1.2: tutto peggiorato tranne icona Task Manager, interfaccia scattosa/lenta. Log reali precedenti: paint chrome 245–502 ms, overlay 75–80 ms.

- Aurora statica in cache bitmap (max 4 dimensioni/palette): gradiente, blob e velo non vengono più ridisegnati a ogni paint/hover/tick.
- GDI+ bilanciato: anti-aliasing resta, niente HighQuality compositing/interpolazione/bicubica su ogni forma; favicon bilineari.
- Fast-path Liquid Glass per pulsanti/schede piccoli: una superficie + bordo invece di clip, gradiente, speculare, rifrazione e bordo separati. Superfici grandi senza blob alpha extra; ombre a 2 strati.
- Niente repaint chrome intera per hover/KickAnim; tick animazione mirato a viewport schede, caption e barra caricamento.
- Frame pacing ~60 fps con delta time clampato ed easing indipendente dal frame rate (`native/perf_logic.h`, testato).
- Resa testo/striscia ripristinata pre-4.1.2: niente tracking extra, banda EDIT arrotondata e fusa, linea di luce superiore sottile. Icona Task Manager corretta mantenuta.
- Default opaco visibile, vero Liquid Glass opt-in con watchdog, funzioni/dati/cookie/profili/estensioni/Shields/updater/Setup invariati.

Limite onesto: fps reali su Windows non promessi senza prova sul PC; il log `Perf:` segnala paint sopra 8 ms per verificare il miglioramento.

## Download
- `FraBrowser-Setup.exe` — installer consigliato.
- `FraBrowser-Windows.zip` — portable.

SmartScreen può avvisare (exe non firmato): Ulteriori informazioni → Esegui comunque.
