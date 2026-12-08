# El motor nativo sobre Direct3D 12 (Xbox One en modo dev)

Un tercer backend del [motor nativo](motor-nativo.md), después de Vulkan y de
[OpenGL ES](motor-nativo-gles.md), para llevar el juego a una **Xbox One original en modo
desarrollador**, como app UWP en modo juego. **Estado: fases 1–5 hechas y comprobadas en el PC (el juego se ve y se juega con D3D12, con caché de shaders y pipelines); fase 6 (UWP) arranca en el PC (vídeos de entrada con sonido); falta la consola.**

## Por qué el renderizador nativo y no la GPU emulada

El SDK ya trae el backend D3D12 de la GPU emulada (`nativo/sdk/src/graphics/d3d12`), y en el PC
es lo que se usa por defecto. Pero emular la GPU cuesta CPU: el procesador de comandos ocupa un
hilo entero, y la EDRAM se imita con copias. En el móvil, el renderizador nativo pasó de 36–45 fps
a 62 por eso mismo ([pipeline-nativo.md](pipeline-nativo.md)). En la Xbox One el límite es la CPU
(Jaguar a 1,75 GHz), así que ahí es donde más se nota.

## Lo que da la consola

Según Microsoft, una app UWP de tipo juego (*expandedResources*) en una Xbox One tiene:

- **D3D12 con nivel de funciones 11.0** y shader model de 5.1 a 6.4. En modo app no hay D3D12 por
  hardware (sale WARP): hace falta el modo juego.
- 4 núcleos exclusivos y 2 compartidos, 5 GB de memoria y toda la GPU.
- Fuentes: [recursos de UWP en Xbox](https://learn.microsoft.com/en-us/windows/uwp/xbox-apps/system-resource-allocation),
  [DirectX y UWP en Xbox One](https://walbourn.github.io/directx-and-uwp-on-xbox-one).

## Decisiones

- **Un backend paralelo, como GLES.** `DestinosNativos` (C2) y los dibujos (C3–C6) se implementan
  con clases de D3D12, y lo común (registros, texturas, copias) sale de las cabeceras que ya
  comparten Vulkan y GLES (`nfsmw_nativo_texturas_comun.h`, `nfsmw_nativo_copias_comun.h`). El
  código de Vulkan no se toca.
- **Se desarrolla en el PC, en Win32, y después se envuelve en UWP.** El backend se prueba en la
  GPU del PC con el ejecutable de Windows que ya existe. La parte de UWP (ventana, paquete, audio,
  mando y rutas) es una fase aparte.
- **La biblioteca de Vulkan tal cual, convertida en el dispositivo.** La app cambia el SPIR-V en
  tiempo de ejecución (poda de escrituras de color, pruebas tempranas, media precisión), así que,
  como GLES, D3D12 parte del SPIR-V y no del HLSL del traductor: SPIRV-Cross lo pasa a HLSL y DXC
  (`dxcompiler.dll` + `dxil.dll`, dentro del paquete) a DXIL de shader model 6.0.
- **Los heaps de descriptores se quedan.** La biblioteca lee las texturas de montones indexados
  (`g_Texture2DDescriptorHeap[i]`), que D3D12 tiene de serie. Con *resource binding tier* 3 (GCN, y
  este PC) caben tablas sin límite. No hace falta una biblioteca aparte, como en GLES.

## Fases

1. **Shaders.** Hecha (ver abajo).
2. **Proveedor y presentador.** Hecha (ver abajo).
3. **C2: destinos, copias y presentación.** Hecha (ver abajo).
4. **C3–C6: los dibujos.** Hecha (ver abajo).
5. **Caché de shaders y de pipelines en disco.** Hecha (ver abajo).
6. **UWP.** Hecha y probada en el PC hasta los vídeos de entrada (ver abajo).
7. **En la consola.** Medir fps y el tiempo del hilo principal y del anillo; afinidad de hilos con
   los 4 núcleos exclusivos, como `afinidad.cpp` en Android.

## Fase 1: los shaders

[`nfsmw_d3d12_shaders.cpp`](../nativo/app/src/nfsmw_d3d12_shaders.cpp) convierte el SPIR-V de la
biblioteca a HLSL y lo compila a DXIL.

### Recursos y firma raíz

Todos los pipelines usan la misma firma raíz:

| Parámetro | SPIR-V | HLSL |
|---|---|---|
| 0, CBV raíz | conjunto 4, enlace 0 (constantes del VS) | `b0` |
| 1, CBV raíz | conjunto 4, enlace 1 (constantes del PS) | `b1` |
| 2, CBV raíz | conjunto 4, enlace 2 (constantes compartidas) | `b2` |
| 3, tabla | conjunto 0 (texturas 2D) | `t0, space0`, sin límite |
| 4, tabla | conjunto 1 (texturas 3D) | `t0, space1` |
| 5, tabla | conjunto 2 (cubos) | `t0, space2` |
| 6, tabla | conjunto 3 (samplers) | `s0, space0` |

Los índices de las texturas siguen llegando por las constantes compartidas, como en Vulkan: no hay
que escribir descriptores por dibujo.

### Orientación

Los vertex shaders vienen con `-fvk-invert-y`. Vulkan pone la fila 0 del framebuffer en y = −1 del
NDC, y D3D en y = +1. Con la y volteada otra vez en el VS (`flip_vert_y`), la fila 0 es la de arriba
en los dos, así que los render targets, viewports, tijeras, `SV_Position` y filas de textura llevan
los mismos números que en el backend de Vulkan. La profundidad es [0, 1] en los dos. **Pendiente
para la fase 4:** comprobar la cara frontal, que en GLES hubo que invertir.

### Lo que hubo que arreglar

- **El bloque compartido, de 31 `float4`.** Es el mismo fallo que en GLES: la cabecera declara 23,
  pero `1/tamaño` de los registros 2 en adelante se lee más allá (el bloque real son 488 bytes).
  DXC no da un error: se cae con `llvm::cast<X>() argument of incompatible type!` (19 pixel
  shaders). La declaración se agranda sobre el texto (`AgrandarCompartidas`).
- **Las salidas del VS, exactamente las que lee el PS y en orden de ubicación.** D3D12 enlaza las
  etapas por registros de la firma, no por nombre: con las 22 salidas que declara el traductor,
  17 de los 89 pipelines daban `E_INVALIDARG`. SPIRV-Cross tiene `mask_stage_output_by_location`,
  pero esta versión lo ignora en HLSL, así que se quitan sobre el texto (`QuitarSalidas`). Las que
  el PS lee y el VS no escribe se añaden a cero (`RellenarSalidas`): Vulkan las deja indefinidas y
  D3D12 rechazaría el pipeline. Con esta biblioteca no hace falta nunca, porque todos los VS
  declaran todas las salidas, pero el camino está probado.
- **Las entradas de vértices enteras.** El conversor dice cuáles lee el VS como `uint`/`int`
  (`entradas_enteras`, `entradas_con_signo`): en el *input layout* necesitan un formato `*_UINT` o
  `*_SINT`, porque uno flotante o normalizado convertiría el valor (como en Vulkan). La capa de
  depuración lo avisa en el VS 126.
- **La especialización** es `SPIRV_CROSS_CONSTANT_ID_0`, que se pasa a DXC como `-D`: cada valor
  es una compilación, de ahí la caché de la fase 5.

### Comprobado en el PC

[`nativo/tools/tests/d3d12_shaders_test.cpp`](../nativo/tools/tests/d3d12_shaders_test.cpp)
convierte la biblioteca entera con ese mismo código, compila cada shader con `dxcompiler.dll` (con
la especialización a 0 y con la típica, `0x00060302`), y crea en la GPU de este PC un pipeline D3D12
por cada pareja, con la firma raíz del backend. La forma de compilarla está en su cabecera.

| Biblioteca | Shaders | Compilan (2 especializaciones) | Pipelines |
|---|---|---|---|
| PAL España (`out/nfsmw_shaders.nfsp`) | 152 (63 VS, 89 PS) | todos | 89 de 89 PS con su pareja; 1.449 de 1.449 VS × máscara de PS |

- Dispositivo: el adaptador por defecto de este PC (Intel UHD Graphics; también tiene una GTX 1650), *binding tier* 3, shader model 6.0, nivel de funciones 11.0, con
  la capa de depuración de D3D12: ni errores ni avisos en ningún pipeline.
- DXC: 17,8 ms de media por compilación (dxcompiler 1.8.2502, del Windows SDK 10.0.26100).
- Falta probar las variantes que la app crea en tiempo de ejecución (sin escrituras de color,
  pruebas tempranas, media precisión) y las otras ediciones.

## Fase 2: proveedor, presentador y color de prueba

Con `nfsmw_renderizador = "nativo"` y `nfsmw_nativo_api = "d3d12"` (solo en Windows; en las demás
plataformas avisa y sigue con Vulkan), `nfsmw_nativo_sistema.cpp` crea el `D3D12Provider` y el
`D3D12Presenter` del SDK en vez de los de Vulkan.

- [`nfsmw_d3d12_contexto.{h,cpp}`](../nativo/app/src/nfsmw_d3d12_contexto.h): las listas de
  comandos del hilo del anillo. Tres *command allocators* en anillo, cada uno reutilizado solo
  cuando la GPU ha terminado el envío que lo usó (`D3D12SubmissionTracker`), y se envían a la cola
  directa del proveedor, la misma del presentador: este pone su valla después de que vuelve
  `RefreshGuestOutput`, así que lo enviado antes va primero sin más sincronización. Se crea y se
  destruye en el hilo del anillo; las fases 3 y 4 grabarán ahí.
- La salida del presentador (`R10G10B10A2`) solo admite UAV, no es *render target*: el color de
  prueba se pinta con `ClearUnorderedAccessViewFloat`, el fondo y luego la franja blanca con un
  rectángulo (con una barrera UAV entre medias). Los descriptores van en una ranura por
  *allocator*.
- Los destinos y copias (fase 3) todavía no existen en D3D12: `AsegurarDestinos` lo dice una vez
  en el registro y devuelve falso, así que no se dibuja nada.

### Compilar y probar en el PC

El motor nativo no se había compilado para Windows en este árbol. `nativo/tools/compilar_win.bat`
configura `nativo/out/win` (Ninja, clang de las Build Tools, `-DREXGLUE_USE_VULKAN=ON
-DREXGLUE_USE_D3D12=ON`: en Windows el SDK deja Vulkan apagado por defecto y el motor nativo lo
necesita) y compila `nfsmw.exe`. Hubo que arreglar tres cosas que solo fallan en Windows:

- `xam_net.cpp` (la red LAN) usa `socklen_t`: falta `ws2tcpip.h`.
- `nfsmw_nativo_destinos.cpp`: con el ABI de Microsoft los enums de Vulkan son `int`, y uno dentro
  de unas llaves que inicializan un campo `unsigned` es un error de *narrowing*.
- `nfsmw_gsr2.cpp`: en Windows el runtime del SDK es una DLL (`WINDOWS_EXPORT_ALL_SYMBOLS`), que
  exporta también sus variables, pero una variable hay que importarla con `__declspec(dllimport)`
  (`g_nfsmw_secuencia_swap`).

Se arranca con:

```
nfsmw.exe --game_data_root=<repo>\nativo\assets\game_root --nfsmw_renderizador=nativo --nfsmw_nativo_api=d3d12
```

Resultado (Intel UHD de este PC): el juego corre (538 Swaps en los primeros 20 s, el anillo
funcionando), la ventana muestra el color de prueba con la franja blanca **arriba** (orientación
correcta) y no hay errores de D3D12 en el registro. El audio de las cinemáticas falla en el PC
(«Audio subsystem is not initialized»), que no tiene que ver con D3D12.

## Fase 3: destinos, copias y presentación (C2)

[`nfsmw_nativo_destinos_d3d12.{h,cpp}`](../nativo/app/src/nfsmw_nativo_destinos_d3d12.cpp) es el
`DestinosNativos` de D3D12, calcado del de GLES (que a su vez sigue al de Vulkan, sin sus
optimizaciones):

- Un destino de render es un recurso por (base, formato, pitch), tan alto como en Vulkan; una
  textura resuelta, otro por dirección de destino. Color en `R8G8B8A8_UNORM`; profundidad en
  `R24G8_TYPELESS` (vista `D24_UNORM_S8_UINT` para escribir, `R24_UNORM_X8_TYPELESS` para leer).
  Cada imagen recuerda su estado y cada uso graba la barrera que necesita.
- La copia de color es `CopyTextureRegion`; cuando la escena es mayor que la textura, un dibujo con
  muestreo lineal (los casos del *blit* de Vulkan).
- La copia de profundidad es un dibujo que escribe `SV_Depth`, porque `CopyTextureRegion` solo copia
  subrecursos de profundidad enteros. No copia el stencil: el juego muestrea esas texturas por su
  profundidad.
- Las texturas resueltas pequeñas (la exposición) van a un búfer de lectura y se escriben en la
  memoria del juego cuando la GPU ha terminado ese envío, sin esperar.
- La salida del presentador solo admite UAV, así que la pasada de salida (rampa de gamma del juego,
  posproceso, FXAA) es un *compute shader* con el mismo código que el de GLES.
- Los shaders internos se compilan al arrancar con el `dxcompiler.dll` que carga el proveedor:
  **`dxcompiler.dll` y `dxil.dll` tienen que estar junto al ejecutable** (en el PC, copiadas del
  Windows SDK, `bin.0.26100.0d`).
- `ContextoD3D12` ganó lo que comparten los destinos y los dibujos: anillo de descriptores visibles
  por envío (32.768 por envío), montones de RTV/DSV, memoria de subida, recursos diferidos hasta
  que la GPU acaba, compilación de HLSL y firmas raíz. Con `--d3d12_debug=true`, los avisos y
  errores de la capa de depuración van al registro (`[nativo] D3D12 depuracion`).
- La oclusión por GPU queda para la fase 4 (`OclusionGpuPermitida` es falso: el sistema usa su
  modo seguro).

Comprobado en el PC: sin dibujos la pantalla sale negra (los borrados del juego), y con
`--nfsmw_nativo_diag_borrado=true` sale el color de diagnóstico del destino principal a pantalla
completa: borrado, copia, salida y presentación funcionan. Con la capa de depuración, 0 avisos y 0
errores en 25 s.

## Fase 4: los dibujos (C3–C6)

[`nfsmw_nativo_dibujos_d3d12.cpp`](../nativo/app/src/nfsmw_nativo_dibujos_d3d12.cpp) sigue el
orden del `Dibujar` de GLES (registros, índices, vértices, texturas, framebuffer, especialización,
programa, pipeline, constantes) con lo propio de D3D12:

- **Un PSO por (programa, estado fijo)**, con una clave de 56 bytes: mezcla por destino, máscaras,
  profundidad, stencil, rasterizado, sesgo y topología (con el *strip cut*). Los abanicos pasan a
  listas en la CPU; los quads, a triángulos.
- **Cara frontal sin invertir:** en Xenos el bit de la cara a 1 es «horaria», así que
  `FrontCounterClockwise = !bit` (en GLES hubo que invertirlo). Una altura de viewport negativa es
  un volteo del NDC, como en GLES.
- **Texturas por montón:** cada dibujo escribe una tabla de descriptores: las ranuras 0–2 son las
  texturas vacías 2D, 3D y cubo, y detrás van las del dibujo. Las tablas raíz 2D, 3D y cubo
  empiezan en base, base+1 y base+2, así que la textura de la ranura s se escribe en las
  constantes compartidas como `s − dimensión`. La tabla se reutiliza si el dibujo anterior del
  mismo envío tenía las mismas fuentes. El swizzle va en el *component mapping* de la SRV (la
  codificación coincide con la empaquetada). BC1–5 se suben tal cual.
- **Muestreadores** en un montón visible de 2.048, con caché por hash de la descripción.
- **Entradas de vértices:** `USCALED`/`SSCALED` cambian el tipo del miembro en el HLSL;
  `2_10_10_10` con signo se lee como `R10G10B10A2_UINT` y se convierte en el shader; las que el VS
  lee y el layout no tiene, de un búfer a cero (ranura 16, paso 0).
- **Variantes:** pruebas tempranas con `[earlydepthstencil]`; alfa constante sin color constante
  pone el factor a (a,a,a,a); las dos caras recortadas no dibujan.
- La memoria de subida tiene páginas de 16 MiB; lo que no cabe va a un búfer propio diferido.

### Comprobado en el PC

**El renderizado por franjas:** con los valores por defecto del PC, el juego dibuja la escena en
3 franjas (MSAA) y los renderizadores nativos (Vulkan y D3D12) solo muestran la primera en las
carreras. Android y la Switch fuerzan una sola; en el PC hay que arrancar con
`--nfsmw_render_sin_mosaico=true`. En la Xbox será el valor por defecto.

Vídeos de entrada, menús (iguales que con Vulkan) y una carrera rápida entera (coche, ciudad,
retrovisor, HUD) en la Intel UHD:

| | Swaps en 20 s | Anillo, dibujos (op 22) | Anillo, presentación (op 3C) |
|---|---|---|---|
| D3D12 | 1.172–1.200 (60 fps) | 600–720 ms/s | 200–260 ms/s |
| Vulkan | 1.200 (60 fps) | 248 ms/s | 600–670 ms/s |

- Capa de depuración: 0 mensajes. 0 dibujos rechazados en 4,2 millones; 49 programas, 101
  pipelines, 570 texturas (93 MB).
- Grabar un dibujo cuesta en D3D12 unas 2,5 veces más CPU que en Vulkan (que lleva meses de
  optimizaciones: memo de texturas por registro, encuadre por generación…); a cambio espera menos
  en la presentación. Es lo primero que mirar si en la consola el anillo no llega.
- Pendiente: el cielo diferido, la oclusión por GPU (la visibilidad del reflejo va por el modo
  seguro) y las máscaras de stencil de la cara trasera.

## Fase 5: caché de shaders y de pipelines

[`nfsmw_d3d12_cache.{h,cpp}`](../nativo/app/src/nfsmw_d3d12_cache.cpp), abiertas por `ContextoD3D12`
y usadas por los destinos (sus shaders y pipelines internos) y por los dibujos:

- **`nfsmw_d3d12_dxil.bin`, el DXIL.** Un archivo al que solo se añaden registros (`ND3X`, versión, y
  registros {clave, bytes, DXIL}), cada uno vaciado a disco al momento; al arrancar se lee entero.
  La clave es el XXH3 del **texto HLSL final** más los ajustes del compilador (perfil,
  especialización, versión de los argumentos), así que un cambio en el conversor o en las variantes
  da claves nuevas sin versionar nada: los registros viejos simplemente no se leen. Tope de 64 MB.
  El DXIL no depende de la GPU: **el archivo llenado jugando en el PC sirve en la consola.**
- **`nfsmw_d3d12_pipelines.bin`, una `ID3D12PipelineLibrary`.** Cada pipeline tiene un nombre
  estable: la clave de estado fijo con la huella del programa (XXH3 del DXIL de las dos etapas y del
  *input layout*) en vez de su id, que lleva un puntero. Se guarda (a un temporal y luego encima)
  cuando hay pipelines nuevos y no se ha creado ninguno en 3 s, y al destruir el contexto: en UWP el
  proceso puede morir al suspenderse sin pasar por el destructor. El blob es de esa GPU y ese driver:
  si no vale, la biblioteca empieza vacía. `CachePipelines::kVersion` hay que subirlo si cambia la
  firma raíz.
- La carpeta: la cvar `cache_root`; si no, `<user_data_root>/cache` (en UWP, `LocalState`: la
  carpeta del paquete es de solo lectura); si no, `cache/` junto al ejecutable.

Comprobado en el PC, matando el proceso al final (sin destructor), dos arranques hasta una carrera
rápida:

| | Programas | Shaders | Pipelines |
|---|---|---|---|
| Caché vacía | 48, en 1.902 ms | 80 con DXC | 99 creados (20–90 ms cada uno) |
| Caché llena | 46, en 246 ms | 73 de la caché, 8 con DXC (combinaciones nuevas) | 89 de la caché (0,1–0,2 ms), 6 creados |

Lo que queda por programa (0,3–2 ms) es SPIRV-Cross pasando a HLSL; se podría guardar también,
pero ya no da tirones. Ojo al probar en Windows: el tamaño que da el listado de una carpeta no se
actualiza mientras el archivo sigue abierto.

## Fase 6: la app UWP

`nativo/tools/compilar_uwp.bat` compila en `nativo/out/uwp` (CMake con `-DREXGLUE_PLATFORM_UWP=ON`,
entorno `vcvarsall x64 store`, `-march=btver2`, el Jaguar de la consola) y
`nativo/tools/empaquetar_uwp.ps1` arma el paquete.

### Cómo se enlaza

Con las cabeceras de escritorio y contra **`WindowsApp.lib`** (más `oldnames`) en vez de `kernel32`,
`user32`…, con `/APPCONTAINER` y el CRT de la Store (`vcruntime140_app`). Lo que la app llame y una
app UWP no pueda sale como símbolo sin resolver: con el SDK 10.0.26100 solo salieron dos
(`isatty` de FFmpeg, que está en `oldnames`, y `EnumProcessModules` del perfilador del PC). La
memoria (`CreateFileMapping`, `MapViewOfFile3`), las excepciones vectorizadas, `CreateFileW` y los
hilos se resuelven: **falta ver en tiempo de ejecución si el contenedor de la app los deja hacer.**

### Lo que cambia (`PARCHE LOCAL - UWP` en el SDK)

- **Sin SDL3**, como en la Switch (`REXGLUE_SIN_SDL`): `windowed_app_context_uwp` y `window_uwp`
  (el hilo de la interfaz duerme en `CoreDispatcher::ProcessEvents`; los demás hilos lo despiertan
  con un `RunAsync` vacío), superficie `CoreWindowSurface` y `D3D12Presenter` con
  `CreateSwapChainForCoreWindow`.
- **Punto de entrada** `windowed_app_main_uwp.cpp`: `CoreApplication` con una `IFrameworkView`
  (C++/WinRT), `SetDesiredBoundsMode(UseCoreWindow)` para usar la pantalla entera de la tele, y
  los argumentos montados ahí (ver abajo).
- **Audio** `xaudio2_audio_system.cpp` (una voz 5.1 en float por driver; cada búfer acabado
  devuelve un permiso al semáforo del juego) y, para las cinemáticas, las llamadas de
  `SDL_AudioStream` que usa el reproductor WMV3, sobre XAudio2 (`nfsmw_flujo_audio_uwp`).
- **Mando** por XInput importado de `xinputuap.lib` (sin el botón Guía: `XInputGetStateEx` no
  existe ahí).
- **D3D12** importado (`d3d12.lib`, `dxgi.lib`); `dxcompiler.dll` y `dxil.dll` del paquete con
  `LoadPackagedLibrary`.
- **Compilación:** sin las herramientas del PC (un `rexglue.exe` de contenedor no arranca fuera
  de un paquete): las fuentes generadas las pone la compilación Win32. Salida del SDK en
  `sdk/out/uwp-amd64`, no en la de Win32. Sin el plugin de la GPU emulada.
- **La app**: `nfsmw_renderizador = nativo`, `nfsmw_nativo_api = d3d12` y
  `nfsmw_render_sin_mosaico = true` por defecto; ni `gpu_plugin` ni `mnk_mode`; partidas y
  `nfsmw.toml` en `LocalState`.

### Rutas y argumentos

Una app UWP no tiene línea de comandos y solo puede escribir en su `LocalState`
(`%LOCALAPPDATA%\Packages\NFSMWRecompiled.Nativo_<id>\LocalState` en el PC; en la consola, con el
explorador de archivos del Device Portal). El punto de entrada pasa:

```
--user_data_root=<LocalState>  --cache_root=<LocalState>\cache  --log_file=<LocalState>\rex.log
--game_data_root=<LocalState>\game_root        (si existe esa carpeta)
```

y después las líneas de `<LocalState>\argumentos.txt` (una por línea; las vacías y las que empiezan
por `#` no cuentan), que ganan. **El juego va aparte:** la ISO (en un USB o con «Examinar…») o la
carpeta extraída en `LocalState\game_root`. La caché de DXIL llenada en el PC
(`nfsmw_d3d12_dxil.bin`) se puede copiar a `LocalState\cache`.

### El paquete

`empaquetar_uwp.ps1` deja en `out/uwp/paquete` el manifiesto (`nativo/uwp/AppxManifest.xml`),
`nfsmw.exe`, `rexruntime.dll`, `dxcompiler.dll`, `dxil.dll`, unos logotipos lisos que genera y
**`nfsmw_shaders.nfsp`**, copiada de `out/win` o de `out`.

La biblioteca va junto a `nfsmw.exe` porque ahí la busca primero el renderizador nativo. Así en la
consola no hay que subirla a `LocalState`; si está en los dos sitios, gana la del paquete. Comprobado
en el PC sin ninguna otra copia: la biblioteca carga y salen sus 152 shaders. Como sale de los datos
del juego, el `.msix` es para la consola propia, igual que el APK: no hay que repartirlo.
`-SinBiblioteca` la deja fuera.
Depende del marco `Microsoft.VCLibs.140.00` (x64), que tienen este PC y, casi seguro, la consola;
si el Device Portal dice que falta, hay que subir su `.appx` como dependencia (las Build Tools de
este PC solo traen el de ARM64).

- `-Registrar`: lo registra en este PC sin empaquetar (**hace falta el modo desarrollador de
  Windows**, ahora apagado) y se arranca desde Inicio.
- `-Firmar`: crea `out/uwp/nfsmw.msix` firmado con un certificado propio (`out/uwp/nfsmw.cer`,
  sujeto `CN=NFSMW-Recompiled`, el Publisher del manifiesto). En la consola: Device Portal → Add,
  el `.msix` y el `.cer`. Luego, en Dev Home, poner la app como **Game** para que tenga los recursos
  del modo juego (D3D12 por hardware; en modo app sale WARP).

### Probado en el PC

Registrada con `-Registrar` (modo desarrollador) y con el juego copiado a `LocalState\game_root`:
la app arranca en su CoreWindow, la cadena de intercambio de D3D12 funciona y se ven los vídeos
de entrada **con sonido por XAudio2** (también el de las cinemáticas, que en la versión Win32 de
este PC no sale). El contenedor deja hacer todo lo que el SDK necesita (mapeos de la memoria del
juego, excepciones, archivos en LocalState). La caché de DXIL copiada del PC se aprovecha (93
shaders) y la de pipelines se guarda en `LocalState\cache`. Sin errores en `rex.log`.

- **`-mno-sse4a`:** con `-march=btver2` solo, clang emitía `insertq` (SSE4a, que tiene el Jaguar
  pero no los Intel) y la app moría con 0xC000001D. Con `-mno-sse4a` el mismo binario vale para
  el PC y la consola.
- Sin mando no se puede pasar de los vídeos: en UWP no hay teclado (ni `mnk_mode`). Con un mando
  de Xbox conectado al PC, XInput debería verlo.
- El cierre de la app se ve en el Visor de eventos (Aplicación, «Application Error» y
  «MoAppCrash»), con el código de excepción y el desplazamiento dentro de `nfsmw.exe`.

### El lanzador (`nfsmw_lanzador_uwp.cpp`)

Antes de crear el runtime sale una pantalla de ImGui para elegir el juego y los ajustes gráficos.
`OnFinalizePaths` devuelve `nullopt` y el lanzador llama después a `resume(PathConfig)` con el
`game_data_root` elegido, en el hilo de la interfaz. Se maneja con ratón, teclado o mando.

**De dónde sale el juego** (una carpeta con `default.xex` o una ISO de Xbox 360):

- `LocalState` y lo que haya dentro (`game_root`, por ejemplo).
- **Unidades USB** (`KnownFolders::RemovableDevices`, con la capacidad `removableStorage` y la
  asociación de `.iso` del manifiesto). Es el camino de la consola, que no tiene
  `broadFileSystemAccess`.
- **«Examinar…»** (`FileOpenPicker` de `.iso`).
- Las letras de unidad, con las API `*FromApp`. En el PC solo funcionan si se da permiso en
  Configuración → Privacidad → Sistema de archivos (`broadFileSystemAccess`). Sin ese permiso sale
  un aviso de acceso denegado.

Una ISO elegida como `StorageFile` no se abre con `CreateFileW`. El lanzador guarda el
`StorageFile`, y con `rex::filesystem::SetUwpFileOpener` el SDK le pide un `HANDLE`
(`IStorageItemHandleAccess::Create`) cuando `CreateFile2FromAppW` falla. Esto vale para
`OpenUwpFile`, `UwpPathExists`, el mapeo de la imagen y `SetupVfs`. Antes de aceptar una ISO, el
lanzador comprueba la firma `MICROSOFT*XBOX*MEDIA` en las particiones habituales.

La elección queda en la `FutureAccessList` (token `juego`) y en `LocalState\lanzador.txt`, con las
líneas `juego=`, `token=` y `directo=`. Si «Arrancar directamente» está marcado, el juego arranca
solo a los 3 s, salvo que se toque algo.

**Gráficos:** combos con la resolución interna, el límite de fps, el antialiasing, el resplandor
del cielo, el tratamiento visual, el posproceso, la escala de las sombras, el anisotrópico y la
proporción 21:9. «Jugar» los guarda en `nfsmw.toml`. «Todos los ajustes…» abre el diálogo
completo del SDK.

**Mando en la consola:** los botones llegan como `KeyDown` de la `CoreWindow` con los
`VirtualKey::Gamepad*` y se traducen así:

| Mando | Tecla |
|---|---|
| Cruceta / stick izquierdo | flechas |
| A | Espacio |
| B | Escape (subir de carpeta) |
| LB / RB | cambiar de pestaña |
| View + Menu | F4 |

`BackRequested` se marca como atendido para que B no cierre la app.

**Cambios en el SDK que hicieron falta:**

- `window_uwp` y `windowed_app_context_uwp` pasan el puntero (posición × escala de la pantalla),
  la rueda, las teclas y los caracteres a los `On*` de `Window`.
- `presenter.cpp` no pintaba desde el hilo de la interfaz porque buscaba el monitor con
  `MonitorFromWindow`, y una `CoreWindow` no tiene HWND. Además, `IDXGIOutput::WaitForVBlank`
  vuelve enseguida en UWP (1700 fps medidos, 1,3 núcleos). En UWP se considera que la superficie
  siempre está en un monitor y el ritmo lo marca un limitador de 60 Hz con `sleep_until`. Gasta
  un 5 % de la CPU.
- ImGui 1.92 no hacía caso del clic en las pestañas de un `TabBar` en UWP. Por eso las dos pestañas
  son botones.

**Paquete:** el manifiesto cambió (capacidades y asociación de `.iso`), y en modo desarrollador un
paquete con la misma versión no se vuelve a registrar (0x80073CFB). Por eso `empaquetar_uwp.ps1`
calcula la versión como `0.1.<días desde 2026-01-01>.<minuto del día>` si no se le pasa
`-Version`. **No desinstalar el paquete:** se borraría `LocalState`, con el juego de pruebas.

**Probado en el PC:**

- La fuente es Segoe UI y responden el ratón, el teclado y los combos.
- «Jugar» con `LocalState\game_root` arranca el juego: se ven los vídeos y quedan escritos
  `lanzador.txt` y `nfsmw.toml`.
- «Examinar…» con la ISO de otro juego de 360 en `D:` la reconoce («imagen de Xbox 360, 7.30 GB»).
  Así queda probado el camino `StorageFile` → `HANDLE`, que es el mismo de un USB en la consola.
- **La ISO de NFS MW** (fuera de `LocalState`, elegida con «Examinar…») arranca el juego: el SDK
  monta la imagen con el `HANDLE` del `StorageFile` y se ven los vídeos de entrada, sin errores en
  `rex.log`. Al volver a abrir la app sigue elegida (`FutureAccessList`).

**Sin probar:** un USB de verdad, el mando y la consola.

### Solo funciones del conjunto UWP

Con cabeceras de escritorio, el enlazador resolvía en silencio funciones que una app UWP no tiene
(con una biblioteca por defecto como `user32.lib`). En el PC funcionan, pero en la Xbox la DLL no
cargaría. `rexruntime.dll` importaba estas, y se cambiaron (`PARCHE LOCAL - UWP`):

| Función | Quién | En UWP |
|---|---|---|
| Portapapeles (`USER32`), `Imm*` (`IMM32`), `ShellExecuteW` (`SHELL32`) | ImGui | `IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS`, `..._IME_FUNCTIONS` y `IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` (sin portapapeles en ImGui) |
| `ConvertThreadToFiber`, `CreateFiber` | `fiber_win32.cpp` | las variantes `Ex`, iguales en el PC |
| `PulseEvent` | `threading_win.cpp` | `SetEvent` + `ResetEvent` |
| `RemoveVectoredContinueHandler` | `exception_handler_win.cpp` | fuera (nunca se instala uno) |
| `GetClientRect` | `surface_win.cpp` | sin superficie HWND en UWP |
| `SHGetKnownFolderPath` | `GetUserFolder` | `ApplicationData::LocalFolder` |
| `MessageBoxW` | `ShowSimpleMessageBox` | solo `rex.log` y `OutputDebugString` |

`WS2_32` sigue importado por ordinal, pero `WindowsApp.lib` también lo hace así. Las de
`dxcompiler.dll` y `dxil.dll` están dentro del conjunto UWP (solo ordinales de `OLEAUT32`).

### La ISO se lee, no se mapea

En la consola, el primer arranque desde una USB (exFAT, `E:\NFSMW.iso`) falló: «Disc image could not
be mapped» y la app se cerró. El lanzador sí había leído la imagen, pero el SDK mapeaba los 7,3 GB
enteros y la Xbox no lo permite (en el PC sí se podía). Ahora, en UWP, `DiscImageDevice` sigue el
mismo camino que en iOS (`REX_DISC_IMAGE_READS`):

- monta leyendo las tablas de carpetas;
- cada archivo se lee cuando el juego lo pide, con `ReadFile` y desplazamiento sobre el `HANDLE` de
  `OpenUwpFile` (que sirve desde varios hilos);
- `default.xex` va a un búfer.

Comprobado en el PC con la ISO: monta («Disc image read from the file, not mapped») y carga el XEX.
Con el mando virtual de pruebas (`nfsmw_prueba_botones` en `argumentos.txt`) pasa los vídeos y
llega al menú del modo carrera con su escena 3D, igual que con la carpeta extraída y que la versión
Win32 con la ISO mapeada.

**Un cierre que no se repitió.** La primera vuelta UWP con la ISO se cerró al cargar el menú. En el
log salieron un atasco del hilo de audio y «UWP: suspending»; en el Visor de eventos, dos
`LiveKernelEvent 141` (cuelgue de la GPU Intel) y luego `MoAppCrash` en `xaudio2_9.dll`. Las tres
vueltas siguientes (dos con la carpeta y una con la ISO) llegaron al menú sin fallos. Si vuelve a
pasar, hay que mirar primero esos eventos.

El adaptador en la consola se llama `SraKmd` (vendor 0x1414, device 0xD000): D3D12 por hardware, con
binding tier 3. Solo existe con la app en modo **Game**. En modo App, `D3D12CreateDevice` falla con
todos los adaptadores. Instalar una versión nueva desde el Device Portal vuelve a poner la app en App;
hay que cambiarlo en Dev Home (botón Menú, View details, App type) después de cada instalación. Si no
hay GPU por hardware, el provider registra cada adaptador (`D3D12 UWP: adaptador ...`) y un error que
dice qué cambiar. No usa nunca el adaptador por software.

**Dispositivo perdido al darle a Jugar (Xbox).** En modo Game, el launcher se pinta y la
ISO se monta. Pero cuando arranca el hilo del anillo, el dispositivo ya está perdido:
`CreatePipelineLibrary` devuelve 0x887a0005 (`DXGI_ERROR_DEVICE_REMOVED`, no «el driver no lo da») y
luego falla `CreateFence`. La app se cierra. En el PC no pasa. Para saber por qué, el provider ahora:

- activa DRED sin la capa de depuración (`d3d12_dred`, encendido por defecto en UWP);
- vigila la pérdida con una fence esperando a `UINT64_MAX`, que salta en cuanto se pierde el
  dispositivo, y lo registra en el momento;
- da `ReportDeviceRemoved(dónde)` con el motivo, las migas de DRED (las listas tienen nombre:
  `presenter pintado`, `presenter captura`, `nfsmw anillo`; la cola se llama `directa`) y el fallo de
  página con las asignaciones cercanas.

En el log son las líneas `D3D12 removed`.

Con eso salió la causa: `0x887a0020 DRIVER_INTERNAL_ERROR`, sin ninguna lista a medias y sin fallo de
página, 2 ms después de abrir la caché de DXIL. Lo único que toca la GPU entre medias es
`CreatePipelineLibrary(nullptr, 0)`. El driver de la consola no se limita a fallar esa llamada: pierde
la GPU. Arreglo en `CachePipelines::Iniciar`:

- primero pregunta `D3D12_FEATURE_SHADER_CACHE` (`D3D12_SHADER_CACHE_SUPPORT_LIBRARY`);
- con el adaptador SraKmd (0x1414:0xD000) no la pide nunca;
- `nfsmw_d3d12_biblioteca_pipelines = false` la apaga a mano.

En la consola los pipelines se crean en cada arranque; la caché de DXIL sigue funcionando.

**Color de prueba en la consola (siguiente paso, sin confirmar).** Con la caché de pipelines quitada,
el juego corre entero (vídeos, audio, anillo), pero falla `CreateComputePipelineState` del shader de
salida (C2). Sin destinos nativos solo queda el color de prueba. DXC compila sin errores. Según
Walbourn, D3D12 en modo Game en la One admite SM 5.1 y 6.4, así que DXIL vale. Sospecha: DXIL sin
firmar. `dxcompiler.dll` abre `dxil.dll` con su propio `LoadLibraryW`, que dentro de una app puede no
mirar en el paquete. Cambios:

- el provider (UWP) y `CompiladorDxil::Iniciar` cargan antes `dxil.dll` con `LoadPackagedLibrary`;
- `DxilFirmado` mira el resumen de 16 bytes del contenedor; `CacheDxil::Guardar` no guarda DXIL sin
  firmar y avisa una vez;
- `kVersionDxil` = 2;
- el fallo del pipeline de salida registra el HRESULT y si el DXIL va firmado;
- el provider registra el shader model más alto y la versión de firma raíz (en el PC: 6.5 y 1.1).

Resultado en la consola: `dxil.dll` cargada y DXIL **firmado**, y aun así `0x80004005`. El driver
dice **shader model 5.1 como mucho** (firma raíz 1.1): esta One en UWP no acepta DXIL. No llega al 6.4
que cita Walbourn. Solución: **DXBC con FXC** cuando el driver no llega al 6.0.

- `ContextoD3D12::dxbc()`: `CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL)` por debajo de 6.0, o
  `nfsmw_d3d12_dxbc = true` para probarlo en el PC.
- `CompiladorDxil::IniciarFxc` carga `d3dcompiler_47.dll` (en el paquete, del Redist\D3D del SDK;
  `D3DCompile` está en WindowsApp.lib). `CompilarEtapa` compila `vs_5_1`/`ps_5_1`/`cs_5_1` con
  `D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES` (montones de texturas sin límite) y nivel 3.
- SPIRV-Cross escribe HLSL de shader model 5.1 (`ConvertirAHlsl(..., sm51)`). Los shaders escritos a
  mano (salida, copias, profundidad) valen tal cual.
- Las claves de la caché llevan `dxbc`, así que DXIL y DXBC no se mezclan.

Probado en el PC con `--nfsmw_d3d12_dxbc=true`: FXC compila los 216 shaders del juego y los 5 propios
sin errores, todos los pipelines se crean y se ve el menú principal igual que con DXIL. En la consola,
FXC en los Jaguar será lento la primera vez; la caché de DXIL/DXBC
(`LocalState\cache\nfsmw_d3d12_dxil.bin`) lo guarda para los arranques siguientes.

**Semilla de la caché en el paquete.** Para que la consola no compile nada con FXC,
`CacheDxil::Iniciar` también lee `nfsmw_d3d12_semilla.bin` junto a `nfsmw.exe`. Es del mismo formato
que la caché, se lee sin escribirla, y sus registros solo se usan si la clave coincide. Así vale
aunque la consola ya tenga su propia caché. `empaquetar_uwp.ps1` la mete en el paquete desde
`out/uwp/nfsmw_d3d12_semilla.bin` (`-SinSemilla` la deja fuera).

Para rellenarla en el PC:

1. borrar `LocalState\cache\nfsmw_d3d12_dxil.bin`;
2. arrancar con `--nfsmw_d3d12_dxbc=true`;
3. recorrer los menús y una carrera rápida (mando virtual: `40:derecha,42:derecha,46:a,52:a,58:a`
   tras llegar al menú, más `--nfsmw_prueba_ia_conduce=true` para que conduzca la IA);
4. copiar el fichero.

La de ahora pesa 441 KB y tiene 101 shaders: menús, carrera Sprint por la ciudad, HUD, retrovisor y
pantalla de resultados. Comprobado: con la caché de `LocalState` vacía, esa vuelta entera no compiló
ninguno (el fichero se quedó en la cabecera, 8 bytes). Las claves llevan el texto HLSL, así que si
cambia el conversor, la biblioteca o los shaders propios, hay que rellenarla otra vez. Lo que no
esté en ella (otros coches, otras zonas, efectos raros) se compila en la consola y se guarda en su
caché.

### Marcador de fps y frametime (`nfsmw_marcador_fps.cpp`)

Es un recuadro en la esquina superior izquierda, a un 3 % del borde por el sobrebarrido de las teles.
Muestra:

- los fps, en verde, amarillo o rojo según el límite de `nfsmw_limite_fps`;
- el frametime medio del último segundo, el máximo y el «1 % bajo»;
- una gráfica de los últimos 120 fotogramas con una raya en el frametime objetivo.

Mide los fotogramas **del juego**: en cada `Swap` se guarda el instante en un anillo de 256
(`g_nfsmw_instantes_fotograma`, junto a `g_nfsmw_fotogramas_juego`). No mide los repintados de la
interfaz. Las cifras cambian dos veces por segundo y la gráfica en cada repintado. El «1 % bajo»
abarca los 255 fotogramas guardados e incluye las pausas de carga de hasta 5 s.

Se enciende con `nfsmw_marcador_fps` (casilla en Gráficos del lanzador). Mientras se juega, se abre
y se cierra con **F2**, o con **Vista + X** en el mando (`windowed_app_context_uwp` lo convierte en
F2). F2 no guarda nada. Funciona en cualquier plataforma con dibujante de ImGui, y viene apagado
por defecto: con él abierto, el hilo de la interfaz pinta una ventana más en cada repintado.

### `nfsmw.toml` se perdía en cada arranque

`SerializeToTOML` del SDK escribía los textos entre comillas tal cual. En UWP se guardan las rutas
de los argumentos (`C:\Users\...`), y en TOML `\U` empieza una secuencia de escape. Así, el
archivo entero fallaba al leerse en el siguiente arranque. El error pasa antes de que exista el log,
así que no se veía, y todos los ajustes volvían a sus valores por defecto. Ahora los textos se
escapan (`PARCHE LOCAL - TOML strings` en `cvar.cpp`). En el PC pasaba igual si se guardaba con F4
una ruta con barras invertidas.

**`empaquetar_uwp.ps1` lo comprueba en cada paquete.** Cada función que `nfsmw.exe` o
`rexruntime.dll` importan por nombre tiene que estar en `WindowsApp.lib`, y los ordinales solo valen
de `WS2_32` y `OLEAUT32`. Si no se cumple, el script se para con la lista.

## FSR 1.0 y CAS en el presentador

El presentador D3D12 del SDK ya traía AMD FSR 1.0 (EASU + RCAS) y CAS, con los shaders
precompilados a DXBC 5.1 en `sdk/src/ui/shaders/bytecode/d3d12_5_1`. Por eso valen en la consola,
que solo acepta SM 5.1. Estaban apagados porque iban bajo `REX_HAS_FIDELITYFX_SDK`, y ese símbolo
solo existía cuando se bajaba el SDK de FidelityFX, cosa que no se hacía en Windows ni en UWP.

Ese símbolo no protege nada que use el SDK: FSR 2/3, lo único que llama a `ffx*`, va bajo
`REX_HAS_FIDELITYFX_RUNTIME`. Ahora `sdk/src/ui/CMakeLists.txt` define `REX_HAS_FIDELITYFX_SDK`
siempre, y como `PUBLIC`, para que la app vea la misma estructura de `Presenter` que `rexui`.
Con esto, `present_effect` acepta `bilinear`, `cas`, `fsr` y `gsr`. En D3D12, `gsr` se pinta como
`fsr`. `fsr2` y `fsr3` siguen necesitando el runtime.

- El presentador escribe la cadena de efectos cada vez que cambia, por ejemplo
  `D3D12Presenter: efectos de salida [FSR EASU > FSR RCAS] 1024x576 -> 1920x1080`. Si falta un
  pipeline lo dice («FALTA un pipeline: no se pinta»): en ese caso la pantalla se queda en negro.
- El lanzador UWP ofrece «Escalado» (Bilineal / AMD FSR 1.0 / AMD CAS) y «Nitidez de FSR»
  (`present_fsr_sharpness_reduction`).
- El presentador lee esos cvars una sola vez, al crearse, y en UWP ya existe porque pinta el
  lanzador. Por eso, al pulsar Jugar, la app llama a
  `Presenter::ReloadGuestOutputPaintConfigFromCVars()` a través de `ImGuiDrawer::presenter()`
  (las dos son `PARCHE LOCAL`).
- FSR solo agranda cuando la resolución interna es menor que la de salida (1280x720 o 1024x576 en
  una tele 1080p). Con 1920x1080 en una tele 1080p, solo actúa RCAS.

Probado en el PC (`--present_effect=fsr --nfsmw_resolucion_interna=1024x576`, pantalla completa
1920x1080): la cadena es EASU > RCAS y no falta ningún pipeline. En la consola está sin probar.

## CPU y GPU en el marcador

`nfsmw_marcador_cpu_gpu` (activado por defecto; en el lanzador, «CPU y GPU en el marcador») añade
al marcador de FPS ([`nfsmw_carga.{h,cpp}`](../nativo/app/src/nfsmw_carga.cpp)):

- **CPU del proceso**: porcentaje de todos los núcleos y núcleos equivalentes («0,7 de 8»). Sale de
  `GetProcessTimes`; en Linux/Android, de `CLOCK_PROCESS_CPUTIME_ID`.
- **Los 3 hilos más cargados**, en porcentaje de *un* núcleo, con su nombre. En Windows/UWP se leen
  con Toolhelp, `GetThreadTimes` y `GetThreadDescription`, que están todas en WindowsApp.lib; en
  Linux/Android, de `/proc/self/task`. Un hilo cerca del 100 % es el que limita los FPS aunque el
  total sea bajo. El hilo de la interfaz sale como «interfaz (pinta el marcador)».
- **GPU**: porcentaje del tiempo ocupada y ms por fotograma. La medida sale de marcas de tiempo al
  principio y al final de cada envío del anillo (`ContextoD3D12::Abrir/Enviar/LeerMarcas`; en
  Vulkan, `CompletarUna`), y los solapes se cuentan una sola vez. No cuenta la pasada del
  presentador (salida, FSR, ImGui) ni los vídeos. GLES no mide la GPU.

Se mide cada 0,5 s en el hilo de la interfaz. La resolución es el *tick* del planificador (15,6 ms
en Windows): un hilo puede variar unos pocos puntos.

Visto en el PC (Intel UHD, menú): 60 fps, CPU 9 % (0,7 de 8 núcleos), anillo 22 %, GPU 68 %
(11,4 ms por fotograma).

### Registro de carga y el log de la consola en directo

`nfsmw_log_carga_s` (en UWP, 10 por defecto; en el resto, 0) hace que un hilo propio («registro de
carga») escriba cada N segundos una línea así:

```
[carga] 59.8 fps | CPU 15 % (1.2 de 8 nucleos) | GPU 79 % 13.2 ms/fotograma | hilos: 44 % GPU anillo nativo (F800001C), 32 % XThread1FAC (F800002C), 27 % interfaz, ...
```

El registro y el marcador miden por separado: cada uno tiene su `carga::Medidor`. El hilo de la
interfaz se llama «interfaz» (`NombrarHiloActual` en `OnCreateDialogs`).

[`nativo/tools/xbox_log.ps1`](../nativo/tools/xbox_log.ps1) sigue el `rex.log` de la consola desde
el PC mientras se juega. Usa la API REST del Device Portal: busca el paquete en
`/api/app/packagemanager/packages` y descarga el registro de `/api/filesystem/apps/file`, en
`LocalAppData` → `\LocalState`. Opciones: `-Filtro "carga|ERROR"` filtra líneas, `-Guardar`
guarda una copia, y `-Usuario`/`-Clave` sirven si el portal pide credenciales. El juego vuelca
el registro cada segundo. Sin probar contra la consola.
