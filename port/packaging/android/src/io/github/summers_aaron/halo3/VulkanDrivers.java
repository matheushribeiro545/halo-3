package io.github.summers_aaron.halo3;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.system.ErrnoException;
import android.system.Os;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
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
