package com.sickomenu;

import android.accounts.Account;
import android.accounts.AccountManager;
import android.accounts.AccountManagerFuture;
import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.net.Uri;
import android.os.Bundle;
import android.os.IBinder;
import android.os.Parcel;
import android.os.Parcelable;
import android.util.Log;

import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

/**
 * microG / ReVanced GmsCore permanent Google ID Token helper for SickoMenu-Android.
 *
 * Uses app.revanced.android.gms (ReVanced GmsCore) or com.mgoogle.android.gms (Vanced microG)
 * with manifest SPOOFED_PACKAGE_NAME / SPOOFED_PACKAGE_SIGNATURE metadata to mint fresh
 * Google OAuth ID tokens for Among Us's Web Client ID automatically without 1-hour re-logins.
 */
public final class MicroGAuth {
    private static final String TAG = "SickoMicroG";

    // Among Us official Google OAuth Web Client ID (from global-metadata.dat & strings.xml)
    private static final String AMONG_US_WEB_CLIENT_ID =
            "229679017402-kjalm0imngijq5q4vhesmsvqqgm2h5t7.apps.googleusercontent.com";
    private static final String ID_TOKEN_SCOPE =
            "audience:server:client_id:" + AMONG_US_WEB_CLIENT_ID;

    // Supported microG / GmsCore packages in priority order
    private static final String[] MICROG_PACKAGES = new String[] {
            "app.revanced.android.gms",
            "com.mgoogle.android.gms"
    };

    // Account types used by ReVanced GmsCore, Vanced microG, and standard microG
    private static final String[] MICROG_ACCOUNT_TYPES = new String[] {
            "app.revanced",
            "app.revanced.android.gms",
            "com.mgoogle",
            "com.mgoogle.android.gms",
            "com.google"
    };

    private static final String IAUTH_DESCRIPTOR = "com.google.android.auth.IAuthManagerService";
    // Standard AIDL transaction codes in IAuthManagerService:
    // 1 = getToken(String email, String scope, Bundle extras)
    // 2 = clearToken(String token, Bundle extras)
    // 5 = getTokenByAccount(Account account, String scope, Bundle extras)
    private static final int TRANSACTION_GET_TOKEN_EMAIL = 1;
    private static final int TRANSACTION_CLEAR_TOKEN = 2;
    private static final int TRANSACTION_GET_TOKEN_ACCOUNT = 5;

    private static volatile String sLastEmail = "";
    private static volatile String sLastError = "";
    private static volatile String sLastToken = "";
    private static volatile String sDetectedPackage = "";

    private MicroGAuth() {}

    private static Activity getActivity() {
        try {
            Class<?> cls = Class.forName("com.innersloth.spacemafia.EosUnityPlayerActivity");
            Field f = cls.getDeclaredField("sInstance");
            f.setAccessible(true);
            Object val = f.get(null);
            if (val instanceof Activity) {
                return (Activity) val;
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to get EosUnityPlayerActivity.sInstance: " + t.getMessage());
        }
        return null;
    }

    public static String getDetectedMicroGPackage() {
        Activity act = getActivity();
        if (act == null) return "";
        PackageManager pm = act.getPackageManager();
        for (String pkg : MICROG_PACKAGES) {
            try {
                pm.getPackageInfo(pkg, 0);
                sDetectedPackage = pkg;
                return pkg;
            } catch (Throwable ignored) {
            }
        }
        sDetectedPackage = "";
        return "";
    }

    public static boolean isMicroGInstalled() {
        return !getDetectedMicroGPackage().isEmpty();
    }

    public static String getLastEmail() {
        return sLastEmail != null ? sLastEmail : "";
    }

    public static String getLastError() {
        return sLastError != null ? sLastError : "";
    }

    /**
     * Opens the installed microG / ReVanced GmsCore app so the user can add or manage their Google account.
     * If not installed, opens the official ReVanced GmsCore GitHub Releases page.
     */
    public static boolean openMicroGApp() {
        Activity act = getActivity();
        if (act == null) return false;
        String pkg = getDetectedMicroGPackage();
        try {
            if (!pkg.isEmpty()) {
                Intent launch = act.getPackageManager().getLaunchIntentForPackage(pkg);
                if (launch != null) {
                    launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    act.startActivity(launch);
                    return true;
                }
                // Try opening GmsCore settings activity directly
                Intent settings = new Intent();
                settings.setClassName(pkg, "org.microg.gms.ui.SettingsActivity");
                settings.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                act.startActivity(settings);
                return true;
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to launch microG app: " + t.getMessage());
        }
        // Fallback: open ReVanced GmsCore releases page
        try {
            Intent browser = new Intent(Intent.ACTION_VIEW,
                    Uri.parse("https://github.com/ReVanced/GmsCore/releases/latest"));
            browser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            act.startActivity(browser);
            return true;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to open GmsCore download URL: " + t.getMessage());
            return false;
        }
    }

    /**
     * Discovers accounts registered in microG / ReVanced GmsCore.
     */
    private static List<Account> findMicroGAccounts(Context ctx, String gmsPkg) {
        List<Account> result = new ArrayList<Account>();
        String preferredType = gmsPkg.startsWith("app.revanced") ? "app.revanced" :
                (gmsPkg.startsWith("com.mgoogle") ? "com.mgoogle" : "com.google");

        // 1) Try GmsCore's auth.accounts ContentProvider (works even when AccountManager hides accounts on Android 8+)
        String[] authorities = new String[] {
                gmsPkg + ".auth.accounts",
                "com.google.android.gms.auth.accounts"
        };
        String[] queryTypes = new String[] { "com.google", preferredType, gmsPkg };
        for (String auth : authorities) {
            if (!auth.startsWith(gmsPkg) && !gmsPkg.equals("com.google.android.gms")) continue;
            for (String qType : queryTypes) {
                try {
                    Bundle res = ctx.getContentResolver().call(
                            Uri.parse("content://" + auth),
                            "get_accounts",
                            qType,
                            null
                    );
                    if (res != null) {
                        res.setClassLoader(Account.class.getClassLoader());
                        Parcelable[] arr = res.getParcelableArray("accounts");
                        if (arr != null) {
                            for (Parcelable p : arr) {
                                if (p instanceof Account) {
                                    Account acc = (Account) p;
                                    if (acc.name != null && !acc.name.isEmpty()) {
                                        addUniqueAccount(result, acc);
                                    }
                                }
                            }
                        }
                    }
                } catch (Throwable t) {
                    Log.d(TAG, "ContentProvider " + auth + " (" + qType + ") failed: " + t.getMessage());
                }
            }
            if (!result.isEmpty()) break;
        }

        // 2) Try AccountManager.getAccountsByType for microG account types
        try {
            AccountManager am = AccountManager.get(ctx);
            for (String type : MICROG_ACCOUNT_TYPES) {
                // Skip stock com.google when using ReVanced/Vanced microG so we don't accidentally hit stock GMS
                if ("com.google".equals(type) && !gmsPkg.equals("com.google.android.gms")) {
                    continue;
                }
                try {
                    Account[] accs = am.getAccountsByType(type);
                    if (accs != null) {
                        for (Account a : accs) {
                            if (a != null && a.name != null && !a.name.isEmpty()) {
                                addUniqueAccount(result, a);
                            }
                        }
                    }
                } catch (Throwable ignored) {
                }
            }

            // 3) Fallback: scan all visible accounts for matching microG types
            if (result.isEmpty()) {
                Account[] all = am.getAccounts();
                if (all != null) {
                    for (Account a : all) {
                        if (a != null && a.name != null && a.type != null) {
                            if (a.type.contains("revanced") || a.type.contains("mgoogle") || a.type.contains("microg")) {
                                addUniqueAccount(result, a);
                            }
                        }
                    }
                }
            }
        } catch (Throwable t) {
            Log.w(TAG, "AccountManager account query failed: " + t.getMessage());
        }

        return result;
    }

    private static void addUniqueAccount(List<Account> list, Account acc) {
        for (Account existing : list) {
            if (existing.name.equalsIgnoreCase(acc.name) && existing.type.equals(acc.type)) {
                return;
            }
        }
        list.add(acc);
    }

    private static Intent buildGetTokenServiceIntent(Context ctx, String gmsPkg) {
        PackageManager pm = ctx.getPackageManager();
        String[] actions = new String[] {
                gmsPkg + ".auth.GetToken",
                "com.google.android.gms.auth.GetToken"
        };
        for (String action : actions) {
            Intent intent = new Intent(action);
            intent.setPackage(gmsPkg);
            try {
                List<ResolveInfo> resolved = pm.queryIntentServices(intent, 0);
                if (resolved != null && !resolved.isEmpty()) {
                    ResolveInfo ri = resolved.get(0);
                    if (ri.serviceInfo != null) {
                        Intent explicit = new Intent(action);
                        explicit.setComponent(new ComponentName(ri.serviceInfo.packageName, ri.serviceInfo.name));
                        return explicit;
                    }
                    return intent;
                }
            } catch (Throwable ignored) {
            }
        }
        // Fallback explicit component names used by microG GmsCore
        String[] classNames = new String[] {
                "org.microg.gms.auth.GetToken",
                "com.google.android.gms.auth.GetToken"
        };
        for (String cls : classNames) {
            Intent explicit = new Intent();
            explicit.setComponent(new ComponentName(gmsPkg, cls));
            try {
                List<ResolveInfo> resolved = pm.queryIntentServices(explicit, 0);
                if (resolved != null && !resolved.isEmpty()) {
                    return explicit;
                }
            } catch (Throwable ignored) {
            }
        }
        // Last resort: default microG action + package
        Intent fallback = new Intent("com.google.android.gms.auth.GetToken");
        fallback.setPackage(gmsPkg);
        return fallback;
    }

    private static Bundle callIAuthGetTokenByAccount(IBinder binder, Account account, String scope, Bundle extras)
            throws Exception {
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(IAUTH_DESCRIPTOR);
            data.writeInt(1);
            account.writeToParcel(data, 0);
            data.writeString(scope);
            data.writeInt(1);
            extras.writeToParcel(data, 0);
            binder.transact(TRANSACTION_GET_TOKEN_ACCOUNT, data, reply, 0);
            reply.readException();
            if (reply.readInt() != 0) {
                return Bundle.CREATOR.createFromParcel(reply);
            }
            return null;
        } finally {
            reply.recycle();
            data.recycle();
        }
    }

    private static Bundle callIAuthGetTokenByEmail(IBinder binder, String email, String scope, Bundle extras)
            throws Exception {
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(IAUTH_DESCRIPTOR);
            data.writeString(email);
            data.writeString(scope);
            data.writeInt(1);
            extras.writeToParcel(data, 0);
            binder.transact(TRANSACTION_GET_TOKEN_EMAIL, data, reply, 0);
            reply.readException();
            if (reply.readInt() != 0) {
                return Bundle.CREATOR.createFromParcel(reply);
            }
            return null;
        } finally {
            reply.recycle();
            data.recycle();
        }
    }

    private static void callIAuthClearToken(IBinder binder, String token, Bundle extras) {
        if (token == null || token.isEmpty()) return;
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            data.writeInterfaceToken(IAUTH_DESCRIPTOR);
            data.writeString(token);
            data.writeInt(1);
            extras.writeToParcel(data, 0);
            binder.transact(TRANSACTION_CLEAR_TOKEN, data, reply, 0);
            reply.readException();
        } catch (Throwable t) {
            Log.d(TAG, "clearToken ignored error: " + t.getMessage());
        } finally {
            reply.recycle();
            data.recycle();
        }
    }

    private static String extractTokenFromBundle(Bundle bundle) {
        if (bundle == null) return "";
        String tok = bundle.getString("authtoken");
        if (tok != null && !tok.isEmpty()) return tok;
        tok = bundle.getString("token");
        if (tok != null && !tok.isEmpty()) return tok;
        try {
            // Check nested tokenDetails (TokenData parcelable)
            bundle.setClassLoader(MicroGAuth.class.getClassLoader());
            Object details = bundle.get("tokenDetails");
            if (details != null) {
                for (String methodName : new String[] { "zzb", "getToken", "zza" }) {
                    try {
                        Object v = details.getClass().getMethod(methodName).invoke(details);
                        if (v instanceof String && ((String) v).contains(".")) {
                            return (String) v;
                        }
                    } catch (Throwable ignored) {
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return "";
    }

    private static String fetchViaGetTokenService(Activity act, String gmsPkg, Account account, boolean forceRefresh) {
        Intent svcIntent = buildGetTokenServiceIntent(act, gmsPkg);
        final CountDownLatch latch = new CountDownLatch(1);
        final AtomicReference<IBinder> binderRef = new AtomicReference<IBinder>(null);

        ServiceConnection conn = new ServiceConnection() {
            @Override
            public void onServiceConnected(ComponentName name, IBinder service) {
                binderRef.set(service);
                latch.countDown();
            }

            @Override
            public void onServiceDisconnected(ComponentName name) {
            }
        };

        boolean bound = false;
        try {
            bound = act.getApplicationContext().bindService(svcIntent, conn, Context.BIND_AUTO_CREATE);
            if (!bound) {
                Log.w(TAG, "bindService failed for " + svcIntent);
                return "";
            }
            if (!latch.await(10, TimeUnit.SECONDS)) {
                Log.w(TAG, "Timed out binding to microG GetToken service");
                return "";
            }
            IBinder binder = binderRef.get();
            if (binder == null) return "";

            Bundle extras = new Bundle();
            String pkgName = act.getPackageName();
            extras.putString("clientPackageName", pkgName);
            extras.putString("androidPackageName", pkgName);
            extras.putBoolean("suppressProgressScreen", true);

            if (forceRefresh && sLastToken != null && !sLastToken.isEmpty()) {
                callIAuthClearToken(binder, sLastToken, extras);
            }

            // microG expects account type "com.google" internally in AuthManagerServiceImpl
            Account authAccount = new Account(account.name, "com.google");
            Bundle res = null;
            try {
                res = callIAuthGetTokenByAccount(binder, authAccount, ID_TOKEN_SCOPE, extras);
            } catch (Throwable t) {
                Log.w(TAG, "getTokenByAccount failed, trying getToken(email): " + t.getMessage());
            }
            if (res == null) {
                try {
                    res = callIAuthGetTokenByEmail(binder, account.name, ID_TOKEN_SCOPE, extras);
                } catch (Throwable t) {
                    Log.w(TAG, "getToken(email) failed: " + t.getMessage());
                }
            }
            if (res == null) return "";

            String token = extractTokenFromBundle(res);
            if (!token.isEmpty()) {
                return token;
            }

            String err = res.getString("Error");
            Intent recovery = null;
            try {
                Parcelable p = res.getParcelable("userRecoveryIntent");
                if (p instanceof Intent) {
                    recovery = (Intent) p;
                }
            } catch (Throwable ignored) {
            }
            if (recovery != null) {
                final Intent launchIntent = recovery;
                launchIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                act.runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        try {
                            act.startActivity(launchIntent);
                        } catch (Throwable t) {
                            Log.e(TAG, "Failed to start microG userRecoveryIntent: " + t.getMessage());
                        }
                    }
                });
                sLastError = "microG NeedPermission: Open microG Settings -> Google Accounts -> enable 'Trust Google for app permissions' (or approve the prompt), then tap Sign In again.";
            } else if (err != null && !err.isEmpty()) {
                sLastError = "microG auth error: " + err;
                Log.w(TAG, sLastError);
            }
        } catch (Throwable t) {
            sLastError = "microG service error: " + t.getMessage();
            Log.e(TAG, sLastError, t);
        } finally {
            if (bound) {
                try {
                    act.getApplicationContext().unbindService(conn);
                } catch (Throwable ignored) {
                }
            }
        }
        return "";
    }

    private static String fetchViaAccountManager(Activity act, Account account, boolean forceRefresh) {
        try {
            AccountManager am = AccountManager.get(act);
            if (forceRefresh && sLastToken != null && !sLastToken.isEmpty()) {
                try {
                    am.invalidateAuthToken(account.type, sLastToken);
                } catch (Throwable ignored) {
                }
            }
            Bundle options = new Bundle();
            String pkgName = act.getPackageName();
            options.putString("clientPackageName", pkgName);
            options.putString("androidPackageName", pkgName);

            AccountManagerFuture<Bundle> future = am.getAuthToken(
                    account,
                    ID_TOKEN_SCOPE,
                    options,
                    act,
                    null,
                    null
            );
            Bundle res = future.getResult(15, TimeUnit.SECONDS);
            if (res != null) {
                String tok = extractTokenFromBundle(res);
                if (!tok.isEmpty()) return tok;
                Intent intent = res.getParcelable(AccountManager.KEY_INTENT);
                if (intent != null) {
                    intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    act.runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            try {
                                act.startActivity(intent);
                            } catch (Throwable ignored) {
                            }
                        }
                    });
                    sLastError = "microG requires account permission. Approve the popup and tap Sign In again.";
                }
            }
        } catch (Throwable t) {
            Log.w(TAG, "AccountManager.getAuthToken failed: " + t.getMessage());
            if (sLastError == null || sLastError.isEmpty()) {
                sLastError = "AccountManager error: " + t.getMessage();
            }
        }
        return "";
    }

    /**
     * Synchronously fetches a fresh Google ID Token (JWT) from microG / ReVanced GmsCore.
     * MUST be called from a background thread (never the Android main/UI thread).
     *
     * @param forceRefresh if true, invalidates any previously cached token so microG mints a new 1-hour JWT.
     * @return Google ID Token JWT string, or empty string on failure (check getLastError()).
     */
    public static String fetchGoogleIdToken(boolean forceRefresh) {
        sLastError = "";
        Activity act = getActivity();
        if (act == null) {
            sLastError = "Activity not ready yet.";
            return "";
        }

        String gmsPkg = getDetectedMicroGPackage();
        if (gmsPkg.isEmpty()) {
            sLastError = "microG (ReVanced GmsCore) is not installed. Tap 'Install ReVanced GmsCore' first.";
            return "";
        }

        // Request GET_ACCOUNTS runtime permission automatically on Android 6+ if not granted yet
        if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.M
                && act.checkSelfPermission(android.Manifest.permission.GET_ACCOUNTS) != PackageManager.PERMISSION_GRANTED) {
            act.runOnUiThread(new Runnable() {
                @Override
                public void run() {
                    try {
                        act.requestPermissions(new String[] { android.Manifest.permission.GET_ACCOUNTS }, 9001);
                    } catch (Throwable ignored) {
                    }
                }
            });
            sLastError = "Contacts/Accounts permission required. Tap Allow on the popup, then tap Sign In again.";
            return "";
        }

        List<Account> accounts = findMicroGAccounts(act, gmsPkg);
        if (accounts.isEmpty()) {
            sLastError = "No Google account found in microG (" + gmsPkg + "). Open microG Settings and sign in to your Google account once.";
            return "";
        }

        Account target = accounts.get(0);
        sLastEmail = target.name;
        Log.i(TAG, "Fetching Google ID Token from " + gmsPkg + " for account " + target.name
                + " (type=" + target.type + ", forceRefresh=" + forceRefresh + ")");

        // Path 1: Direct IAuthManagerService binder to microG GetToken service
        String token = fetchViaGetTokenService(act, gmsPkg, target, forceRefresh);
        if (token != null && !token.isEmpty()) {
            sLastToken = token;
            sLastError = "";
            Log.i(TAG, "Successfully obtained Google ID Token via microG GetToken service (len=" + token.length() + ")");
            return token;
        }

        // Path 2: AccountManager.getAuthToken fallback
        token = fetchViaAccountManager(act, target, forceRefresh);
        if (token != null && !token.isEmpty()) {
            sLastToken = token;
            sLastError = "";
            Log.i(TAG, "Successfully obtained Google ID Token via AccountManager (len=" + token.length() + ")");
            return token;
        }

        if (sLastError == null || sLastError.isEmpty()) {
            sLastError = "Could not obtain Google ID Token from microG (" + gmsPkg + ").";
        }
        return "";
    }
}
