package io.github.summers_aaron.halo3;

import android.app.ActivityManager;
import android.content.ContentResolver;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.net.Uri;
import android.system.ErrnoException;
import android.system.Os;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;
import org.json.JSONException;
import org.json.JSONObject;

// User-imported Vulkan drivers (AdrenoTools package format: a zip with meta.json and the driver library) and the
// launcher's selection. The native side opens the selected driver through libadrenotools in
// port/sdk/runtime/vulkan_host_linux.c, reading the variables in KEYS.
final class VulkanDrivers {
    static final String PREF = "vulkanDriver", SYSTEM = "system";
    // Order matches env(): driver directory, library name, hook directory, adrenotools tmp, Mesa shader cache.
    static final String[] KEYS = {"HALO3_VULKAN_DRIVER", "HALO3_VULKAN_DRIVER_LIB", "HALO3_VULKAN_HOOKS",
                                  "HALO3_VULKAN_TMP", "HALO3_VULKAN_CACHE"};
    private static final long MAX_IMPORT_BYTES = 256L << 20;
    private static final int MAX_IMPORT_ENTRIES = 64, MAX_ENTRY_NAME = 255; // AdrenoTools packages hold 2 to 5 files
    private static final String HOOK_ASSETS = "adrenotools/hooks", HOOK_STAMP = "adrenotools/hooks.sha256";

    static final class Driver {
        final String name, libraryName;
        final File dir;
        Driver(String name, String libraryName, File dir) { this.name = name; this.libraryName = libraryName; this.dir = dir; }
    }

    private VulkanDrivers() {}

    static File root(Context context) { return new File(context.getNoBackupFilesDir(), "drivers"); }
    private static File hooks(Context context) { return new File(context.getNoBackupFilesDir(), "adrenotools/hooks"); }

    // Installed drivers, by folder; folders without a readable meta.json are skipped.
    static List<Driver> installed(Context context) {
        List<Driver> drivers = new ArrayList<>();
        File[] folders = root(context).listFiles();
        if (folders == null) return drivers;
        Arrays.sort(folders);
        for (File folder : folders) {
            if (!folder.isDirectory() || folder.getName().startsWith(".")) continue;
            try { drivers.add(read(folder)); } catch (IOException ignored) {}
        }
        return drivers;
    }

    // The selected driver folder name, or null for the system driver.
    static String selectedFolder(SharedPreferences prefs) {
        String folder = prefs.getString(PREF, SYSTEM);
        return folder == null || folder.isEmpty() || folder.equals(SYSTEM) ? null : folder;
    }

    // The selected driver, or null for the system driver. A selected driver that is gone is an error, never a
    // silent switch back to the system driver.
    static Driver resolve(Context context, SharedPreferences prefs) throws IOException {
        String folder = selectedFolder(prefs);
        if (folder == null) return null;
        File dir = new File(root(context), folder);
        try {
            Driver driver = read(dir);
            if (new File(dir, driver.libraryName).isFile()) return driver;
        } catch (IOException ignored) {}
        throw new IOException("The Vulkan driver \"" + folder + "\" is missing. Choose System driver in Settings.");
    }

    // Extracts an AdrenoTools zip into drivers/<sanitized name>/ and returns the driver name. The zip is user input
    // carrying native code: entries must stay inside the import folder, the total size is capped, and a failed import
    // leaves nothing behind.
    static String importZip(Context context, ContentResolver resolver, Uri uri) throws IOException {
        File root = root(context), tmp = new File(root, ".import.tmp");
        deleteTree(tmp);
        if (!tmp.mkdirs()) throw new IOException("Cannot create " + tmp);
        try {
            String base = tmp.getCanonicalPath() + File.separator;
            long extracted = 0;
            int entries = 0;
            byte[] buffer = new byte[65536];
            try (InputStream raw = resolver.openInputStream(uri)) {
                if (raw == null) throw new IOException("Cannot open the driver package.");
                ZipInputStream zip = new ZipInputStream(new BufferedInputStream(raw));
                for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                    String name = entry.getName();
                    if (++entries > MAX_IMPORT_ENTRIES) throw new IOException("Invalid driver package: too many files.");
                    if (name.length() > MAX_ENTRY_NAME) throw new IOException("Invalid driver package: file name too long.");
                    if (name.contains("..") || name.contains("\\") || name.startsWith("/"))
                        throw new IOException("Invalid driver package: unsafe file path.");
                    File target = new File(tmp, name);
                    if (!target.getCanonicalPath().startsWith(base)) throw new IOException("Invalid driver package: unsafe file path.");
                    if (entry.isDirectory()) { mkdirs(target); continue; }
                    mkdirs(target.getParentFile());
                    try (OutputStream out = new FileOutputStream(target)) {
                        for (int n; (n = zip.read(buffer)) > 0; ) {
                            extracted += n;
                            if (extracted > MAX_IMPORT_BYTES) throw new IOException("Invalid driver package: larger than 256 MiB.");
                            out.write(buffer, 0, n);
                        }
                    }
                }
            } catch (ZipException e) {
                // Also raised by Android 14+ for unsafe entry names, before the checks above.
                throw new IOException("Invalid driver package: " + e.getMessage());
            }
            File meta = new File(tmp, "meta.json");
            if (!meta.isFile()) throw new IOException("Invalid driver package: meta.json is missing.");
            Driver driver = read(tmp);
            if (!new File(tmp, driver.libraryName).isFile())
                throw new IOException("Invalid driver package: " + driver.libraryName + " is missing.");
            String folder = driver.name.replaceAll("[^A-Za-z0-9._-]", "_");
            if (folder.length() > 60) folder = folder.substring(0, 60);
            if (folder.startsWith(".") || folder.equalsIgnoreCase(SYSTEM)) folder = "_" + folder;
            // Re-importing the same name replaces that driver (the selection keeps pointing at it). A different name
            // that sanitizes to the same folder gets a suffix instead of overwriting another driver.
            File dir = new File(root, folder);
            for (int n = 2; dir.exists() && !sameName(dir, driver.name); n++) dir = new File(root, folder + "_" + n);
            File old = new File(root, ".replaced.tmp");
            deleteTree(old);
            if (dir.exists()) Files.move(dir.toPath(), old.toPath(), StandardCopyOption.ATOMIC_MOVE);
            Files.move(tmp.toPath(), dir.toPath(), StandardCopyOption.ATOMIC_MOVE);
            deleteTree(old);
            return driver.name;
        } finally {
            try { deleteTree(tmp); } catch (IOException ignored) {} // never hide the import's own error
        }
    }

    private static boolean sameName(File dir, String name) {
        try { return read(dir).name.equals(name); } catch (IOException e) { return false; }
    }

    static void deleteTree(File file) throws IOException {
        if (Files.isSymbolicLink(file.toPath())) { Files.deleteIfExists(file.toPath()); return; }
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        Files.deleteIfExists(file.toPath());
    }

    // pid of this app's live :game process, or 0. It already opened its Vulkan driver, so a new selection only takes
    // effect in a new process (entry_android.c reuses a running game).
    static int gamePid(Context context) {
        ActivityManager manager = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        List<ActivityManager.RunningAppProcessInfo> processes = manager == null ? null : manager.getRunningAppProcesses();
        if (processes != null)
            for (ActivityManager.RunningAppProcessInfo process : processes)
                if (process.processName.equals(context.getPackageName() + ":game")) return process.pid;
        return 0;
    }

    static Driver read(File dir) throws IOException {
        JSONObject meta = meta(readText(new File(dir, "meta.json")));
        return new Driver(meta.optString("name"), meta.optString("libraryName"), dir);
    }

    // Validates an AdrenoTools meta.json: schemaVersion, name and a plain libraryName file name.
    static JSONObject meta(String text) throws IOException {
        try {
            JSONObject meta = new JSONObject(text);
            if (!(meta.opt("schemaVersion") instanceof Number)) throw new IOException("Invalid driver package: meta.json has no schemaVersion.");
            String name = meta.optString("name", ""), library = meta.optString("libraryName", "");
            if (name.trim().isEmpty() || library.isEmpty()) throw new IOException("Invalid driver package: meta.json needs name and libraryName.");
            if (library.contains("/") || library.contains("\\") || library.contains(".."))
                throw new IOException("Invalid driver package: libraryName must be a plain file name.");
            return meta;
        } catch (JSONException e) {
            throw new IOException("Invalid driver package: meta.json is not valid JSON.");
        }
    }

    private static String readText(File file) throws IOException {
        return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
    }

    // Copies the libadrenotools hook libraries out of the APK (native libraries stay compressed inside it) when the
    // bundled set changed, and creates the directories the native side expects.
    static void prepareHooks(Context context) throws IOException {
        AssetManager assets = context.getAssets();
        File dir = hooks(context), stamp = new File(dir.getParentFile(), "hooks.sha256");
        String bundled;
        try (InputStream in = assets.open(HOOK_STAMP)) { bundled = readStream(in); }
        if (!stamp.isFile() || !readText(stamp).equals(bundled)) {
            if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create " + dir);
            String[] names = assets.list(HOOK_ASSETS);
            if (names == null || names.length == 0) throw new IOException("This build has no Vulkan driver support files.");
            byte[] buffer = new byte[65536];
            for (String name : names) {
                File tmp = new File(dir, name + ".tmp");
                try (InputStream in = assets.open(HOOK_ASSETS + "/" + name); OutputStream out = new FileOutputStream(tmp)) {
                    for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
                }
                Files.move(tmp.toPath(), new File(dir, name).toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            }
            File tmp = new File(stamp.getPath() + ".tmp");
            Files.write(tmp.toPath(), bundled.getBytes(StandardCharsets.UTF_8));
            Files.move(tmp.toPath(), stamp.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        }
        mkdirs(new File(context.getCodeCacheDir(), "adrenotools"));
        mkdirs(new File(context.getNoBackupFilesDir(), "mesa_cache"));
    }

    private static void mkdirs(File dir) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create " + dir);
    }

    private static String readStream(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[4096];
        for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
        return new String(out.toByteArray(), StandardCharsets.UTF_8);
    }

    // Values for KEYS, or null for the system driver.
    static String[] env(Context context, Driver driver) {
        if (driver == null) return null;
        return new String[]{driver.dir.getAbsolutePath(), driver.libraryName, hooks(context).getAbsolutePath(),
                            new File(context.getCodeCacheDir(), "adrenotools").getAbsolutePath(),
                            new File(context.getNoBackupFilesDir(), "mesa_cache").getAbsolutePath()};
    }

    // Sets KEYS for this process, or clears them for the system driver: a reused process must not keep a previous one.
    static void applyEnv(String[] values) throws ErrnoException {
        for (int i = 0; i < KEYS.length; i++) {
            if (values == null || i >= values.length || values[i] == null) Os.unsetenv(KEYS[i]);
            else Os.setenv(KEYS[i], values[i], true);
        }
    }
}
