package io.github.nfsmwrecomp;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.graphics.Point;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.util.Log;
import android.util.TypedValue;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.RelativeLayout;
import android.widget.TextView;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Locale;

/**
 * La actividad del juego (y de la sonda de Vulkan).
 *
 * Corre en su propio proceso (":juego", ver AndroidManifest.xml). Las librerias
 * nativas no se pueden descargar ni volver a cargar en el mismo proceso, asi
 * que cada partida o cada sonda empieza en un proceso limpio y al salir se
 * mata. La pantalla de inicio vive en el proceso principal y no se entera.
 *
 * Los argumentos los monta Ajustes.argumentos() en la pantalla de inicio. Aqui
 * solo se anade uno: la ISO.
 */
public class GameActivity extends SDLActivity {

    static final String EXTRA_ARGUMENTOS = "io.github.nfsmwrecomp.ARGUMENTOS";
    static final String EXTRA_ISO = "io.github.nfsmwrecomp.ISO";
    /** Ajustes.RES_480P, RES_720P o RES_NATIVA. */
    static final String EXTRA_RESOLUCION = "io.github.nfsmwrecomp.RESOLUCION";
    /** Llenar la pantalla entera en vez de 16:9 con barras. */
    static final String EXTRA_ESTIRAR = "io.github.nfsmwrecomp.ESTIRAR";
    /** Dibujar a la proporcion de la pantalla (Ajustes.panoramico): llena la pantalla sin deformar. */
    static final String EXTRA_PANORAMICO = "io.github.nfsmwrecomp.PANORAMICO";
    static final String EXTRA_MOSTRAR_FPS = "io.github.nfsmwrecomp.MOSTRAR_FPS";
    /** El id de la edicion del juego de la ISO (Ediciones); sin el, la principal. */
    static final String EXTRA_EDICION = "io.github.nfsmwrecomp.EDICION";

    private static final String TAG = "nfsmw";
    /** Las marcas del rotulo de fps: generacion de fotogramas y escalador. */
    private static final int COLOR_GENERACION = 0xFF7CFC7C;
    private static final int COLOR_ESCALADOR = 0xFF7CC8FF;

    private String[] argumentos = new String[0];
    /** Cual libmain cargar: la de la edicion de la ISO. */
    private Ediciones.Edicion edicion = Ediciones.principal();

    private final Handler reloj = new Handler(Looper.getMainLooper());
    private TextView textoFps;
    private Runnable actualizarFps;
    private TouchControllerView touchController;

    /** Los fps del juego (tools/parche_fps.py), o -1 si el plugin no ha cargado. */
    private static native float nativeFps();

    /** Milisegundos por fotograma, media del ultimo medio segundo. */
    private static native float nativeMsPorFotograma();

    /**
     * Generacion de fotogramas (nfsmw_lsfg): fotogramas mostrados por cada uno del juego
     * mientras se estan generando (2 = x2), 0 si no se genero en el ultimo segundo.
     * Solo el motor nativo la tiene.
     */
    private static native int nativeGeneracionFotogramas();

    /** El escalador activo ("SGSR2", "SGSR1", "FSR", "CAS" o "" con el bilineal). Solo el motor nativo. */
    private static native String nativeEscalador();

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(Idioma.envolver(base));
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        Intent intent = getIntent();
        ArrayList<String> lista = new ArrayList<>();
        String[] recibidos = intent.getStringArrayExtra(EXTRA_ARGUMENTOS);
        if (recibidos != null) {
            lista.addAll(Arrays.asList(recibidos));
        }

        // LA ISO NO SE COPIA: se le pasa al juego su URI content:// tal cual.
        // El SDK la monta con DiscImageDevice y, cuando toca mapearla, pide el
        // descriptor de vuelta por JNI a openContentFd (mas abajo). Ver
        // tools/parche_iso.py.
        //
        // Pasar /proc/self/fd/N con el descriptor ya abierto NO funciona: open()
        // sobre esa ruta reabre el fichero de verdad, y la app no tiene permiso
        // sobre el almacenamiento compartido.
        String iso = intent.getStringExtra(EXTRA_ISO);
        if (iso != null) {
            lista.add("--game_data_root=" + iso);
        }

        // Apaisado y bloqueado. El manifiesto ya lo pide, pero algunas ROMs y
        // Android 16 se lo saltan; pedirlo aqui tambien es lo que acaba
        // mandando.
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);

        String idEdicion = intent.getStringExtra(EXTRA_EDICION);
        if (idEdicion != null) {
            edicion = Ediciones.porId(idEdicion);
        }

        // Motor nativo: sus carpetas, sus ajustes y sus shaders, antes de que
        // super.onCreate cargue las librerias.
        if (MotorNativo.ACTIVO) {
            MotorNativo.preparar(this, edicion);
            // OpenGL ES pedido para una edicion que no lo trae: con Vulkan.
            if (lista.contains("--nfsmw_nativo_api=gles") && !MotorNativo.glesDisponible(this)) {
                lista.remove("--nfsmw_nativo_api=gles");
                Toast.makeText(this, R.string.gles_no_disponible, Toast.LENGTH_LONG).show();
            }
        }

        // Pantalla ancha: la pantalla entera, tambien la franja de la camara, y su
        // proporcion al juego, que dibuja a ella (nfsmw_proporcion_pantalla).
        boolean panoramico = intent.getBooleanExtra(EXTRA_PANORAMICO, false);
        if (panoramico) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                WindowManager.LayoutParams atributos = getWindow().getAttributes();
                atributos.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                getWindow().setAttributes(atributos);
            }
            lista.add(String.format(Locale.ROOT, "--nfsmw_proporcion_pantalla=%.4f", proporcionPantalla()));
        }

        if (lista.contains("--nfsmw_lsfg=true")) {
            pedirRefrescoMaximo();
        }

        argumentos = lista.toArray(new String[0]);
        // Release: sin registro (ver Ajustes.argumentos).
        if (BuildConfig.DEBUG) Log.i(TAG, "Argumentos: " + String.join(" ", argumentos));
        super.onCreate(savedInstanceState);

        boolean estirar = intent.getBooleanExtra(EXTRA_ESTIRAR, false) || panoramico;
        ajustarSuperficie(intent.getStringExtra(EXTRA_RESOLUCION), estirar, panoramico);
        if (intent.getBooleanExtra(EXTRA_MOSTRAR_FPS, true)) {
            ponerContadorFps();
        }

        vibracion = new Ajustes(this).vibracion();
        if (android.os.Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = (VibratorManager) getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            vibrador = vm == null ? null : vm.getDefaultVibrator();
        } else {
            vibrador = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        }
        if (vibrador != null && !vibrador.hasVibrator()) vibrador = null;

        touchController = new TouchControllerView(this);
        // Los toques en los menus van a la imagen del juego, que sin estirar es el
        // 16:9 del centro (ajustarSuperficie).
        touchController.estirar(intent.getBooleanExtra(EXTRA_ESTIRAR, false)
                || intent.getBooleanExtra(EXTRA_PANORAMICO, false));
        mLayout.addView(touchController, new ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    /** Un boton de mando fisico esconde los controles tactiles. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (touchController != null && TouchControllerView.esFuenteDeMando(event.getSource())) {
            touchController.mandoUsado();
        }
        return super.dispatchKeyEvent(event);
    }

    /** Y tambien los sticks y gatillos, que llegan como movimiento. */
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (touchController != null && TouchControllerView.esFuenteDeMando(event.getSource())) {
            touchController.mandoUsado();
        }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    protected void onPause() {
        if (touchController != null) touchController.clearInput();
        callarVibracion(CALLADA_SEGUNDO_PLANO, true);
        // En segundo plano no hay nadie mirando el rotulo: no despertar al hilo
        // principal dos veces por segundo para nada.
        reloj.removeCallbacksAndMessages(null);
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        callarVibracion(CALLADA_SEGUNDO_PLANO, false);
        if (actualizarFps != null) {
            reloj.removeCallbacks(actualizarFps);
            reloj.post(actualizarFps);
        }
    }

    /**
     * Donde y a que tamano se ve el juego. Dos cosas por separado:
     *
     *   la VISTA   el rectangulo de la pantalla que ocupa. Sin estirar, el
     *              16:9 mas grande que cabe, centrado sobre negro; estirando,
     *              la pantalla entera.
     *   el BUFER   los pixeles que se presentan: 720x480, 1280x720, o los de
     *              la vista. El compositor de Android escala el bufer a la
     *              vista gratis, asi que 720x480 en una vista 16:9 queda
     *              anamorfico, como el 480p panoramico de la Xbox 360.
     *
     * La proporcion la pone la vista: el presentador va con
     * present_letterbox=false y llena el bufer entero (ver Ajustes).
     *
     * SDL mete la superficie con WRAP_CONTENT, y con setFixedSize un
     * SurfaceView en WRAP_CONTENT mide lo que el bufer (SurfaceView.onMeasure):
     * la vista encogia al tamano del bufer, en una esquina. Por eso aqui la
     * vista lleva siempre un tamano exacto.
     */
    private void ajustarSuperficie(String resolucion, boolean estirar, boolean panoramico) {
        if (mSurface == null || mLayout == null) {
            return;
        }
        mLayout.setBackgroundColor(Color.BLACK);
        int anchoBufer = Ajustes.ancho(resolucion);
        int altoBufer = Ajustes.alto(resolucion);
        if (anchoBufer > 0) {
            mSurface.getHolder().setFixedSize(anchoBufer, altoBufer);
        } else {
            mSurface.getHolder().setSizeFromLayout();
        }
        // El tamano real de lo que deja Android (recorte de la camara, barras
        // del sistema) solo se sabe al maquetar, y puede cambiar.
        mLayout.addOnLayoutChangeListener(new View.OnLayoutChangeListener() {
            private int ultimoAncho = -1;
            private int ultimoAlto = -1;

            @Override
            public void onLayoutChange(View v, int l, int t, int r, int b,
                                       int ol, int ot, int or, int ob) {
                int ancho = r - l;
                int alto = b - t;
                if (ancho <= 0 || alto <= 0 || (ancho == ultimoAncho && alto == ultimoAlto)) {
                    return;
                }
                ultimoAncho = ancho;
                ultimoAlto = alto;
                int w = ancho;
                int h = alto;
                if (!estirar) {
                    if (ancho * 9 > alto * 16) {
                        w = alto * 16 / 9;
                    } else {
                        h = ancho * 9 / 16;
                    }
                }
                // Panoramico con un bufer fijo: del alto fijo, y del ancho que da la
                // vista; si no, el juego (ya ancho) se encogeria a 16:9 y se estiraria.
                int anchoPanoramico = panoramico && anchoBufer > 0
                        ? Math.round(altoBufer * (float) w / h) & ~1 : 0;
                RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(w, h);
                lp.addRule(RelativeLayout.CENTER_IN_PARENT);
                // Cambiar la maquetacion desde su propio aviso no se aplica
                // hasta la siguiente pasada: se pide despues.
                v.post(() -> {
                    if (anchoPanoramico > 0) {
                        mSurface.getHolder().setFixedSize(anchoPanoramico, altoBufer);
                    }
                    mSurface.setLayoutParams(lp);
                });
                if (BuildConfig.DEBUG) {
                    Log.i(TAG, "Superficie: vista " + w + "x" + h + ", bufer "
                            + (anchoBufer > 0 ? anchoBufer + "x" + altoBufer : w + "x" + h)
                            + (estirar ? " (estirada)" : " (16:9)"));
                }
            }
        });
    }

    /** Ancho entre alto de la pantalla entera, en horizontal. */
    private double proporcionPantalla() {
        int ancho;
        int alto;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Rect r = getWindowManager().getMaximumWindowMetrics().getBounds();
            ancho = r.width();
            alto = r.height();
        } else {
            Point p = new Point();
            getWindowManager().getDefaultDisplay().getRealSize(p);
            ancho = p.x;
            alto = p.y;
        }
        return Math.max(ancho, alto) / (double) Math.max(1, Math.min(ancho, alto));
    }

    /**
     * Generacion de fotogramas (nfsmw_lsfg): la pantalla a su refresco mas alto.
     * Sin pedirlo, Android deja la app a 60 Hz (en el RedMagic, 60 de 144), y
     * con el juego a 30 un x3 o un x4 tira los fotogramas inventados que no
     * caben: se ve igual que x2. Solo con la misma resolucion (cambiarla
     * parpadea y recrea la superficie). Quien elige generar fotogramas ya
     * asume el gasto.
     */
    private void pedirRefrescoMaximo() {
        Display pantalla = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
                ? getDisplay() : getWindowManager().getDefaultDisplay();
        if (pantalla == null) {
            return;
        }
        Display.Mode actual = pantalla.getMode();
        Display.Mode mejor = actual;
        for (Display.Mode m : pantalla.getSupportedModes()) {
            if (m.getPhysicalWidth() == actual.getPhysicalWidth()
                    && m.getPhysicalHeight() == actual.getPhysicalHeight()
                    && m.getRefreshRate() > mejor.getRefreshRate()) {
                mejor = m;
            }
        }
        WindowManager.LayoutParams atributos = getWindow().getAttributes();
        atributos.preferredDisplayModeId = mejor.getModeId();
        getWindow().setAttributes(atributos);
        if (BuildConfig.DEBUG || BuildConfig.REGISTRO) {
            Log.i(TAG, String.format(Locale.ROOT, "Generacion de fotogramas: pantalla a %.0f Hz (estaba a %.0f)",
                    mejor.getRefreshRate(), actual.getRefreshRate()));
        }
    }

    /** Un rotulo en la esquina con los fps del juego, cada medio segundo. */
    private void ponerContadorFps() {
        if (mLayout == null) {
            return;
        }
        textoFps = new TextView(this);
        textoFps.setTextColor(Color.WHITE);
        textoFps.setBackgroundColor(0x99000000);
        textoFps.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        textoFps.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        int m = (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, 6,
                getResources().getDisplayMetrics());
        textoFps.setPadding(m, m / 2, m, m / 2);
        textoFps.setText("-- fps");
        RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.WRAP_CONTENT, RelativeLayout.LayoutParams.WRAP_CONTENT);
        lp.addRule(RelativeLayout.ALIGN_PARENT_TOP);
        lp.addRule(RelativeLayout.ALIGN_PARENT_START);
        lp.setMargins(m * 2, m * 2, 0, 0);
        mLayout.addView(textoFps, lp);
        actualizarFps = new Runnable() {
            // El ultimo texto puesto: setText relanza la maquetacion del rotulo
            // aunque el texto no cambie, y con los fps clavados es lo normal.
            private String ultimo = "";
            // Solo se pregunta mientras la generacion de fotogramas esta pedida.
            private final boolean conGeneracion = Arrays.asList(argumentos).contains("--nfsmw_lsfg=true");
            private boolean motorNativo = true;

            @Override
            public void run() {
                float fps, ms;
                try {
                    fps = nativeFps();
                    ms = nativeMsPorFotograma();
                } catch (UnsatisfiedLinkError e) {
                    fps = ms = -1;
                }
                int generacion = 0;
                String escalador = "";
                if (motorNativo) {
                    try {
                        if (conGeneracion) generacion = nativeGeneracionFotogramas();
                        escalador = nativeEscalador();
                    } catch (UnsatisfiedLinkError e) {
                        motorNativo = false;  // motor de Xenos: no las tiene
                    }
                }
                String texto = fps < 0
                        ? "-- fps"
                        : String.format(Locale.ROOT, "%.0f fps  %.1f ms", fps, ms);
                String lsfg = generacion > 1 ? "  LSFG x" + generacion : "";
                String esc = escalador == null || escalador.isEmpty() ? "" : "  " + escalador;
                String todo = texto + lsfg + esc;
                if (!todo.equals(ultimo)) {
                    if (todo.length() == texto.length()) {
                        textoFps.setText(texto);
                    } else {
                        // Las marcas en color, para verlas de un vistazo.
                        SpannableString rotulo = new SpannableString(todo);
                        int i = texto.length();
                        if (!lsfg.isEmpty()) {
                            rotulo.setSpan(new ForegroundColorSpan(COLOR_GENERACION), i, i + lsfg.length(),
                                    Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                            i += lsfg.length();
                        }
                        if (!esc.isEmpty()) {
                            rotulo.setSpan(new ForegroundColorSpan(COLOR_ESCALADOR), i, i + esc.length(),
                                    Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                        }
                        textoFps.setText(rotulo);
                    }
                    ultimo = todo;
                }
                reloj.postDelayed(this, 500);
            }
        };
        reloj.post(actualizarFps);
    }

    @Override
    protected void onDestroy() {
        if (touchController != null) touchController.disconnect();
        reloj.removeCallbacksAndMessages(null);
        super.onDestroy();
        // Proceso propio: al cerrar la partida, fuera. Asi la siguiente arranca
        // con las librerias nativas sin cargar.
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    /**
     * SDL3 va enlazado ESTATICO dentro de librexruntime.so, y ahi estan sus
     * metodos JNI (nativeSetupJNI y compania). Java solo los encuentra en
     * librerias cargadas con System.loadLibrary, no en las que arrastra el
     * enlazador como dependencia, asi que rexruntime va explicita. La ultima
     * de la lista es la que tiene SDL_main: la libmain de la edicion de la ISO
     * (libmain.so, o libmain_usa.so... en un APK con varias; ver Ediciones).
     */
    @Override
    protected String[] getLibraries() {
        // Con el motor nativo SDL3 va en su propia libreria, como espera SDLActivity.
        return MotorNativo.ACTIVO
                ? new String[] {"SDL3", edicion.libreria}
                : new String[] {"rexruntime", edicion.libreria};
    }

    /**
     * SDL pide una orientacion segun el tamano de su ventana al crearla, y con
     * un bufer fijo (720x480, 1280x720) o al volver de segundo plano le puede
     * salir vertical. El juego va siempre apaisado, hacia el lado que se gire
     * el movil. La pantalla de inicio no: esa gira libremente.
     */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected String[] getArguments() {
        return argumentos;
    }

    /**
     * Puente que busca el parche Android del SDK (android_runtime.cpp) por esta
     * firma exacta en la clase de la actividad, para abrir URIs content:// desde
     * codigo nativo. Devuelve null si algo falla.
     */
    // --- La vibracion del mando tactil (Ajustes.vibracion).
    private static volatile boolean vibracion;
    private static Vibrator vibrador;
    // Lo ultimo que pidio el juego (0..255), lo que esta puesto y por que se
    // calla (en segundo plano, editando el mando): sin perder lo pedido, para
    // volver a vibrar al acabar.
    private static int vibracionPedida;
    private static int vibracionPuesta;
    private static int vibracionCallada;
    static final int CALLADA_SEGUNDO_PLANO = 1;
    static final int CALLADA_EDITOR = 2;
    // Hay un mando fisico (USB o Bluetooth): vibra el, no el movil.
    static final int CALLADA_MANDO = 4;

    /**
     * El mando tactil vibra: lo pide el juego desde su hilo (nativo_android.cpp),
     * con una fuerza de 0 a 255; 0 la para. Dura hasta que el juego la cambie,
     * como en el mando de la Xbox 360.
     */
    public static synchronized void vibrarMando(int amplitud) {
        vibracionPedida = amplitud;
        aplicarVibracion();
    }

    /** Calla la vibracion por un motivo (CALLADA_*) mientras dure. */
    static synchronized void callarVibracion(int motivo, boolean callar) {
        vibracionCallada = callar ? vibracionCallada | motivo : vibracionCallada & ~motivo;
        aplicarVibracion();
    }

    private static void aplicarVibracion() {
        Vibrator v = vibrador;
        if (v == null) return;
        int a = vibracion && vibracionCallada == 0 ? Math.min(255, vibracionPedida) : 0;
        if (a == vibracionPuesta) return;
        vibracionPuesta = a;
        if (a <= 0) {
            v.cancel();
        } else {
            // Una forma de onda que se repite: sigue hasta la siguiente llamada.
            v.vibrate(VibrationEffect.createWaveform(new long[] {1000}, new int[] {a}, 0));
        }
    }

    public static ParcelFileDescriptor openContentFd(String uri, String mode) {
        SDLActivity yo = mSingleton;
        if (yo == null || uri == null) {
            return null;
        }
        try {
            return yo.getContentResolver()
                    .openFileDescriptor(Uri.parse(uri), mode == null ? "r" : mode);
        } catch (Exception e) {
            return null;
        }
    }
}
