# FraBrowser v2.1.3

## Novità: menu e pannelli overlay, niente area grigia

Aprendo il menu ⋮, la scheda si restringeva e a destra restava un grande blocco grigio: per non far coprire menu e pannelli dal contenuto, il layout riservava loro 308–360 px e riduceva la larghezza della pagina.

- Menu ⋮, Shields, Cronologia e Preferiti ora sono **overlay sopra la pagina**: la scheda resta sempre a tutta larghezza.
- La finestra UI è sopra il contenuto solo nella toolbar e nei rettangoli di menu/pannelli/impostazioni aperti (regione HWND dinamica, sfondo UI trasparente): fuori da lì vista e click passano alla pagina.
- Sfondo coerente col tema: niente più blocco grigio sotto o accanto al menu.

Include 2.1.2 (Shields non rompe YouTube) e 2.1.1 (meno RAM).

## Download

`FraBrowser-Windows.zip` (2,2 MB): estrai e apri `FraBrowser.exe`, oppure aggiorna da **Impostazioni → Informazioni e aggiornamenti**.

SHA-256 zip: `eb3126055ff911c9907f4842497a20cbe0fcb865fb6a545eab7e69e907aee076`
