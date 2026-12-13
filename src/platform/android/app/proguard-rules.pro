-keepclassmembers class com.vyom.app.VyomActivity {
    public void onNativeReply(int, java.lang.String, boolean);
    public void onNativeEvent(java.lang.String, java.lang.String);
    public void onWindowSetTitle(java.lang.String);
    public void onWindowClose();
    public void onWindowMinimize();
    public int[] onWindowGetSize();
    public void onClipboardWrite(java.lang.String);
    public void onClipboardClear();
    public java.lang.String onClipboardRead();
    public boolean onClipboardHasText();
    public void onNotificationSend(java.lang.String, java.lang.String);
    public void onDialogMessage(java.lang.String, java.lang.String);
    public boolean onDialogConfirm(java.lang.String, java.lang.String);
    private native java.lang.String nativeInit(java.lang.String);
    private native void nativeDestroy();
    private native void nativeInvoke(int, java.lang.String, java.lang.String);
}

-keepclassmembers class com.vyom.app.VyomActivity$VyomBridge {
    @android.webkit.JavascriptInterface <methods>;
}
