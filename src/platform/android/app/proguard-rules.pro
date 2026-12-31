-keepclassmembers class com.vyom.app.VyomActivity {
    public *;
    private native java.lang.String nativeInit(java.lang.String);
    private native void nativeDestroy();
    private native void nativeInvoke(int, java.lang.String, java.lang.String);
}

-keepclassmembers class com.vyom.app.VyomActivity$VyomBridge {
    @android.webkit.JavascriptInterface <methods>;
}
