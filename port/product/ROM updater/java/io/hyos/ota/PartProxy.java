// SPDX-License-Identifier: GPL-3.0-or-later
package io.hyos.ota;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.ConnectivityManager;
import android.net.Network;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;

/**
 * HyOS990: serves the ROM package, published in parts below the 2 GiB limit of GitHub
 * releases, as a single file at http://127.0.0.1:47822/<version>/<file>. The DownloadManager
 * used by the Updater downloads without knowing about the parts: progress, Range resume and
 * MD5 remain Xiaomi's.
 *
 * Adapted from io.unica.fota.PartProxy from ShitStockMod (the At30c/ShitStockModOrSomething
 * fork of Salvo Giangreco's UN1CA, GPL-3.0-or-later). Changes: path /<anything>/<file> instead
 * of the OMA DD descriptor; no descriptor.
 *
 * - The part list lives in the app preferences; Application.onCreate calls resume(), so that
 *   a download resumed after the process died or after a reboot still finds the proxy.
 * - Each transfer is bound to the network active when it started and is cut if it changes:
 *   the DownloadManager connection is local and would not notice a switch from Wi-Fi to mobile data.
 * - Listens only on 127.0.0.1 and only relays the public files of the release.
 */
public final class PartProxy {
    private static final String TAG = UpdateQuery.TAG;
    static final int PORT = 47822;
    static final String BASE = "http://127.0.0.1:" + PORT;

    // Preference file and keys are stored on the device; their values stay unchanged so a
    // pending download survives an update of the Updater.
    private static final String PREFS = "hyos_ota_partes";
    // Stored SharedPreferences key: kept as is so downloads saved by earlier builds resume.
    private static final String KEY_FILE = "arquivo";
    private static final String KEY_PARTS = "partes";
    // Since 29/11/2026: {file: parts} for every file of the offer (the incremental and the full A/B
    // package); KEY_FILE/KEY_PARTS are still read for a download saved by an older build.
    private static final String KEY_FILES = "arquivos";
    private static final int TIMEOUT_MS = 30000;
    private static final long NETWORK_CHECK_MS = 1000;

    private static Context appContext;
    private static ServerSocket server;

    private PartProxy() {}

    private static SharedPreferences prefs(Context c) {
        return c.getApplicationContext().getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    /** Application.onCreate: resumes serving a pending download. */
    public static void resume(Context context) {
        try {
            SharedPreferences p = prefs(context);
            if (p.contains(KEY_FILES) || p.contains(KEY_PARTS)) start(context);
        } catch (Throwable t) {
            Log.e(TAG, "proxy: could not start", t);
        }
    }

    static void publish(Context context, String file, JSONArray parts) throws IOException {
        try {
            publish(context, new JSONObject().put(file, parts));
        } catch (JSONException e) {
            throw new IOException("invalid part list", e);
        }
    }

    /** Serves every file of {file: parts}; replaces the previous offer. */
    static void publish(Context context, JSONObject files) throws IOException {
        prefs(context).edit().remove(KEY_FILE).remove(KEY_PARTS)
                .putString(KEY_FILES, files.toString()).commit();
        start(context);
    }

    static void clear(Context context) {
        prefs(context).edit().remove(KEY_FILE).remove(KEY_PARTS).remove(KEY_FILES).commit();
    }

    private static synchronized void start(Context context) throws IOException {
        appContext = context.getApplicationContext();
        if (server != null && !server.isClosed()) return;
        ServerSocket s = new ServerSocket();
        s.setReuseAddress(true);
        s.bind(new InetSocketAddress(InetAddress.getByName("127.0.0.1"), PORT));
        server = s;
        Thread t = new Thread(() -> accept(s), "HyosOtaProxy");
        t.setDaemon(true);
        t.start();
        Log.i(TAG, "proxy listening on " + BASE);
    }

    private static void accept(ServerSocket s) {
        while (!s.isClosed()) {
            try {
                Socket c = s.accept();
                Thread t = new Thread(() -> serve(c), "HyosOtaProxyConnection");
                t.setDaemon(true);
                t.start();
            } catch (IOException e) {
                if (!s.isClosed()) Log.w(TAG, "proxy: accept failed", e);
            }
        }
    }

    private static String line(InputStream in) throws IOException {
        StringBuilder sb = new StringBuilder();
        int b;
        while ((b = in.read()) != -1) {
            if (b == '\n') break;
            if (b != '\r') sb.append((char) b);
            if (sb.length() > 8192) throw new IOException("header line too long");
        }
        if (b == -1 && sb.length() == 0) return null;
        return sb.toString();
    }

    private static void header(OutputStream out, String status, String type, long size,
            String extra) throws IOException {
        StringBuilder h = new StringBuilder();
        h.append("HTTP/1.1 ").append(status).append("\r\n");
        if (type != null) h.append("Content-Type: ").append(type).append("\r\n");
        h.append("Content-Length: ").append(size).append("\r\n");
        h.append("Accept-Ranges: bytes\r\n");
        if (extra != null) h.append(extra);
        h.append("Connection: close\r\n\r\n");
        out.write(h.toString().getBytes(StandardCharsets.US_ASCII));
    }

    private static void serve(Socket c) {
        try (Socket sock = c) {
            sock.setSoTimeout(TIMEOUT_MS);
            InputStream in = sock.getInputStream();
            OutputStream out = new BufferedOutputStream(sock.getOutputStream(), 65536);

            String request = line(in);
            if (request == null) return;
            String range = null;
            String l;
            while ((l = line(in)) != null && !l.isEmpty()) {
                int colon = l.indexOf(':');
                if (colon > 0 && l.substring(0, colon).trim().equalsIgnoreCase("Range")) {
                    range = l.substring(colon + 1).trim();
                }
            }
            String[] req = request.split(" ");
            if (req.length < 2) return;
            String method = req[0];
            String path = req[1];
            int q = path.indexOf('?');
            if (q >= 0) path = path.substring(0, q);
            boolean head = method.equals("HEAD");
            Log.i(TAG, "proxy: " + method + " " + path + (range != null ? " " + range : ""));

            SharedPreferences p = prefs(appContext);
            String partsJson = null;
            String filesJson = p.getString(KEY_FILES, null);
            if (filesJson != null) {
                JSONObject files = new JSONObject(filesJson);
                JSONArray names = files.names();
                for (int i = 0; names != null && i < names.length(); i++) {
                    String name = names.getString(i);
                    if (path.endsWith("/" + name)) partsJson = files.getJSONArray(name).toString();
                }
            } else {
                String file = p.getString(KEY_FILE, null);
                if (file != null && path.endsWith("/" + file)) partsJson = p.getString(KEY_PARTS, null);
            }
            if (partsJson == null || !(method.equals("GET") || head)) {
                header(out, "404 Not Found", null, 0, null);
                out.flush();
                return;
            }

            JSONArray parts = new JSONArray(partsJson);
            int n = parts.length();
            String[] urls = new String[n];
            long[] starts = new long[n + 1];
            for (int i = 0; i < n; i++) {
                JSONObject part = parts.getJSONObject(i);
                urls[i] = part.getString("url");
                starts[i + 1] = starts[i] + part.getLong("size");
            }
            long total = starts[n];

            long from = 0;
            long to = total - 1;
            boolean partial = false;
            if (range != null && range.startsWith("bytes=")) {
                String spec = range.substring(6);
                int dash = spec.indexOf('-');
                if (dash < 0 || spec.indexOf(',') >= 0) {
                    header(out, "416 Range Not Satisfiable", null, 0, "Content-Range: bytes */" + total + "\r\n");
                    out.flush();
                    return;
                }
                String a = spec.substring(0, dash).trim();
                String b = spec.substring(dash + 1).trim();
                if (a.isEmpty()) {
                    from = Math.max(0, total - Long.parseLong(b));
                } else {
                    from = Long.parseLong(a);
                    if (!b.isEmpty()) to = Math.min(to, Long.parseLong(b));
                }
                if (from >= total || from > to) {
                    header(out, "416 Range Not Satisfiable", null, 0, "Content-Range: bytes */" + total + "\r\n");
                    out.flush();
                    return;
                }
                partial = true;
            }

            long size = to - from + 1;
            if (partial) {
                header(out, "206 Partial Content", "application/zip", size,
                        "Content-Range: bytes " + from + "-" + to + "/" + total + "\r\n");
            } else {
                header(out, "200 OK", "application/zip", size, null);
            }
            if (head) {
                out.flush();
                return;
            }

            ConnectivityManager cm = appContext.getSystemService(ConnectivityManager.class);
            Network network = cm.getActiveNetwork();
            if (network == null) throw new IOException("no active network");
            long pos = from;
            byte[] buf = new byte[65536];
            for (int i = 0; i < n && pos <= to; i++) {
                if (pos >= starts[i + 1]) continue;
                long partFrom = pos - starts[i];
                long partTo = Math.min(to, starts[i + 1] - 1) - starts[i];
                long wanted = partTo - partFrom + 1;
                copy(cm, network, urls[i], partFrom, partTo, wanted, out, buf);
                pos += wanted;
            }
            out.flush();
        } catch (Throwable t) {
            // Closing the socket in the middle of the body tells the DownloadManager, which resumes with Range.
            Log.w(TAG, "proxy: transfer interrupted", t);
        }
    }

    private static void copy(ConnectivityManager cm, Network network, String url, long from, long to,
            long wanted, OutputStream out, byte[] buf) throws IOException {
        HttpURLConnection c = (HttpURLConnection) network.openConnection(new URL(url));
        try {
            c.setConnectTimeout(TIMEOUT_MS);
            c.setReadTimeout(TIMEOUT_MS);
            c.setInstanceFollowRedirects(true);
            c.setUseCaches(false);
            c.setRequestProperty("Range", "bytes=" + from + "-" + to);
            int code = c.getResponseCode();
            long skip;
            if (code == HttpURLConnection.HTTP_PARTIAL) {
                skip = 0;
            } else if (code == HttpURLConnection.HTTP_OK) {
                skip = from;
            } else {
                throw new IOException("HTTP " + code + " on " + url);
            }
            try (InputStream in = c.getInputStream()) {
                while (skip > 0) {
                    long s = in.skip(skip);
                    if (s <= 0) {
                        if (in.read() < 0) throw new IOException("short part " + url);
                        s = 1;
                    }
                    skip -= s;
                }
                long remaining = wanted;
                long next = 0;
                while (remaining > 0) {
                    long now = System.currentTimeMillis();
                    if (now >= next) {
                        if (!network.equals(cm.getActiveNetwork())) throw new IOException("the network changed");
                        next = now + NETWORK_CHECK_MS;
                    }
                    int r = in.read(buf, 0, (int) Math.min(buf.length, remaining));
                    if (r < 0) throw new IOException("short part " + url);
                    out.write(buf, 0, r);
                    remaining -= r;
                }
            }
        } finally {
            c.disconnect();
        }
    }
}
