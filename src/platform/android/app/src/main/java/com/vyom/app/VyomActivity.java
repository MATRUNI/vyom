package com.vyom.app;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.database.Cursor;
import android.provider.OpenableColumns;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import java.util.concurrent.CountDownLatch;
import android.widget.Toast;
import android.app.AlertDialog;

import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

public class VyomActivity extends Activity 
{

    static 
    {
        System.loadLibrary("vyom");
    }

    private WebView webView;
    private String bridgeScript = "";

    private static final int REQ_DIALOG_OPEN_FILE = 9101;
    private static final int REQ_DIALOG_SAVE_FILE = 9102;
    private static final int REQ_DIALOG_OPEN_DIR  = 9103;
    private final Object dialogLock = new Object();
    private CountDownLatch pendingDialogLatch = null;
    private String pendingDialogResult = null;

    private native String nativeInit(String configPath);
    private native void nativeDestroy();
    private native void nativeInvoke(int id, String cmd, String args);

    public class VyomBridge 
    {
        @JavascriptInterface
        public void postMessage(int id, String cmd, String args) 
        {
            nativeInvoke(id, cmd, args);
        }
    }

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    @Override
    protected void onCreate(Bundle savedInstanceState) 
    {
        super.onCreate(savedInstanceState);

        bridgeScript = readAssetText("bridge.js");
        String configPath = copyAssetToCache("vyom.conf");
        String cfgJson = nativeInit(configPath);

        String title = "Vyom";
        boolean fullscreen = false;
        boolean devtools = false;
        boolean jsEnabled = true;
        boolean domStorage = true;
        String startUrl = "https://app.localhost/";
        String userAgent = "";
        boolean autoLoadImages = true;
        boolean jsCanOpenWindows = false;
        String startupScript = "";
        String customCss = "";
        try 
        {
            JSONObject cfg = new JSONObject(cfgJson);
            title = cfg.optString("title", title);
            fullscreen = cfg.optBoolean("fullscreen", false);
            devtools = cfg.optBoolean("devtools", false);
            jsEnabled = cfg.optBoolean("javascript_enabled", true);
            domStorage = cfg.optBoolean("enable_local_storage", true);
            startUrl = cfg.optString("url", startUrl);
            autoLoadImages = cfg.optBoolean("auto_load_images", true);
            jsCanOpenWindows = cfg.optBoolean("javascript_can_open_windows", false);
            startupScript = cfg.optString("startup_script", "");
            customCss = cfg.optString("custom_css", "");
            if (startUrl.startsWith("app://localhost/"))
                startUrl = "https://app.localhost/" + startUrl.substring("app://localhost/".length());
            userAgent = cfg.optString("user_agent", "");
        } 
        catch (Exception ignored) {}
        final String finalStartupScript = startupScript;
        final String finalCustomCss = customCss;
        setTitle(title);

        WebView.setWebContentsDebuggingEnabled(devtools);
        webView = new WebView(this);
        CookieManager cookieManager = CookieManager.getInstance();
        cookieManager.setAcceptCookie(true);
        cookieManager.setAcceptThirdPartyCookies(webView, true);
        WebSettings settings = webView.getSettings();
        settings.setJavaScriptEnabled(jsEnabled);
        settings.setDomStorageEnabled(domStorage);
        if (!userAgent.isEmpty()) settings.setUserAgentString(userAgent);
        settings.setLoadsImagesAutomatically(autoLoadImages);
        settings.setJavaScriptCanOpenWindowsAutomatically(jsCanOpenWindows);

        webView.addJavascriptInterface(new VyomBridge(), "VyomAndroid");
        webView.setWebViewClient(new WebViewClient() 
        {
            @Override
            public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) 
            {
                String url = request.getUrl().toString();
                if (!url.startsWith("https://app.localhost/")) 
                {
                    return super.shouldInterceptRequest(view, request);
                }

                String rel = request.getUrl().getPath();
                if (rel == null || rel.equals("/") || rel.isEmpty()) 
                    rel = "index.html";
                else if (rel.startsWith("/"))
                    rel = rel.substring(1);

                InputStream stream = openDistAsset(rel);
                if (stream == null) 
                {
                    rel = "index.html";
                    stream = openDistAsset(rel);
                }
                if (stream == null) 
                    return null;

                return new WebResourceResponse(guessMime(rel), "UTF-8", stream);
            }

            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request)
            {
                String url = request.getUrl().toString();
                if (!url.startsWith("https://app.localhost/") &&
                    !url.startsWith("http://localhost") &&
                    !url.startsWith("http://127.0.0.1") &&
                    (url.startsWith("https://") || url.startsWith("http://") || url.startsWith("mailto:")))
                {
                    shellOpenExternal(url);
                    return true;
                }
                return false;
            }

            @Override
            public void onPageStarted(WebView view, String url, android.graphics.Bitmap favicon) 
            {
                super.onPageStarted(view, url, favicon);
                if (!bridgeScript.isEmpty()) 
                    view.evaluateJavascript(bridgeScript, null);
            }
            @Override
            public void onPageFinished(WebView view, String url)
            {
                super.onPageFinished(view, url);
                if (!finalStartupScript.isEmpty())
                    view.evaluateJavascript(finalStartupScript, null);
                if (!finalCustomCss.isEmpty())
                {
                    String cssJs = "(() => { const s = document.createElement('style'); s.textContent = "
                        + JSONObject.quote(finalCustomCss)
                        + "; (document.head || document.documentElement).appendChild(s); })();";
                    view.evaluateJavascript(cssJs, null);
                }
                Intent launch = getIntent();
                if (launch != null && launch.getDataString() != null) {
                    String deepUrl = launch.getDataString();
                    launch.setData(null);
                    view.evaluateJavascript(
                        "window.vyom && window.vyom._emit('app:deep-link', { url: "
                        + JSONObject.quote(deepUrl) + " });", null);
                }
            }
        });

        setContentView(webView);
        if (fullscreen) webView.post(this::applyFullscreen);
        webView.loadUrl(startUrl);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (intent != null && intent.getDataString() != null && webView != null) {
            String deepUrl = intent.getDataString();
            intent.setData(null);
            webView.evaluateJavascript(
                "window.vyom && window.vyom._emit('app:deep-link', { url: "
                + JSONObject.quote(deepUrl) + " });", null);
        }
    }

    @Override
    protected void onDestroy() 
    {
        nativeDestroy();
        if (webView != null) 
        {
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }

    @Override
    public void onBackPressed() 
    {
        if (webView != null && webView.canGoBack()) 
            webView.goBack();
        else 
            super.onBackPressed();
    }

    // Called from C (jni_bridge.c)
    public void onNativeReply(int id, String msg, boolean isError)
    {
        String payload = isError ? "{\"error\":" + JSONObject.quote(msg) + "}" : "{\"result\":" + JSONObject.quote(msg) + "}";
        String js = "window.vyom && window.vyom._emit('__reply_" + id + "', " + payload + ");";
        runOnUiThread(() -> {
            if (webView != null) webView.evaluateJavascript(js, null);
        });
    }

    // Called from C (jni_bridge.c)
    public void onNativeEvent(String event, String jsonData) 
    {
        String data = (jsonData != null && !jsonData.isEmpty()) ? jsonData : "null";
        String js = "window.vyom && window.vyom._emit(" + JSONObject.quote(event) + ", " + data + ");";
        runOnUiThread(() -> {
            if (webView != null) webView.evaluateJavascript(js, null);
        });
    }
    public void onWindowSetTitle(String title) {
        runOnUiThread(() -> setTitle(title));
    }
    public void onWindowClose() {
        runOnUiThread(this::finish);
    }
    public void onWindowMinimize() {
        runOnUiThread(() -> moveTaskToBack(true));
    }
    public int[] onWindowGetSize() {
        View decor = getWindow().getDecorView();
        return new int[] { decor.getWidth(), decor.getHeight() };
    }
    public void onClipboardWrite(String text) {
        runOnUiThread(() -> {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null) cm.setPrimaryClip(ClipData.newPlainText("vyom", text));
        });
    }

    public void onClipboardClear() {
        runOnUiThread(() -> {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            if (cm != null) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) cm.clearPrimaryClip();
                else cm.setPrimaryClip(ClipData.newPlainText("", ""));
            }
        });
    }

    public String onClipboardRead() {
        final String[] out = { null };
        final CountDownLatch latch = new CountDownLatch(1);
        runOnUiThread(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                if (cm != null && cm.hasPrimaryClip()) {
                    ClipData clip = cm.getPrimaryClip();
                    if (clip != null && clip.getItemCount() > 0) {
                        CharSequence cs = clip.getItemAt(0).coerceToText(this);
                        if (cs != null) out[0] = cs.toString();
                    }
                }
            } finally {
                latch.countDown();
            }
        });
        try { latch.await(); } catch (InterruptedException ignored) {}
        return out[0];
    }

    public boolean onClipboardHasText() {
        final boolean[] has = { false };
        final CountDownLatch latch = new CountDownLatch(1);
        runOnUiThread(() -> {
            try {
                ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                has[0] = cm != null && cm.hasPrimaryClip()
                    && cm.getPrimaryClipDescription() != null
                    && cm.getPrimaryClipDescription().hasMimeType("text/plain");
            } finally {
                latch.countDown();
            }
        });
        try { latch.await(); } catch (InterruptedException ignored) {}
        return has[0];
    }
    public void onNotificationSend(String title, String body) {
        runOnUiThread(() -> {
            String msg = (title != null && !title.isEmpty()) ? (title + ": " + body) : body;
            Toast.makeText(this, msg, Toast.LENGTH_LONG).show();
        });
    }

    public void onDialogMessage(String title, String message) {
        runOnUiThread(() -> new AlertDialog.Builder(this)
            .setTitle(title)
            .setMessage(message)
            .setPositiveButton("OK", null)
            .show());
    }

    public boolean onDialogConfirm(String title, String message) {
        final boolean[] confirmed = { false };
        final CountDownLatch latch = new CountDownLatch(1);
        runOnUiThread(() -> new AlertDialog.Builder(this)
            .setTitle(title)
            .setMessage(message)
            .setPositiveButton("OK", (d, w) -> { confirmed[0] = true; latch.countDown(); })
            .setNegativeButton("Cancel", (d, w) -> { confirmed[0] = false; latch.countDown(); })
            .setOnCancelListener(d -> latch.countDown())
            .show());
        try { latch.await(); } catch (InterruptedException ignored) {}
        return confirmed[0];
    }

    private String runDocumentPicker(Intent intent, int reqCode) {
        synchronized (dialogLock) {
            pendingDialogResult = null;
            pendingDialogLatch = new CountDownLatch(1);
            runOnUiThread(() -> {
                try {
                    startActivityForResult(intent, reqCode);
                } catch (Exception e) {
                    if (pendingDialogLatch != null) pendingDialogLatch.countDown();
                }
            });
            try { pendingDialogLatch.await(); } catch (InterruptedException ignored) {}
            pendingDialogLatch = null;
            return pendingDialogResult;
        }
    }

    public String onDialogOpenFile(String title, String filter) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType((filter != null && filter.contains("/")) ? filter : "*/*");
        if (title != null && !title.isEmpty()) intent.putExtra(Intent.EXTRA_TITLE, title);
        return runDocumentPicker(intent, REQ_DIALOG_OPEN_FILE);
    }

    public String onDialogSaveFile(String filter, String defaultName) {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType((filter != null && filter.contains("/")) ? filter : "*/*");
        if (defaultName != null && !defaultName.isEmpty()) {
            intent.putExtra(Intent.EXTRA_TITLE, defaultName);
        }
        return runDocumentPicker(intent, REQ_DIALOG_SAVE_FILE);
    }

    public String onDialogOpenDirectory(String title, String unused) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        return runDocumentPicker(intent, REQ_DIALOG_OPEN_DIR);
    }

    private String copyDocumentUriToCache(Uri uri) {
        if (uri == null) return null;
        String displayName = "picked_file";
        try (Cursor c = getContentResolver().query(uri, new String[]{ OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String name = c.getString(0);
                if (name != null && !name.isEmpty()) displayName = name.replaceAll("[^A-Za-z0-9._-]", "_");
            }
        } catch (Exception ignored) {}
        File dir = new File(getCacheDir(), "vyom_picked");
        if (!dir.exists()) dir.mkdirs();
        File out = new File(dir, System.currentTimeMillis() + "_" + displayName);
        try (InputStream is = getContentResolver().openInputStream(uri);
             FileOutputStream fos = new FileOutputStream(out)) {
            if (is == null) return null;
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) != -1) fos.write(buf, 0, n);
            return out.getAbsolutePath();
        } catch (Exception e) {
            return null;
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_DIALOG_OPEN_FILE || requestCode == REQ_DIALOG_SAVE_FILE || requestCode == REQ_DIALOG_OPEN_DIR) {
            String result = null;
            if (resultCode == RESULT_OK && data != null && data.getData() != null) {
                Uri uri = data.getData();
                if (requestCode == REQ_DIALOG_OPEN_FILE) {
                    result = copyDocumentUriToCache(uri);
                } else {
                    result = uri.toString();
                }
            }
            pendingDialogResult = result;
            if (pendingDialogLatch != null) pendingDialogLatch.countDown();
        }
    }
    private String copyAssetToCache(String name) 
    {
        try (InputStream is = getAssets().open(name)) 
        {
            File out = new File(getCacheDir(), name);
            try (FileOutputStream fos = new FileOutputStream(out)) 
            {
                byte[] buf = new byte[4096];
                int n;
                while ((n = is.read(buf)) != -1) fos.write(buf, 0, n);
            }
            return out.getAbsolutePath();
        } 
        catch (Exception e) 
        {
            return null;
        }
    }

    @SuppressWarnings("deprecation")
    private void applyFullscreen() 
    {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) 
        {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) 
            {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } 
        else 
        {
            getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            );
        }
    }

    private InputStream openDistAsset(String relPath) 
    {
        try 
        {
            return getAssets().open(relPath);
        } 
        catch (Exception e) 
        {
            return null;
        }
    }

    private String readAssetText(String name) 
    {
        try (InputStream is = getAssets().open(name); ByteArrayOutputStream out = new ByteArrayOutputStream()) 
        {
            byte[] buf = new byte[4096];
            int n;
            while ((n = is.read(buf)) != -1) out.write(buf, 0, n);
            return out.toString(StandardCharsets.UTF_8.name());
        } catch (Exception e) 
        {
            return "";
        }
    }

    private static String guessMime(String path) 
    {
        if (path.endsWith(".html")) return "text/html";
        if (path.endsWith(".js"))   return "application/javascript";
        if (path.endsWith(".css"))  return "text/css";
        if (path.endsWith(".svg"))  return "image/svg+xml";
        if (path.endsWith(".png"))  return "image/png";
        if (path.endsWith(".json")) return "application/json";
        if (path.endsWith(".wasm")) return "application/wasm";
        return "application/octet-stream";
    }

    public boolean shellOpenExternal(String url) {
        try {
            if (url == null || url.isEmpty()) return false;
            if (!url.startsWith("https://") && !url.startsWith("http://") && !url.startsWith("mailto:"))
                return false;
            Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            startActivity(intent);
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    private SecretKey getOrCreateVaultKey() throws Exception {
        KeyStore ks = KeyStore.getInstance("AndroidKeyStore");
        ks.load(null);
        final String alias = "vyom_vault_master";
        if (!ks.containsAlias(alias)) {
            KeyGenerator kg = KeyGenerator.getInstance(
                    KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
            kg.init(new KeyGenParameterSpec.Builder(
                    alias,
                    KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                    .setKeySize(256)
                    .build());
            kg.generateKey();
        }
        return ((KeyStore.SecretKeyEntry) ks.getEntry(alias, null)).getSecretKey();
    }

    public boolean vaultSaveKey(String appId, String hexKey) {
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, getOrCreateVaultKey());
            byte[] iv = cipher.getIV();
            byte[] enc = cipher.doFinal(hexKey.getBytes(StandardCharsets.UTF_8));

            String payload = Base64.encodeToString(iv, Base64.NO_WRAP) + ":" +
                             Base64.encodeToString(enc, Base64.NO_WRAP);
            SharedPreferences prefs = getSharedPreferences("vyom_vault", MODE_PRIVATE);
            return prefs.edit().putString(appId, payload).commit();
        } catch (Exception e) {
            return false;
        }
    }

    public String vaultLoadKey(String appId) {
        try {
            SharedPreferences prefs = getSharedPreferences("vyom_vault", MODE_PRIVATE);
            String payload = prefs.getString(appId, null);
            if (payload == null) return null;

            String[] parts = payload.split(":", 2);
            if (parts.length != 2) return null;

            byte[] iv = Base64.decode(parts[0], Base64.NO_WRAP);
            byte[] enc = Base64.decode(parts[1], Base64.NO_WRAP);

            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.DECRYPT_MODE, getOrCreateVaultKey(), new GCMParameterSpec(128, iv));
            byte[] plain = cipher.doFinal(enc);
            return new String(plain, StandardCharsets.UTF_8);
        } catch (Exception e) {
            return null;
        }
    }

    public String[] onHttpRequest(String method, String urlStr, String headersJson, String body, int timeoutMs) {
        long t0 = System.currentTimeMillis();
        java.net.HttpURLConnection conn = null;
        try {
            java.net.URL url = new java.net.URL(urlStr);
            conn = (java.net.HttpURLConnection) url.openConnection();
            conn.setRequestMethod(method);
            conn.setConnectTimeout(timeoutMs);
            conn.setReadTimeout(timeoutMs);

            if (headersJson != null && !headersJson.isEmpty()) {
                JSONObject hdrs = new JSONObject(headersJson);
                java.util.Iterator<String> keys = hdrs.keys();
                while (keys.hasNext()) {
                    String k = keys.next();
                    conn.setRequestProperty(k, hdrs.optString(k, ""));
                }
            }

            if (body != null && !body.isEmpty() && !method.equals("GET") && !method.equals("HEAD")) {
                conn.setDoOutput(true);
                byte[] outBytes = body.getBytes(StandardCharsets.UTF_8);
                try (java.io.OutputStream os = conn.getOutputStream()) {
                    os.write(outBytes);
                }
            }

            int status = conn.getResponseCode();
            InputStream is = status >= 400 ? conn.getErrorStream() : conn.getInputStream();
            String respBody = "";
            if (is != null) {
                ByteArrayOutputStream baos = new ByteArrayOutputStream();
                byte[] buf = new byte[8192];
                int n;
                while ((n = is.read(buf)) != -1) baos.write(buf, 0, n);
                respBody = new String(baos.toByteArray(), StandardCharsets.UTF_8);
                is.close();
            }

            JSONObject respHdrs = new JSONObject();
            for (java.util.Map.Entry<String, java.util.List<String>> e : conn.getHeaderFields().entrySet()) {
                if (e.getKey() != null && e.getValue() != null && !e.getValue().isEmpty()) {
                    respHdrs.put(e.getKey(), e.getValue().get(0));
                }
            }
            long dur = System.currentTimeMillis() - t0;
            return new String[]{ String.valueOf(status), String.valueOf(dur), respHdrs.toString(), respBody, "" };
        } catch (Exception e) {
            long dur = System.currentTimeMillis() - t0;
            return new String[]{ "0", String.valueOf(dur), "{}", "", e.getMessage() != null ? e.getMessage() : "HTTP error" };
        } finally {
            if (conn != null) conn.disconnect();
        }
    }
}
