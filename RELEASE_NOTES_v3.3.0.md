# FraBrowser v3.3.0

## Novità: UI tutta moderna, niente pixel

Restyling completo dell'interfaccia nativa, stile Chrome moderno:

- **Anti-aliasing ovunque**: forme, angoli arrotondati, cerchi, linee diagonali e icone vettoriali ora sono disegnati con GDI+ in alta qualità (smoothing anti-alias, compositing source-over). Prima il GDI classico disegnava cerchi/angoli/icone senza anti-aliasing: era quello l'effetto "si vedono i pixel".
- **Favicon scalate in alta qualità** (bicubic), niente più scalini.
- **Tipografia moderna**: Segoe UI Variable Display/Text quando presente su Windows, fallback Segoe UI, con ClearType naturale.
- **Tema scuro neutro profondo, non blu**: palette ridisegnata (strip, toolbar, schede, pill, pannelli, carte Impostazioni, Nuova scheda), accento arancione rifinito. Anche il tema chiaro è stato aggiornato.
- **Raggi coerenti e ombre morbide** su menu, pannelli, toast, modali, Impostazioni e Nuova scheda; omnibox con anello di focus accentato, schede stile Chrome con separatori e highlight, pulsanti pillola, switch/checkbox/radio ridisegnati.
- **Nuova scheda ridisegnata**: gradiente con bagliori tenui (in cache bitmap), logo sollevato con ombra, ricerca e scorciatoie con ombre e raggi moderni.
- **Hover con fade e micro-animazioni fluide** di menu/pannelli/toast/modali (reveal con clip, niente ghosting sopra la pagina), rispettando "riduci animazioni" di Windows.
- **DPI per-monitor v2** come prima, angoli finestra arrotondati DWM su Windows 11, controlli nativi con tema scuro Explorer.
- Spaziature menu/pannelli più ariose.

## Invariato

RAM bassa (UI nativa, WebView2 lazy solo per le pagine), velocità, tutte le funzioni, cookie/login dopo l'aggiornamento, cambio lingua (inglese di default), estensioni Chrome Web Store con ricerca, Shields, updater da GitHub con conferma: tutto come nella 3.2.1.

## Limiti onesti

- Eseguibile non firmato: Windows SmartScreen può avvisare (**Ulteriori informazioni → Esegui comunque**).
- Limiti estensioni invariati: niente auto-update, popup/badge/side-panel possono non avere un punto di accesso, non tutte le API `chrome.*`, firma CRX non verificata da FraBrowser.

## Download

`FraBrowser-Windows.zip` (2.616.029 byte): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `22b28fb51dd8ae36e6328c0b488127ba1e91a2600f12c2a80dcf54ba200b9ebc`
