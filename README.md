# FSR 4 + Frame Generation per RedM

Porta **AMD FSR 4.1.2** in RedM al posto dell'FSR 2 del gioco e aggiunge una **frame generation** (AMD FSR 3.1.6) che funziona in finestra senza bordi.

> ## ⚠️ Leggi prima di installare
>
> - **È un progetto sperimentale.** Lo usi a tuo rischio, senza alcuna garanzia.
> - **La frame generation può ancora far crashare il gioco e riavviare il driver video.** È successo due volte, entrambe con le statistiche di AMD Adrenalin accese. La causa non è confermata. Salva i lavori aperti prima di giocare.
> - **Non usarlo in Red Dead Online.** Modifica una DLL del gioco: togli tutto prima di entrarci, altrimenti rischi il ban.
> - **Sui server RedM chiedi prima** agli amministratori se è permesso.
> - Installazione e rimozione sono **manuali**: fai sempre la copia della DLL originale (passo 2).
> - Progetto amatoriale, **non affiliato** ad AMD, Rockstar Games, Take-Two o Cfx.re. I marchi sono dei rispettivi proprietari.

## Cosa serve

- RedM, con Red Dead Redemption 2 per PC
- Windows 11 e gioco impostato su **DirectX 12**
- Gioco in **finestra senza bordi**
- Scheda AMD Radeon con driver aggiornati

Provato **solo** su questa configurazione: RX 7800 XT, Ryzen 7 5800X, Windows 11, 2560×1440 a 185 Hz, RedM build 1491. Altre schede, risoluzioni o l'HDR non sono stati provati.

## Installazione

Chiudi RedM e RDR2 prima di iniziare.

### 1. Scarica i file

**Da questa repo:** pulsante verde **Code → Download ZIP**, poi estrai. Ti serve la cartella `da-copiare`.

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

1. Copia il **contenuto** di `da-copiare` nella cartella di Red Dead Redemption 2. Se stai aggiornando la mod, conferma la sostituzione.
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
   └─ frame_gen.txt
```

**Vuoi solo FSR 4, senza frame generation?** Cancella `frame_gen.txt`. È la scelta più prudente: i due crash noti sono avvenuti con la frame generation attiva.

### 4. Imposta il gioco

1. Spegni le **statistiche/overlay di AMD Adrenalin** e chiudi **RivaTuner (RTSS)** e MSI Afterburner.
2. Avvia RedM.
3. Nelle impostazioni grafiche scegli DirectX 12, finestra senza bordi e **FSR 2** attivo. Il gioco continuerà a chiamarlo FSR 2, ma sotto lavora FSR 4.

## In gioco

| Tasto | Cosa fa |
|---|---|
| **F10** | Accende o spegne la frame generation |
| **F11** | Colora in rosso ciò che viene riconosciuto come HUD (solo per controllo) |

Con la frame generation attiva vedi un **quadratino verde** in alto a sinistra. Parte da sola circa un secondo dopo essere entrati in partita.

Il contatore FPS del gioco può mostrare solo i fotogrammi reali, non quelli generati.

### Come controllare che FSR 4 funzioni

Premi `Win + R`, incolla `%TEMP%\fsr2_bridge.log` e apri il file. Devi trovare:

```
using FSR 4.1.2
```

Con la frame generation trovi anche `FG ready` e `FG start`.

## Problemi noti

- **Crash con riavvio del driver** (errore `ERR_GFX_STATE`), vedi l'avviso in alto.
- **RivaTuner / RTSS non è compatibile** con la frame generation. Se è aperto all'avvio, la frame generation resta spenta. Non aprirlo a gioco avviato.
- **Aloni o piccoli flicker** attorno al personaggio, al mirino e all'HUD, soprattutto muovendo in fretta la visuale.
- La frame generation costa circa 2 ms di GPU per fotogramma sulla RX 7800 XT e, come tutte, aggiunge un po' di ritardo ai comandi.

| Problema | Cosa fare |
|---|---|
| Nel log non c'è `using FSR 4.1.2` | Controlla i nomi dei file e che in gioco siano attivi FSR 2 e DirectX 12 |
| Manca il quadratino verde | Controlla `frame_gen.txt`, la finestra senza bordi, RTSS chiuso, poi premi F10 |
| Il gioco non parte o crasha | Rimuovi la mod come spiegato sotto |

Se segnali un problema, allega `%TEMP%\fsr2_bridge.log` **prima di riaprire il gioco** e indica scheda video, driver e overlay attivi.

## Rimozione

A gioco chiuso, nella cartella di Red Dead Redemption 2:

1. Cancella `ffx_fsr2_api_x64.dll`.
2. Rinomina `ffx_fsr2_api_x64_orig.dll` in `ffx_fsr2_api_x64.dll`.
3. Cancella la cartella `fsr4_bridge`.

Se hai perso l'originale, usa la verifica dei file di Steam, Epic o Rockstar Launcher.

## Come funziona

1. Il gioco carica `ffx_fsr2_api_x64.dll` convinto che sia FSR 2.
2. La nostra DLL traduce le chiamate e le passa a FSR 4. Se FSR 4 non è disponibile, usa l'FSR 2 originale.
3. Per la frame generation copia ogni fotogramma finito, ne calcola uno intermedio con la libreria AMD e li mostra in un livello sopra la finestra del gioco.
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
| `*test*` | Programmi di prova |
| `sdk/` | Header di AMD FidelityFX SDK, licenza MIT riportata in ogni file |

## Crediti

FSR 4, FSR 3 e FidelityFX SDK sono di [AMD](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK). Le due DLL AMD vanno scaricate dalla loro repo e seguono la [loro licenza](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/license.md).
