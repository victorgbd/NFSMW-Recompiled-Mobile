package io.github.nfsmwrecomp;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

/**
 * Versiones nuevas de la app, de las releases de GitHub (BuildConfig.REPO_ACTUALIZACIONES).
 *
 * Cada release de Android lleva la etiqueta vX.Y.Z y un APK, nfsmw-all-X.Y.Z-release.apk.
 * ultima() busca la mas nueva de esas (las de otras plataformas, sin APK, no cuentan) y
 * instalar() baja
 * su APK directamente a una sesion del instalador de Android, sin copia intermedia: son
 * unos 120 MB. Al cerrar la sesion, Android pide al usuario que acepte la actualizacion y
 * contesta a SetupActivity (onNewIntent) con el resultado.
 *
 * Android solo la instala encima si va firmada con la misma clave que la instalada (los
 * APK de release se firman con la clave de depuracion del PC que los compila).
 *
 * Todo lo que va por red se llama fuera del hilo principal. A GitHub solo se le pide la
 * release: nada del movil ni del usuario.
 */
final class Actualizaciones {

    /** El extra con que vuelve a SetupActivity el resultado de la instalacion. */
    static final String ACCION_RESULTADO = "io.github.nfsmwrecomp.RESULTADO_ACTUALIZACION";

    private static final int TIEMPO_MS = 15_000;
    // La API de GitHub rechaza las peticiones sin User-Agent. Uno generico.
    private static final String AGENTE = "NFSMW-Android";

    private Actualizaciones() {}

    /** Una release con APK. */
    static final class Version {
        final String version;   // sin la v de la etiqueta: 0.5.8
        final String notas;     // el texto de la release, en Markdown
        final String urlApk;
        final long tamano;      // bytes; 0 si GitHub no lo dice

        Version(String version, String notas, String urlApk, long tamano) {
            this.version = version;
            this.notas = notas;
            this.urlApk = urlApk;
            this.tamano = tamano;
        }

        boolean esNueva() {
            return comparar(version, BuildConfig.VERSION_NAME) > 0;
        }
    }

    /** Este APK sabe de donde actualizarse. */
    static boolean disponible() {
        return !BuildConfig.REPO_ACTUALIZACIONES.isEmpty();
    }

    /**
     * La release mas nueva que trae APK; null si no hay ninguna.
     *
     * No se usa /releases/latest: en el mismo repositorio hay releases de otras plataformas
     * (Xbox, con un .msix y sin APK), y si una de esas quedaba como "latest" los moviles no
     * veian ninguna actualizacion. Se miran las ultimas releases, se descartan borradores,
     * prereleases, las que no traen APK y las de etiqueta que no es vX.Y.Z, y gana la de
     * version mas alta.
     */
    static Version ultima() throws IOException {
        HttpURLConnection c = abrir("https://api.github.com/repos/"
                + BuildConfig.REPO_ACTUALIZACIONES + "/releases?per_page=30");
        c.setRequestProperty("Accept", "application/vnd.github+json");
        try {
            int codigo = c.getResponseCode();
            if (codigo == HttpURLConnection.HTTP_NOT_FOUND) {
                return null;
            }
            if (codigo != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + codigo);
            }
            JSONArray releases = new JSONArray(leer(c.getInputStream()));
            Version mejor = null;
            for (int i = 0; i < releases.length(); i++) {
                Version v = conApk(releases.getJSONObject(i));
                if (v != null && (mejor == null || comparar(v.version, mejor.version) > 0)) {
                    mejor = v;
                }
            }
            return mejor;
        } catch (JSONException e) {
            throw new IOException("respuesta de GitHub no valida", e);
        } finally {
            c.disconnect();
        }
    }

    /** La release como Version si es de la app de Android; null si no lo es. */
    private static Version conApk(JSONObject r) throws JSONException {
        if (r.optBoolean("draft", false) || r.optBoolean("prerelease", false)) {
            return null;
        }
        // Solo vX.Y.Z (o X.Y.Z): una etiqueta como "xbox-v0.1.0" es de otra plataforma.
        String version = sinV(r.optString("tag_name", ""));
        if (version.isEmpty() || !Character.isDigit(version.charAt(0))) {
            return null;
        }
        JSONArray adjuntos = r.optJSONArray("assets");
        JSONObject apk = null;
        for (int i = 0; adjuntos != null && i < adjuntos.length(); i++) {
            JSONObject a = adjuntos.getJSONObject(i);
            String nombre = a.optString("name", "");
            if (!nombre.endsWith(".apk")) continue;
            // El de todas las ediciones, si hubiera mas de un APK.
            if (apk == null || nombre.startsWith("nfsmw-all-")) {
                apk = a;
            }
        }
        if (apk == null) {
            return null;
        }
        return new Version(version, r.optString("body", ""),
                apk.getString("browser_download_url"), apk.optLong("size", 0));
    }

    /** Lo que se va bajando, y si hay que parar. */
    interface Progreso {
        void avance(long hecho, long total);
        boolean cancelado();
    }

    /**
     * Baja el APK de v a una sesion del instalador y la cierra: Android pide confirmacion
     * al usuario y avisa a SetupActivity. Si falla o se cancela, la sesion se tira.
     */
    static void instalar(Context ctx, Version v, Progreso progreso) throws IOException {
        PackageInstaller instalador = ctx.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(ctx.getPackageName());
        if (v.tamano > 0) {
            params.setSize(v.tamano);
        }
        int id = instalador.createSession(params);
        boolean cerrada = false;
        try (PackageInstaller.Session sesion = instalador.openSession(id)) {
            HttpURLConnection c = abrir(v.urlApk);
            try {
                int codigo = c.getResponseCode();
                if (codigo != HttpURLConnection.HTTP_OK) {
                    throw new IOException("HTTP " + codigo);
                }
                long total = c.getContentLengthLong() > 0 ? c.getContentLengthLong() : v.tamano;
                try (InputStream in = c.getInputStream();
                     OutputStream out = sesion.openWrite("base.apk", 0, total > 0 ? total : -1)) {
                    byte[] b = new byte[1 << 16];
                    long hecho = 0;
                    int n;
                    while ((n = in.read(b)) > 0) {
                        if (progreso.cancelado()) {
                            throw new InterruptedIOException("cancelada");
                        }
                        out.write(b, 0, n);
                        hecho += n;
                        progreso.avance(hecho, total);
                    }
                    if (total > 0 && hecho != total) {
                        throw new IOException("descarga incompleta");
                    }
                    sesion.fsync(out);
                }
            } finally {
                c.disconnect();
            }
            // El resultado vuelve a la pantalla de inicio, que esta delante (SINGLE_TOP: a la
            // misma, por onNewIntent). Mutable: el sistema le pone el estado como extras.
            Intent resultado = new Intent(ctx, SetupActivity.class)
                    .setAction(ACCION_RESULTADO)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP
                            | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            int banderas = PendingIntent.FLAG_UPDATE_CURRENT
                    | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
            PendingIntent alAcabar = PendingIntent.getActivity(ctx, id, resultado, banderas);
            sesion.commit(alAcabar.getIntentSender());
            cerrada = true;
        } finally {
            if (!cerrada) {
                instalador.abandonSession(id);
            }
        }
    }

    /** Compara dos versiones X.Y.Z numero a numero; lo que no es numero cuenta 0. */
    static int comparar(String a, String b) {
        String[] x = sinV(a).split("[.\\-+]");
        String[] y = sinV(b).split("[.\\-+]");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int d = Long.compare(numero(x, i), numero(y, i));
            if (d != 0) return d;
        }
        return 0;
    }

    /** El Markdown de las notas, legible como texto llano. */
    static String textoNotas(String md) {
        String t = md.replace("\r", "")
                // Saltos de linea dentro de un parrafo o de un punto (como los junta GitHub):
                // no antes de una linea en blanco, un punto nuevo o un titulo.
                .replaceAll("(?<=\\S)\n[ \t]*(?![-*+]\\s|#|\\d+\\.\\s)(?=\\S)", " ")
                .replaceAll("(?m)^#{1,6}\\s*", "")
                .replaceAll("(?m)^(\\s*)[-*]\\s+", "$1• ")
                .replace("**", "")
                .replace("`", "")
                .replaceAll("\\[([^\\]]+)\\]\\([^)]+\\)", "$1")
                .replaceAll("\n{3,}", "\n\n")
                .trim();
        return t.length() > 4000 ? t.substring(0, 4000) + "…" : t;
    }

    private static long numero(String[] partes, int i) {
        if (i >= partes.length) return 0;
        try {
            return Long.parseLong(partes[i]);
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static String sinV(String v) {
        v = v.trim();
        return v.startsWith("v") || v.startsWith("V") ? v.substring(1) : v;
    }

    private static HttpURLConnection abrir(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(TIEMPO_MS);
        c.setReadTimeout(TIEMPO_MS);
        c.setRequestProperty("User-Agent", AGENTE);
        // El APK esta en otro servidor (GitHub redirige): https a https, lo sigue solo.
        c.setInstanceFollowRedirects(true);
        return c;
    }

    private static String leer(InputStream in) throws IOException {
        try (InputStream i = in) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] b = new byte[8192];
            int n;
            while ((n = i.read(b)) > 0) out.write(b, 0, n);
            return out.toString(StandardCharsets.UTF_8.name());
        }
    }
}
