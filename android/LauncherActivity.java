package net.rusjj.oxr16;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.*;
import android.os.storage.*;
import android.provider.Settings;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewGroup;
import android.widget.*;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;
import java.io.*;
import java.util.*;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class LauncherActivity extends Activity
{
    private static final int STORAGE = 1;
    private static final String APP_FOLDER = "app";
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private SharedPreferences prefs;
    private TextView status;
    private Button start;
    private boolean preparing;
    private boolean pendingStart;
    private boolean pickAfterPermission;
    private File readyDirectory;

    @Override protected void onCreate(Bundle state)
    {
        super.onCreate(state);
        setContentView(R.layout.activity_launcher);
        findViewById(R.id.launcher_root).setFitsSystemWindows(true);
        prefs = getPreferences(MODE_PRIVATE);
        pickAfterPermission = state != null && state.getBoolean("pick");
        status = findViewById(R.id.launcher_folder_status);
        start = findViewById(R.id.launcher_play);
        start.setOnClickListener(v -> {
            if (needsPermission())
                explainStorage(false);
            else
                launch();
        });
        findViewById(R.id.launcher_choose_folder).setOnClickListener(v -> {
            if (hasAccess())
                locations();
            else
                explainStorage(true);
        });
        findViewById(R.id.launcher_alternate_folder).setOnClickListener(v -> select(prefs.contains("path") ? null : APP_FOLDER));
        findViewById(R.id.launcher_share_log).setOnClickListener(v -> shareLog());
        bind(R.id.launcher_skip_intro, "skip", false);
        bind(R.id.sound, "sound", true);
        bind(R.id.reduced_resolution, "reduced", false);
        bind(R.id.show_fps, "fps", false);
    }

    private void bind(int id, String key, boolean value)
    {
        Switch toggle = findViewById(id);
        toggle.setChecked(prefs.getBoolean(key, value));
        toggle.setOnCheckedChangeListener((button, checked) -> prefs.edit().putBoolean(key, checked).apply());
    }

    @Override protected void onSaveInstanceState(Bundle state)
    {
        super.onSaveInstanceState(state);
        state.putBoolean("pick", pickAfterPermission);
    }

    public static final class GameActivity extends SDLActivity
    {
        private float mouseX, mouseY;
        private float scaleX = 1, scaleY = 1;

        @Override protected SDLSurface createSDLSurface(Context context)
        {
            if (!getIntent().getBooleanExtra("reduced", false))
                return super.createSDLSurface(context);

            return new SDLSurface(context)
            {
                @Override protected void onSizeChanged(int w, int h, int oldWidth, int oldHeight)
                {
                    super.onSizeChanged(w, h, oldWidth, oldHeight);
                    if (w > 0 && h > 0)
                        getHolder().setFixedSize(Math.max(1, w * 3 / 4), Math.max(1, h * 3 / 4));
                }

                @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height)
                {
                    super.surfaceChanged(holder, format, width, height);
                    // SDL normalizes touch coordinates in view pixels.
                    mWidth = Math.max(1, getWidth());
                    mHeight = Math.max(1, getHeight());
                    scaleX = width / mWidth;
                    scaleY = height / mHeight;
                }
            };
        }

        @Override protected void onCreate(Bundle state)
        {
            super.onCreate(state);
            if (mSurface != null && getIntent().getBooleanExtra("reduced", false))
                mSurface.setLayoutParams(new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            setWindowStyle(true);
        }

        @Override protected String[] getArguments()
        {
            return getIntent().getStringArrayExtra("args");
        }

        @Override public boolean dispatchTouchEvent(MotionEvent event)
        {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN)
                getWindow().getDecorView().requestUnbufferedDispatch(event);
            if (event.getSource() == InputDevice.SOURCE_MOUSE)
            {
                float x = event.getX(), y = event.getY();
                int buttons = event.getButtonState();
                if (action == MotionEvent.ACTION_DOWN && buttons == 0)
                    buttons = MotionEvent.BUTTON_PRIMARY;
                if (action == MotionEvent.ACTION_CANCEL)
                {
                    action = MotionEvent.ACTION_UP;
                    buttons = 0;
                }
                // Absolute drags can still arrive while SDL captures relative motion.
                if (Build.VERSION.SDK_INT >= 26 && getWindow().getDecorView().hasPointerCapture())
                {
                    boolean move = action == MotionEvent.ACTION_MOVE;
                    onNativeMouse(buttons, action, move ? x - mouseX : 0, move ? y - mouseY : 0, true);
                }
                else
                    onNativeMouse(buttons, action, x * scaleX, y * scaleY, false);
                mouseX = x;
                mouseY = y;
                return true;
            }
            return super.dispatchTouchEvent(event);
        }
    }

    @Override protected void onResume()
    {
        super.onResume();
        if (!preparing)
        {
            refresh();
            if (Build.VERSION.SDK_INT >= 30)
                checkExit();
        }
    }

    private void checkExit()
    {
        long launched = prefs.getLong("launched", 0);
        if (launched == 0)
            return;
        for (ApplicationExitInfo info : getSystemService(ActivityManager.class)
                .getHistoricalProcessExitReasons(getPackageName(), 0, 8))
        {
            if (info.getTimestamp() < launched || !(getPackageName() + ":game").equals(info.getProcessName()))
                continue;
            int message;
            switch (info.getReason())
            {
            case ApplicationExitInfo.REASON_CRASH:
            case ApplicationExitInfo.REASON_CRASH_NATIVE: message = R.string.launcher_game_crashed; break;
            case ApplicationExitInfo.REASON_ANR: message = R.string.launcher_game_anr; break;
            case ApplicationExitInfo.REASON_LOW_MEMORY: message = R.string.launcher_game_memory; break;
            default: return;
            }
            TextView exit = findViewById(R.id.exit_status);
            exit.setText(message);
            exit.setVisibility(View.VISIBLE);
            break;
        }
    }

    private void select(String path)
    {
        prefs.edit().putString("path", path).apply();
        refresh();
    }

    private File gameDirectory()
    {
        String path = prefs.getString("path", null);
        if (APP_FOLDER.equals(path))
            return getExternalFilesDir(null);
        return path == null ? new File(Environment.getExternalStorageDirectory(), "OpenXR16") : new File(path);
    }

    private boolean hasAccess()
    {
        return Build.VERSION.SDK_INT >= 30 ? Environment.isExternalStorageManager() :
            checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private boolean needsPermission()
    {
        return !APP_FOLDER.equals(prefs.getString("path", null)) && !hasAccess();
    }

    private void explainStorage(boolean pick)
    {
        LauncherPanel panel = new LauncherPanel(this, R.string.launcher_storage_title);
        panel.setMessage(Build.VERSION.SDK_INT >= 30 ? R.string.launcher_storage_all_files : R.string.launcher_storage_legacy);
        panel.setAction(R.string.launcher_continue, () -> {
            panel.dismiss();
            pickAfterPermission = pick;
            if (Build.VERSION.SDK_INT < 30)
            {
                requestPermissions(new String[]{Manifest.permission.READ_EXTERNAL_STORAGE,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE}, STORAGE);
                return;
            }
            Intent settings = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                Uri.fromParts("package", getPackageName(), null));
            try
            {
                startActivityForResult(settings, STORAGE);
            }
            catch (ActivityNotFoundException e)
            {
                try
                {
                    startActivityForResult(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION), STORAGE);
                }
                catch (ActivityNotFoundException unavailable)
                {
                    pickAfterPermission = false;
                    message(R.string.launcher_storage_settings_missing);
                }
            }
        });
        panel.show();
    }

    @Override protected void onActivityResult(int request, int result, Intent data)
    {
        super.onActivityResult(request, result, data);
        if (request == STORAGE)
            storageResult();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results)
    {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == STORAGE)
            storageResult();
    }

    private void storageResult()
    {
        if (pickAfterPermission && hasAccess())
            locations();
        pickAfterPermission = false;
        refresh();
    }

    private void locations()
    {
        List<File> roots = new ArrayList<>();
        List<String> names = new ArrayList<>();
        roots.add(Environment.getExternalStorageDirectory());
        names.add(getString(R.string.launcher_internal_storage));
        for (StorageVolume volume : getSystemService(StorageManager.class).getStorageVolumes())
        {
            if (volume.isPrimary() || !Environment.MEDIA_MOUNTED.equals(volume.getState()))
                continue;
            File root = Build.VERSION.SDK_INT >= 30 ? volume.getDirectory() :
                volume.getUuid() == null ? null : new File("/storage", volume.getUuid());
            if (root != null && root.canRead())
            {
                roots.add(root);
                names.add(volume.getDescription(this));
            }
        }
        if (roots.size() == 1)
            browse(roots.get(0), roots.get(0));
        else
        {
            LauncherPanel panel = new LauncherPanel(this, R.string.launcher_storage_locations);
            panel.setItems(R.layout.launcher_folder, names.toArray(new String[0]));
            panel.list.setOnItemClickListener((parent, view, index, id) -> {
                panel.dismiss();
                browse(roots.get(index), roots.get(index));
            });
            panel.show();
        }
    }

    private void browse(File root, File directory)
    {
        worker.execute(() -> {
            File[] files = directory.listFiles(file -> file.isDirectory() && !file.isHidden() && file.canRead());
            if (files != null)
                Arrays.sort(files, Comparator.comparing(File::getName, String.CASE_INSENSITIVE_ORDER));
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed())
                    return;
                if (files == null)
                {
                    message(R.string.launcher_folder_unavailable);
                    return;
                }
                String[] names = new String[files.length];
                for (int i = 0; i < files.length; ++i)
                    names[i] = files[i].getName();
                LauncherPanel picker = new LauncherPanel(this, R.string.launcher_choose_folder);
                picker.setPath(directory.getPath());
                picker.list.setEmptyView(picker.findViewById(R.id.picker_empty));
                picker.setItems(R.layout.launcher_folder, names);
                picker.list.setOnItemClickListener((parent, view, index, id) -> {
                    picker.dismiss();
                    browse(root, files[index]);
                });
                if (!directory.equals(root))
                {
                    picker.back.setText(R.string.launcher_folder_back);
                    picker.back.setOnClickListener(v -> picker.cancel());
                    picker.setOnCancelListener(d -> browse(root, directory.getParentFile()));
                    picker.setAction(R.string.launcher_use_folder, () -> {
                        int issue = folderIssue(directory);
                        if (issue != 0)
                            message(issue);
                        else
                        {
                            select(directory.getPath());
                            picker.dismiss();
                        }
                    });
                }
                picker.show();
            });
        });
    }

    private void message(int id)
    {
        Toast.makeText(this, id, Toast.LENGTH_LONG).show();
    }

    private void refresh()
    {
        File root = gameDirectory();
        boolean permission = needsPermission();
        int issue = permission ? R.string.launcher_storage_required : folderIssue(root);
        TextView folder = findViewById(R.id.launcher_folder_path);
        folder.setText(root == null ? getString(R.string.launcher_no_folder) : root.getPath());
        status.setText(issue == 0 ? R.string.launcher_ready : issue);
        start.setText(permission ? R.string.launcher_allow_storage : R.string.launcher_play);
        start.setEnabled(!preparing && (permission || issue == 0));
        Button alternate = findViewById(R.id.launcher_alternate_folder);
        alternate.setText(prefs.contains("path") ? R.string.launcher_reset_folder : R.string.launcher_app_folder);
        findViewById(R.id.launcher_share_log).setVisibility(!permission && latestLog(root) != null ? View.VISIBLE : View.GONE);
    }

    private static int folderIssue(File root)
    {
        if (root == null || !root.isDirectory() || !root.canRead())
            return R.string.launcher_folder_unavailable;
        if (!root.canWrite())
            return R.string.launcher_folder_read_only;
        boolean shoc = new File(root, "gamedata.db0").length() > 0;
        return shoc == hasCallOfPripyat(root) ? R.string.launcher_missing : 0;
    }

    private static File latestLog(File root)
    {
        if (root == null)
            return null;
        File[] logs = new File(root, "_appdata_/logs").listFiles(file -> file.isFile() &&
            file.getName().startsWith("openxray_") && file.getName().endsWith(".log"));
        return logs == null || logs.length == 0 ? null : Collections.max(Arrays.asList(logs),
            Comparator.comparingLong(File::lastModified));
    }

    private void shareLog()
    {
        File log = latestLog(gameDirectory());
        if (log == null)
            return;
        worker.execute(() -> {
            try (RandomAccessFile file = new RandomAccessFile(log, "r"))
            {
                byte[] tail = new byte[(int)Math.min(32768, file.length())];
                file.seek(file.length() - tail.length);
                file.readFully(tail);
                Intent share = new Intent(Intent.ACTION_SEND).setType("text/plain")
                    .putExtra(Intent.EXTRA_TEXT, new String(tail, java.nio.charset.StandardCharsets.UTF_8));
                runOnUiThread(() -> {
                    if (!isFinishing() && !isDestroyed())
                        startActivity(Intent.createChooser(share, getString(R.string.launcher_share_log)));
                });
            }
            catch (IOException e)
            {
                runOnUiThread(() -> message(R.string.launcher_folder_unavailable));
            }
        });
    }
    @Override public void onWindowFocusChanged(boolean focused)
    {
        super.onWindowFocusChanged(focused);
        if (focused && pendingStart)
            startEngine();
    }

    private void startEngine()
    {
        if (isFinishing() || isDestroyed())
            return;
        preparing = false;
        pendingStart = !hasWindowFocus();
        if (pendingStart)
            return;
        if (!readyDirectory.equals(gameDirectory()) || needsPermission())
        {
            refresh();
            return;
        }
        List<String> args = new ArrayList<>();
        args.add(readyDirectory.getAbsolutePath());
        if (prefs.getBoolean("skip", false))
            args.add("-nointro");
        if (!prefs.getBoolean("sound", true))
            args.add("-nosound");
        if (prefs.getBoolean("fps", false))
            args.add("-showfps");
        findViewById(R.id.exit_status).setVisibility(View.GONE);
        prefs.edit().putLong("launched", System.currentTimeMillis()).apply();
        startActivity(new Intent(this, GameActivity.class)
            .putExtra("reduced", prefs.getBoolean("reduced", false))
            .putExtra("args", args.toArray(new String[0])));
    }

    private static boolean hasCallOfPripyat(File root)
    {
        if (new File(root, "gamedata/configs/system.ltx").isFile() &&
            new File(root, "gamedata/configs/game.ltx").isFile())
            return true;
        File[] archives = new File(root, "resources").listFiles(file ->
            file.isFile() && file.getName().startsWith("configs.db"));
        return archives != null && archives.length != 0;
    }

    private void launch()
    {
        File root = gameDirectory();
        if (root == null)
            return;
        preparing = true;
        start.setEnabled(false);
        status.setText(R.string.launcher_preparing);
        worker.execute(() ->
        {
            try
            {
                boolean shoc = new File(root, "gamedata.db0").isFile();
                int issue = folderIssue(root);
                if (issue != 0)
                    throw new IOException(getString(issue));
                byte[] buffer = new byte[32768];
                String layout = shoc ? "fsgame_shoc.ltx" : "fsgame.ltx";
                install(new File(root, layout), layout, buffer);
                if (shoc)
                {
                    restoreShocMenus(root);
                    install(new File(root, "gamedata/config/openxray.ltx"), "gamedata/configs/openxray.ltx", buffer);
                    install(new File(root, "gamedata/config/text"), "gamedata/configs/text", buffer);
                    install(new File(root, "gamedata/shaders"), "gamedata/shaders", buffer);
                }
                else
                    install(new File(root, "gamedata"), "gamedata", buffer);
                runOnUiThread(() -> {
                    readyDirectory = root;
                    startEngine();
                });
            }
            catch (IOException e)
            {
                runOnUiThread(() ->
                {
                    preparing = false;
                    status.setText(e.getMessage());
                    start.setEnabled(true);
                });
            }
        });
    }

    // Older builds installed CoP menu layouts over the original SHOC menus.
    private void restoreShocMenus(File root) throws IOException
    {
        File ui = new File(root, "gamedata/config/ui");
        if (!ui.isDirectory())
            return;
        File backup = new File(root, "_appdata_/cop_ui_backup");
        for (String name : getAssets().list("gamedata/configs/ui"))
        {
            File file = new File(ui, name);
            if (!name.endsWith(".xml") || !file.isFile())
                continue;
            try (DataInputStream asset = new DataInputStream(getAssets().open("gamedata/configs/ui/" + name));
                 DataInputStream input = new DataInputStream(new FileInputStream(file)))
            {
                if (asset.available() != file.length())
                    continue;
                byte[] original = new byte[asset.available()];
                byte[] installed = new byte[original.length];
                asset.readFully(original);
                input.readFully(installed);
                if (!Arrays.equals(original, installed))
                    continue;
            }
            File destination = new File(backup, name);
            if ((!backup.isDirectory() && !backup.mkdirs()) || destination.exists() || !file.renameTo(destination))
                throw new IOException(getString(R.string.launcher_folder_read_only));
        }
    }

    private void install(File target, String path, byte[] buffer) throws IOException
    {
        if (Thread.currentThread().isInterrupted())
            throw new InterruptedIOException();
        if (target.isFile())
            return;
        String[] children = getAssets().list(path);
        if (children != null && children.length != 0)
        {
            if (!target.isDirectory() && !target.mkdirs())
                throw new IOException(getString(R.string.launcher_folder_read_only));
            for (String name : children)
                install(new File(target, name), path + "/" + name, buffer);
            return;
        }

        File parent = target.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs())
            throw new IOException(getString(R.string.launcher_folder_read_only));
        File temp = File.createTempFile("oxr", ".tmp", parent);
        try
        {
            try (InputStream input = getAssets().open(path); OutputStream output = new FileOutputStream(temp))
            {
                for (int n; (n = input.read(buffer)) != -1;)
                    output.write(buffer, 0, n);
            }
            if (!target.exists() && !temp.renameTo(target))
                throw new IOException(getString(R.string.launcher_folder_read_only));
        }
        finally
        {
            if (temp.exists())
                temp.delete();
        }
    }

    @Override protected void onDestroy()
    {
        worker.shutdownNow();
        super.onDestroy();
    }
}
