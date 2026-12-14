// nfsmw - the texts of the UWP launcher: see nfsmw_textos_uwp.h.

#include "nfsmw_textos_uwp.h"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <utility>
#include <cwchar>

#include <windows.h>

#include <unknwn.h>  // before winrt/base.h
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.UserProfile.h>

namespace nfsmw::textos {

namespace {

// French puts a no-break space before : ; ? ! and inside « » (ImGui does not wrap lines there).
#define NB " "

struct Fila {
  Id id;
  // es, en, pt, it, de, fr, pl, ja, ko, zh-TW: the order of Idioma.
  const char* t[kNumIdiomas];
};

constexpr Fila kFilas[] = {
    // ---- Header and language ----
    {Id::kMotorNativo,
     {"Motor nativo", "Native engine", "Motor nativo", "Motore nativo", "Native Engine", "Moteur natif",
      "Silnik natywny", "ネイティブエンジン", "네이티브 엔진", "原生引擎"}},
    {Id::kVersion,
     {"versión {0}", "version {0}", "versão {0}", "versione {0}", "Version {0}", "version {0}", "wersja {0}",
      "バージョン {0}", "버전 {0}", "版本 {0}"}},
    {Id::kIdioma, {"Idioma", "Language", "Idioma", "Lingua", "Sprache", "Langue", "Język", "言語", "언어", "語言"}},
    {Id::kIdiomaAuto,
     {"Automático (idioma de la consola)", "Automatic (console language)", "Automático (idioma do console)",
      "Automatica (lingua della console)", "Automatisch (Sprache der Konsole)", "Automatique (langue de la console)",
      "Automatyczny (język konsoli)", "自動（本体の言語）", "자동 (본체 언어)", "自動（主機語言）"}},

    // ---- The game and Jugar ----
    {Id::kJuego, {"JUEGO", "GAME", "JOGO", "GIOCO", "SPIEL", "JEU", "GRA", "ゲーム", "게임", "遊戲"}},
    {Id::kNingunJuego,
     {"Ninguno elegido: búscalo abajo, en un USB o en la carpeta de la app.",
      "None chosen: look for it below, on a USB drive or in the app's folder.",
      "Nenhum escolhido: procure abaixo, em um USB ou na pasta do app.",
      "Nessuno scelto: cercalo qui sotto, su una chiavetta USB o nella cartella dell'app.",
      "Keins ausgewählt: Suche es unten, auf einem USB-Laufwerk oder im Ordner der App.",
      "Aucun choisi" NB ": cherchez-le ci-dessous, sur une clé USB ou dans le dossier de l'appli.",
      "Nic nie wybrano: znajdź grę poniżej, na dysku USB lub w folderze aplikacji.",
      "未選択です。下の一覧の USB またはアプリのフォルダーから探してください。",
      "선택된 게임이 없습니다. 아래에서 USB나 앱 폴더를 찾아보세요.",
      "尚未選擇：請在下方的 USB 或應用程式資料夾中尋找。"}},
    {Id::kComprobandoPermiso,
     {"Comprobando el permiso guardado...", "Checking the saved permission...", "Verificando a permissão salva...",
      "Controllo del permesso salvato...", "Gespeicherte Berechtigung wird geprüft...",
      "Vérification de l'autorisation enregistrée...", "Sprawdzanie zapisanego uprawnienia...",
      "保存済みのアクセス許可を確認しています...", "저장된 권한을 확인하는 중...", "正在檢查已儲存的權限..."}},
    {Id::kJugar,
     {"JUGAR", "PLAY", "JOGAR", "GIOCA", "SPIELEN", "JOUER", "GRAJ", "プレイ", "플레이", "開始遊戲"}},
    {Id::kExaminar,
     {"Examinar...", "Browse...", "Procurar...", "Sfoglia...", "Durchsuchen...", "Parcourir...", "Przeglądaj...",
      "参照...", "찾아보기...", "瀏覽..."}},
    {Id::kArrancarDirecto,
     {"Arrancar directamente la próxima vez", "Start straight away next time", "Iniciar direto da próxima vez",
      "Avvia direttamente la prossima volta", "Beim nächsten Mal direkt starten",
      "Démarrer directement la prochaine fois", "Następnym razem uruchom od razu", "次回はすぐに起動する",
      "다음에는 바로 시작", "下次直接啟動"}},
    {Id::kArrancandoEn,
     {"Arrancando en {0} s... pulsa cualquier tecla o botón para quedarte aquí.",
      "Starting in {0} s... press any key or button to stay here.",
      "Iniciando em {0} s... pressione qualquer tecla ou botão para ficar aqui.",
      "Avvio tra {0} s... premi un tasto o un pulsante per restare qui.",
      "Start in {0} s... Drücke eine beliebige Taste, um hierzubleiben.",
      "Démarrage dans {0}" NB "s... appuyez sur une touche ou un bouton pour rester ici.",
      "Uruchamianie za {0} s... naciśnij dowolny klawisz lub przycisk, aby tu zostać.",
      "{0} 秒後に起動します... ここに留まるには、いずれかのキーかボタンを押してください。",
      "{0}초 후에 시작합니다... 여기 머무르려면 아무 키나 버튼을 누르세요.",
      "{0} 秒後啟動...按任意鍵或按鈕即可留在這裡。"}},
    {Id::kInfoNoSeEncuentra,
     {"no se encuentra o no hay permiso para leerlo", "not found, or no permission to read it",
      "não encontrado ou sem permissão para lê-lo", "non trovato o senza permesso di lettura",
      "nicht gefunden oder keine Leseberechtigung", "introuvable ou sans autorisation de lecture",
      "nie znaleziono lub brak uprawnień do odczytu", "見つからないか、読み取る権限がありません",
      "찾을 수 없거나 읽을 권한이 없습니다", "找不到，或沒有讀取權限"}},
    {Id::kInfoCarpetaJuego,
     {"carpeta con el juego extraído", "folder with the extracted game", "pasta com o jogo extraído",
      "cartella con il gioco estratto", "Ordner mit dem entpackten Spiel", "dossier avec le jeu extrait",
      "folder z rozpakowaną grą", "展開済みゲームのフォルダー", "압축 해제된 게임 폴더", "含已解壓遊戲的資料夾"}},
    {Id::kInfoSinXex,
     {"esta carpeta no tiene default.xex", "this folder has no default.xex", "esta pasta não tem default.xex",
      "questa cartella non contiene default.xex", "dieser Ordner enthält keine default.xex",
      "ce dossier ne contient pas default.xex", "ten folder nie zawiera pliku default.xex",
      "このフォルダーには default.xex がありません", "이 폴더에 default.xex가 없습니다", "此資料夾沒有 default.xex"}},
    {Id::kInfoImagen,
     {"imagen de Xbox 360, {0}", "Xbox 360 disc image, {0}", "imagem de Xbox 360, {0}", "immagine Xbox 360, {0}",
      "Xbox-360-Image, {0}", "image Xbox 360, {0}", "obraz Xbox 360, {0}", "Xbox 360 のディスクイメージ、{0}",
      "Xbox 360 디스크 이미지, {0}", "Xbox 360 光碟映像檔，{0}"}},
    {Id::kInfoNoEsImagen,
     {"no es una imagen de disco de Xbox 360 (sin cabecera GDFX)", "not an Xbox 360 disc image (no GDFX header)",
      "não é uma imagem de disco de Xbox 360 (sem cabeçalho GDFX)",
      "non è un'immagine disco Xbox 360 (manca l'intestazione GDFX)", "kein Xbox-360-Disc-Image (kein GDFX-Header)",
      "pas une image disque Xbox 360 (pas d'en-tête GDFX)", "to nie jest obraz płyty Xbox 360 (brak nagłówka GDFX)",
      "Xbox 360 のディスクイメージではありません（GDFX ヘッダーなし）",
      "Xbox 360 디스크 이미지가 아닙니다 (GDFX 헤더 없음)", "不是 Xbox 360 光碟映像檔（沒有 GDFX 標頭）"}},
    {Id::kInfoNoSeAbre,
     {"no se puede abrir: sin permiso para leerla", "can't be opened: no permission to read it",
      "não pode ser aberta: sem permissão para lê-la", "impossibile aprirla: nessun permesso di lettura",
      "lässt sich nicht öffnen: keine Leseberechtigung", "impossible de l'ouvrir" NB ": pas d'autorisation de lecture",
      "nie można otworzyć: brak uprawnień do odczytu", "開けません: 読み取る権限がありません",
      "열 수 없습니다: 읽을 권한이 없습니다", "無法開啟：沒有讀取權限"}},

    // ---- Tabs and footer ----
    {Id::kPestanaJuego,
     {"Elegir juego", "Choose game", "Escolher jogo", "Scegli gioco", "Spiel wählen", "Choisir le jeu", "Wybierz grę",
      "ゲームを選ぶ", "게임 선택", "選擇遊戲"}},
    {Id::kPestanaGraficos,
     {"Gráficos", "Graphics", "Gráficos", "Grafica", "Grafik", "Graphismes", "Grafika", "グラフィック", "그래픽", "圖形"}},
    {Id::kPestanaPartidas,
     {"Partidas", "Saves", "Jogos salvos", "Salvataggi", "Spielstände", "Sauvegardes", "Zapisy", "セーブデータ",
      "저장 데이터", "存檔"}},
    {Id::kAyudaPie,
     {"Mando: cruceta y A; B atrás; LB/RB cambian de pestaña.   Teclado: flechas, Espacio, Esc.   El juego en USB: "
      ".iso en una unidad NTFS o exFAT.",
      "Controller: D-pad and A; B back; LB/RB switch tabs.   Keyboard: arrows, Space, Esc.   The game on USB: an "
      ".iso on an NTFS or exFAT drive.",
      "Controle: direcional e A; B volta; LB/RB trocam de aba.   Teclado: setas, Espaço, Esc.   O jogo no USB: .iso "
      "em uma unidade NTFS ou exFAT.",
      "Controller: croce direzionale e A; B indietro; LB/RB cambiano scheda.   Tastiera: frecce, Spazio, Esc.   Il "
      "gioco su USB: .iso su un'unità NTFS o exFAT.",
      "Controller: Steuerkreuz und A; B zurück; LB/RB wechseln den Tab.   Tastatur: Pfeile, Leertaste, Esc.   Das "
      "Spiel auf USB: .iso auf einem NTFS- oder exFAT-Laufwerk.",
      "Manette" NB ": croix directionnelle et A" NB "; B retour" NB "; LB/RB changent d'onglet.   Clavier" NB
      ": flèches, Espace, Échap.   Le jeu sur USB" NB ": .iso sur un lecteur NTFS ou exFAT.",
      "Pad: krzyżak i A; B wstecz; LB/RB zmieniają kartę.   Klawiatura: strzałki, Spacja, Esc.   Gra na USB: .iso "
      "na dysku NTFS lub exFAT.",
      "コントローラー: 十字ボタンと A、B で戻る、LB/RB でタブ切り替え。   キーボード: 矢印、Space、Esc。   USB "
      "のゲーム: NTFS か exFAT のドライブに .iso を置きます。",
      "컨트롤러: 방향 패드와 A, B 뒤로, LB/RB 탭 전환.   키보드: 화살표, Space, Esc.   USB의 게임: NTFS 또는 exFAT "
      "드라이브의 .iso.",
      "控制器：方向鍵與 A；B 返回；LB/RB 切換分頁。   鍵盤：方向鍵、空白鍵、Esc。   USB 上的遊戲：NTFS 或 exFAT "
      "磁碟機上的 .iso。"}},

    // ---- Game browser ----
    {Id::kUnidades,
     {"Unidades", "Drives", "Unidades", "Unità", "Laufwerke", "Lecteurs", "Dyski", "ドライブ", "드라이브", "磁碟機"}},
    {Id::kSubir,
     {"< Subir", "< Up", "< Subir", "< Su", "< Nach oben", "< Remonter", "< W górę", "< 上へ", "< 위로", "< 上一層"}},
    {Id::kEligeUnidad,
     {"Elige una unidad", "Choose a drive", "Escolha uma unidade", "Scegli un'unità", "Wähle ein Laufwerk",
      "Choisissez un lecteur", "Wybierz dysk", "ドライブを選んでください", "드라이브를 선택하세요", "選擇磁碟機"}},
    {Id::kUsarCarpeta,
     {"Usar esta carpeta (juego extraído)", "Use this folder (extracted game)", "Usar esta pasta (jogo extraído)",
      "Usa questa cartella (gioco estratto)", "Diesen Ordner verwenden (entpacktes Spiel)",
      "Utiliser ce dossier (jeu extrait)", "Użyj tego folderu (rozpakowana gra)",
      "このフォルダーを使う（展開済みゲーム）", "이 폴더 사용 (압축 해제된 게임)", "使用此資料夾（已解壓的遊戲）"}},
    {Id::kLeyendo,
     {"Leyendo...", "Reading...", "Lendo...", "Lettura...", "Wird gelesen...", "Lecture...", "Wczytywanie...",
      "読み込み中...", "읽는 중...", "讀取中..."}},
    {Id::kCarpetaVacia,
     {"No hay carpetas ni imágenes .iso aquí.", "No folders or .iso images here.",
      "Não há pastas nem imagens .iso aqui.", "Nessuna cartella o immagine .iso qui.",
      "Hier gibt es keine Ordner oder .iso-Images.", "Aucun dossier ni image .iso ici.",
      "Brak tu folderów i obrazów .iso.", "ここにはフォルダーも .iso イメージもありません。",
      "여기에는 폴더나 .iso 이미지가 없습니다.", "這裡沒有資料夾或 .iso 映像檔。"}},
    {Id::kEtiquetaUnidad,
     {"[unidad]", "[drive]", "[unidade]", "[unità]", "[Laufwerk]", "[lecteur]", "[dysk]", "[ドライブ]", "[드라이브]",
      "[磁碟機]"}},
    {Id::kEtiquetaCarpeta,
     {"[carpeta]", "[folder]", "[pasta]", "[cartella]", "[Ordner]", "[dossier]", "[folder]", "[フォルダー]", "[폴더]",
      "[資料夾]"}},
    {Id::kJuegoExtraido,
     {"(juego extraído)", "(extracted game)", "(jogo extraído)", "(gioco estratto)", "(entpacktes Spiel)",
      "(jeu extrait)", "(rozpakowana gra)", "（展開済みゲーム）", "(압축 해제된 게임)", "（已解壓的遊戲）"}},
    {Id::kCarpetaApp,
     {"Carpeta de la app (LocalState)", "The app's folder (LocalState)", "Pasta do app (LocalState)",
      "Cartella dell'app (LocalState)", "Ordner der App (LocalState)", "Dossier de l'appli (LocalState)",
      "Folder aplikacji (LocalState)", "アプリのフォルダー（LocalState）", "앱 폴더 (LocalState)",
      "應用程式資料夾（LocalState）"}},
    {Id::kUnidadLetra,
     {"Unidad {0}", "Drive {0}", "Unidade {0}", "Unità {0}", "Laufwerk {0}", "Lecteur {0}", "Dysk {0}", "ドライブ {0}",
      "드라이브 {0}", "磁碟機 {0}"}},
    {Id::kNoSeLeeCarpeta,
     {"No se pudo leer la carpeta", "Couldn't read the folder", "Não foi possível ler a pasta",
      "Impossibile leggere la cartella", "Der Ordner konnte nicht gelesen werden", "Impossible de lire le dossier",
      "Nie udało się odczytać folderu", "フォルダーを読み込めませんでした", "폴더를 읽을 수 없습니다",
      "無法讀取資料夾"}},
    {Id::kSinPermisoCarpeta,
     {"Sin permiso para leer esta carpeta (error {0}). En el PC: Configuración > Privacidad y seguridad > Sistema de "
      "archivos, permitir a esta app. En la Xbox: entra por la unidad USB de la lista (no por la letra) o usa "
      "«Examinar».",
      "No permission to read this folder (error {0}). On a PC: Settings > Privacy & security > File system, allow "
      "this app. On the Xbox: go in through the USB drive in the list (not its letter) or use “Browse”.",
      "Sem permissão para ler esta pasta (erro {0}). No PC: Configurações > Privacidade e segurança > Sistema de "
      "arquivos, permita este app. No Xbox: entre pela unidade USB da lista (não pela letra) ou use “Procurar”.",
      "Nessun permesso per leggere questa cartella (errore {0}). Sul PC: Impostazioni > Privacy e sicurezza > File "
      "system, consenti a questa app. Su Xbox: entra dall'unità USB dell'elenco (non dalla lettera) o usa «Sfoglia».",
      "Keine Berechtigung, diesen Ordner zu lesen (Fehler {0}). Am PC: Einstellungen > Datenschutz und Sicherheit > "
      "Dateisystem, dieser App erlauben. Auf der Xbox: über das USB-Laufwerk in der Liste gehen (nicht über den "
      "Buchstaben) oder „Durchsuchen“ verwenden.",
      "Pas d'autorisation pour lire ce dossier (erreur {0}). Sur PC" NB ": Paramètres > Confidentialité et sécurité > "
      "Système de fichiers, autoriser cette appli. Sur Xbox" NB ": passez par la clé USB de la liste (pas par sa "
      "lettre) ou utilisez «" NB "Parcourir" NB "».",
      "Brak uprawnień do odczytu tego folderu (błąd {0}). Na PC: Ustawienia > Prywatność i zabezpieczenia > System "
      "plików, zezwól tej aplikacji. Na Xboksie: wejdź przez dysk USB z listy (nie przez literę) albo użyj "
      "„Przeglądaj”.",
      "このフォルダーを読む権限がありません（エラー {0}）。PC では「設定 > プライバシーとセキュリティ > ファイル "
      "システム」でこのアプリを許可してください。Xbox では、一覧の USB ドライブから（ドライブ文字ではなく）入るか、"
      "「参照」を使ってください。",
      "이 폴더를 읽을 권한이 없습니다 (오류 {0}). PC: 설정 > 개인 정보 및 보안 > 파일 시스템에서 이 앱을 "
      "허용하세요. Xbox: 목록의 USB 드라이브로(드라이브 문자 말고) 들어가거나 '찾아보기'를 사용하세요.",
      "沒有讀取此資料夾的權限（錯誤 {0}）。在 PC 上：到「設定 > 隱私權與安全性 > 檔案系統」允許此應用程式。在 Xbox "
      "上：請從清單中的 USB 磁碟機進入（不要用磁碟機代號），或使用「瀏覽」。"}},
    {Id::kSelectorNoDisponible,
     {"El selector de archivos no está disponible ({0})", "The file picker isn't available ({0})",
      "O seletor de arquivos não está disponível ({0})", "Il selettore di file non è disponibile ({0})",
      "Die Dateiauswahl ist nicht verfügbar ({0})", "Le sélecteur de fichiers n'est pas disponible ({0})",
      "Okno wyboru plików jest niedostępne ({0})", "ファイル選択画面を使えません（{0}）",
      "파일 선택기를 사용할 수 없습니다 ({0})", "無法使用檔案選擇器（{0}）"}},

    // ---- Graphics ----
    {Id::kAjResolucion,
     {"Resolución de render", "Render resolution", "Resolução de renderização", "Risoluzione di rendering",
      "Renderauflösung", "Résolution de rendu", "Rozdzielczość renderowania", "描画解像度", "렌더링 해상도",
      "渲染解析度"}},
    {Id::kAjResolucionAyuda,
     {"A la que dibuja el juego. Automática = 1920x1080. 1280x720 es la de la Xbox 360.",
      "What the game draws at. Automatic = 1920x1080. 1280x720 is the Xbox 360's.",
      "A resolução em que o jogo desenha. Automática = 1920x1080. 1280x720 é a do Xbox 360.",
      "Quella a cui disegna il gioco. Automatica = 1920x1080. 1280x720 è quella di Xbox 360.",
      "In dieser Auflösung zeichnet das Spiel. Automatisch = 1920x1080. 1280x720 ist die der Xbox 360.",
      "Celle à laquelle le jeu dessine. Automatique = 1920x1080. 1280x720 est celle de la Xbox 360.",
      "W tej rozdzielczości gra rysuje obraz. Automatyczna = 1920x1080. 1280x720 to rozdzielczość Xbox 360.",
      "ゲームが描画する解像度。自動 = 1920x1080。1280x720 は Xbox 360 と同じです。",
      "게임이 그리는 해상도입니다. 자동 = 1920x1080. 1280x720은 Xbox 360의 해상도입니다.",
      "遊戲繪製畫面的解析度。自動 = 1920x1080。1280x720 是 Xbox 360 的解析度。"}},
    {Id::kOpAutomatica,
     {"Automática (1920x1080)", "Automatic (1920x1080)", "Automática (1920x1080)", "Automatica (1920x1080)",
      "Automatisch (1920x1080)", "Automatique (1920x1080)", "Automatyczna (1920x1080)", "自動（1920x1080）",
      "자동 (1920x1080)", "自動（1920x1080）"}},
    {Id::kOpMasRapida,
     {"1024x576 (más rápida)", "1024x576 (faster)", "1024x576 (mais rápida)", "1024x576 (più veloce)",
      "1024x576 (schneller)", "1024x576 (plus rapide)", "1024x576 (szybsza)", "1024x576（高速）", "1024x576 (더 빠름)",
      "1024x576（較快）"}},
    {Id::kAjEscalado,
     {"Escalado a la pantalla", "Scaling to the screen", "Escala para a tela", "Scalatura allo schermo",
      "Skalierung auf den Bildschirm", "Mise à l'échelle de l'écran", "Skalowanie do ekranu", "画面へのスケーリング",
      "화면 스케일링", "縮放到螢幕"}},
    {Id::kAjEscaladoAyuda,
     {"Cómo se agranda la imagen a la pantalla. FSR 1.0 da más nitidez si la resolución de render es menor que la de "
      "la tele (1280x720 o 1024x576 en una tele 1080p).",
      "How the image is enlarged to the screen. FSR 1.0 gives more sharpness when the render resolution is below the "
      "TV's (1280x720 or 1024x576 on a 1080p TV).",
      "Como a imagem é ampliada para a tela. O FSR 1.0 dá mais nitidez se a resolução de renderização for menor que a "
      "da TV (1280x720 ou 1024x576 em uma TV 1080p).",
      "Come l'immagine viene ingrandita sullo schermo. FSR 1.0 dà più nitidezza se la risoluzione di rendering è "
      "inferiore a quella della TV (1280x720 o 1024x576 su una TV 1080p).",
      "Wie das Bild auf den Bildschirm vergrößert wird. FSR 1.0 bringt mehr Schärfe, wenn die Renderauflösung unter "
      "der des Fernsehers liegt (1280x720 oder 1024x576 an einem 1080p-Fernseher).",
      "Comment l'image est agrandie à l'écran. FSR 1.0 donne plus de netteté si la résolution de rendu est inférieure "
      "à celle de la télé (1280x720 ou 1024x576 sur une télé 1080p).",
      "Jak obraz jest powiększany do ekranu. FSR 1.0 daje więcej ostrości, gdy rozdzielczość renderowania jest niższa "
      "niż telewizora (1280x720 lub 1024x576 na telewizorze 1080p).",
      "画像を画面サイズに拡大する方法。描画解像度がテレビより低いとき（1080p のテレビで 1280x720 や 1024x576）、"
      "FSR 1.0 の方がシャープになります。",
      "이미지를 화면 크기로 확대하는 방식입니다. 렌더링 해상도가 TV보다 낮을 때(1080p TV에서 1280x720 또는 "
      "1024x576) FSR 1.0이 더 선명합니다.",
      "影像放大到螢幕的方式。渲染解析度低於電視時（1080p 電視上的 1280x720 或 1024x576），FSR 1.0 會更清晰。"}},
    {Id::kOpBilineal,
     {"Bilineal", "Bilinear", "Bilinear", "Bilineare", "Bilinear", "Bilinéaire", "Dwuliniowe", "バイリニア",
      "바이리니어", "雙線性"}},
    {Id::kOpSoloNitidez,
     {"AMD CAS (solo nitidez)", "AMD CAS (sharpening only)", "AMD CAS (só nitidez)", "AMD CAS (solo nitidezza)",
      "AMD CAS (nur Schärfe)", "AMD CAS (netteté seule)", "AMD CAS (tylko wyostrzanie)", "AMD CAS（シャープ化のみ）",
      "AMD CAS (선명도만)", "AMD CAS（僅銳利化）"}},
    {Id::kAjNitidez,
     {"Nitidez de FSR", "FSR sharpness", "Nitidez do FSR", "Nitidezza FSR", "FSR-Schärfe", "Netteté FSR",
      "Ostrość FSR", "FSR のシャープネス", "FSR 선명도", "FSR 銳利度"}},
    {Id::kAjNitidezAyuda,
     {"Lo que se reduce el afilado de FSR 1.0 (RCAS): 0 = el máximo.",
      "How much FSR 1.0 sharpening (RCAS) is reduced: 0 = the most.",
      "Quanto a nitidez do FSR 1.0 (RCAS) é reduzida: 0 = o máximo.",
      "Quanto si riduce la nitidezza di FSR 1.0 (RCAS): 0 = il massimo.",
      "Wie stark die Schärfung von FSR 1.0 (RCAS) reduziert wird: 0 = maximal.",
      "De combien la netteté de FSR 1.0 (RCAS) est réduite" NB ": 0 = le maximum.",
      "O ile zmniejszyć wyostrzanie FSR 1.0 (RCAS): 0 = maksymalne.",
      "FSR 1.0 のシャープ化（RCAS）をどれだけ弱めるか。0 = 最大。", "FSR 1.0 선명화(RCAS)를 줄이는 정도입니다. 0 = 최대.",
      "FSR 1.0 銳利化（RCAS）的減弱程度：0 = 最強。"}},
    {Id::kOpMaxima,
     {"Máxima", "Maximum", "Máxima", "Massima", "Maximal", "Maximale", "Maksymalna", "最大", "최대", "最高"}},
    {Id::kOpAltaDefecto,
     {"Alta (por defecto)", "High (default)", "Alta (padrão)", "Alta (predefinita)", "Hoch (Standard)",
      "Élevée (par défaut)", "Wysoka (domyślna)", "高（既定）", "높음 (기본값)", "高（預設）"}},
    {Id::kOpMedia, {"Media", "Medium", "Média", "Media", "Mittel", "Moyenne", "Średnia", "中", "중간", "中"}},
    {Id::kOpBaja, {"Baja", "Low", "Baixa", "Bassa", "Niedrig", "Faible", "Niska", "低", "낮음", "低"}},
    {Id::kAjLimiteFps,
     {"Límite de fps", "Frame rate limit", "Limite de fps", "Limite di fotogrammi", "Bildratenbegrenzung",
      "Limite d'images par seconde", "Limit klatek", "フレームレート上限", "프레임 제한", "影格率上限"}},
    {Id::kAjLimiteFpsAyuda,
     {"60 = sin límite propio; 30 = ritmo fijo, sin altibajos.",
      "60 = no limit of its own; 30 = a steady pace, without ups and downs.",
      "60 = sem limite próprio; 30 = ritmo fixo, sem altos e baixos.",
      "60 = nessun limite proprio; 30 = ritmo fisso, senza alti e bassi.",
      "60 = keine eigene Begrenzung; 30 = festes Tempo, ohne Schwankungen.",
      "60 = pas de limite propre" NB "; 30 = rythme fixe, sans à-coups.",
      "60 = bez własnego limitu; 30 = stałe tempo, bez wahań.", "60 = 独自の上限なし。30 = 一定のペースで、ばらつきなし。",
      "60 = 자체 제한 없음, 30 = 기복 없는 고정 속도.", "60 = 不另設上限；30 = 固定節奏，不忽快忽慢。"}},
    {Id::kOpSinLimite,
     {"Sin límite", "Unlimited", "Sem limite", "Nessun limite", "Unbegrenzt", "Illimité", "Bez limitu", "無制限",
      "제한 없음", "無上限"}},
    {Id::kAjAntialiasing,
     {"Antialiasing", "Anti-aliasing", "Antisserrilhamento", "Antialiasing", "Kantenglättung", "Anticrénelage",
      "Wygładzanie krawędzi", "アンチエイリアス", "안티에일리어싱", "反鋸齒"}},
    {Id::kAjAntialiasingAyuda,
     {"FXAA en la pasada de salida.", "FXAA in the output pass.", "FXAA na passada de saída.",
      "FXAA nel passaggio di uscita.", "FXAA im Ausgabedurchgang.", "FXAA dans la passe de sortie.",
      "FXAA w przebiegu wyjściowym.", "出力パスで FXAA をかけます。", "출력 패스에서 FXAA를 적용합니다.",
      "在輸出階段套用 FXAA。"}},
    {Id::kAjResplandor,
     {"Resplandor del cielo", "Sky glow", "Brilho do céu", "Bagliore del cielo", "Himmelsglühen", "Halo du ciel",
      "Poświata nieba", "空の輝き", "하늘 광채", "天空光暈"}},
    {Id::kAjFiltroColor,
     {"Filtro de color", "Color filter", "Filtro de cor", "Filtro colore", "Farbfilter", "Filtre de couleur",
      "Filtr kolorów", "カラーフィルター", "색상 필터", "色彩濾鏡"}},
    {Id::kAjPosproceso,
     {"Posproceso", "Post-processing", "Pós-processamento", "Post-elaborazione", "Nachbearbeitung", "Post-traitement",
      "Postprocesing", "ポストプロセス", "후처리", "後處理"}},
    {Id::kAjPosprocesoAyuda,
     {"Corrección de color, viñeta y líneas de TV (opcional).", "Color correction, vignette and TV lines (optional).",
      "Correção de cor, vinheta e linhas de TV (opcional).", "Correzione colore, vignettatura e linee TV (facoltativo).",
      "Farbkorrektur, Vignette und TV-Linien (optional).", "Correction des couleurs, vignettage et lignes TV (facultatif).",
      "Korekcja kolorów, winieta i linie TV (opcjonalnie).", "色補正、ビネット、テレビの走査線（任意）。",
      "색 보정, 비네트, TV 주사선 (선택).", "色彩校正、暈影與電視掃描線（選用）。"}},
    {Id::kAjSombras,
     {"Calidad de las sombras", "Shadow quality", "Qualidade das sombras", "Qualità delle ombre", "Schattenqualität",
      "Qualité des ombres", "Jakość cieni", "影の品質", "그림자 품질", "陰影品質"}},
    {Id::kAjSombrasAyuda,
     {"Tamaño de los mapas de sombras. 100 % = como la Xbox 360.", "Size of the shadow maps. 100 % = like the Xbox 360.",
      "Tamanho dos mapas de sombras. 100 % = como no Xbox 360.",
      "Dimensione delle mappe delle ombre. 100 % = come Xbox 360.", "Größe der Schattenmaps. 100 % = wie auf der Xbox 360.",
      "Taille des cartes d'ombres. 100" NB "% = comme la Xbox 360.", "Rozmiar map cieni. 100 % = jak na Xbox 360.",
      "シャドウマップのサイズ。100 % = Xbox 360 と同じ。", "그림자 맵 크기입니다. 100 % = Xbox 360과 같음.",
      "陰影貼圖的大小。100 % = 與 Xbox 360 相同。"}},
    {Id::kOpRapida,
     {"64 % (rápida)", "64 % (fast)", "64 % (rápida)", "64 % (veloce)", "64 % (schnell)", "64" NB "% (rapide)",
      "64 % (szybka)", "64 %（高速）", "64 % (빠름)", "64 %（快速）"}},
    {Id::kAjSombrasRefresco,
     {"Actualización de las sombras", "Shadow updates", "Atualização das sombras", "Aggiornamento delle ombre",
      "Schattenaktualisierung", "Mise à jour des ombres", "Odświeżanie cieni", "影の更新", "그림자 갱신", "陰影更新"}},
    {Id::kAjSombrasRefrescoAyuda,
     {"Cada 2 fotogramas: unos 5 fps más en carrera; las sombras pueden temblar un poco en movimiento.",
      "Every 2 frames: about 5 more fps in a race; shadows may shimmer slightly in motion.",
      "A cada 2 quadros: cerca de 5 fps a mais na corrida; as sombras podem tremer um pouco em movimento.",
      "Ogni 2 fotogrammi: circa 5 fps in più in gara; le ombre possono tremolare un po' in movimento.",
      "Alle 2 Bilder: etwa 5 fps mehr im Rennen; Schatten können in Bewegung leicht flimmern.",
      "Toutes les 2 images" NB ": environ 5" NB "fps de plus en course" NB "; les ombres peuvent trembler un peu en "
      "mouvement.",
      "Co 2 klatki: około 5 fps więcej w wyścigu; cienie mogą lekko drgać w ruchu.",
      "2 フレームごと：レース中に約 5 fps 向上。動いているときに影が少し揺れることがあります。",
      "2 프레임마다: 레이스에서 약 5 fps 향상. 움직일 때 그림자가 약간 떨릴 수 있습니다.",
      "每 2 幀：比賽中約多 5 fps；移動時陰影可能會輕微閃動。"}},
    {Id::kOpCadaFotograma,
     {"Cada fotograma (Xbox 360)", "Every frame (Xbox 360)", "Cada quadro (Xbox 360)", "Ogni fotogramma (Xbox 360)",
      "Jedes Bild (Xbox 360)", "Chaque image (Xbox 360)", "Co klatkę (Xbox 360)", "毎フレーム（Xbox 360）",
      "매 프레임 (Xbox 360)", "每幀（Xbox 360）"}},
    {Id::kOpCadaDosFotogramas,
     {"Cada 2 fotogramas (más rápida)", "Every 2 frames (faster)", "A cada 2 quadros (mais rápida)",
      "Ogni 2 fotogrammi (più veloce)", "Alle 2 Bilder (schneller)", "Toutes les 2 images (plus rapide)",
      "Co 2 klatki (szybciej)", "2 フレームごと（高速）", "2 프레임마다 (빠름)", "每 2 幀（較快）"}},
    {Id::kAjAnisotropico,
     {"Filtro anisótropo", "Anisotropic filtering", "Filtro anisotrópico", "Filtro anisotropico", "Anisotrope Filterung",
      "Filtrage anisotrope", "Filtrowanie anizotropowe", "異方性フィルタリング", "이방성 필터링", "各向異性過濾"}},
    {Id::kAjAnisotropicoAyuda,
     {"Texturas más nítidas de lado y a distancia; cuesta GPU.",
      "Sharper textures at an angle and in the distance; costs GPU.",
      "Texturas mais nítidas de lado e à distância; custa GPU.", "Texture più nitide di lato e in lontananza; costa GPU.",
      "Schärfere Texturen von der Seite und in der Ferne; kostet GPU.",
      "Textures plus nettes de biais et au loin" NB "; coûte du GPU.",
      "Ostrzejsze tekstury pod kątem i w oddali; obciąża GPU.",
      "斜めや遠くのテクスチャーがシャープになります。GPU 負荷が増えます。",
      "비스듬하거나 먼 텍스처가 선명해집니다. GPU를 더 씁니다.", "斜角與遠處的材質更清晰；會增加 GPU 負擔。"}},
    {Id::kOpDesactivado,
     {"Desactivado (Xbox 360)", "Off (Xbox 360)", "Desativado (Xbox 360)", "Disattivato (Xbox 360)", "Aus (Xbox 360)",
      "Désactivé (Xbox 360)", "Wyłączone (Xbox 360)", "オフ（Xbox 360）", "끄기 (Xbox 360)", "關閉（Xbox 360）"}},
    {Id::kAjProporcion,
     {"Proporción de pantalla", "Aspect ratio", "Proporção de tela", "Proporzioni dello schermo", "Seitenverhältnis",
      "Format d'image", "Proporcje obrazu", "画面のアスペクト比", "화면 비율", "畫面比例"}},
    {Id::kAjProporcionAyuda,
     {"Prototipo: con 21:9 la cámara ve más por los lados, pero el HUD se estira.",
      "Prototype: with 21:9 the camera sees more at the sides, but the HUD gets stretched.",
      "Protótipo: com 21:9 a câmera vê mais pelos lados, mas o HUD fica esticado.",
      "Prototipo: con 21:9 la telecamera vede di più ai lati, ma l'HUD si allarga.",
      "Prototyp: Mit 21:9 sieht die Kamera mehr an den Seiten, aber das HUD wird gestreckt.",
      "Prototype" NB ": en 21:9 la caméra voit plus sur les côtés, mais le HUD est étiré.",
      "Prototyp: przy 21:9 kamera widzi więcej po bokach, ale HUD jest rozciągnięty.",
      "試作: 21:9 ではカメラが左右をより広く映しますが、HUD が引き伸ばされます。",
      "시험 기능: 21:9에서는 카메라가 양옆을 더 보여 주지만 HUD가 늘어납니다.",
      "原型：21:9 時鏡頭能看到更多兩側畫面，但 HUD 會被拉伸。"}},
    {Id::kOpPrototipo,
     {"21:9 (prototipo)", "21:9 (prototype)", "21:9 (protótipo)", "21:9 (prototipo)", "21:9 (Prototyp)",
      "21:9 (prototype)", "21:9 (prototyp)", "21:9（試作）", "21:9 (시험 기능)", "21:9（原型）"}},
    {Id::kAjMarcadorFps,
     {"Marcador de FPS", "FPS counter", "Contador de FPS", "Contatore FPS", "FPS-Anzeige", "Compteur de FPS",
      "Licznik FPS", "FPS 表示", "FPS 표시", "FPS 顯示"}},
    {Id::kAjMarcadorFpsAyuda,
     {"FPS y frametime en la esquina. En el juego: Vista + X (F2).",
      "FPS and frame time in the corner. In game: View + X (F2).", "FPS e frametime no canto. No jogo: Exibir + X (F2).",
      "FPS e frametime nell'angolo. Nel gioco: Visualizza + X (F2).",
      "FPS und Frametime in der Ecke. Im Spiel: Ansicht + X (F2).",
      "FPS et temps d'image dans le coin. En jeu" NB ": Affichage + X (F2).",
      "FPS i czas klatki w rogu. W grze: Widok + X (F2).", "FPS とフレーム時間を隅に表示します。ゲーム中: ビュー + X（F2）。",
      "모서리에 FPS와 프레임 시간을 표시합니다. 게임 중: 보기 + X (F2).", "在角落顯示 FPS 與影格時間。遊戲中：檢視 + X（F2）。"}},
    {Id::kOpNo, {"No", "No", "Não", "No", "Nein", "Non", "Nie", "いいえ", "아니요", "否"}},
    {Id::kOpSi, {"Sí", "Yes", "Sim", "Sì", "Ja", "Oui", "Tak", "はい", "예", "是"}},
    {Id::kAjCpuGpu,
     {"CPU y GPU en el marcador", "CPU and GPU in the counter", "CPU e GPU no contador", "CPU e GPU nel contatore",
      "CPU und GPU in der Anzeige", "CPU et GPU dans le compteur", "CPU i GPU w liczniku", "表示に CPU と GPU を追加",
      "표시에 CPU와 GPU 포함", "顯示 CPU 與 GPU"}},
    {Id::kAjCpuGpuAyuda,
     {"Uso de CPU (total y los 3 hilos más cargados, en % de un núcleo) y de GPU. Un hilo cerca del 100 % es el que "
      "limita los FPS.",
      "CPU use (total and the 3 busiest threads, in % of one core) and GPU use. A thread near 100 % is the one "
      "limiting the FPS.",
      "Uso de CPU (total e as 3 threads mais carregadas, em % de um núcleo) e de GPU. Uma thread perto de 100 % é a "
      "que limita o FPS.",
      "Uso della CPU (totale e i 3 thread più carichi, in % di un core) e della GPU. Un thread vicino al 100 % è "
      "quello che limita gli FPS.",
      "CPU-Auslastung (gesamt und die 3 am stärksten ausgelasteten Threads, in % eines Kerns) und GPU-Auslastung. Ein "
      "Thread nahe 100 % begrenzt die FPS.",
      "Utilisation du CPU (totale et les 3 threads les plus chargés, en" NB "% d'un cœur) et du GPU. Un thread proche "
      "de 100" NB "% est celui qui limite les FPS.",
      "Użycie CPU (łącznie i 3 najbardziej obciążone wątki, w % jednego rdzenia) oraz GPU. Wątek bliski 100 % to ten, "
      "który ogranicza FPS.",
      "CPU 使用率（合計と負荷の高い 3 スレッド、1 コアに対する %）と GPU 使用率。100 % 近いスレッドが FPS "
      "を制限しています。",
      "CPU 사용률(전체와 가장 바쁜 스레드 3개, 코어 1개 기준 %)과 GPU 사용률입니다. 100 %에 가까운 스레드가 FPS를 "
      "제한합니다.",
      "CPU 使用率（總計與最忙的 3 個執行緒，以單一核心的 % 表示）與 GPU 使用率。接近 100 % 的執行緒就是限制 FPS "
      "的那一個。"}},
    {Id::kTodosAjustes,
     {"Todos los ajustes...", "All settings...", "Todas as configurações...", "Tutte le impostazioni...",
      "Alle Einstellungen...", "Tous les paramètres...", "Wszystkie ustawienia...", "すべての設定...", "모든 설정...",
      "所有設定..."}},
    {Id::kCerrarAjustes,
     {"Cerrar todos los ajustes", "Close all settings", "Fechar todas as configurações", "Chiudi tutte le impostazioni",
      "Alle Einstellungen schließen", "Fermer tous les paramètres", "Zamknij wszystkie ustawienia", "すべての設定を閉じる",
      "모든 설정 닫기", "關閉所有設定"}},
    {Id::kMenuCompleto,
     {"El menú completo (F4 en el juego; en el mando, Vista + Menú).",
      "The full menu (F4 in game; on the controller, View + Menu).",
      "O menu completo (F4 no jogo; no controle, Exibir + Menu).",
      "Il menu completo (F4 nel gioco; sul controller, Visualizza + Menu).",
      "Das vollständige Menü (F4 im Spiel; am Controller Ansicht + Menü).",
      "Le menu complet (F4 en jeu" NB "; sur la manette, Affichage + Menu).",
      "Pełne menu (F4 w grze; na padzie Widok + Menu).",
      "すべての項目があるメニュー（ゲーム中は F4、コントローラーではビュー + メニュー）。",
      "전체 메뉴 (게임 중 F4, 컨트롤러는 보기 + 메뉴).", "完整選單（遊戲中按 F4；控制器上按檢視 + 功能表）。"}},
    // The values of nfsmw_antialiasing, nfsmw_resplandor_cielo, nfsmw_tratamiento_visual and nfsmw_posproceso.
    // Polish takes a noun or an adverb where one adjective would have to agree with two settings.
    {Id::kOpApagado,
     {"Apagado", "Off", "Desligado", "Disattivato", "Aus", "Désactivé", "Wyłączone", "オフ", "끄기", "關閉"}},
    {Id::kOpOriginal,
     {"Original", "Original", "Original", "Originale", "Original", "Original", "Oryginał", "オリジナル", "원본",
      "原始"}},
    {Id::kOpNatural,
     {"Natural", "Natural", "Natural", "Naturale", "Natürlich", "Naturel", "Naturalna", "ナチュラル", "자연스럽게",
      "自然"}},
    {Id::kOpSuave,
     {"Suave", "Soft", "Suave", "Morbido", "Weich", "Doux", "Łagodnie", "ソフト", "부드럽게", "柔和"}},
    {Id::kOpCine,
     {"Cine", "Cinema", "Cinema", "Cinema", "Kino", "Cinéma", "Kino", "シネマ", "시네마", "電影"}},
    {Id::kOpSepia,
     {"Sepia", "Sepia", "Sépia", "Seppia", "Sepia", "Sépia", "Sepia", "セピア", "세피아", "棕褐色"}},
    {Id::kOpNoir,
     {"Noir", "Noir", "Noir", "Noir", "Noir", "Noir", "Noir", "ノワール", "누아르", "黑色電影"}},
    {Id::kOpFrio,
     {"Frío", "Cold", "Frio", "Freddo", "Kalt", "Froid", "Zimny", "寒色", "차갑게", "冷色調"}},
    {Id::kOpCalido,
     {"Cálido", "Warm", "Quente", "Caldo", "Warm", "Chaud", "Ciepły", "暖色", "따뜻하게", "暖色調"}},
    {Id::kOpVivo,
     {"Vivo", "Vivid", "Vívido", "Vivace", "Lebendig", "Vif", "Żywy", "ビビッド", "선명하게", "鮮豔"}},
    {Id::kOpPersonalizado,
     {"Personalizado", "Custom", "Personalizado", "Personalizzato", "Benutzerdefiniert", "Personnalisé",
      "Niestandardowy", "カスタム", "사용자 지정", "自訂"}},

    // ---- Saves tab ----
    {Id::kSecPartidas,
     {"PARTIDAS EN LA CONSOLA", "SAVES ON THE CONSOLE", "JOGOS SALVOS NO CONSOLE", "SALVATAGGI SULLA CONSOLE",
      "SPIELSTÄNDE AUF DER KONSOLE", "SAUVEGARDES SUR LA CONSOLE", "ZAPISY NA KONSOLI", "本体のセーブデータ",
      "본체의 저장 데이터", "主機上的存檔"}},
    {Id::kSinPartidas,
     {"Todavía no hay partidas guardadas.", "No saved games yet.", "Ainda não há jogos salvos.",
      "Non ci sono ancora salvataggi.", "Noch keine Spielstände.", "Aucune sauvegarde pour l'instant.",
      "Nie ma jeszcze zapisów gry.", "セーブデータはまだありません。", "아직 저장 데이터가 없습니다.", "還沒有遊戲存檔。"}},
    {Id::kResumenPartidas,
     {"{0}   ·   {1}   ·   última vez el {2}", "{0}   ·   {1}   ·   last saved {2}",
      "{0}   ·   {1}   ·   última vez em {2}", "{0}   ·   {1}   ·   ultimo salvataggio {2}",
      "{0}   ·   {1}   ·   zuletzt am {2}", "{0}   ·   {1}   ·   dernière fois le {2}", "{0}   ·   {1}   ·   ostatnio {2}",
      "{0}   ·   {1}   ·   最終保存 {2}", "{0}   ·   {1}   ·   마지막 저장 {2}", "{0}   ·   {1}   ·   上次儲存 {2}"}},
    {Id::kEstanEn,
     {"Están en {0}, que se borra si desinstalas la app: guarda una copia en un USB.",
      "They're in {0}, which is deleted if you uninstall the app: keep a copy on a USB drive.",
      "Ficam em {0}, que é apagada se você desinstalar o app: guarde uma cópia em um USB.",
      "Si trovano in {0}, che viene cancellata se disinstalli l'app: salvane una copia su una chiavetta USB.",
      "Sie liegen in {0}, das beim Deinstallieren der App gelöscht wird: Leg eine Kopie auf einem USB-Laufwerk ab.",
      "Elles sont dans {0}, qui est supprimé si vous désinstallez l'appli" NB ": gardez-en une copie sur une clé USB.",
      "Są w {0}, który zostanie usunięty po odinstalowaniu aplikacji: zachowaj kopię na dysku USB.",
      "{0} にあり、アプリをアンインストールすると消えます。USB にコピーを保存しておきましょう。",
      "{0}에 있으며 앱을 제거하면 삭제됩니다. USB에 사본을 보관하세요.",
      "存檔位於 {0}，解除安裝應用程式時會被刪除：請在 USB 上保留一份副本。"}},
    {Id::kSecDonde,
     {"DÓNDE SE GUARDAN", "WHERE THEY'RE KEPT", "ONDE FICAM SALVOS", "DOVE VENGONO SALVATI", "WO SIE GESPEICHERT WERDEN",
      "OÙ ELLES SONT ENREGISTRÉES", "GDZIE SĄ ZAPISYWANE", "保存先", "저장 위치", "儲存位置"}},
    {Id::kSoloConsola,
     {"Solo en la consola", "Only on the console", "Só no console", "Solo sulla console", "Nur auf der Konsole",
      "Uniquement sur la console", "Tylko na konsoli", "本体のみ", "본체에만", "僅限主機"}},
    {Id::kConsolaYUsbNombre,
     {"En la consola y en el USB «{0}»", "On the console and on the USB drive “{0}”", "No console e no USB “{0}”",
      "Sulla console e sulla chiavetta USB «{0}»", "Auf der Konsole und auf dem USB-Laufwerk „{0}“",
      "Sur la console et sur la clé USB «" NB "{0}" NB "»", "Na konsoli i na dysku USB „{0}”", "本体と USB「{0}」",
      "본체와 USB '{0}'", "主機與 USB「{0}」"}},
    {Id::kConsolaYUsb,
     {"En la consola y en un USB", "On the console and on a USB drive", "No console e em um USB",
      "Sulla console e su una chiavetta USB", "Auf der Konsole und auf einem USB-Laufwerk",
      "Sur la console et sur une clé USB", "Na konsoli i na dysku USB", "本体と USB", "본체와 USB", "主機與 USB"}},
    {Id::kNotaUsbActivo,
     {"Cada vez que el juego guarda, deja también partidas.zip en la carpeta NFSMW Recompiled de {0}. Al pulsar "
      "Jugar, si las del USB son más nuevas (de otra consola o de antes de reinstalar), se traen primero.",
      "Every time the game saves, it also leaves partidas.zip in the NFSMW Recompiled folder on {0}. When you press "
      "Play, if the ones on the USB drive are newer (from another console, or from before reinstalling), they're "
      "brought over first.",
      "Sempre que o jogo salva, também deixa partidas.zip na pasta NFSMW Recompiled de {0}. Ao pressionar Jogar, se "
      "os do USB forem mais novos (de outro console ou de antes de reinstalar), eles são trazidos primeiro.",
      "Ogni volta che il gioco salva, lascia anche partidas.zip nella cartella NFSMW Recompiled di {0}. Quando premi "
      "Gioca, se quelli sulla chiavetta USB sono più recenti (di un'altra console o di prima di reinstallare), vengono "
      "recuperati per primi.",
      "Jedes Mal, wenn das Spiel speichert, legt es auch partidas.zip im Ordner NFSMW Recompiled von {0} ab. Wenn du "
      "Spielen drückst und die Spielstände auf dem USB-Laufwerk neuer sind (von einer anderen Konsole oder von vor "
      "einer Neuinstallation), werden sie zuerst übernommen.",
      "Chaque fois que le jeu sauvegarde, il laisse aussi partidas.zip dans le dossier NFSMW Recompiled de {0}. Quand "
      "vous appuyez sur Jouer, si celles de la clé USB sont plus récentes (d'une autre console ou d'avant une "
      "réinstallation), elles sont récupérées d'abord.",
      "Za każdym razem, gdy gra zapisuje, zostawia też partidas.zip w folderze NFSMW Recompiled na {0}. Po naciśnięciu "
      "Graj, jeśli zapisy na USB są nowsze (z innej konsoli lub sprzed ponownej instalacji), najpierw zostaną "
      "przeniesione.",
      "ゲームが保存するたびに、{0} の NFSMW Recompiled フォルダーにも partidas.zip を残します。プレイを押したとき、"
      "USB の方が新しければ（別の本体のものや再インストール前のもの）、先にそれを取り込みます。",
      "게임이 저장할 때마다 {0}의 NFSMW Recompiled 폴더에도 partidas.zip을 남깁니다. 플레이를 누를 때 USB의 데이터가 "
      "더 최신이면(다른 본체나 재설치 전의 데이터) 먼저 가져옵니다.",
      "每次遊戲存檔時，也會在 {0} 的 NFSMW Recompiled 資料夾留下 partidas.zip。按下「開始遊戲」時，如果 USB "
      "上的存檔較新（來自另一台主機或重新安裝之前），會先把它們帶回來。"}},
    {Id::kNotaUsbInactivo,
     {"UWP no deja al juego guardar directamente en un USB (allí solo puede escribir ficheros .zip). Con la segunda "
      "opción sigue guardando en la consola y deja una copia en el USB cada vez que guarda.",
      "UWP doesn't let the game save straight to a USB drive (there it can only write .zip files). With the second "
      "option it keeps saving on the console and leaves a copy on the USB drive every time it saves.",
      "O UWP não deixa o jogo salvar direto em um USB (lá ele só pode gravar arquivos .zip). Com a segunda opção, ele "
      "continua salvando no console e deixa uma cópia no USB sempre que salva.",
      "UWP non permette al gioco di salvare direttamente su una chiavetta USB (lì può scrivere solo file .zip). Con la "
      "seconda opzione continua a salvare sulla console e lascia una copia sulla chiavetta ogni volta che salva.",
      "UWP lässt das Spiel nicht direkt auf ein USB-Laufwerk speichern (dort darf es nur .zip-Dateien schreiben). Mit "
      "der zweiten Option speichert es weiter auf der Konsole und legt bei jedem Speichern eine Kopie auf dem "
      "USB-Laufwerk ab.",
      "UWP ne laisse pas le jeu sauvegarder directement sur une clé USB (il ne peut y écrire que des fichiers .zip). "
      "Avec la deuxième option, il continue de sauvegarder sur la console et laisse une copie sur la clé à chaque "
      "sauvegarde.",
      "UWP nie pozwala grze zapisywać bezpośrednio na dysku USB (może tam zapisywać tylko pliki .zip). Przy drugiej "
      "opcji gra nadal zapisuje na konsoli i przy każdym zapisie zostawia kopię na USB.",
      "UWP では、ゲームが USB に直接保存することはできません（書き込めるのは .zip ファイルだけです）。2 "
      "つ目のオプションでは本体に保存したまま、保存するたびに USB にコピーを残します。",
      "UWP에서는 게임이 USB에 직접 저장할 수 없습니다(.zip 파일만 쓸 수 있음). 두 번째 옵션을 고르면 계속 본체에 "
      "저장하면서 저장할 때마다 USB에 사본을 남깁니다.",
      "UWP 不允許遊戲直接存檔到 USB（只能寫入 .zip 檔）。選擇第二個選項時，遊戲仍存在主機上，並在每次存檔時於 USB "
      "留下一份副本。"}},
    {Id::kSecCopias,
     {"COPIAS", "BACKUPS", "CÓPIAS", "COPIE", "KOPIEN", "COPIES", "KOPIE", "バックアップ", "백업", "備份"}},
    {Id::kCopiarUsb,
     {"Copiar a un USB...", "Copy to a USB drive...", "Copiar para um USB...", "Copia su una chiavetta USB...",
      "Auf ein USB-Laufwerk kopieren...", "Copier sur une clé USB...", "Kopiuj na dysk USB...", "USB にコピー...",
      "USB에 복사...", "複製到 USB..."}},
    {Id::kCopiarConsola,
     {"Copiar en la consola", "Copy on the console", "Copiar no console", "Copia sulla console",
      "Auf der Konsole kopieren", "Copier sur la console", "Kopiuj na konsoli", "本体にコピー", "본체에 복사",
      "複製到主機"}},
    {Id::kRestaurarCopia,
     {"Restaurar una copia...", "Restore a backup...", "Restaurar uma cópia...", "Ripristina una copia...",
      "Kopie wiederherstellen...", "Restaurer une copie...", "Przywróć kopię...", "バックアップを復元...", "백업 복원...",
      "還原備份..."}},
    {Id::kNotaCopias,
     {"Una copia es un .zip con todas las partidas: en el USB va a la carpeta NFSMW Recompiled, y se abre en un PC. "
      "Restaurar guarda antes las partidas de ahora en copias\\ de la consola.",
      "A backup is a .zip with all the saves: on a USB drive it goes in the NFSMW Recompiled folder, and a PC can open "
      "it. Restoring first keeps the current saves in copias\\ on the console.",
      "Uma cópia é um .zip com todos os jogos salvos: no USB, vai para a pasta NFSMW Recompiled e pode ser aberta em "
      "um PC. Restaurar guarda antes os jogos salvos atuais em copias\\ no console.",
      "Una copia è uno .zip con tutti i salvataggi: sulla chiavetta USB va nella cartella NFSMW Recompiled e si apre "
      "su un PC. Il ripristino conserva prima i salvataggi attuali in copias\\ sulla console.",
      "Eine Kopie ist eine .zip-Datei mit allen Spielständen: Auf einem USB-Laufwerk landet sie im Ordner NFSMW "
      "Recompiled und lässt sich am PC öffnen. Beim Wiederherstellen werden die aktuellen Spielstände vorher in "
      "copias\\ auf der Konsole gesichert.",
      "Une copie est un .zip avec toutes les sauvegardes" NB ": sur une clé USB elle va dans le dossier NFSMW "
      "Recompiled, et un PC peut l'ouvrir. La restauration garde d'abord les sauvegardes actuelles dans copias\\ sur "
      "la console.",
      "Kopia to plik .zip ze wszystkimi zapisami: na dysku USB trafia do folderu NFSMW Recompiled i można ją otworzyć "
      "na PC. Przywracanie najpierw zachowuje obecne zapisy w copias\\ na konsoli.",
      "バックアップはすべてのセーブデータを含む .zip です。USB では NFSMW Recompiled フォルダーに入り、PC "
      "で開けます。復元するときは、先に今のセーブデータを本体の copias\\ に保存します。",
      "백업은 모든 저장 데이터가 든 .zip 파일입니다. USB에서는 NFSMW Recompiled 폴더에 들어가며 PC에서 열 수 "
      "있습니다. 복원할 때는 먼저 현재 저장 데이터를 본체의 copias\\에 보관합니다.",
      "備份是包含所有存檔的 .zip：在 USB 上會放在 NFSMW Recompiled 資料夾，PC 也能開啟。還原前會先把目前的存檔保存到"
      "主機的 copias\\。"}},
    {Id::kTrabajando,
     {"Trabajando...", "Working...", "Trabalhando...", "In corso...", "Wird ausgeführt...", "En cours...", "Pracuję...",
      "処理中...", "작업 중...", "處理中..."}},
    {Id::kComprobandoUsb,
     {"Comprobando las partidas del USB...", "Checking the saves on the USB drive...",
      "Verificando os jogos salvos do USB...", "Controllo dei salvataggi sulla chiavetta USB...",
      "Spielstände auf dem USB-Laufwerk werden geprüft...", "Vérification des sauvegardes de la clé USB...",
      "Sprawdzanie zapisów na USB...", "USB のセーブデータを確認しています...", "USB의 저장 데이터를 확인하는 중...",
      "正在檢查 USB 上的存檔..."}},
    {Id::kCopiando,
     {"Copiando...", "Copying...", "Copiando...", "Copia in corso...", "Wird kopiert...", "Copie en cours...",
      "Kopiowanie...", "コピーしています...", "복사하는 중...", "正在複製..."}},
    {Id::kRestaurando,
     {"Restaurando...", "Restoring...", "Restaurando...", "Ripristino in corso...", "Wird wiederhergestellt...",
      "Restauration en cours...", "Przywracanie...", "復元しています...", "복원하는 중...", "正在還原..."}},
    {Id::kSoloConsolaHecho,
     {"Las partidas se guardan solo en la consola.", "Saves are kept only on the console.",
      "Os jogos salvos ficam só no console.", "I salvataggi restano solo sulla console.",
      "Spielstände werden nur auf der Konsole gespeichert.", "Les sauvegardes restent uniquement sur la console.",
      "Zapisy są przechowywane tylko na konsoli.", "セーブデータは本体にのみ保存されます。",
      "저장 데이터를 본체에만 보관합니다.", "存檔只保存在主機上。"}},
    {Id::kRestaurarPregunta,
     {"¿Restaurar esta copia?", "Restore this backup?", "Restaurar esta cópia?", "Ripristinare questa copia?",
      "Diese Kopie wiederherstellen?", "Restaurer cette copie" NB "?", "Przywrócić tę kopię?",
      "このバックアップを復元しますか？", "이 백업을 복원할까요?", "要還原此備份嗎？"}},
    {Id::kDetalleConfirmar,
     {"{0}, {1}, del {2}. Las partidas de ahora se sustituyen; antes se guardan en copias\\ de la consola.",
      "{0}, {1}, from {2}. The current saves are replaced; they're kept first in copias\\ on the console.",
      "{0}, {1}, de {2}. Os jogos salvos atuais são substituídos; antes, são guardados em copias\\ no console.",
      "{0}, {1}, del {2}. I salvataggi attuali vengono sostituiti; prima vengono conservati in copias\\ sulla console.",
      "{0}, {1}, vom {2}. Die aktuellen Spielstände werden ersetzt; vorher werden sie in copias\\ auf der Konsole "
      "gesichert.",
      "{0}, {1}, du {2}. Les sauvegardes actuelles sont remplacées" NB "; elles sont d'abord gardées dans copias\\ sur "
      "la console.",
      "{0}, {1}, z {2}. Obecne zapisy zostaną zastąpione; najpierw trafią do copias\\ na konsoli.",
      "{0}、{1}、{2}。今のセーブデータは置き換えられます（その前に本体の copias\\ に保存されます）。",
      "{0}, {1}, {2}. 현재 저장 데이터는 교체되며, 그 전에 본체의 copias\\에 보관됩니다.",
      "{0}，{1}，{2}。目前的存檔會被取代；取代前會先保存到主機的 copias\\。"}},
    {Id::kSiRestaurar,
     {"Sí, restaurar", "Yes, restore", "Sim, restaurar", "Sì, ripristina", "Ja, wiederherstellen", "Oui, restaurer",
      "Tak, przywróć", "はい、復元する", "예, 복원", "是，還原"}},
    {Id::kCancelar,
     {"Cancelar", "Cancel", "Cancelar", "Annulla", "Abbrechen", "Annuler", "Anuluj", "キャンセル", "취소", "取消"}},
    {Id::kEligeCopia,
     {"Elige la copia que quieres recuperar:", "Choose the backup you want to restore:",
      "Escolha a cópia que você quer recuperar:", "Scegli la copia da recuperare:",
      "Wähle die Kopie, die du wiederherstellen willst:", "Choisissez la copie à récupérer" NB ":",
      "Wybierz kopię do przywrócenia:", "復元するバックアップを選んでください:", "복원할 백업을 선택하세요:",
      "選擇要還原的備份："}},
    {Id::kEligeUsb,
     {"Elige el USB donde guardar también las partidas:", "Choose the USB drive to also keep the saves on:",
      "Escolha o USB onde também salvar os jogos:", "Scegli la chiavetta USB su cui tenere anche i salvataggi:",
      "Wähle das USB-Laufwerk, auf dem die Spielstände zusätzlich liegen sollen:",
      "Choisissez la clé USB où garder aussi les sauvegardes" NB ":",
      "Wybierz dysk USB, na którym też mają być zapisy:", "セーブデータを一緒に保存する USB を選んでください:",
      "저장 데이터를 함께 보관할 USB를 선택하세요:", "選擇也要保存存檔的 USB："}},
    {Id::kEligeDestino,
     {"Elige dónde copiar las partidas:", "Choose where to copy the saves:", "Escolha onde copiar os jogos salvos:",
      "Scegli dove copiare i salvataggi:", "Wähle, wohin die Spielstände kopiert werden:",
      "Choisissez où copier les sauvegardes" NB ":", "Wybierz, gdzie skopiować zapisy:",
      "セーブデータのコピー先を選んでください:", "저장 데이터를 복사할 위치를 선택하세요:", "選擇要把存檔複製到哪裡："}},
    {Id::kBuscandoCopias,
     {"Buscando copias...", "Looking for backups...", "Procurando cópias...", "Ricerca delle copie...",
      "Kopien werden gesucht...", "Recherche des copies...", "Szukanie kopii...", "バックアップを探しています...",
      "백업을 찾는 중...", "正在尋找備份..."}},
    {Id::kBuscandoUsb,
     {"Buscando unidades USB...", "Looking for USB drives...", "Procurando unidades USB...", "Ricerca delle unità USB...",
      "USB-Laufwerke werden gesucht...", "Recherche des clés USB...", "Szukanie dysków USB...",
      "USB ドライブを探しています...", "USB 드라이브를 찾는 중...", "正在尋找 USB 磁碟機..."}},
    {Id::kSinCopias,
     {"No hay copias en la consola ni en NFSMW Recompiled de los USB conectados.",
      "There are no backups on the console, nor in NFSMW Recompiled on the connected USB drives.",
      "Não há cópias no console nem em NFSMW Recompiled nos USB conectados.",
      "Non ci sono copie sulla console né in NFSMW Recompiled sulle chiavette USB collegate.",
      "Keine Kopien auf der Konsole und keine in NFSMW Recompiled auf den angeschlossenen USB-Laufwerken.",
      "Aucune copie sur la console ni dans NFSMW Recompiled sur les clés USB branchées.",
      "Brak kopii na konsoli i w folderze NFSMW Recompiled na podłączonych dyskach USB.",
      "本体にも、接続した USB の NFSMW Recompiled にもバックアップがありません。",
      "본체에도, 연결된 USB의 NFSMW Recompiled에도 백업이 없습니다.",
      "主機上與已連接 USB 的 NFSMW Recompiled 中都沒有備份。"}},
    {Id::kSinUsb,
     {"No hay ninguna unidad USB conectada (NTFS o exFAT).", "No USB drive is connected (NTFS or exFAT).",
      "Não há nenhuma unidade USB conectada (NTFS ou exFAT).", "Nessuna unità USB collegata (NTFS o exFAT).",
      "Kein USB-Laufwerk angeschlossen (NTFS oder exFAT).", "Aucune clé USB branchée (NTFS ou exFAT).",
      "Nie podłączono żadnego dysku USB (NTFS lub exFAT).", "USB ドライブが接続されていません（NTFS または exFAT）。",
      "연결된 USB 드라이브가 없습니다 (NTFS 또는 exFAT).", "沒有連接任何 USB 磁碟機（NTFS 或 exFAT）。"}},

    // ---- Messages of the saves ----
    {Id::kZipNoValido,
     {"No es un .zip válido.", "Not a valid .zip.", "Não é um .zip válido.", "Non è uno .zip valido.",
      "Keine gültige .zip-Datei.", "Ce n'est pas un .zip valide.", "To nie jest prawidłowy plik .zip.",
      "有効な .zip ではありません。", "올바른 .zip 파일이 아닙니다.", "不是有效的 .zip。"}},
    {Id::kZipComprimido,
     {"La copia está comprimida ({0}): el lanzador solo lee las copias que hace él, sin comprimir.",
      "The backup is compressed ({0}): the launcher only reads the uncompressed backups it makes itself.",
      "A cópia está compactada ({0}): o iniciador só lê as cópias que ele mesmo faz, sem compactação.",
      "La copia è compressa ({0}): il launcher legge solo le copie che crea lui, non compresse.",
      "Die Kopie ist komprimiert ({0}): Der Launcher liest nur seine eigenen, unkomprimierten Kopien.",
      "La copie est compressée ({0})" NB ": le lanceur ne lit que les copies non compressées qu'il crée lui-même.",
      "Kopia jest skompresowana ({0}): launcher czyta tylko własne, nieskompresowane kopie.",
      "バックアップが圧縮されています（{0}）。ランチャーが読めるのは、自分で作った無圧縮のバックアップだけです。",
      "백업이 압축되어 있습니다 ({0}). 런처는 직접 만든 비압축 백업만 읽을 수 있습니다.",
      "備份已壓縮（{0}）：啟動器只能讀取它自己建立的未壓縮備份。"}},
    {Id::kZipDanado,
     {"La copia está dañada ({0} no cuadra con su CRC).", "The backup is damaged ({0} doesn't match its CRC).",
      "A cópia está danificada ({0} não confere com seu CRC).", "La copia è danneggiata ({0} non corrisponde al suo CRC).",
      "Die Kopie ist beschädigt ({0} passt nicht zu seiner CRC).", "La copie est endommagée ({0} ne correspond pas à son CRC).",
      "Kopia jest uszkodzona ({0} nie zgadza się z sumą CRC).", "バックアップが壊れています（{0} の CRC が一致しません）。",
      "백업이 손상되었습니다 ({0}의 CRC가 맞지 않음).", "備份已損壞（{0} 與其 CRC 不符）。"}},
    {Id::kDemasiadosFicheros,
     {"Demasiados ficheros para una copia.", "Too many files for one backup.", "Arquivos demais para uma cópia.",
      "Troppi file per una copia.", "Zu viele Dateien für eine Kopie.", "Trop de fichiers pour une copie.",
      "Za dużo plików na jedną kopię.", "1 つのバックアップにはファイルが多すぎます。", "백업 하나에 파일이 너무 많습니다.",
      "檔案太多，無法放進一個備份。"}},
    {Id::kNoSeLee,
     {"No se pudo leer {0}.", "Couldn't read {0}.", "Não foi possível ler {0}.", "Impossibile leggere {0}.",
      "{0} konnte nicht gelesen werden.", "Impossible de lire {0}.", "Nie udało się odczytać {0}.",
      "{0} を読み込めませんでした。", "{0}을(를) 읽을 수 없습니다.", "無法讀取 {0}。"}},
    {Id::kCopiaGrande,
     {"La copia pasaría de 4 GB.", "The backup would be over 4 GB.", "A cópia passaria de 4 GB.",
      "La copia supererebbe i 4 GB.", "Die Kopie wäre größer als 4 GB.", "La copie dépasserait 4" NB "Go.",
      "Kopia przekroczyłaby 4 GB.", "バックアップが 4 GB を超えてしまいます。", "백업이 4GB를 넘게 됩니다.",
      "備份會超過 4 GB。"}},
    {Id::kCopiaConIntruso,
     {"La copia tiene algo que no es una partida ({0}): no se restaura.",
      "The backup has something that isn't a save ({0}): it won't be restored.",
      "A cópia tem algo que não é um jogo salvo ({0}): não será restaurada.",
      "La copia contiene qualcosa che non è un salvataggio ({0}): non viene ripristinata.",
      "Die Kopie enthält etwas, das kein Spielstand ist ({0}): Sie wird nicht wiederhergestellt.",
      "La copie contient autre chose qu'une sauvegarde ({0})" NB ": elle n'est pas restaurée.",
      "Kopia zawiera coś, co nie jest zapisem ({0}): nie zostanie przywrócona.",
      "バックアップにセーブデータ以外のもの（{0}）が含まれているため、復元しません。",
      "백업에 저장 데이터가 아닌 항목({0})이 있어 복원하지 않습니다.", "備份中含有不是存檔的內容（{0}）：不會還原。"}},
    {Id::kCopiaVacia,
     {"La copia no tiene partidas.", "The backup has no saves.", "A cópia não tem jogos salvos.",
      "La copia non contiene salvataggi.", "Die Kopie enthält keine Spielstände.",
      "La copie ne contient aucune sauvegarde.", "Kopia nie zawiera zapisów.", "バックアップにセーブデータがありません。",
      "백업에 저장 데이터가 없습니다.", "備份中沒有存檔。"}},
    {Id::kSinRespaldo,
     {"No se pudo guardar una copia de las partidas de ahora, así que no se ha tocado nada.",
      "Couldn't keep a copy of the current saves, so nothing was touched.",
      "Não foi possível guardar uma cópia dos jogos salvos atuais, então nada foi alterado.",
      "Impossibile conservare una copia dei salvataggi attuali, quindi non è stato toccato nulla.",
      "Von den aktuellen Spielständen konnte keine Kopie gesichert werden, daher wurde nichts verändert.",
      "Impossible de garder une copie des sauvegardes actuelles, donc rien n'a été modifié.",
      "Nie udało się zachować kopii obecnych zapisów, więc niczego nie zmieniono.",
      "今のセーブデータのコピーを保存できなかったため、何も変更していません。",
      "현재 저장 데이터의 사본을 보관할 수 없어 아무것도 변경하지 않았습니다.", "無法保存目前存檔的副本，因此沒有變更任何東西。"}},
    {Id::kNoSeEscribe,
     {"No se pudo escribir {0}.", "Couldn't write {0}.", "Não foi possível gravar {0}.", "Impossibile scrivere {0}.",
      "{0} konnte nicht geschrieben werden.", "Impossible d'écrire {0}.", "Nie udało się zapisać {0}.",
      "{0} を書き込めませんでした。", "{0}을(를) 쓸 수 없습니다.", "無法寫入 {0}。"}},
    {Id::kAntesEstanEn,
     {" Las partidas de antes están en copias\\{0}.", " The previous saves are in copias\\{0}.",
      " Os jogos salvos anteriores estão em copias\\{0}.", " I salvataggi precedenti sono in copias\\{0}.",
      " Die vorherigen Spielstände liegen in copias\\{0}.", " Les sauvegardes précédentes sont dans copias\\{0}.",
      " Poprzednie zapisy są w copias\\{0}.", " 以前のセーブデータは copias\\{0} にあります。",
      " 이전 저장 데이터는 copias\\{0}에 있습니다.", " 先前的存檔在 copias\\{0}。"}},
    {Id::kRestaurado,
     {"Restaurado desde {0} ({1}).", "Restored from {0} ({1}).", "Restaurado a partir de {0} ({1}).",
      "Ripristinato da {0} ({1}).", "Wiederhergestellt aus {0} ({1}).", "Restauré depuis {0} ({1}).",
      "Przywrócono z {0} ({1}).", "{0} から復元しました（{1}）。", "{0}에서 복원했습니다 ({1}).", "已從 {0} 還原（{1}）。"}},
    {Id::kWindowsNoDeja,
     {"Windows no lo deja ({0}: {1}).", "Windows won't allow it ({0}: {1}).", "O Windows não permite ({0}: {1}).",
      "Windows non lo consente ({0}: {1}).", "Windows lässt das nicht zu ({0}: {1}).",
      "Windows ne le permet pas ({0}" NB ": {1}).", "Windows na to nie pozwala ({0}: {1}).",
      "Windows が許可しません（{0}: {1}）。", "Windows에서 허용하지 않습니다 ({0}: {1}).", "Windows 不允許（{0}：{1}）。"}},
    {Id::kUsbAunSinPartidas,
     {"Todavía no hay partidas que llevar al USB: irán la primera vez que guardes.",
      "No saves to take to the USB drive yet: they'll go the first time you save.",
      "Ainda não há jogos salvos para levar ao USB: eles irão na primeira vez que você salvar.",
      "Non ci sono ancora salvataggi da portare sulla chiavetta USB: ci andranno la prima volta che salvi.",
      "Noch keine Spielstände für das USB-Laufwerk: Sie kommen beim ersten Speichern dorthin.",
      "Pas encore de sauvegardes à mettre sur la clé USB" NB ": elles y iront la première fois que vous sauvegarderez.",
      "Nie ma jeszcze zapisów do przeniesienia na USB: trafią tam przy pierwszym zapisie.",
      "USB に移すセーブデータはまだありません。初めて保存したときに移されます。",
      "아직 USB로 옮길 저장 데이터가 없습니다. 처음 저장할 때 옮겨집니다.",
      "還沒有可帶到 USB 的存檔：第一次存檔時就會複製過去。"}},
    {Id::kCopiaHechaConsola,
     {"Copia hecha en la consola: copias\\{0} ({1}, {2}).", "Backup made on the console: copias\\{0} ({1}, {2}).",
      "Cópia feita no console: copias\\{0} ({1}, {2}).", "Copia creata sulla console: copias\\{0} ({1}, {2}).",
      "Kopie auf der Konsole erstellt: copias\\{0} ({1}, {2}).", "Copie créée sur la console" NB ": copias\\{0} ({1}, {2}).",
      "Utworzono kopię na konsoli: copias\\{0} ({1}, {2}).", "本体にバックアップを作成しました: copias\\{0}（{1}、{2}）。",
      "본체에 백업을 만들었습니다: copias\\{0} ({1}, {2}).", "已在主機上建立備份：copias\\{0}（{1}，{2}）。"}},
    {Id::kNoSeEncuentraUsb,
     {"No se encuentra el USB «{0}». ¿Sigue conectado?", "Can't find the USB drive “{0}”. Is it still connected?",
      "Não foi possível encontrar o USB “{0}”. Ele ainda está conectado?",
      "Impossibile trovare la chiavetta USB «{0}». È ancora collegata?",
      "Das USB-Laufwerk „{0}“ wurde nicht gefunden. Ist es noch angeschlossen?",
      "Impossible de trouver la clé USB «" NB "{0}" NB "». Est-elle toujours branchée" NB "?",
      "Nie znaleziono dysku USB „{0}”. Czy nadal jest podłączony?", "USB「{0}」が見つかりません。接続されたままですか？",
      "USB '{0}'을(를) 찾을 수 없습니다. 아직 연결되어 있나요?", "找不到 USB「{0}」。它還連接著嗎？"}},
    {Id::kCopiaHechaEn,
     {"Copia hecha en {0} ({1}, {2}).", "Backup made in {0} ({1}, {2}).", "Cópia feita em {0} ({1}, {2}).",
      "Copia creata in {0} ({1}, {2}).", "Kopie erstellt in {0} ({1}, {2}).", "Copie créée dans {0} ({1}, {2}).",
      "Utworzono kopię w {0} ({1}, {2}).", "{0} にバックアップを作成しました（{1}、{2}）。",
      "{0}에 백업을 만들었습니다 ({1}, {2}).", "已在 {0} 建立備份（{1}，{2}）。"}},
    {Id::kNoSeEscribeUsb,
     {"No se pudo escribir en el USB. {0}", "Couldn't write to the USB drive. {0}", "Não foi possível gravar no USB. {0}",
      "Impossibile scrivere sulla chiavetta USB. {0}", "Auf das USB-Laufwerk konnte nicht geschrieben werden. {0}",
      "Impossible d'écrire sur la clé USB. {0}", "Nie udało się zapisać na USB. {0}", "USB に書き込めませんでした。{0}",
      "USB에 쓸 수 없습니다. {0}", "無法寫入 USB。{0}"}},
    {Id::kNoSeEncuentraUsbCopia,
     {"No se encuentra el USB de esa copia. ¿Sigue conectado?", "Can't find that backup's USB drive. Is it still connected?",
      "Não foi possível encontrar o USB dessa cópia. Ele ainda está conectado?",
      "Impossibile trovare la chiavetta USB di quella copia. È ancora collegata?",
      "Das USB-Laufwerk dieser Kopie wurde nicht gefunden. Ist es noch angeschlossen?",
      "Impossible de trouver la clé USB de cette copie. Est-elle toujours branchée" NB "?",
      "Nie znaleziono dysku USB tej kopii. Czy nadal jest podłączony?",
      "そのバックアップの USB が見つかりません。接続されたままですか？",
      "그 백업이 있는 USB를 찾을 수 없습니다. 아직 연결되어 있나요?", "找不到該備份所在的 USB。它還連接著嗎？"}},
    {Id::kCopiaYaNoEsta,
     {"La copia ya no está en el USB.", "The backup is no longer on the USB drive.", "A cópia não está mais no USB.",
      "La copia non è più sulla chiavetta USB.", "Die Kopie ist nicht mehr auf dem USB-Laufwerk.",
      "La copie n'est plus sur la clé USB.", "Kopii nie ma już na USB.", "バックアップはもう USB にありません。",
      "백업이 더 이상 USB에 없습니다.", "備份已不在 USB 上。"}},
    {Id::kNoSeLeeCopiaUsb,
     {"No se pudo leer la copia del USB. {0}", "Couldn't read the backup on the USB drive. {0}",
      "Não foi possível ler a cópia do USB. {0}", "Impossibile leggere la copia sulla chiavetta USB. {0}",
      "Die Kopie auf dem USB-Laufwerk konnte nicht gelesen werden. {0}", "Impossible de lire la copie de la clé USB. {0}",
      "Nie udało się odczytać kopii z USB. {0}", "USB のバックアップを読み込めませんでした。{0}",
      "USB의 백업을 읽을 수 없습니다. {0}", "無法讀取 USB 上的備份。{0}"}},
    {Id::kNoEstaUsb,
     {"No está el USB «{0}»: se juega con las partidas de la consola.",
      "The USB drive “{0}” isn't there: playing with the console's saves.",
      "O USB “{0}” não está conectado: o jogo usa os jogos salvos do console.",
      "La chiavetta USB «{0}» non c'è: si gioca con i salvataggi della console.",
      "Das USB-Laufwerk „{0}“ fehlt: Es wird mit den Spielständen der Konsole gespielt.",
      "La clé USB «" NB "{0}" NB "» n'est pas là" NB ": on joue avec les sauvegardes de la console.",
      "Brak dysku USB „{0}”: gra użyje zapisów z konsoli.", "USB「{0}」がありません。本体のセーブデータでプレイします。",
      "USB '{0}'이(가) 없습니다. 본체의 저장 데이터로 플레이합니다.", "USB「{0}」不在：將使用主機上的存檔進行遊戲。"}},
    {Id::kUsbSinPartidas,
     {"En el USB todavía no hay partidas: se copiarán la primera vez que guardes.",
      "There are no saves on the USB drive yet: they'll be copied the first time you save.",
      "Ainda não há jogos salvos no USB: eles serão copiados na primeira vez que você salvar.",
      "Sulla chiavetta USB non ci sono ancora salvataggi: verranno copiati la prima volta che salvi.",
      "Auf dem USB-Laufwerk sind noch keine Spielstände: Sie werden beim ersten Speichern kopiert.",
      "Il n'y a pas encore de sauvegardes sur la clé USB" NB ": elles seront copiées la première fois que vous "
      "sauvegarderez.",
      "Na USB nie ma jeszcze zapisów: zostaną skopiowane przy pierwszym zapisie.",
      "USB にはまだセーブデータがありません。初めて保存したときにコピーされます。",
      "USB에 아직 저장 데이터가 없습니다. 처음 저장할 때 복사됩니다.", "USB 上還沒有存檔：第一次存檔時會複製過去。"}},
    {Id::kNoSeLeenPartidasUsb,
     {"No se pudieron leer las partidas del USB. {0}", "Couldn't read the saves on the USB drive. {0}",
      "Não foi possível ler os jogos salvos do USB. {0}", "Impossibile leggere i salvataggi sulla chiavetta USB. {0}",
      "Die Spielstände auf dem USB-Laufwerk konnten nicht gelesen werden. {0}",
      "Impossible de lire les sauvegardes de la clé USB. {0}", "Nie udało się odczytać zapisów z USB. {0}",
      "USB のセーブデータを読み込めませんでした。{0}", "USB의 저장 데이터를 읽을 수 없습니다. {0}",
      "無法讀取 USB 上的存檔。{0}"}},
    {Id::kEspejoUsb,
     {"partidas.zip del USB: {0}", "partidas.zip on the USB drive: {0}", "partidas.zip do USB: {0}",
      "partidas.zip sulla chiavetta USB: {0}", "partidas.zip auf dem USB-Laufwerk: {0}",
      "partidas.zip de la clé USB" NB ": {0}", "partidas.zip na USB: {0}", "USB の partidas.zip: {0}",
      "USB의 partidas.zip: {0}", "USB 上的 partidas.zip：{0}"}},
    {Id::kAlDia,
     {"Las partidas de la consola están al día con las del USB.", "The console's saves are up to date with the USB drive's.",
      "Os jogos salvos do console estão em dia com os do USB.",
      "I salvataggi della console sono aggiornati rispetto a quelli della chiavetta USB.",
      "Die Spielstände der Konsole sind auf dem Stand des USB-Laufwerks.",
      "Les sauvegardes de la console sont à jour avec celles de la clé USB.",
      "Zapisy na konsoli są aktualne względem tych na USB.", "本体のセーブデータは USB と同じく最新です。",
      "본체의 저장 데이터가 USB와 같이 최신 상태입니다.", "主機上的存檔已與 USB 上的同步。"}},
    // After "Restaurado desde" (kRestaurado): without an article in Italian and Portuguese, where "da la" and
    // "de o" would have to contract.
    {Id::kElUsb,
     {"el USB «{0}»", "the USB drive “{0}”", "USB “{0}”", "chiavetta USB «{0}»", "dem USB-Laufwerk „{0}“",
      "la clé USB «" NB "{0}" NB "»", "dysku USB „{0}”", "USB「{0}」", "USB '{0}'", "USB「{0}」"}},
    {Id::kDondeConsola,
     {"consola", "console", "console", "console", "Konsole", "console", "konsola", "本体", "본체", "主機"}},

    // ---- Plural and units ----
    {Id::kPartidas1,
     {"{0} partida", "{0} save", "{0} jogo salvo", "{0} salvataggio", "{0} Spielstand", "{0} sauvegarde", "{0} zapis",
      "セーブデータ {0} 件", "저장 데이터 {0}개", "{0} 個存檔"}},
    {Id::kPartidas2,
     {"{0} partidas", "{0} saves", "{0} jogos salvos", "{0} salvataggi", "{0} Spielstände", "{0} sauvegardes",
      "{0} zapisy", "セーブデータ {0} 件", "저장 데이터 {0}개", "{0} 個存檔"}},
    {Id::kPartidas5,
     {"{0} partidas", "{0} saves", "{0} jogos salvos", "{0} salvataggi", "{0} Spielstände", "{0} sauvegardes",
      "{0} zapisów", "セーブデータ {0} 件", "저장 데이터 {0}개", "{0} 個存檔"}},
    {Id::kKB, {"KB", "KB", "KB", "KB", "KB", "Ko", "KB", "KB", "KB", "KB"}},
    {Id::kMB, {"MB", "MB", "MB", "MB", "MB", "Mo", "MB", "MB", "MB", "MB"}},
    {Id::kGB, {"GB", "GB", "GB", "GB", "GB", "Go", "GB", "GB", "GB", "GB"}},
};

#undef NB

// The table follows Id, has every language and the same {N} in every translation as in the Spanish one.
constexpr uint32_t Marcadores(const char* s) {
  uint32_t m = 0;
  for (; *s; ++s) {
    if (s[0] == '{' && s[1] >= '0' && s[1] <= '9' && s[2] == '}') {
      m |= 1u << (s[1] - '0');
    }
  }
  return m;
}
constexpr bool TablaBien() {
  if (std::size(kFilas) != size_t(Id::kCuantos)) {
    return false;
  }
  for (size_t i = 0; i < std::size(kFilas); ++i) {
    if (kFilas[i].id != Id(i) || !kFilas[i].t[0]) {
      return false;
    }
    const uint32_t espanol = Marcadores(kFilas[i].t[0]);
    for (const char* t : kFilas[i].t) {
      if (!t || Marcadores(t) != espanol) {
        return false;
      }
    }
  }
  return true;
}
static_assert(TablaBien(), "kFilas: order of Id, ten languages, the same {N} as in Spanish");

constexpr const char* kCodigos[kNumIdiomas] = {"es", "en", "pt", "it", "de", "fr", "pl", "ja", "ko", "zh-TW"};
constexpr const char* kNombres[kNumIdiomas] = {"Español", "English", "Português", "Italiano", "Deutsch",
                                               "Français", "Polski",  "日本語",    "한국어",   "繁體中文"};

std::string g_elegido;              // "" = automatic; only the UI thread touches it
std::atomic<int> g_actual{-1};      // Idioma, or -1 before the first use
std::atomic<int> g_del_sistema{-1};

std::string Minusculas(std::string s) {
  for (char& c : s) {
    c = char(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

// A BCP 47 tag ("es-ES", "zh-Hant-TW") to one of the languages; Simplified Chinese is not here (Android falls back to
// English for it too).
std::optional<Idioma> DeEtiqueta(const std::string& etiqueta) {
  const std::string t = Minusculas(etiqueta);
  const std::string principal = t.substr(0, t.find_first_of("-_"));
  static constexpr std::pair<const char*, Idioma> kPrincipales[] = {
      {"es", Idioma::kEs}, {"en", Idioma::kEn}, {"pt", Idioma::kPt}, {"it", Idioma::kIt}, {"de", Idioma::kDe},
      {"fr", Idioma::kFr}, {"pl", Idioma::kPl}, {"ja", Idioma::kJa}, {"ko", Idioma::kKo}};
  for (const auto& [codigo, idioma] : kPrincipales) {
    if (principal == codigo) {
      return idioma;
    }
  }
  if (principal == "zh") {
    for (const char* tradicional : {"-hant", "-tw", "-hk", "-mo"}) {
      if (t.find(tradicional) != std::string::npos) {
        return Idioma::kZhTw;
      }
    }
  }
  return std::nullopt;
}

int Forma(Idioma idioma, uint32_t n) {
  switch (idioma) {
    case Idioma::kPl: {
      if (n == 1) {
        return 0;
      }
      const uint32_t d = n % 10, c = n % 100;
      return d >= 2 && d <= 4 && !(c >= 12 && c <= 14) ? 1 : 2;
    }
    case Idioma::kFr:
    case Idioma::kPt:  // Brazilian Portuguese, like French: 0 and 1 take the singular
      return n <= 1 ? 0 : 1;
    default:
      return n == 1 ? 0 : 1;
  }
}

}  // namespace

const Idioma kOrdenSelector[kNumIdiomas] = {Idioma::kDe, Idioma::kEn, Idioma::kEs, Idioma::kFr, Idioma::kIt,
                                            Idioma::kPl, Idioma::kPt, Idioma::kJa, Idioma::kKo, Idioma::kZhTw};

Idioma DelSistema() {
  int v = g_del_sistema.load();
  if (v >= 0) {
    return Idioma(v);
  }
  // The display language first: what Windows (or the console) shows. GlobalizationPreferences can hold another
  // list on a PC (en-US alone on one with Windows in Spanish), so it only comes after.
  std::optional<Idioma> idioma;
  ULONG numero = 0, tamano = 0;
  if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numero, nullptr, &tamano) && tamano) {
    std::wstring lista(tamano, L'\0');
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &numero, lista.data(), &tamano)) {
      for (const wchar_t* p = lista.c_str(); *p && !idioma; p += std::wcslen(p) + 1) {
        idioma = DeEtiqueta(winrt::to_string(std::wstring_view(p)));
      }
    }
  }
  if (!idioma) {
    try {
      for (const auto& etiqueta : winrt::Windows::System::UserProfile::GlobalizationPreferences::Languages()) {
        if ((idioma = DeEtiqueta(winrt::to_string(etiqueta)))) {
          break;
        }
      }
    } catch (const winrt::hresult_error&) {
    }
  }
  const Idioma resultado = idioma.value_or(Idioma::kEn);
  g_del_sistema.store(int(resultado));
  return resultado;
}

void Elegir(std::string_view codigo) {
  g_elegido.clear();
  for (int i = 0; i < kNumIdiomas; ++i) {
    if (codigo == kCodigos[i]) {
      g_elegido = kCodigos[i];
      g_actual.store(i);
      return;
    }
  }
  g_actual.store(int(DelSistema()));
}

const std::string& Elegido() {
  return g_elegido;
}

Idioma Actual() {
  int v = g_actual.load();
  if (v < 0) {
    int sin = -1;
    g_actual.compare_exchange_strong(sin, int(DelSistema()));
    v = g_actual.load();
  }
  return Idioma(v);
}

void CargarElegido(const std::filesystem::path& lanzador_txt) {
  std::ifstream f(lanzador_txt);
  std::string linea;
  bool primera = true;
  while (std::getline(f, linea)) {
    if (!linea.empty() && linea.back() == '\r') {
      linea.pop_back();
    }
    if (primera && linea.rfind("\xEF\xBB\xBF", 0) == 0) {
      linea.erase(0, 3);
    }
    primera = false;
    if (linea.rfind("idioma=", 0) == 0) {
      Elegir(std::string_view(linea).substr(7));
      return;
    }
  }
  Elegir({});
}

void UsarRespaldo() {
  g_actual.store(int(Idioma::kEn));
}

const char* Codigo(Idioma idioma) {
  return kCodigos[int(idioma)];
}

const char* Nombre(Idioma idioma) {
  return kNombres[int(idioma)];
}

bool EsCjk(Idioma idioma) {
  return idioma == Idioma::kJa || idioma == Idioma::kKo || idioma == Idioma::kZhTw;
}

const char* Texto(Id id, Idioma idioma) {
  return size_t(id) < std::size(kFilas) ? kFilas[size_t(id)].t[int(idioma)] : "";
}

const char* Texto(Id id) {
  return Texto(id, Actual());
}

std::string Formato(Id id, std::initializer_list<std::string_view> argumentos) {
  return Formato(Actual(), id, argumentos);
}

std::string Formato(Idioma idioma, Id id, std::initializer_list<std::string_view> argumentos) {
  const char* t = Texto(id, idioma);
  std::string salida;
  salida.reserve(std::strlen(t) + 32);
  for (; *t; ++t) {
    if (t[0] == '{' && t[1] >= '0' && t[1] <= '9' && t[2] == '}' && size_t(t[1] - '0') < argumentos.size()) {
      salida += *(argumentos.begin() + (t[1] - '0'));
      t += 2;
    } else {
      salida += *t;
    }
  }
  return salida;
}

std::string Partidas(uint32_t n) {
  static constexpr Id kFormas[] = {Id::kPartidas1, Id::kPartidas2, Id::kPartidas5};
  return Formato(kFormas[Forma(Actual(), n)], {std::to_string(n)});
}

std::string Decimal(double valor, int decimales) {
  char texto[64];
  std::snprintf(texto, sizeof(texto), "%.*f", decimales, valor);
  switch (Actual()) {
    case Idioma::kEn:
    case Idioma::kJa:
    case Idioma::kKo:
    case Idioma::kZhTw:
      break;
    default:
      if (char* punto = std::strchr(texto, '.')) {
        *punto = ',';
      }
  }
  return texto;
}

const char* PatronFecha() {
  switch (Actual()) {
    case Idioma::kEn:
      return "%Y-%m-%d %H:%M";  // unambiguous for both sides of the Atlantic
    case Idioma::kDe:
    case Idioma::kPl:
      return "%d.%m.%Y %H:%M";
    case Idioma::kJa:
    case Idioma::kZhTw:
      return "%Y/%m/%d %H:%M";
    case Idioma::kKo:
      return "%Y.%m.%d %H:%M";
    default:
      return "%d/%m/%Y %H:%M";
  }
}

}  // namespace nfsmw::textos
