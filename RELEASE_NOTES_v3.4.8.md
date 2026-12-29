# FraBrowser 3.4.8

## Setup wizard + collegamenti senza .exe

- Nuovo **FraBrowser-Setup.exe**: wizard moderno per-utente (niente
  admin), percorso a scelta con default
  `%LOCALAPPDATA%\Programs\FraBrowser`, collegamenti Start/Desktop,
  avvio al termine e disinstallazione da Impostazioni di Windows.
- Aggiornamento con Setup senza perdere dati, cookie e impostazioni:
  vengono sostituiti solo i file del programma. Se FraBrowser è
  aperto, il vecchio exe viene rinominato e il nuovo installato;
  chiudi e riapri per usare la nuova versione.
- Collegamento chiamato **FraBrowser** (mai FraBrowser.exe) nel menu
  Start e sul Desktop, con icona corretta. Viene creato/aggiornato a
  ogni avvio sullo stesso file, quindi niente doppioni e percorso
  sempre giusto dopo aggiornamenti o spostamenti dell'exe portable.
- Collegamenti disattivabili in **Impostazioni → Informazioni e
  aggiornamenti** (Start e Desktop separati). La scelta vale per
  tutti i profili.
- Disinstallazione: rimuove programma e collegamenti; dati, cookie e
  impostazioni si conservano di default e si cancellano solo
  deselezionando l'opzione nel wizard.
- La versione **portable** in `FraBrowser-Windows.zip` resta
  disponibile e crea gli stessi collegamenti.

## Download

- `FraBrowser-Setup.exe` (4.283.904 byte): consigliato.
- `FraBrowser-Windows.zip` (2.763.837 byte): portable, estrai e apri
  `FraBrowser.exe`, oppure aggiorna da
  **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 Setup: `1158593ef0b881b6f67f3b22844b4e5af7e2176aaf74921d469fefe68a8eb575`
SHA-256 zip: `f95d5da016a325ae871eefe5c60ba376665c5c76390260afec09dd55d7b51b7e`

Eseguibili non firmati: Windows SmartScreen può avvisare
(**Ulteriori informazioni → Esegui comunque**).
