package io.github.summers_aaron.halo3;

import android.app.*;
import android.content.*;
import android.content.res.*;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.*;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;

public final class Halo3LauncherActivity extends Activity implements LauncherModel.Listener {
    private static final int GOLD = 0xffefc477, CYAN = 0xff9ddcef, INK = 0xff101923,
            TEXT = 0xffedf4f8, MUTED = 0xffb2c2cf, LINE = 0xff405462;
    static final String SETUP = "io.github.summers_aaron.halo3.SETUP";
    private static final int INSTALL_PERMISSION = 5;
    private LauncherModel model;
    private boolean autoPending, resumed, ready, installGranted;
    private String requestedTag;
    private LinearLayout content, primary, secondary;
    private ScrollView scroll;
    private ProgressBar bar;
    private TextView transfer;
    private File activePack, userData;
    private boolean hasDisc;
    private boolean compact;
    private int mapCount;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        Intent intent = getIntent();
        if (!isTaskRoot() && (intent.getAction() == null ||
                (Intent.ACTION_MAIN.equals(intent.getAction()) && intent.hasCategory(Intent.CATEGORY_LAUNCHER)))) {
            // Some launchers start MAIN again above the running game.
            finish();
            return;
        }
        model = LauncherModel.get(this);
        autoPending = state == null ? !SETUP.equals(getIntent().getAction()) : state.getBoolean("auto");
        if (state != null) {
            requestedTag = state.getString("requestedTag");
            installGranted = state.getBoolean("installGranted");
        }
        model.listener = this;
        layout();
        model.prepare();
    }
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (isFinishing()) return;
        setIntent(intent);
        autoPending = !SETUP.equals(intent.getAction()) && (autoPending || !model.busy);
        model.listener = this;
        model.prepare();
        changed(false);
    }
    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putBoolean("auto", autoPending);
        state.putString("requestedTag", requestedTag);
        state.putBoolean("installGranted", installGranted);
    }
    @Override protected void onResume() {
        super.onResume();
        if (isFinishing()) return;
        resumed = true;
        model.listener = this;
        changed(false);
    }
    @Override protected void onPause() { resumed = false; super.onPause(); }
    @Override protected void onDestroy() {
        if (model != null && model.listener == this) model.listener = null;
        super.onDestroy();
    }
    @Override public void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        if (isFinishing()) return;
        layout();
        changed(false);
    }

    private int dp(float n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    private LinearLayout column() {
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        return col;
    }
    private void pad(View view, int x, int y) { view.setPadding(dp(x), dp(y), dp(x), dp(y)); }
    private TextView label(LinearLayout parent, String value, int size, int color) {
        TextView text = new TextView(this);
        text.setText(value);
        text.setTextColor(color);
        text.setTextSize(size);
        text.setGravity(Gravity.CENTER_VERTICAL);
        if (size >= 18) text.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        parent.addView(text);
        return text;
    }
    private GradientDrawable shape(int first, int last, int radius, int stroke) {
        GradientDrawable d = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{first, last});
        d.setCornerRadius(dp(radius));
        if (stroke != 0) d.setStroke(dp(1), stroke);
        return d;
    }
    // A cropped orbital ring echoes the home-screen emblem on the primary card.
    private final class LibraryCard extends LinearLayout {
        private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
        LibraryCard() {
            super(Halo3LauncherActivity.this);
            setWillNotDraw(false);
            setClipToOutline(true);
            ring.setStyle(Paint.Style.STROKE);
        }
        @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
            super.onSizeChanged(w, h, oldW, oldH);
            ring.setShader(new LinearGradient(w - dp(142), 0, w, dp(72), 0x0073b3d0, 0x6082b8c5, Shader.TileMode.CLAMP));
        }
        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            canvas.save();
            canvas.rotate(-28, getWidth(), 0);
            ring.setStrokeWidth(dp(8));
            canvas.drawOval(getWidth() - dp(148), -dp(50), getWidth() + dp(66), dp(48), ring);
            ring.setStrokeWidth(dp(1));
            canvas.drawOval(getWidth() - dp(139), -dp(43), getWidth() + dp(57), dp(41), ring);
            canvas.restore();
        }
    }

    private LinearLayout card(LinearLayout parent, boolean hero) {
        LinearLayout box = hero ? new LibraryCard() : column();
        box.setOrientation(LinearLayout.VERTICAL);
        pad(box, compact ? 12 : 20, compact ? 10 : 18);
        box.setBackground(shape(hero ? 0xff243a49 : 0xff1a2834, hero ? 0xff152330 : 0xff16212a, 16,
                hero ? 0xff4d6878 : 0xff344651));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.bottomMargin = dp(compact ? 8 : 12);
        parent.addView(box, lp);
        return box;
    }
    private Button action(LinearLayout parent, String title, boolean accented, Runnable click) {
        Button b = new Button(this);
        b.setText(title);
        b.setAllCaps(false);
        b.setTextSize(16);
        b.setTextColor(accented ? INK : TEXT);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        b.setMinHeight(dp(50));
        b.setGravity(Gravity.CENTER);
        pad(b, 12, 8);
        int normal = accented ? GOLD : 0xff273946;
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_focused}, shape(normal, normal, 9, CYAN));
        states.addState(new int[0], shape(normal, normal, 9, accented ? 0 : LINE));
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x447bcadd), states, null));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = dp(compact ? 4 : 8);
        if (parent.getOrientation() == LinearLayout.HORIZONTAL) {
            lp.width = 0;
            lp.height = LinearLayout.LayoutParams.MATCH_PARENT;
            lp.weight = 1;
            if (parent.getChildCount() != 0) lp.leftMargin = dp(8);
        }
        parent.addView(b, lp);
        b.setOnClickListener(v -> click.run());
        return b;
    }

    private void layout() {
        scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackground(shape(0xff111f2b, 0xff090f15, 0, 0));
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets safe = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(safe.left, safe.top, safe.right, safe.bottom);
            }
            return insets;
        });
        setContentView(scroll);
        LinearLayout center = column();
        center.setGravity(Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        scroll.addView(center);
        content = column();
        int width = getResources().getConfiguration().screenWidthDp;
        boolean wide = width >= 680;
        compact = wide && getResources().getConfiguration().screenHeightDp < 480;
        center.addView(content, new LinearLayout.LayoutParams(width > 960 ? dp(960) : -1, -2));
        pad(content, wide ? 28 : 16, compact ? 6 : wide ? 16 : 24);

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        content.addView(header);
        ImageView mark = new ImageView(this);
        mark.setImageResource(R.drawable.halo3_mark);
        int markSize = dp(compact ? 42 : 54);
        header.addView(mark, new LinearLayout.LayoutParams(markSize, markSize));
        TextView name = label(header, "HALO 3", 26, TEXT);
        name.setLetterSpacing(.14f);
        name.setPadding(dp(10), 0, 0, 0);
        name.setLayoutParams(new LinearLayout.LayoutParams(0, -2, 1));
        TextView version = label(header, model.updates.version.replaceFirst("-(\\d+)-g[0-9a-fA-F]+$", " · build $1"), 12, MUTED);
        version.setGravity(Gravity.END);
        LinearLayout panels = new LinearLayout(this);
        panels.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        panels.setPadding(0, dp(compact ? 6 : 16), 0, 0);
        content.addView(panels);
        primary = column();
        secondary = column();
        if (wide) {
            panels.addView(primary, new LinearLayout.LayoutParams(0, -2, 1.25f));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
            lp.leftMargin = dp(14);
            panels.addView(secondary, lp);
        } else { panels.addView(primary); panels.addView(secondary); }
    }

    private File resolve(String path) {
        File file = new File(path);
        return file.isAbsolute() ? file : new File(getFilesDir(), path);
    }
    private File shaderPack(GameIni ini) {
        String configured = ini.get("paths", "shaders_pack", "");
        if (!configured.isEmpty()) {
            File file = resolve(configured);
            return DiscImport.validPack(file) ? file : null;
        }
        // Match port_config's automatic search for existing Android installations.
        String dataDir = ini.get("paths", "userdata_dir", "");
        File user = dataDir.isEmpty() ? getFilesDir() : resolve(dataDir);
        File managed = new File(user, "shaders/halo3_shaders.pack");
        File bindless = new File(user, "shaders/halo3_shaders.abi6.pack");
        if (DiscImport.validPack(managed)) return DiscImport.validPack(bindless) ? bindless : managed;
        for (String name : new String[]{DiscImport.XENOS, "halo3_shaders_all.pack", "halo3_shaders.pack", DiscImport.PERFORMANCE}) {
            for (File folder : new File[]{model.root, getFilesDir()}) {
                File file = new File(folder, name);
                if (DiscImport.validPack(file)) return file;
            }
        }
        return DiscImport.validPack(bindless) ? bindless : null;
    }
    private void inspect() throws IOException {
        ready = hasDisc = false;
        activePack = null;
        if (!model.prepared || model.root == null) return;
        GameIni ini = model.updates.ini();
        activePack = shaderPack(ini);
        String dataDir = ini.get("paths", "userdata_dir", "");
        userData = dataDir.isEmpty() ? getFilesDir() : resolve(dataDir);
        String mapsDir = ini.get("paths", "maps_dir", "");
        File disc = mapsDir.isEmpty() ? model.root : resolve(mapsDir);
        if (!mapsDir.isEmpty() && new File(disc, "mainmenu.map").isFile() && !new File(disc, "maps").isDirectory())
            disc = disc.getParentFile();
        File menu = new File(disc, "maps/mainmenu.map"), xex = new File(disc, "default.xex");
        hasDisc = menu.isFile() && xex.isFile() && DiscImport.startsWith(xex, "XEX2") && DiscImport.map(menu);
        String[] maps = new File(disc, "maps").list((dir, name) -> name.endsWith(".map"));
        mapCount = maps == null ? 0 : maps.length;
        ready = hasDisc && activePack != null;
    }
    private void play() {
        autoPending = false;
        VulkanDrivers.Driver driver;
        try {
            driver = VulkanDrivers.resolve(this, model.updates.prefs);
            if (driver != null) VulkanDrivers.prepareHooks(this);
        } catch (IOException e) { showError(LauncherModel.error(e)); return; }
        model.optimize(activePack, userData, driver);
    }
    @Override public void changed(boolean progressOnly) {
        if (isFinishing() || isDestroyed()) return;
        if (resumed && model.launchPack != null) {
            Intent game = new Intent(this, Halo3GameActivity.class)
                    .putExtra("shaderPack", model.launchPack.getAbsolutePath())
                    .putExtra("userData", model.launchData.getAbsolutePath())
                    .putExtra("vulkanEnv", VulkanDrivers.env(this, model.launchDriver));
            model.launchPack = model.launchData = null;
            model.launchDriver = null;
            // Keep MAIN as the task root so both Recents and the home icon restore the game.
            startActivity(game);
            return;
        }
        if (progressOnly) { updateProgress(); return; }
        try { inspect(); } catch (IOException e) { ready = false; model.message = LauncherModel.error(e); }
        if (resumed && autoPending && ready && !model.busy && model.updates.prefs.getBoolean("auto", false)) {
            play();
            return;
        }
        if (resumed && installGranted && model.prepared && !model.busy) {
            if (model.available != null && model.available.tag.equals(requestedTag)) {
                installGranted = false;
                requestedTag = null;
                model.install();
                return;
            }
            if (!model.checking) {
                installGranted = false;
                requestedTag = null;
                model.message = "Install permission granted. Check for updates to see available releases.";
            }
        }
        primary.removeAllViews();
        secondary.removeAllViews();
        bar = null;
        if (model.busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        LinearLayout hero = card(primary, true);
        String title = model.optimizing ? "Optimizing shaders" : model.busy ? (model.installing ? "Installing update" : model.cancellable ? "Importing files" : "Preparing library")
                : activePack != null && activePack.equals(model.incompatiblePack) ? "Graphics compatibility"
                : ready ? "Ready to play" : hasDisc ? "Add a shader pack" : "Set up Halo 3";
        label(hero, title, 28, TEXT);
        if (model.busy) {
            bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, dp(8));
            lp.topMargin = dp(16);
            hero.addView(bar, lp);
            transfer = label(hero, "", 14, MUTED);
            transfer.setPadding(0, dp(10), 0, 0);
            updateProgress();
            if (model.cancellable) action(hero, model.optimizing ? "Cancel" : "Cancel import", false, () -> model.canceled = true);
        } else if (ready) {
            label(hero, mapCount + " map files   ·   " + packLabel(activePack), 15, MUTED);
            action(hero, "Play Halo 3", true, this::play);
        } else {
            label(hero, hasDisc ? "Choose a Halo 3 shader pack or check for a game data update." :
                    "Import your Halo 3 disc image or the folder containing default.xex.", 16, MUTED);
            if (model.prepared && !hasDisc) {
                action(hero, "Import Halo 3 disc ISO", true, () -> pick(LauncherModel.ISO));
                action(hero, "Import extracted folder", false, () -> pick(LauncherModel.TREE));
            } else if (model.prepared) action(hero, "Import shader pack", true, () -> pick(LauncherModel.PACK));
            else action(hero, "Retry setup", false, model::prepare);
        }
        if (!model.message.isEmpty()) {
            TextView m = label(hero, model.message, 15, GOLD);
            m.setPadding(0, dp(12), 0, 0);
            m.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        }
        if (!model.busy && model.prepared && hasDisc) {
            LinearLayout library = card(primary, false);
            label(library, "DLC Map Packs", 19, TEXT);
            LinearLayout actions = library;
            if (compact) {
                actions = new LinearLayout(this);
                library.addView(actions);
            }
            action(actions, "Add ODST Disc 2 (MP) ISO", false, () -> pick(LauncherModel.ODST));
            action(actions, "Import game files", false, this::importMenu);
        }
        LinearLayout release = card(secondary, false);
        label(release, "Updates", 19, TEXT);
        label(release, model.updateStatus, 15, MUTED);
        if (!model.busy && model.prepared) {
            if (model.available != null) action(release, "Install " + model.available.tag, true, this::install);
            Button check = action(release, model.checking ? "Checking…" : "Check for updates", false, () -> model.check(true));
            check.setEnabled(!model.checking);
        }
        if (!model.busy && model.prepared) {
            LinearLayout settings = card(secondary, false);
            label(settings, "Settings", 19, TEXT);
            label(settings, "Display, shaders and launch preferences", 15, MUTED);
            action(settings, "Open settings", false, this::settings);
        }
    }

    private String packLabel(File pack) {
        return LauncherModel.displayName(pack.getName());
    }
    private void updateProgress() {
        if (bar == null) return;
        boolean known = model.total > 0;
        int percent = known ? (int)(100 * (double)model.bytes / model.total) : 0;
        bar.setIndeterminate(!known);
        if (known) bar.setProgress(percent);
        if (model.optimizing) {
            transfer.setText(known ? String.format(Locale.US, "Preparing graphics for this device (%,d / %,d)...\n%d%%",
                    model.bytes, model.total, percent) : "Preparing graphics for this device...");
            return;
        }
        transfer.setText(LauncherModel.displayName(model.progressFile) + (known ? String.format(Locale.ROOT, "\n%d%%  ·  %.1f / %.1f MiB",
                percent, model.bytes / 1048576., model.total / 1048576.) :
                model.bytes > 0 ? String.format(Locale.ROOT, "\n%.1f MiB copied", model.bytes / 1048576.) : ""));
    }
    private void importMenu() {
        String[] labels = {"Halo 3 disc ISO", "Extracted folder", "Shader pack"};
        int[] kinds = {LauncherModel.ISO, LauncherModel.TREE, LauncherModel.PACK};
        new AlertDialog.Builder(this).setTitle("Import game files").setItems(labels, (d, i) -> pick(kinds[i])).show();
    }
    private void pick(int kind) {
        autoPending = false;
        Intent intent = new Intent(kind == LauncherModel.TREE ? Intent.ACTION_OPEN_DOCUMENT_TREE : Intent.ACTION_OPEN_DOCUMENT);
        if (kind != LauncherModel.TREE) intent.setType("*/*").addCategory(Intent.CATEGORY_OPENABLE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        try { startActivityForResult(intent, kind); }
        catch (ActivityNotFoundException e) { showError("Install or enable an Android document picker to import files."); }
    }
    private void install() {
        autoPending = false;
        if (getPackageManager().canRequestPackageInstalls()) { model.install(); return; }
        requestedTag = model.available.tag;
        new AlertDialog.Builder(this).setTitle("Allow Halo 3 updates")
                .setMessage("Turn on “Allow from this source” for Halo 3, then return to confirm the update.")
                .setPositiveButton("Open Android settings", (d, i) -> {
                    try { startActivityForResult(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                            Uri.parse("package:" + getPackageName())), INSTALL_PERMISSION); }
                    catch (ActivityNotFoundException e) { showError("Open Android Settings → Install unknown apps → Halo 3."); }
                }).setNegativeButton("Cancel", null).show();
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == INSTALL_PERMISSION) {
            installGranted = getPackageManager().canRequestPackageInstalls() && requestedTag != null;
            changed(false);
        } else if ((request >= LauncherModel.ISO && request <= LauncherModel.PACK || request == LauncherModel.DRIVER) &&
                result == RESULT_OK && data != null && data.getData() != null) {
            Uri document = data.getData();
            // A game in the background keeps the driver files it opened; replacing the selected driver must restart it.
            int game = request == LauncherModel.DRIVER && VulkanDrivers.selectedFolder(model.updates.prefs) != null
                    ? VulkanDrivers.gamePid(this) : 0;
            if (game == 0) { model.importDocument(request, document); return; }
            new AlertDialog.Builder(this)
                    .setMessage("The game is running in the background and will be closed to import a Vulkan driver.")
                    .setNegativeButton("Cancel", null)
                    .setPositiveButton("Continue", (d, w) -> {
                        android.os.Process.killProcess(game);
                        model.importDocument(request, document);
                    })
                    .show();
        }
    }
    private void showError(String text) {
        new AlertDialog.Builder(this).setMessage(text).setPositiveButton("Close", null).show();
    }
    private Spinner choice(LinearLayout form, String title, String selected, String... options) {
        TextView label = label(form, title, 14, CYAN);
        label.setPadding(0, dp(12), 0, 0);
        List<String> choices = new ArrayList<>(Arrays.asList(options));
        if (!choices.contains(selected)) choices.add(0, selected);
        Spinner spinner = new Spinner(this);
        spinner.setId(View.generateViewId());
        label.setLabelFor(spinner.getId());
        ArrayAdapter<String> adapter = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, choices);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        spinner.setAdapter(adapter);
        spinner.setSelection(choices.indexOf(selected));
        spinner.setMinimumHeight(dp(48));
        form.addView(spinner);
        return spinner;
    }
    private void settings() {
        autoPending = false;
        try {
            GameIni snapshot = model.updates.ini();
            LinearLayout form = column();
            pad(form, 24, 6);
            DisplayResolutions sizes = new DisplayResolutions(this, snapshot);
            String[] values = sizes.labels.keySet().toArray(new String[0]);
            Spinner resolution = choice(form, "Resolution", sizes.labels.get(sizes.selected),
                    sizes.labels.values().toArray(new String[0]));
            Spinner fps = choice(form, "FPS cap", snapshot.get("display", "fps_cap", "60"), "60", "120");
            Spinner shadow = choice(form, "Shadow resolution", snapshot.get("display", "shadow_resolution", "512"), "512", "1024");
            Map<String, String> packs = new LinkedHashMap<>();
            File clean = new File(model.root, DiscImport.PERFORMANCE), xenos = new File(model.root, DiscImport.XENOS);
            if (DiscImport.validPack(clean)) packs.put("Performance", clean.toString());
            if (DiscImport.validPack(xenos)) packs.put("Original", xenos.toString());
            String selected = "Automatic";
            for (Map.Entry<String, String> pack : packs.entrySet())
                if (activePack != null && pack.getValue().equals(activePack.toString())) selected = pack.getKey();
            String configured = snapshot.get("paths", "shaders_pack", "");
            if (selected.equals("Automatic") && !configured.isEmpty()) {
                selected = "Configured (" + packLabel(new File(configured)) + ")";
                packs.put(selected, configured);
            }
            String original = selected;
            Spinner shader = choice(form, "Shader pack", selected, packs.keySet().toArray(new String[0]));
            Map<String, String> drivers = new LinkedHashMap<>(); // label -> folder; labels are made unique
            drivers.put("System driver", VulkanDrivers.SYSTEM);
            String driverFolder = VulkanDrivers.selectedFolder(model.updates.prefs);
            String driverLabel = driverFolder == null ? "System driver" : driverFolder;
            for (VulkanDrivers.Driver d : VulkanDrivers.installed(this)) {
                String label = drivers.containsKey(d.name) ? d.name + " (" + d.dir.getName() + ")" : d.name;
                drivers.put(label, d.dir.getName());
                if (d.dir.getName().equals(driverFolder)) driverLabel = label;
            }
            // A selected driver that is gone keeps its folder name as label, so saving does not silently drop it.
            if (!drivers.containsKey(driverLabel)) drivers.put(driverLabel, driverFolder);
            String currentDriver = driverFolder == null ? VulkanDrivers.SYSTEM : driverFolder;
            Spinner vulkanDriver = choice(form, "Vulkan driver", driverLabel, drivers.keySet().toArray(new String[0]));
            String mapsDirCfg = snapshot.get("paths", "maps_dir", "");
            File discDir = mapsDirCfg.isEmpty() ? model.root : resolve(mapsDirCfg);
            if (!mapsDirCfg.isEmpty() && new File(discDir, "mainmenu.map").isFile() && !new File(discDir, "maps").isDirectory())
                discDir = discDir.getParentFile();
            int langMask = DiscImport.scanMapLanguages(new File(discDir, "maps/mainmenu.map"));
            Map<String, String> langMap = new LinkedHashMap<>();
            langMap.put("Auto (System)", "auto");
            String[][] allLangs = {
                {"0", "en", "English"}, {"3", "fr", "French"}, {"2", "de", "German"},
                {"4", "es", "Spanish"}, {"5", "es-mx", "Spanish (MX)"}, {"6", "it", "Italian"},
                {"10", "pt", "Portuguese"}, {"1", "ja", "Japanese"}, {"7", "ko", "Korean"},
                {"8", "zh-tw", "Chinese (Trad.)"}, {"9", "zh-cn", "Chinese (Simp.)"}, {"11", "pl", "Polish"}
            };
            String curLangCode = snapshot.get("display", "language", "auto").trim().toLowerCase(Locale.ROOT);
            String curLangLabel = "Auto (System)";
            for (String[] entry : allLangs) {
                int bit = Integer.parseInt(entry[0]);
                if ((langMask & (1 << bit)) != 0 || entry[1].equals(curLangCode)) {
                    langMap.put(entry[2], entry[1]);
                    if (entry[1].equals(curLangCode)) curLangLabel = entry[2];
                }
            }
            String originalLang = curLangLabel;
            Spinner language = choice(form, "Language", curLangLabel, langMap.keySet().toArray(new String[0]));
            Switch auto = new Switch(this);
            auto.setText("Auto-launch when ready");
            auto.setMinHeight(dp(56));
            auto.setChecked(model.updates.prefs.getBoolean("auto", false));
            form.addView(auto);
            label(form, "Long-press the app icon for Setup & Updates.", 14, MUTED);
            Button importPack = action(form, "Import shader pack", false, () -> pick(LauncherModel.PACK));
            Button importDriver = action(form, "Import driver", false, () -> pick(LauncherModel.DRIVER));
            TextView sourceLabel = label(form, "Release feed URL", 14, CYAN);
            sourceLabel.setPadding(0, dp(16), 0, 0);
            EditText endpoint = new EditText(this);
            endpoint.setSingleLine();
            endpoint.setId(View.generateViewId());
            sourceLabel.setLabelFor(endpoint.getId());
            endpoint.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_URI);
            endpoint.setText(model.updates.endpoint());
            endpoint.setTextSize(14);
            endpoint.setMinHeight(dp(48));
            form.addView(endpoint);
            form.setFocusableInTouchMode(true);
            ScrollView sheet = new ScrollView(this);
            sheet.addView(form);
            AlertDialog dialog = new AlertDialog.Builder(this).setTitle("Settings").setView(sheet)
                    .setNegativeButton("Cancel", null).setPositiveButton("Save", null).create();
            importPack.setOnClickListener(v -> { dialog.dismiss(); pick(LauncherModel.PACK); });
            importDriver.setOnClickListener(v -> { dialog.dismiss(); pick(LauncherModel.DRIVER); });
            dialog.show();
            Runnable save = () -> {
                try {
                    String feed = endpoint.getText().toString().trim();
                    if (feed.isEmpty()) feed = model.updates.assetLine("update-url.txt");
                    Release.url(feed);
                    GameIni ini = model.updates.ini();
                    String value = values[resolution.getSelectedItemPosition()];
                    boolean edited = !value.equals(sizes.selected);
                    if (edited) ini.set("display", "resolution", value);
                    edited |= applyChoice(ini, snapshot, "fps_cap", fps, "60");
                    edited |= applyChoice(ini, snapshot, "shadow_resolution", shadow, "1024");
                    String chosen = shader.getSelectedItem().toString();
                    if (!chosen.equals(original)) {
                        ini.set("paths", "shaders_pack", packs.get(chosen));
                        edited = true;
                    }
                    String chosenLang = language.getSelectedItem().toString();
                    if (!chosenLang.equals(originalLang)) {
                        String code = langMap.get(chosenLang);
                        if (code != null) {
                            ini.set("display", "language", code);
                            edited = true;
                        }
                    }
                    if (edited) ini.save();
                    boolean newFeed = !feed.equals(model.updates.endpoint());
                    model.updates.prefs.edit().putBoolean("auto", auto.isChecked()).putString("endpoint", feed)
                            .putString(VulkanDrivers.PREF, drivers.get(vulkanDriver.getSelectedItem().toString())).apply();
                    if (newFeed) model.feedChanged();
                    dialog.dismiss();
                    changed(false);
                } catch (IOException e) { showError(LauncherModel.error(e)); }
            };
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                String folder = drivers.get(vulkanDriver.getSelectedItem().toString());
                int game = folder.equals(currentDriver) ? 0 : VulkanDrivers.gamePid(this);
                if (game == 0) { save.run(); return; }
                new AlertDialog.Builder(this)
                        .setMessage("The game is running in the background and will be closed to switch the Vulkan driver.")
                        .setNegativeButton("Cancel", null)
                        .setPositiveButton("Continue", (d, w) -> {
                            save.run();
                            if (!dialog.isShowing()) android.os.Process.killProcess(game); // save dismisses only on success
                        })
                        .show();
            });
        } catch (IOException e) { showError(LauncherModel.error(e)); }
    }
    private boolean applyChoice(GameIni ini, GameIni before, String key, Spinner spinner, String fallback) {
        String value = spinner.getSelectedItem().toString();
        if (value.equals(before.get("display", key, fallback))) return false;
        ini.set("display", key, value);
        return true;
    }
}
