package com.vyom.app;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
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

public class VyomActivity extends Activity 
{

    static 
    {
        System.loadLibrary("vyom");
    }

    private WebView webView;
    private String bridgeScript = "";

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
        String startUrl = "https://app.localhost/index.html";
        String userAgent = "";

        try 
        {
            JSONObject cfg = new JSONObject(cfgJson);
            title = cfg.optString("title", title);
            fullscreen = cfg.optBoolean("fullscreen", false);
            devtools = cfg.optBoolean("devtools", false);
            jsEnabled = cfg.optBoolean("javascript_enabled", true);
            domStorage = cfg.optBoolean("enable_local_storage", true);
            startUrl = cfg.optString("url", startUrl);
            if (startUrl.startsWith("app://localhost/"))
                startUrl = "https://app.localhost/" + startUrl.substring("app://localhost/".length());
            userAgent = cfg.optString("user_agent", "");
        } 
        catch (Exception ignored) {}

        setTitle(title);

        WebView.setWebContentsDebuggingEnabled(devtools);
        webView = new WebView(this);
        WebSettings settings = webView.getSettings();
        settings.setJavaScriptEnabled(jsEnabled);
        settings.setDomStorageEnabled(domStorage);
        if (!userAgent.isEmpty()) settings.setUserAgentString(userAgent);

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
            public void onPageStarted(WebView view, String url, android.graphics.Bitmap favicon) 
            {
                super.onPageStarted(view, url, favicon);
                if (!bridgeScript.isEmpty()) 
                    view.evaluateJavascript(bridgeScript, null);
            }
        });

        setContentView(webView);
        if (fullscreen) webView.post(this::applyFullscreen);
        webView.loadUrl(startUrl);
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
}
