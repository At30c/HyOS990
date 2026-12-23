// SPDX-License-Identifier: GPL-3.0-or-later
package io.hyos.ota;

import android.content.Context;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/**
 * HyOS990: update query of the HyperOS Updater (com.android.updater).
 *
 * Replaces the body of com.android.updater.y.b(), which asked Xiaomi's miotaV3.php for the
 * JSON response read by new UpdateInfo(String, Context). Here the response is built on the
 * device, in the same format, from the ROM manifest published in the release:
 *
 *   {"device": "y2slte",
 *    "builds": [{"version": "0.2.0", "timestamp": 1795500000,
 *                "filename": "HyOS990_y2slte_0.2.0.zip", "size": 6896518262,
 *                "md5": "...", "changelog": ["line", ...],
 *                "parts": [{"url": "HyOS990_y2slte_0.2.0.zip.001", "size": 2097152000}, ...]}]}
 *
 * Model: io.unica.fota.UpdateChecker from ShitStockMod (At30c/ShitStockModOrSomething fork of
 * Salvo Giangreco's UN1CA, GPL-3.0-or-later): manifest in ro.*.ota.manifest, comparison with
 * ro.*.timestamp, newest build wins, URLs relative to the manifest, 1 MiB and 30 s limits.
 *
 * - "{device}" in ro.hyos.ota.manifest becomes ro.hyos.device, set at boot from the phone model.
 * - The build is offered only if device = ro.hyos.device and timestamp > ro.hyos.timestamp.
 * - Entries with base_timestamp are ignored. Incrementals live inside a build (29/11/2026):
 *   "incrementals": [{"base_version", "base_timestamp", "filename", "size", "md5", "parts",
 *   "payload"}]; on A/B, the one whose base_timestamp equals ro.hyos.timestamp becomes
 *   IncrementRom (its own Payload and parts), the full build stays LatestRom. PartProxy serves both.
 * - The package is always downloaded through PartProxy on 127.0.0.1, even when it is a single
 *   file: the Updater builds the URL as mirror + version + "/" + filename.
 * - A/B devices (ro.boot.slot_suffix set, as on HyOS990 since its virtual A/B): a build must carry
 *   "payload" ({"file_hash", "file_size", "metadata_hash", "metadata_size", "offset"}, the
 *   payload_properties.txt values and the offset of the stored payload.bin inside the OTA ZIP).
 *   It becomes LatestRom.Payload (FILEHASH, FILESIZE, METAHASH, METASIZE, BINOFFSET) plus
 *   ABOption {"download": 4} (DOWNLOADER_ONLY): the Updater downloads the ZIP through PartProxy,
 *   then calls UpdateEngine.applyPayload on the file at that offset (abupdate.UpdateEngineClient).
 *   "Erase" is never sent: it adds POWERWASH=1, a data wipe. Builds without "payload" are
 *   skipped there, since the TWRP path cannot read an encrypted /sdcard.
 * - Without an update, the response only has CurrentRom, which the Updater shows as up to date.
 * - A network failure or an invalid manifest becomes an IOException, which the Updater handles
 *   as a connection error (y.run()).
 */
public final class UpdateQuery {
    static final String TAG = "HyOS990-OTA";
    private static final int LIMIT = 1 << 20;
    private static final int TIMEOUT_MS = 30000;

    private UpdateQuery() {}

    static String prop(String key) {
        String v = miuix.core.util.SystemProperties.get(key, "");
        return v == null ? "" : v.trim();
    }

    private static boolean safe(String s) {
        return s != null && !s.isEmpty() && s.length() <= 128 && s.matches("[A-Za-z0-9._-]+");
    }

    /** JSON in the format of the decrypted miotaV3.php response. */
    public static String json(Context context) throws IOException {
        String device = prop("ro.hyos.device");
        String version = prop("ro.hyos.version");
        String manifest = prop("ro.hyos.ota.manifest");
        long current;
        try {
            current = Long.parseLong(prop("ro.hyos.timestamp"));
        } catch (NumberFormatException e) {
            current = 0;
        }
        if (!safe(device) || !safe(version) || current <= 0) {
            throw new IOException("ROM without ro.hyos.* identification");
        }
        if (manifest.isEmpty()) {
            throw new IOException("ro.hyos.ota.manifest empty: OTA disabled");
        }
        // One ROM serves several models: the manifest is the one of this phone (ro.hyos.device).
        manifest = manifest.replace("{device}", device);
        try {
            JSONObject response = new JSONObject();
            response.put("CurrentRom", rom(device, version, "HyOS990_" + device + "_" + version + ".zip"));
            response.put("Code", new JSONObject().put("code", 0));

            URL base = new URL(manifest);
            JSONObject m = new JSONObject(download(base));
            if (!device.equals(m.optString("device"))) {
                Log.w(TAG, "manifest for another device: " + m.optString("device"));
                return response.toString();
            }
            boolean ab = !prop("ro.boot.slot_suffix").isEmpty();
            JSONArray builds = m.optJSONArray("builds");
            JSONObject best = null;
            for (int i = 0; builds != null && i < builds.length(); i++) {
                JSONObject b = builds.optJSONObject(i);
                if (b == null || b.has("base_timestamp")) continue;
                if (ab && b.optJSONObject("payload") == null) {
                    Log.w(TAG, "skipping " + b.optString("version") + ": no A/B payload");
                    continue;
                }
                long ts = b.optLong("timestamp", 0);
                if (ts > current && (best == null || ts > best.optLong("timestamp", 0))) best = b;
            }
            if (best == null) {
                Log.i(TAG, "no update (current timestamp " + current + ")");
                PartProxy.clear(context);
                return response.toString();
            }

            String newVersion = best.getString("version");
            if (!safe(newVersion)) throw new IOException("invalid version in the manifest");
            JSONObject files = new JSONObject();
            JSONObject latest = offer(base, device, newVersion, best, ab, files);
            JSONArray lines = best.optJSONArray("changelog");
            JSONObject changelog = null;
            if (lines != null && lines.length() > 0) {
                JSONArray cards = new JSONArray();
                for (int i = 0; i < lines.length(); i++) {
                    cards.put(new JSONObject().put("txt", lines.optString(i)));
                }
                changelog = new JSONObject().put("HyOS990 " + newVersion, cards);
                latest.put("changelog", changelog);
            }
            // Incremental (A/B only): the entry whose base_timestamp is exactly the running build.
            JSONObject increment = null;
            JSONArray incs = ab ? best.optJSONArray("incrementals") : null;
            for (int i = 0; incs != null && i < incs.length(); i++) {
                JSONObject inc = incs.optJSONObject(i);
                if (inc == null || inc.optLong("base_timestamp", -1) != current) continue;
                increment = offer(base, device, newVersion, inc, true, files);
                if (changelog != null) increment.put("changelog", changelog);
                Log.i(TAG, "incremental from " + inc.optString("base_version") + " (" + current + ")");
                break;
            }
            if (increment != null) forgetInstalledPackageName(context);
            PartProxy.publish(context, files);
            if (ab) response.put("ABOption", new JSONObject().put("download", 4));
            response.put("LatestRom", latest);
            // The main screen only offers IncrementRom (UpdateActivity: K0.l = UpdateInfo.incremental
            // != null); LatestRom alone is the "full package" of the menu. Without an incremental for
            // this base, IncrementRom repeats the full entry; with the same md5 the Updater
            // (q0.F checkOtaType "same checksum") treats it as the full package. With an
            // incremental, the Updater still falls back to LatestRom after a failed incremental
            // (last_fail_version); its saved current_rom_file_name is dropped above.
            response.put("IncrementRom", increment != null ? increment : new JSONObject(latest.toString()));
            response.put("MirrorList", new JSONArray().put(PartProxy.BASE + "/"));
            Log.i(TAG, "update " + newVersion + " (" + best.optLong("timestamp", 0) + ", "
                    + (increment != null ? "incremental and full" : "full") + ")");
            return response.toString();
        } catch (JSONException e) {
            throw new IOException("invalid manifest", e);
        }
    }

    /**
     * The Updater falls back to LatestRom when its saved current_rom_file_name differs from
     * CurrentRom.filename ("checkOtaType: CurrentRom not Same With Server"). It saves that name
     * from a LatestRom whose filename contains the installed version, and after an update through
     * the Updater its cached response (version_json) still names the full package of the build now
     * installed: on 0.4.0 the saved HyOS990_S20Plus_0.4.0.zip turned the 0.4.1 incremental into a
     * full download (23/12/2026). The incremental offered here matches ro.hyos.timestamp exactly,
     * so the saved name is dropped.
     */
    private static void forgetInstalledPackageName(Context context) {
        android.content.SharedPreferences prefs = context.getSharedPreferences(
                "com.android.updater.UPDATER_PREF", Context.MODE_PRIVATE);
        if (prefs.contains("current_rom_file_name")) {
            prefs.edit().remove("current_rom_file_name").commit();
            Log.i(TAG, "dropped the saved current_rom_file_name: incremental for this build");
        }
    }

    /**
     * One downloadable package of the manifest (the build itself or one of its incrementals):
     * checks name, md5, size and parts, adds its parts to files (served by PartProxy) and returns
     * the Xiaomi RomInfo object, with the Payload for A/B.
     */
    private static JSONObject offer(URL base, String device, String version, JSONObject e, boolean ab,
            JSONObject files) throws JSONException, IOException {
        String file = e.getString("filename");
        String md5 = e.getString("md5").toLowerCase(Locale.US);
        long size = e.getLong("size");
        if (!safe(file) || !md5.matches("[0-9a-f]{32}") || size <= 0) {
            throw new IOException("invalid entry in the manifest");
        }
        JSONArray parts = e.optJSONArray("parts");
        if (parts == null) {
            parts = new JSONArray().put(new JSONObject()
                    .put("url", e.optString("url", file)).put("size", size));
        }
        JSONArray resolved = new JSONArray();
        long sum = 0;
        for (int i = 0; i < parts.length(); i++) {
            JSONObject p = parts.getJSONObject(i);
            long s = p.getLong("size");
            if (s <= 0) throw new IOException("part with invalid size");
            sum += s;
            resolved.put(new JSONObject()
                    .put("url", new URL(base, p.getString("url")).toString()).put("size", s));
        }
        if (sum != size) throw new IOException("sum of the parts differs from size");
        files.put(file, resolved);
        JSONObject rom = rom(device, version, file);
        rom.put("filesize", String.format(Locale.US, "%.1fM", size / 1048576.0));
        rom.put("md5", md5);
        if (ab) rom.put("Payload", payload(e.getJSONObject("payload"), size));
        return rom;
    }

    /** Xiaomi Payload object from the manifest "payload" entry, checked against the ZIP size. */
    private static JSONObject payload(JSONObject p, long zipSize) throws JSONException, IOException {
        String fileHash = p.getString("file_hash");
        String metaHash = p.getString("metadata_hash");
        long fileSize = p.getLong("file_size");
        long metaSize = p.getLong("metadata_size");
        long offset = p.getLong("offset");
        String b64 = "[A-Za-z0-9+/]{43}=";
        if (!fileHash.matches(b64) || !metaHash.matches(b64) || fileSize <= 0 || metaSize <= 0
                || metaSize > fileSize || offset <= 0 || offset + fileSize > zipSize) {
            throw new IOException("invalid A/B payload entry in the manifest");
        }
        return new JSONObject()
                .put("FILEHASH", fileHash).put("FILESIZE", fileSize)
                .put("METAHASH", metaHash).put("METASIZE", metaSize)
                .put("BINOFFSET", offset);
    }

    private static JSONObject rom(String device, String version, String file) throws JSONException {
        return new JSONObject()
                .put("device", device)
                .put("version", version)
                .put("name", "HyOS990 " + version)
                .put("filename", file)
                .put("codebase", prop("ro.build.version.release"))
                .put("branch", "F")
                .put("type", "F");
    }

    private static String download(URL url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) url.openConnection();
        try {
            c.setConnectTimeout(TIMEOUT_MS);
            c.setReadTimeout(TIMEOUT_MS);
            c.setInstanceFollowRedirects(true);
            c.setUseCaches(false);
            int code = c.getResponseCode();
            if (code != HttpURLConnection.HTTP_OK) throw new IOException("HTTP " + code + " on the manifest");
            ByteArrayOutputStream output = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            try (InputStream in = c.getInputStream()) {
                int r;
                while ((r = in.read(buf)) > 0) {
                    if (output.size() + r > LIMIT) throw new IOException("manifest larger than 1 MiB");
                    output.write(buf, 0, r);
                }
            }
            return new String(output.toByteArray(), StandardCharsets.UTF_8);
        } finally {
            c.disconnect();
        }
    }
}
