// SPDX-FileCopyrightText: 2026 PSXR contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// PSXR on Quest and the VIVE XR Elite: a plain activity that loads libpsxr.so and runs
// psxr-vrhost (src/vr/android/android_main.cpp) on a thread of its own. Azahar VR's
// AzaharVrActivity, without Qt and the updater.
package io.github.simplysanatori.psxr;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.provider.Settings;
import android.util.Log;
import android.hardware.input.InputManager;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.WindowManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

public class PsxrActivity extends Activity {
    private static final String TAG = "PSXR";
    /// am start ... --ez probe true: only open the three cores and log what they are, then quit.
    private static final String EXTRA_PROBE = "probe";
    private static boolean sLibsLoaded = false;

    private Thread mNativeThread;
    private volatile boolean mStarted = false;
    private volatile boolean mDestroyed = false;
    private long mUpdateTime = 0;
    private boolean mAskedForFiles = false;
    private boolean mLeftForFiles = false;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Runnable mPoll = new Runnable() {
        @Override
        public void run() {
            if (!mAskedForFiles || mDestroyed) {
                return;
            }
            if (Environment.isExternalStorageManager()) {
                mAskedForFiles = false;
                startNative();
                return;
            }
            mHandler.postDelayed(this, 500);
        }
    };

    private static native int nativeRun(Activity activity, String nativeLibDir, String filesDir,
                                        String dataDir, boolean probeOnly);
    private static native void nativeResumed();
    private static native void nativeGamepad(boolean connected, int buttons, float leftX,
                                             float leftY, float rightX, float rightY,
                                             float leftTrigger, float rightTrigger);

    // ---- A paired gamepad (an Xbox controller over Bluetooth): vr/input/gamepad.h ----
    // The one that was used last counts. All of it on the UI thread.

    private static final int VENDOR_META = 0x2833; // the headset's own controllers: OpenXR's
    private int mPadId = -1;
    private int mPadKeys = 0;  // buttons down, by key events
    private int mPadHat = 0;   // the D-pad, by its axes
    private final float[] mPadAxes = new float[6]; // left x, y, right x, y, triggers

    private final InputManager.InputDeviceListener mPadListener =
            new InputManager.InputDeviceListener() {
        @Override
        public void onInputDeviceAdded(int id) {}

        @Override
        public void onInputDeviceChanged(int id) {}

        @Override
        public void onInputDeviceRemoved(int id) {
            if (id == mPadId) {
                Log.i(TAG, "gamepad: gone");
                mPadId = -1;
                releasePad();
            }
        }
    };

    private static int joypadBit(int keyCode) { // RETRO_DEVICE_ID_JOYPAD_*
        switch (keyCode) {
            case KeyEvent.KEYCODE_BUTTON_A: return 1 << 0;      // Cross
            case KeyEvent.KEYCODE_BUTTON_X: return 1 << 1;      // Square
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 1 << 2;
            case KeyEvent.KEYCODE_BUTTON_START: return 1 << 3;
            case KeyEvent.KEYCODE_DPAD_UP: return 1 << 4;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 1 << 5;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 1 << 6;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 1 << 7;
            case KeyEvent.KEYCODE_BUTTON_B: return 1 << 8;      // Circle
            case KeyEvent.KEYCODE_BUTTON_Y: return 1 << 9;      // Triangle
            case KeyEvent.KEYCODE_BUTTON_L1: return 1 << 10;
            case KeyEvent.KEYCODE_BUTTON_R1: return 1 << 11;
            case KeyEvent.KEYCODE_BUTTON_L2: return 1 << 12;
            case KeyEvent.KEYCODE_BUTTON_R2: return 1 << 13;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 1 << 14;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 1 << 15;
            default: return 0;
        }
    }

    private boolean takePad(InputDevice device) {
        if (device == null || device.isVirtual() || device.getVendorId() == VENDOR_META
                || !device.supportsSource(InputDevice.SOURCE_JOYSTICK)) {
            return false;
        }
        if (device.getId() != mPadId) {
            mPadId = device.getId();
            mPadKeys = 0;
            mPadHat = 0;
            java.util.Arrays.fill(mPadAxes, 0.0f);
            Log.i(TAG, "gamepad: " + device.getName());
        }
        return true;
    }

    private void sendPad() {
        if (sLibsLoaded) {
            nativeGamepad(mPadId >= 0, mPadKeys | mPadHat, mPadAxes[0], mPadAxes[1], mPadAxes[2],
                    mPadAxes[3], mPadAxes[4], mPadAxes[5]);
        }
    }

    private void releasePad() {
        mPadKeys = 0;
        mPadHat = 0;
        java.util.Arrays.fill(mPadAxes, 0.0f);
        sendPad();
    }

    private static boolean hasAxis(InputDevice device, int axis) {
        return device.getMotionRange(axis, InputDevice.SOURCE_JOYSTICK) != null;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        final int bit = joypadBit(event.getKeyCode());
        if (bit != 0 && takePad(event.getDevice())) {
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                mPadKeys |= bit;
            } else if (event.getAction() == KeyEvent.ACTION_UP) {
                mPadKeys &= ~bit;
            }
            sendPad();
            return true; // B is not Back
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        final InputDevice device = event.getDevice();
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK)
                || event.getActionMasked() != MotionEvent.ACTION_MOVE || !takePad(device)) {
            return super.dispatchGenericMotionEvent(event);
        }
        mPadAxes[0] = event.getAxisValue(MotionEvent.AXIS_X);
        mPadAxes[1] = event.getAxisValue(MotionEvent.AXIS_Y);
        final boolean named = hasAxis(device, MotionEvent.AXIS_LTRIGGER)
                || hasAxis(device, MotionEvent.AXIS_BRAKE);
        if (!named && hasAxis(device, MotionEvent.AXIS_RX) && hasAxis(device, MotionEvent.AXIS_Z)) {
            // A pad Android has no layout for: Linux's own order, the triggers on Z and RZ.
            mPadAxes[2] = event.getAxisValue(MotionEvent.AXIS_RX);
            mPadAxes[3] = event.getAxisValue(MotionEvent.AXIS_RY);
            mPadAxes[4] = event.getAxisValue(MotionEvent.AXIS_Z);
            mPadAxes[5] = event.getAxisValue(MotionEvent.AXIS_RZ);
        } else {
            mPadAxes[2] = event.getAxisValue(MotionEvent.AXIS_Z);
            mPadAxes[3] = event.getAxisValue(MotionEvent.AXIS_RZ);
            mPadAxes[4] = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER),
                    event.getAxisValue(MotionEvent.AXIS_BRAKE));
            mPadAxes[5] = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER),
                    event.getAxisValue(MotionEvent.AXIS_GAS));
        }
        final float hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X);
        final float hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
        mPadHat = (hatY < -0.5f ? 1 << 4 : 0) | (hatY > 0.5f ? 1 << 5 : 0)
                | (hatX < -0.5f ? 1 << 6 : 0) | (hatX > 0.5f ? 1 << 7 : 0);
        sendPad();
        return true;
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus) {
            releasePad(); // what is let go elsewhere is not heard of here
        }
    }

    private static volatile boolean sInFront = false;

    // The native side asks before it starts the host again after a session stop.
    static boolean isInFront() {
        return sInFront;
    }

    private static synchronized void loadNativeLibraries() {
        if (sLibsLoaded) {
            return;
        }
        for (String lib : new String[] {"openxr_loader", "psxr"}) {
            System.loadLibrary(lib);
            Log.i(TAG, "Loaded lib" + lib + ".so");
        }
        sLibsLoaded = true;
    }

    // The assets as files (the shader set): kept from the last start unless the app was updated.
    private void extractAssets(String dir, File dst) {
        AssetManager am = getAssets();
        String[] names;
        try {
            names = am.list(dir);
        } catch (IOException e) {
            return;
        }
        if (names == null || names.length == 0) { // a file
            if (dst.exists() && dst.length() > 0 && dst.lastModified() >= mUpdateTime) {
                return;
            }
            File parent = dst.getParentFile();
            if (parent != null) {
                parent.mkdirs();
            }
            try (InputStream in = am.open(dir); FileOutputStream out = new FileOutputStream(dst)) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                }
            } catch (IOException e) {
                Log.w(TAG, "Asset " + dir + ": " + e.getMessage());
            }
            return;
        }
        for (String name : names) {
            extractAssets(dir.isEmpty() ? name : dir + "/" + name, new File(dst, name));
        }
    }

    private boolean probeOnly() {
        Intent i = getIntent();
        return i != null && i.getBooleanExtra(EXTRA_PROBE, false);
    }

    // HTC's settings have no All Files Access page (and a 2D page over VR has no controls there).
    private static boolean isMeta() {
        String m = Build.MANUFACTURER == null ? "" : Build.MANUFACTURER.toLowerCase();
        return m.contains("oculus") || m.contains("meta");
    }

    private boolean hasFileAccess() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return Environment.isExternalStorageManager();
        }
        return checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE)
                == PackageManager.PERMISSION_GRANTED;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getSystemService(InputManager.class).registerInputDeviceListener(mPadListener, mHandler);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        try {
            mUpdateTime = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        } catch (PackageManager.NameNotFoundException e) {
            Log.w(TAG, "No package info: " + e.getMessage());
        }
        // /sdcard/PSXR wants All Files Access: asked once, on Meta's headsets only.
        if (!probeOnly() && isMeta() && Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
                && !Environment.isExternalStorageManager()) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName())));
                mAskedForFiles = true;
                mHandler.postDelayed(mPoll, 500);
                return;
            } catch (Exception e) {
                Log.w(TAG, "No All Files Access page: " + e.getMessage());
            }
        }
        startNative();
    }

    @Override
    protected void onPause() {
        sInFront = false;
        super.onPause();
        mLeftForFiles = mAskedForFiles;
    }

    @Override
    protected void onResume() {
        super.onResume();
        sInFront = true;
        if (sLibsLoaded) {
            nativeResumed();
        }
        if (mAskedForFiles && (mLeftForFiles || Environment.isExternalStorageManager())) {
            mAskedForFiles = false;
            startNative();
        }
    }

    private void startNative() {
        if (mStarted) {
            return;
        }
        final File filesDir = getFilesDir();
        extractAssets("shaders", new File(filesDir, "shaders"));
        extractAssets("system", new File(filesDir, "system")); // the cores' packs

        // /sdcard/PSXR (roms, bios, saves); without the access, the app's own external folder.
        File data = new File(Environment.getExternalStorageDirectory(), "PSXR");
        if (!hasFileAccess() || (!data.exists() && !data.mkdirs())) {
            File appExt = getExternalFilesDir(null);
            data = appExt != null ? appExt : filesDir;
            Log.w(TAG, "No /sdcard/PSXR: using " + data.getAbsolutePath());
        }
        loadNativeLibraries();

        final String libDir = getApplicationInfo().nativeLibraryDir;
        final String filesPath = filesDir.getAbsolutePath();
        final String dataPath = data.getAbsolutePath();
        final boolean probe = probeOnly();
        mStarted = true;
        mNativeThread = new Thread(null, () -> {
            int rc = -1;
            try {
                rc = nativeRun(PsxrActivity.this, libDir, filesPath, dataPath, probe);
            } catch (Throwable t) {
                Log.e(TAG, "Uncaught exception in the native thread", t);
            }
            Log.i(TAG, "native thread exited: " + rc);
            runOnUiThread(() -> {
                if (!isFinishing()) {
                    finish();
                }
            });
        }, "PsxrMain", 16L * 1024 * 1024);
        mNativeThread.start();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        mDestroyed = true;
        getSystemService(InputManager.class).unregisterInputDeviceListener(mPadListener);
        mHandler.removeCallbacksAndMessages(null);
        // The host cannot start twice in a process: the next start gets a fresh one.
        Process.killProcess(Process.myPid());
    }
}
