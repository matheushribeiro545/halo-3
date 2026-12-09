package io.github.summers_aaron.halo3;

import org.json.*;
import java.io.*;
import java.math.BigInteger;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.util.*;
import java.util.regex.*;

final class Release {
    private static final Pattern VERSION = Pattern.compile("v?(\\d+)\\.(\\d+)\\.(\\d+)(?:\\.(\\d+))?(?:-(\\d+)-g[0-9a-fA-F]+)?(?:-dirty)?");
    private static final Pattern PRERELEASE_CURRENT = Pattern.compile("v?(\\d+)\\.(\\d+)\\.(\\d+)(?:\\.(\\d+))?-(?:alpha|beta|rc)(?:\\.\\d+)*(?:-(\\d+)-g[0-9a-fA-F]+)?(?:-dirty)?");
    static final Pattern SEED = Pattern.compile("pipeline_keys\\.v2\\.[0-9a-fA-F]{8}\\.bin");
    static final String CHECKSUMS = "SHA256SUMS.txt";
    static final String ARM64_APK = "Halo3-Android-arm64.apk";
    final String tag;
    final List<Asset> data = new ArrayList<>();
    Asset apk, sums, apkSum;

    static boolean newer(String candidate, String current) {
        Matcher a = VERSION.matcher(candidate);
        if (!a.matches()) return false;
        Matcher b = VERSION.matcher(current);
        boolean currentPre = false;
        if (!b.matches()) {
            b = PRERELEASE_CURRENT.matcher(current);
            if (!b.matches()) return false;
            currentPre = true;
        }
        for (int i = 1; i <= 5; i++) {
            BigInteger x = new BigInteger(a.group(i) == null ? "0" : a.group(i));
            BigInteger y = new BigInteger(b.group(i) == null ? "0" : b.group(i));
            int cmp = x.compareTo(y);
            if (cmp != 0) return cmp > 0;
        }
        return currentPre;
    }

    static URL url(String address) throws IOException {
        URL url = new URL(address);
        if (url.getHost().isEmpty() || url.getUserInfo() != null) throw new IOException("Invalid release URL.");
        if (!url.getProtocol().equals("https") && !(url.getProtocol().equals("http") &&
                Arrays.asList("localhost", "127.0.0.1", "10.0.2.2").contains(url.getHost())))
            throw new IOException("Use an HTTPS release URL or a local test server.");
        return url;
    }

    static final class Asset {
        final String name, digest;
        final URL url;
        final long size;
        Asset(JSONObject object) throws JSONException, IOException {
            name = object.getString("name");
            url = url(object.getString("browser_download_url"));
            String raw = object.optString("digest");
            digest = raw.startsWith("sha256:") ? hash(raw.substring(7)) : null;
            size = object.optLong("size", -1);
        }
        String checksum(String manifest) throws IOException {
            if (manifest == null && digest != null) return digest;
            String match = null;
            if (manifest != null) {
                for (String line : manifest.split("\\r?\\n")) {
                    Matcher m = Pattern.compile("^([0-9a-fA-F]{64})\\s+\\*?(?:\\./)?(.+)$").matcher(line);
                    if (m.matches() && m.group(2).equals(name)) {
                        if (match != null) throw new IOException("Duplicate SHA-256 for " + name);
                        match = hash(m.group(1));
                    }
                }
            }
            if (match == null) throw new IOException("The release has no SHA-256 for " + name);
            if (digest != null && !digest.equals(match)) throw new IOException("Conflicting release checksums for " + name);
            return match;
        }
    }

    private static JSONObject pickRelease(String json) throws IOException, JSONException {
        String trimmed = json.trim();
        if (!trimmed.startsWith("[")) return new JSONObject(trimmed);
        JSONArray list = new JSONArray(trimmed);
        JSONObject fallback = null;
        for (int i = 0; i < list.length(); i++) {
            JSONObject cand = list.getJSONObject(i);
            if (cand.optBoolean("draft") || cand.optBoolean("prerelease")) continue;
            if (fallback == null) fallback = cand;
            JSONArray assets = cand.optJSONArray("assets");
            if (assets == null) continue;
            for (int j = 0; j < assets.length(); j++) {
                String lower = assets.getJSONObject(j).optString("name", "").toLowerCase(Locale.ROOT);
                if (lower.matches("halo3-[a-z0-9._-]+\\.apk") && !lower.contains("x86") &&
                        !lower.contains("armeabi") && !lower.contains("armv7"))
                    return cand;
            }
        }
        if (fallback != null) return fallback;
        throw new IOException("No published release found.");
    }

    Release(String json) throws IOException, JSONException {
        JSONObject release = pickRelease(json);
        tag = release.getString("tag_name");
        JSONArray assets = release.getJSONArray("assets");
        Set<String> names = new HashSet<>();
        int best = 0;
        for (int i = 0; i < assets.length(); i++) {
            JSONObject info = assets.getJSONObject(i);
            String name = info.getString("name");
            if (!names.add(name)) throw new IOException("Duplicate release asset: " + name);
            if (name.equals(CHECKSUMS)) sums = new Asset(info);
            else if (name.equals(ARM64_APK + ".sha256")) apkSum = new Asset(info);
            else if (name.equals(DiscImport.PERFORMANCE) || SEED.matcher(name).matches()) data.add(new Asset(info));
            else {
                String lower = name.toLowerCase(Locale.ROOT);
                if (!lower.matches("halo3-[a-z0-9._-]+\\.apk") || lower.contains("x86") ||
                        lower.contains("armeabi") || lower.contains("armv7")) continue;
                int rank = ARM64_APK.equalsIgnoreCase(name) ? 3 : lower.contains("arm64") ? 2 : 1;
                if (rank > best) { apk = new Asset(info); best = rank; }
            }
        }
    }

    private static String hash(String input) throws IOException {
        if (!input.matches("[a-fA-F0-9]{64}")) throw new IOException("Invalid release SHA-256.");
        return input.toLowerCase(Locale.ROOT);
    }

    static HttpURLConnection connect(URL start) throws IOException {
        URL url = start;
        for (int i = 0; i < 6; i++) {
            HttpURLConnection c = (HttpURLConnection)url.openConnection();
            c.setConnectTimeout(5000);
            c.setReadTimeout(20000);
            c.setRequestProperty("User-Agent", "Halo3-Android");
            c.setInstanceFollowRedirects(false);
            try {
                int code = c.getResponseCode();
                if (code == 200) return c;
                String location = c.getHeaderField("Location");
                if (code < 300 || code >= 400 || location == null) throw new IOException("Release server returned HTTP " + code);
                URL next = url(new URL(url, location).toString());
                if (url.getProtocol().equals("https") && !next.getProtocol().equals("https"))
                    throw new IOException("Insecure release redirect.");
                url = next;
            } catch (IOException e) {
                c.disconnect();
                throw e;
            }
            c.disconnect();
        }
        throw new IOException("Too many release redirects.");
    }

    static String text(URL url) throws IOException {
        HttpURLConnection c = connect(url);
        try (InputStream in = c.getInputStream(); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) {
                if (out.size() + n > 1024 * 1024) throw new IOException("Release metadata is too large.");
                out.write(buf, 0, n);
            }
            return out.toString(StandardCharsets.UTF_8.name());
        } finally { c.disconnect(); }
    }

    // The old inode remains readable by the running game until it closes it.
    static void verifiedCopy(InputStream input, File dest, long size, String expected,
                             DiscImport.Progress progress) throws IOException {
        MessageDigest md;
        try { md = MessageDigest.getInstance("SHA-256"); }
        catch (NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
        File tmp = new File(dest.getParentFile(), "." + dest.getName() + ".tmp");
        try {
            try (FileOutputStream output = new FileOutputStream(tmp)) {
                DiscImport.copy(new DigestInputStream(input, md), output, -1, new byte[262144], (name, done, unused) -> {
                    if (size >= 0 && done > size) throw new IOException("Release file exceeds expected size.");
                    progress.show(dest.getName(), done, size);
                });
                output.getFD().sync();
            }
            String actual = String.format(Locale.ROOT, "%064x", new BigInteger(1, md.digest()));
            if ((size >= 0 && tmp.length() != size) || !actual.equals(hash(expected)))
                throw new IOException("SHA-256 or size verification failed for " + dest.getName());
            if (dest.getName().equals(DiscImport.PERFORMANCE) && !DiscImport.validPack(tmp))
                throw new IOException("The downloaded shader pack has an invalid header.");
            Files.move(tmp.toPath(), dest.toPath(), StandardCopyOption.ATOMIC_MOVE);
        } finally { Files.deleteIfExists(tmp.toPath()); }
    }

    static void download(Asset asset, File dest, String expected, DiscImport.Progress progress) throws IOException {
        HttpURLConnection c = connect(asset.url);
        try (InputStream in = c.getInputStream()) {
            verifiedCopy(in, dest, asset.size, expected, progress);
        } finally { c.disconnect(); }
    }
}
