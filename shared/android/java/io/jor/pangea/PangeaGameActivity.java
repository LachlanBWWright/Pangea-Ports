package io.jor.pangea;

import android.app.AlertDialog;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import org.libsdl.app.SDLActivity;

public abstract class PangeaGameActivity extends SDLActivity {
    private static final String TAG = "PangeaData";
    private static final String DATA_DIRECTORY = "BundledGameData";

    @Override
    protected void main() {
        if (prepareBundledData()) {
            super.main();
            return;
        }

        runOnUiThread(() -> new AlertDialog.Builder(this)
                .setTitle("Game data unavailable")
                .setMessage("The game could not prepare its bundled data.")
                .setPositiveButton("Close", (dialog, button) -> finish())
                .show());
    }

    private boolean prepareBundledData() {
        try {
            long updateTime = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
            String stampName = ".apk-" + updateTime;
            File installed = new File(getFilesDir(), DATA_DIRECTORY);
            if (new File(installed, stampName).isFile()) {
                return true;
            }

            AssetManager assets = getAssets();
            String[] bundled = assets.list("");
            File staging = new File(getFilesDir(), DATA_DIRECTORY + ".pending");
            if (bundled == null || bundled.length == 0 || !deleteTree(staging) || !staging.mkdir()) {
                return false;
            }

            byte[] buffer = new byte[64 * 1024];
            for (String asset : bundled) {
                if (!copyAsset(assets, asset, new File(staging, asset), buffer)) {
                    return false;
                }
            }
            if (!new File(staging, stampName).createNewFile() || !deleteTree(installed)) {
                return false;
            }
            return staging.renameTo(installed);
        } catch (PackageManager.NameNotFoundException | IOException error) {
            Log.e(TAG, "Could not install bundled game data", error);
            return false;
        }
    }

    private static boolean copyAsset(AssetManager assets, String path, File target, byte[] buffer) {
        try {
            String[] children = assets.list(path);
            if (children != null && children.length > 0) {
                if (!target.mkdir()) {
                    return false;
                }
                for (String child : children) {
                    if (!copyAsset(assets, path + "/" + child, new File(target, child), buffer)) {
                        return false;
                    }
                }
                return true;
            }
            try (InputStream input = assets.open(path); FileOutputStream output = new FileOutputStream(target)) {
                int count;
                while ((count = input.read(buffer)) != -1) {
                    output.write(buffer, 0, count);
                }
            }
            return true;
        } catch (IOException error) {
            Log.e(TAG, "Could not copy asset " + path, error);
            return false;
        }
    }

    private static boolean deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                if (!deleteTree(child)) {
                    return false;
                }
            }
        }
        return !file.exists() || file.delete();
    }
}
