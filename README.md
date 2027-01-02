# FSR 3/4 + Frame Generation per RedM

🇬🇧 [English version](README.en.md)

Porta **AMD FSR 4.1.2** in RedM al posto dell'FSR 2 del gioco e aggiunge una **frame generation** (AMD FSR 3.1.6) che funziona in finestra senza bordi.

[![Video: FSR 2 e FSR 4 a confronto in RedM](https://img.youtube.com/vi/2LnoHz0ChbM/maxresdefault.jpg)](https://www.youtube.com/watch?v=2LnoHz0ChbM)

▶️ **[Guarda il video](https://www.youtube.com/watch?v=2LnoHz0ChbM)**: FSR 2 e FSR 4 a confronto, menu e frame generation.

> ## ⚠️ Leggi prima di installare
>
> - **È un progetto sperimentale.** Lo usi a tuo rischio, senza alcuna garanzia.
> - **Non usarlo in Red Dead Online.** Modifica una DLL del gioco: togli tutto prima di entrarci, altrimenti rischi il ban.
> - Installazione e rimozione sono **manuali**: fai sempre la copia della DLL originale (passo 2).
> - Progetto amatoriale, **non affiliato** ad AMD, Rockstar Games, Take-Two o Cfx.re. I marchi sono dei rispettivi proprietari.

## Cosa serve

- RedM, con Red Dead Redemption 2 per PC
- **Windows 11** (la frame generation non funziona su Windows 10) e gioco impostato su **DirectX 12**
- Gioco in **finestra senza bordi**
- Scheda AMD Radeon con driver aggiornati

Provato in RedM su queste configurazioni:

| Scheda video | Processore | FSR | Frame generation |
|---|---|---|---|
| Radeon RX 7800 XT | Ryzen 7 5800X | 4.1.2 | sì |
| Radeon 760M (integrata) | Ryzen 5 8600G | 3.1.6 | sì |

La prima è a 2560×1440 e 185 Hz, con Windows 11 e RedM build 1491. La seconda è stata segnalata da un utente, che è passato da circa 60-65 a 90-100 FPS con FSR 3.1.6 e frame generation. Altre schede e l'HDR non sono stati provati.

## Installazione

Chiudi RedM e RDR2 prima di iniziare.

### 1. Scarica i file

**Da questa repo:** scarica lo ZIP dall'[ultima versione](https://github.com/FenixsGame/FSR3-4-FRAMEGEN-REDM/releases) ed estrailo. Ti serve la cartella `copy-to-game`.

**Dalla repo ufficiale AMD** (FidelityFX SDK v2.4.0), queste due DLL. Non sono incluse qui:

- [amd_fidelityfx_upscaler_dx12.dll](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll) (58 MB, FSR 4)
- [amd_fidelityfx_framegeneration_dx12.dll](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/raw/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll) (30 MB, frame generation)

### 2. Salva la DLL originale

Apri la cartella di **Red Dead Redemption 2**, quella con `RDR2.exe`. Non è la cartella di RedM.

Trova `ffx_fsr2_api_x64.dll` e **rinominala** in:

```
ffx_fsr2_api_x64_orig.dll
```

Il nome deve essere esattamente questo: la nostra DLL usa l'originale.

> Se `ffx_fsr2_api_x64_orig.dll` esiste già, hai già installato la mod: **non rinominare nulla** e passa al punto 3.

### 3. Copia i file

1. Copia il **contenuto** di `copy-to-game` nella cartella di Red Dead Redemption 2. Se stai aggiornando la mod, conferma la sostituzione.
2. Metti le due DLL AMD dentro `fsr4_bridge`.

Alla fine deve essere così:

```
Red Dead Redemption 2\
├─ RDR2.exe
├─ ffx_fsr2_api_x64.dll          ← la nostra
├─ ffx_fsr2_api_x64_orig.dll     ← l'originale rinominata
└─ fsr4_bridge\
   ├─ amd_fidelityfx_upscaler_dx12.dll
   ├─ amd_fidelityfx_framegeneration_dx12.dll
   └─ frame_gen.ini
```

**Vuoi solo FSR 4, senza frame generation?** Cancella `frame_gen.ini`. In questo caso non c'è nemmeno il menu.

**Avevi la prima versione?** Cancella anche il vecchio `frame_gen.txt`, che non serve più.

### 4. Imposta il gioco

1. Spegni le **statistiche/overlay di AMD Adrenalin**: con questa versione non sono ancora state provate e potrebbero far crashare il gioco. RivaTuner (RTSS) può restare aperto.
2. Avvia RedM.
3. Nelle impostazioni grafiche scegli DirectX 12, finestra senza bordi e **FSR 2** attivo. Il gioco continuerà a chiamarlo FSR 2, ma sotto lavora FSR 4.

## In gioco

| Tasto | Cosa fa |
|---|---|
| **Ins** | Apre o chiude il menu |
| **F10** | Accende o spegne la frame generation, solo per la partita in corso |

La frame generation parte da sola circa un secondo dopo essere entrati in partita. In alto a sinistra vedi un **contatore**, per esempio `85 → 167`: 85 fotogrammi reali del gioco, 167 mostrati sullo schermo.

### Menu

![Menu della mod](docs/menu.png)

Le frecce scelgono e cambiano le voci, **Esc** chiude. Mentre il menu è aperto, frecce, Invio ed Esc non arrivano al gioco.

| Voce | Valori |
|---|---|
| Frame generation | Accesa o spenta |
| Limite FPS | Spento, oppure Monitor: il gioco non produce più fotogrammi di quanti lo schermo può mostrarne |
| Contatore FPS | Acceso, spento o solo un punto verde |
| Posizione contatore | I quattro angoli dello schermo |
| Nitidezza | Quella del gioco, oppure da 0 a 100%. Valori alti rovinano l'immagine: parti dal 20-30% |
| Versione FSR | FSR 4 o FSR 3, dal prossimo avvio del gioco |
| Lingua | IT o EN |

**Limite FPS:** segue da solo gli Hz dello schermo. Con la frame generation accesa ferma il gioco a circa metà (92 FPS reali su 185 Hz), ma non sotto i 60. Se lo usi, spegni la VSync e gli altri limiti di FPS nel gioco, in RivaTuner e in Adrenalin.

Le scelte restano salvate in `%LOCALAPPDATA%\FSR3-4-FRAMEGEN-REDM\menu.ini`. Cancella quel file per tornare ai valori iniziali.

### Cambiare i tasti

Apri `fsr4_bridge\frame_gen.ini` con il Blocco note. Le modifiche valgono dal prossimo avvio del gioco.

| Voce | Valori |
|---|---|
| `menu` | Tasto che apre il menu: `INS`, `HOME`, `END` o da `F1` a `F24` |
| `tasto` | Tasto che accende e spegne la frame generation: come sopra |

### Usare FSR 3 al posto di FSR 4

Apri il menu, scegli **FSR 3** e riavvia il gioco. Non serve cambiare file: la DLL AMD contiene anche **FSR 3.1.6**. È più leggero, ma l'immagine è un po' meno pulita. La frame generation funziona allo stesso modo.

FSR 3.1.6 è stato usato in RedM su una Radeon 760M integrata, con la frame generation attiva.

### Come controllare che FSR 4 funzioni

Premi `Win + R`, incolla `%TEMP%\fsr2_bridge.log` e apri il file. Devi trovare:

```
using FSR 4.1.2
```

Con la frame generation trovi anche `FG ready` e `FG start`.

## Problemi noti

- Il menu non risponde al mouse.
- Con la frame generation accesa **il contatore di RivaTuner (RTSS) non si vede**: resta sotto le nostre immagini. Usa quello della mod.
- **Aloni o piccoli flicker** attorno al personaggio, al mirino e all'HUD, soprattutto muovendo in fretta la visuale.
- La frame generation costa circa 2 ms di GPU per fotogramma sulla RX 7800 XT.

| Problema | Cosa fare |
|---|---|
| Nel log non c'è `using FSR 4.1.2` | Controlla i nomi dei file e che in gioco siano attivi FSR 2 e DirectX 12 |
| Il menu non si apre | Controlla che `frame_gen.ini` esista e che il server non usi già il tasto Ins |
| Manca il contatore | Controlla che sia acceso nel menu, poi `frame_gen.ini`, la finestra senza bordi e Windows 11. Infine premi F10 |
| Il gioco non parte o crasha | Rimuovi la mod come spiegato sotto |

## Segnalare un problema

Puoi farlo in due modi:

- **GitHub:** apri una [nuova segnalazione](https://github.com/FenixsGame/FSR3-4-FRAMEGEN-REDM/issues/new)
- **Discord:** apri un ticket nel [nostro server](https://discord.com/invite/ZXUBy2snJE)

**Raccogli i file prima di riaprire il gioco.**

### Cosa caricare

1. **Il log della mod, sempre:** premi `Win + R`, incolla `%TEMP%` e prendi il file `fsr2_bridge.log`.
2. **Se il gioco è crashato:** l'ultimo file `CitizenFX_log_...` dalla cartella `RedM.app\logs`. Di solito è in `%LOCALAPPDATA%\RedM\RedM.app\logs`.
3. **Se il problema è nell'immagine:** uno screenshot o un breve video.

### Cosa scrivere

- Scheda video, versione del driver e processore
- Versione di Windows
- Risoluzione e frequenza dello schermo
- Versione della mod e FSR usato (4.1.2 o 3.1.6)
- Frame generation accesa o spenta
- Programmi con overlay aperti: RivaTuner, statistiche AMD, Discord, Steam o altri
- Cosa stavi facendo quando è successo e se si ripete

> GitHub è **pubblico**. Il log di RedM può contenere dati personali, come nomi e indirizzi dei server: se preferisci non mostrarli, usa un ticket su Discord.

## Rimozione

A gioco chiuso, nella cartella di Red Dead Redemption 2:

1. Cancella `ffx_fsr2_api_x64.dll`.
2. Rinomina `ffx_fsr2_api_x64_orig.dll` in `ffx_fsr2_api_x64.dll`.
3. Cancella la cartella `fsr4_bridge`.
4. Se vuoi, cancella anche `%LOCALAPPDATA%\FSR3-4-FRAMEGEN-REDM`, con le scelte del menu.

Se hai perso l'originale, usa la verifica dei file di Steam, Epic o Rockstar Launcher.

## Come funziona

1. Il gioco carica `ffx_fsr2_api_x64.dll` convinto che sia FSR 2.
2. La nostra DLL traduce le chiamate e le passa a FSR 4. Se FSR 4 non è disponibile, usa l'FSR 2 originale.
3. Per la frame generation copia ogni fotogramma finito, ne calcola uno intermedio con la libreria AMD e li mostra in un livello sopra la finestra del gioco, con l'API di presentazione di Windows 11.
4. L'HUD viene riconosciuto da come si muove: se la visuale gira e un pixel resta fermo, è interfaccia. Quei pixel si prendono dal fotogramma reale, così le scritte non tremano.

### Compilare da sé

Serve [Zig](https://ziglang.org/download/) (provato con 0.17.1) e una shell `sh`, ad esempio Git Bash:

```sh
ZIG=/percorso/di/zig.exe sh src/build.sh
```

Il risultato è `src/build/ffx_fsr2_api_x64.dll`.

| File in `src` | Contenuto |
|---|---|
| `shim.c` | Funzioni FSR 2 che il gioco si aspetta |
| `bridge.cpp` | Traduzione da FSR 2 a FSR 4 |
| `present.cpp` | Aggancio alla presentazione dei fotogrammi |
| `fg.cpp` | Frame generation e protezione dell'HUD |
| `menu.cpp` | Menu e carattere del contatore |
| `*test*` | Programmi di prova |
| `sdk/` | Header di AMD FidelityFX SDK, licenza MIT riportata in ogni file |

## Licenza

Il nostro codice e la nostra DLL sono sotto [licenza MIT](LICENSE). I file in `src/sdk` sono di AMD, con la loro licenza MIT riportata in ogni file.

## Crediti

FSR 4, FSR 3 e FidelityFX SDK sono di [AMD](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK). Le due DLL AMD vanno scaricate dalla loro repo e seguono la [loro licenza](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/license.md).
