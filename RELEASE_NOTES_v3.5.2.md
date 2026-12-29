# FraBrowser 3.5.2

## Novità

- **Schede con respiro**: strip 44px, scheda alta 36px con 8px di
  padding sopra (niente più tab strette contro il "soffitto"),
  larghezza massima 248px, favicon/X centrate nella nuova altezza.
- **Impostazioni senza testi sovrapposti**: colonna contenuto 760px,
  sidebar solo sopra 1080px di larghezza (sotto, colonna centrata
  non schiacciata), righe più alte (64–88px, descrizioni lunghe
  76–88px), etichetta e descrizione in aree separate con ellissi.
- **Font geometrico incorporato**: BuilderSans è licenziato da
  Roblox solo per creare/pubblicare contenuti Roblox e promuoverli,
  quindi non è incorporabile legalmente in FraBrowser. Fallback
  dichiarato: **Poppins Regular/Medium** (SIL Open Font License
  1.1), incorporato nell'exe e registrato in memoria per il solo
  processo (omnibox, ricerca centrale, menu, pannelli e
  Impostazioni inclusi); se la registrazione fallisce, fallback
  Segoe UI. Licenza in `LICENSE-Poppins.txt` nello zip e in
  `native/assets/` nel repo (font in `.ttf.b64`, decodificati dalla
  build).

Funzioni, profili, cookie/login, estensioni, Shields, Setup con
cartella automatica e updater invariati.

## Download

- `FraBrowser-Setup.exe` (4.617.216 byte): wizard con cartella
  automatica, collegamenti Start/Desktop, disinstallazione.
  SHA-256: `134efd000328e8a42b40da9edf3a4a364bde674b7d3a2583852364947dd8d317`
- `FraBrowser-Windows.zip` (2.912.726 byte): portable.
  SHA-256: `958cc1acd226fe8626135a99ceb3bc3e2cccf51f9c2638bb13e6942700e4d5ef`

Exe non firmato: SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
