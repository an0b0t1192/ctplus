package com.sickomenu;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.opengl.GLSurfaceView;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.MotionEvent;
import android.view.Window;
import android.view.WindowManager;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * Vertical (Portrait) ImGui-powered Launcher Activity for SickoMenu Android.
 * Renders via OpenGL ES 3.0 + Dear ImGui, letting players launch Among Us
 * either in SickoMenu Modded mode or pure Vanilla mode (zero hooks).
 */
public class SickoLauncherActivity extends Activity {
    private static final String TAG = "SickoLauncher";
    private static final String PREFS_NAME = "sicko_launcher_prefs";
    private static final String KEY_LOAD_MOD = "load_mod";
    private static final int REQ_GET_ACCOUNTS = 9001;

    private static volatile boolean sLibraryLoaded = false;
    private static volatile boolean sModEnabled = false;
    private static volatile boolean sModLoaded = false;

    private GLSurfaceView mGlView;
    private volatile boolean mActionTriggered = false;
    private boolean mPendingModLaunch = false;
    private volatile String mCachedMicroGPkg = "";
    private volatile boolean mCachedHasAccountsPerm = false;

    private static native void nativeStartSickoMod();
    private static native void nativeLauncherInit(float density);
    private static native void nativeLauncherResize(int width, int height);
    private static native void nativeLauncherTouch(int action, float x, float y);
    private static native int nativeLauncherRender(boolean microGInstalled, String microGPkg, boolean hasAccountsPerm);
    private static native void nativeLauncherShutdown();

    private static void ensureLibraryLoaded() {
        if (!sLibraryLoaded) {
            try {
                System.loadLibrary("SickoMenu");
                sLibraryLoaded = true;
            } catch (Throwable t) {
                Log.e(TAG, "Failed to load libSickoMenu.so: " + t.getMessage(), t);
            }
        }
    }

    public static boolean isModLoaded() {
        return sModLoaded;
    }

    public static boolean isModEnabled() {
        return sModEnabled;
    }

    /**
     * Called from EosUnityPlayerActivity.onCreate() before Unity initializes.
     * Starts SickoMenu hooks ONLY when the user chose SickoMenu (Modded) mode.
     */
    public static boolean loadModIfEnabled(Context ctx) {
        if (!sModEnabled) {
            Log.i(TAG, "Launching in VANILLA mode (SickoMenu hooks NOT started)");
            sModLoaded = false;
            return false;
        }
        ensureLibraryLoaded();
        if (sLibraryLoaded && !sModLoaded) {
            try {
                nativeStartSickoMod();
                sModLoaded = true;
                Log.i(TAG, "Launching in SICKOMENU MODDED mode");
            } catch (Throwable t) {
                Log.e(TAG, "nativeStartSickoMod failed: " + t.getMessage(), t);
                sModLoaded = false;
            }
        }
        return sModLoaded;
    }

    private void refreshCachedStatus() {
        String found = "";
        PackageManager pm = getPackageManager();
        for (String pkg : new String[] { "app.revanced.android.gms", "com.mgoogle.android.gms" }) {
            try {
                pm.getPackageInfo(pkg, 0);
                found = pkg;
                break;
            } catch (Throwable ignored) {
            }
        }
        mCachedMicroGPkg = found;
        mCachedHasAccountsPerm = Build.VERSION.SDK_INT < Build.VERSION_CODES.M
                || checkSelfPermission(Manifest.permission.GET_ACCOUNTS) == PackageManager.PERMISSION_GRANTED;
    }

    private void launchAmongUs(final boolean loadMod) {
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        prefs.edit().putBoolean(KEY_LOAD_MOD, loadMod).apply();

        sModEnabled = loadMod;
        if (mGlView != null) {
            mGlView.queueEvent(new Runnable() {
                @Override
                public void run() {
                    if (sLibraryLoaded) {
                        nativeLauncherShutdown();
                    }
                }
            });
            mGlView.onPause();
        }

        Intent intent = new Intent();
        intent.setClassName(getPackageName(), "com.innersloth.spacemafia.EosUnityPlayerActivity");
        intent.putExtra("sicko_load_mod", loadMod);
        intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_NEW_TASK);
        startActivity(intent);
        finish();
    }

    private void onPlayModdedClicked() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M
                && checkSelfPermission(Manifest.permission.GET_ACCOUNTS) != PackageManager.PERMISSION_GRANTED) {
            mPendingModLaunch = true;
            requestPermissions(new String[] { Manifest.permission.GET_ACCOUNTS }, REQ_GET_ACCOUNTS);
            return;
        }
        launchAmongUs(true);
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        refreshCachedStatus();
        if (requestCode == REQ_GET_ACCOUNTS && mPendingModLaunch) {
            mPendingModLaunch = false;
            launchAmongUs(true);
        }
    }

    private void openMicroGOrDownload() {
        String pkg = mCachedMicroGPkg;
        try {
            if (pkg != null && !pkg.isEmpty()) {
                Intent launch = getPackageManager().getLaunchIntentForPackage(pkg);
                if (launch != null) {
                    startActivity(launch);
                    return;
                }
                Intent settings = new Intent();
                settings.setClassName(pkg, "org.microg.gms.ui.SettingsActivity");
                startActivity(settings);
                return;
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to open microG: " + t.getMessage());
        }
        try {
            startActivity(new Intent(Intent.ACTION_VIEW,
                    Uri.parse("https://github.com/ReVanced/GmsCore/releases/latest")));
        } catch (Throwable ignored) {
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().setFlags(
                WindowManager.LayoutParams.FLAG_FULLSCREEN,
                WindowManager.LayoutParams.FLAG_FULLSCREEN
        );

        ensureLibraryLoaded();
        refreshCachedStatus();

        final float density = getResources().getDisplayMetrics().density;

        mGlView = new GLSurfaceView(this) {
            @Override
            public boolean onTouchEvent(MotionEvent event) {
                if (event != null && sLibraryLoaded) {
                    final int action = event.getActionMasked();
                    final float x = event.getX();
                    final float y = event.getY();
                    queueEvent(new Runnable() {
                        @Override
                        public void run() {
                            nativeLauncherTouch(action, x, y);
                        }
                    });
                }
                return true;
            }
        };
        mGlView.setEGLContextClientVersion(3);
        mGlView.setEGLConfigChooser(8, 8, 8, 8, 0, 0);
        mGlView.setRenderer(new GLSurfaceView.Renderer() {
            @Override
            public void onSurfaceCreated(GL10 gl, EGLConfig config) {
                if (sLibraryLoaded) {
                    nativeLauncherInit(density);
                }
            }

            @Override
            public void onSurfaceChanged(GL10 gl, int width, int height) {
                if (sLibraryLoaded) {
                    nativeLauncherResize(width, height);
                }
            }

            @Override
            public void onDrawFrame(GL10 gl) {
                if (!sLibraryLoaded) return;
                String pkg = mCachedMicroGPkg;
                boolean installed = (pkg != null && !pkg.isEmpty());
                final int action = nativeLauncherRender(installed, pkg != null ? pkg : "", mCachedHasAccountsPerm);
                if (action != 0 && !mActionTriggered) {
                    if (action == 1 || action == 2) {
                        mActionTriggered = true;
                    }
                    runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            if (action == 1) {
                                onPlayModdedClicked();
                            } else if (action == 2) {
                                launchAmongUs(false);
                            } else if (action == 3) {
                                openMicroGOrDownload();
                            }
                        }
                    });
                }
            }
        });
        mGlView.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
        setContentView(mGlView);
    }

    @Override
    protected void onResume() {
        super.onResume();
        mActionTriggered = false;
        refreshCachedStatus();
        if (mGlView != null) {
            mGlView.onResume();
        }
    }

    @Override
    protected void onPause() {
        if (mGlView != null) {
            mGlView.onPause();
        }
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (mGlView != null && sLibraryLoaded) {
            mGlView.queueEvent(new Runnable() {
                @Override
                public void run() {
                    nativeLauncherShutdown();
                }
            });
        }
        super.onDestroy();
    }
}
