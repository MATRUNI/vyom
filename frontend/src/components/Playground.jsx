import React, { useState } from "react";

const isAndroid = /Android/i.test(navigator.userAgent);

export default function Playground() {
  const [dialogTitle, setDialogTitle] = useState("Vyom Native");
  const [dialogMsg, setDialogMsg] = useState("Hello from Vyom C11!");
  const [clipInput, setClipInput] = useState("Copied from Vyom!");
  const [notifTitle, setNotifTitle] = useState("Vyom Alert");
  const [notifBody, setNotifBody] = useState("Native notification works!");
  const [winTitle, setWinTitle] = useState("Vyom Studio");
  const [osDesc, setOsDesc] = useState("Tap a button below to inspect what it does and run it.");
  const [trayActive, setTrayActive] = useState(false);
  const [log, setLog] = useState("// Interactive native API playground ready.\n");

  const writeLog = (label, val) => {
    const text = typeof val === "string" ? val : JSON.stringify(val, null, 2);
    setLog(`[${new Date().toLocaleTimeString()}] ${label}: ${text}`);
  };

  return (
    <div>
      <div className="page-header">
        <div>
          <h2 className="page-title">API Playground</h2>
          <p className="page-subtitle">
            Test real C11 + OS native bindings on {isAndroid ? "Android" : "Desktop"}.
          </p>
        </div>
        <span className="status-pill">{isAndroid ? "ANDROID JNI" : "DESKTOP NATIVE"}</span>
      </div>

      <div className="playground-grid">
        {/* Dialogs */}
        <div className="playground-card">
          <div className="card-header">
            <span className="card-title">Dialogs</span>
            <span className="card-tag">vyom.dialog</span>
          </div>
          <div className="field-stack">
            <input className="input" value={dialogTitle} onChange={(e) => setDialogTitle(e.target.value)} placeholder="Dialog title" />
            <input className="input" value={dialogMsg} onChange={(e) => setDialogMsg(e.target.value)} placeholder="Dialog message" />
          </div>
          <div className="btn-row">
            <button
              className="btn btn-primary"
              onClick={async () => {
                try {
                  await window.vyom?.dialog?.message?.({ title: dialogTitle, message: dialogMsg, type: "info" });
                  writeLog("dialog.message", "shown");
                } catch (err) {
                  writeLog("dialog.message ERR", err.message || err);
                }
              }}
            >
              Alert
            </button>
            <button
              className="btn btn-primary"
              onClick={async () => {
                try {
                  const ok = await window.vyom?.dialog?.confirm?.({ title: dialogTitle, message: dialogMsg });
                  writeLog("dialog.confirm", ok);
                } catch (err) {
                  writeLog("dialog.confirm ERR", err.message || err);
                }
              }}
            >
              Confirm
            </button>
            <button
              className="btn"
              onClick={async () => {
                try {
                  const res = await window.vyom?.dialog?.openFile?.({});
                  writeLog("dialog.openFile", res);
                } catch (err) {
                  writeLog("dialog.openFile ERR", err.message || err);
                }
              }}
            >
              Open File
            </button>
            <button
              className="btn"
              onClick={async () => {
                try {
                  const res = await window.vyom?.dialog?.saveFile?.({ defaultName: "export.json" });
                  writeLog("dialog.saveFile", res);
                } catch (err) {
                  writeLog("dialog.saveFile ERR", err.message || err);
                }
              }}
            >
              Save File
            </button>
            <button
              className="btn"
              onClick={async () => {
                try {
                  const res = await window.vyom?.dialog?.openDirectory?.({ title: "Select Folder" });
                  writeLog("dialog.openDirectory", res);
                } catch (err) {
                  writeLog("dialog.openDirectory ERR", err.message || err);
                }
              }}
            >
              Pick Folder
            </button>
          </div>
        </div>

        {/* Clipboard */}
        <div className="playground-card">
          <div className="card-header">
            <span className="card-title">Clipboard</span>
            <span className="card-tag">vyom.clipboard</span>
          </div>
          <div className="field-stack">
            <input className="input" value={clipInput} onChange={(e) => setClipInput(e.target.value)} placeholder="Text to copy..." />
          </div>
          <div className="btn-row">
            <button
              className="btn btn-primary"
              onClick={async () => {
                await window.vyom?.clipboard?.writeText?.(clipInput);
                writeLog("clipboard.writeText", clipInput);
              }}
            >
              Copy
            </button>
            <button
              className="btn"
              onClick={async () => {
                const txt = await window.vyom?.clipboard?.readText?.();
                writeLog("clipboard.readText", txt ?? "(empty)");
              }}
            >
              Read
            </button>
            <button
              className="btn"
              onClick={async () => {
                const has = await window.vyom?.clipboard?.hasText?.();
                writeLog("clipboard.hasText", has);
              }}
            >
              Has Text
            </button>
            <button
              className="btn btn-danger"
              onClick={async () => {
                await window.vyom?.clipboard?.clear?.();
                writeLog("clipboard.clear", "cleared");
              }}
            >
              Clear
            </button>
          </div>
        </div>

        {/* Notifications */}
        <div className="playground-card">
          <div className="card-header">
            <span className="card-title">Notifications</span>
            <span className="card-tag">vyom.notification</span>
          </div>
          <div className="field-stack">
            <input className="input" value={notifTitle} onChange={(e) => setNotifTitle(e.target.value)} placeholder="Notification title" />
            <input className="input" value={notifBody} onChange={(e) => setNotifBody(e.target.value)} placeholder="Notification body" />
          </div>
          <div className="btn-row">
            <button
              className="btn btn-primary"
              onClick={async () => {
                try {
                  await window.vyom?.notification?.send?.({ title: notifTitle, body: notifBody });
                  writeLog("notification.send", `${notifTitle}: ${notifBody}`);
                } catch (err) {
                  writeLog("notification.send ERR", err.message || err);
                }
              }}
            >
              {isAndroid ? "Show Toast" : "Send Notification"}
            </button>
          </div>
        </div>

        {/* Window & Tray */}
        <div className="playground-card">
          <div className="card-header">
            <span className="card-title">Window {isAndroid ? "" : "& Tray"}</span>
            <span className="card-tag">vyom.window</span>
          </div>
          <div className="field-stack">
            <input className="input" value={winTitle} onChange={(e) => setWinTitle(e.target.value)} placeholder="Window / Activity title" />
          </div>
          <div className="btn-row">
            <button
              className="btn btn-primary"
              onClick={async () => {
                await window.vyom?.window?.setTitle?.(winTitle);
                writeLog("window.setTitle", winTitle);
              }}
            >
              Set Title
            </button>
            <button
              className="btn"
              onClick={async () => {
                const size = await window.vyom?.window?.getSize?.();
                writeLog("window.getSize", size);
              }}
            >
              Get Size
            </button>
            <button
              className="btn"
              onClick={async () => {
                await window.vyom?.window?.minimize?.();
                writeLog("window.minimize", "sent");
              }}
            >
              Minimize
            </button>
            {!isAndroid && (
              <>
                <button
                  className="btn"
                  onClick={async () => {
                    await window.vyom?.window?.setSize?.(1024, 720);
                    writeLog("window.setSize", "1024x720");
                  }}
                >
                  Resize 1024x720
                </button>
                <button
                  className="btn"
                  onClick={async () => {
                    if (trayActive) {
                      await window.vyom?.tray?.destroy?.();
                      setTrayActive(false);
                      writeLog("tray.destroy", "destroyed");
                    } else {
                      await window.vyom?.tray?.create?.("Vyom", "");
                      setTrayActive(true);
                      writeLog("tray.create", "spawned");
                    }
                  }}
                >
                  {trayActive ? "Destroy Tray" : "Spawn Tray"}
                </button>
                <button
                  className="btn"
                  onClick={async () => {
                    const isFull = await window.vyom?.window?.isFullscreen?.();
                    await window.vyom?.window?.setFullscreen?.(!isFull);
                    writeLog("window.setFullscreen", !isFull);
                  }}
                >
                  Toggle Fullscreen
                </button>
                <button
                  className="btn"
                  onClick={async () => {
                    const mons = await window.vyom?.window?.getMonitors?.();
                    writeLog("window.getMonitors", mons);
                  }}
                >
                  Monitors
                </button>
                <button
                  className="btn"
                  onClick={async () => {
                    await window.vyom?.window?.requestUserAttention?.(false);
                    writeLog("window.requestUserAttention", "sent");
                  }}
                >
                  Attention
                </button>
              </>
            )}
          </div>
        </div>

        {/* OS & System */}
        <div className="playground-card">
          <div className="card-header">
            <span className="card-title">OS &amp; System</span>
            <span className="card-tag">vyom.os</span>
          </div>
          <div className="field-stack">
            <div
              className="input"
              style={{ fontSize: "12px", lineHeight: 1.45, opacity: 0.9, height: "auto", padding: "8px 10px" }}
            >
              {osDesc}
            </div>
          </div>
          <div className="btn-row">
            <button
              className="btn btn-primary"
              onClick={async () => {
                setOsDesc("System Info — vyom.os.info(): Returns platform, CPU arch, hostname, core count, RAM, and OS uptime.");
                try {
                  const info = await window.vyom?.os?.info?.();
                  writeLog("os.info", info);
                } catch (err) {
                  writeLog("os.info ERR", err.message || err);
                }
              }}
            >
              System Info
            </button>
            <button
              className="btn"
              onClick={async () => {
                setOsDesc("Memory — vyom.os.getMemory(): Returns total system RAM, free RAM, and app RSS bytes.");
                try {
                  const mem = await window.vyom?.os?.getMemory?.();
                  writeLog("os.getMemory", mem);
                } catch (err) {
                  writeLog("os.getMemory ERR", err.message || err);
                }
              }}
            >
              Memory
            </button>
            <button
              className="btn"
              onClick={async () => {
                setOsDesc("Uptime — vyom.os.uptime(): Returns system uptime in seconds since OS boot.");
                try {
                  const up = await window.vyom?.os?.uptime?.();
                  writeLog("os.uptime", `${up} seconds`);
                } catch (err) {
                  writeLog("os.uptime ERR", err.message || err);
                }
              }}
            >
              Uptime
            </button>
            <button
              className="btn"
              onClick={async () => {
                setOsDesc("Copy File — vyom.fs.copy(src, dst): Copies a file inside Vyom Scope (reads src, writes dst).");
                try {
                  const base = await window.vyom?.path?.getSpecial?.("localAppData");
                  const dir = `${base}/com.vyom.app`;
                  await window.vyom?.fs?.createDir?.(dir).catch(() => {});
                  await window.vyom?.fs?.writeTextFile?.(`${dir}/vyom-copy.txt`, "Hello from Vyom fs.copy!", false);
                  const res = await window.vyom?.fs?.copy?.(`${dir}/vyom-copy.txt`, `${dir}/copy-vyom-copy.txt`);
                  writeLog("fs.copy", res);
                } catch (err) {
                  writeLog("fs.copy ERR", err.message || err);
                }
              }}
            >
              Copy File
            </button>
          </div>
        </div>
      </div>

      <div className="playground-output-card">
        <div className="card-header">
          <span className="card-title">Playground Output</span>
          <span className="card-tag">RESULT</span>
        </div>
        <pre className="console-box" style={{ minHeight: "70px", maxHeight: "140px", marginTop: 0 }}>{log}</pre>
      </div>
    </div>
  );
}
