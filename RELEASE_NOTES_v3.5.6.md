# FraBrowser 3.5.6

## Novità

- **Prima pagina molto più rapida**: il motore WebView2 si precarica
  in background circa 1,2 secondi dopo l'apertura, oppure appena
  tocchi la barra degli indirizzi / la ricerca centrale. La prima
  navigazione non aspetta più l'avvio del processo motore.
  Solo environment: nessun renderer nascosto, nessuna pagina
  precaricata.
- **Tradeoff RAM onesto**: a Nuova scheda ferma il processo motore
  resta vivo e usa decine di MB in più rispetto alla sola
  interfaccia nativa (~5 MB). Se preferisci la RAM minima:
  Impostazioni → Prestazioni → **Precarica motore** off, e si torna
  al lazy totale.
- **Avvio più leggero**: collegamenti Start/Desktop e registrazione
  browser predefinito in background dopo la finestra, liste Shields
  dopo il prewarm, controllo aggiornamenti a 20 secondi, log senza
  riaperture continue (timestamp al millisecondo).
- **Cache più capiente**: 64 MB in modalità leggera, 128 MB in
  normale, niente scarto aggressivo: i siti già visitati ripartono
  dalla cache.
- **Misure nel log**: durate reali environment / controller /
  navigazione (`Perf: ... in X ms`) per verificare sul tuo PC.

Funzioni, profili, cookie/login, estensioni, Shields, report bug,
browser predefinito, updater e Setup con cartella automatica
invariati.

## Download

- `FraBrowser-Setup.exe` (4.736.512 byte): wizard con cartella
  automatica, collegamenti Start/Desktop, registrazione browser
  predefinito, disinstallazione.
  SHA-256: `c222c54dd235cf478d0a2d0868d60a0f63da1c46ad3a4472be7f215dc30ad1f2`
- `FraBrowser-Windows.zip` (2.951.160 byte): portable.
  SHA-256: `a437b5a09ffe08825c836804fb90b9f63459d4b264b74155f89c3fded38ed5a4`

Exe non firmato: SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
