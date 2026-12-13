import React, { useState, useEffect } from "react";

const isAndroid = /Android/i.test(navigator.userAgent);

export default function TelemetryHero() {
  const [count, setCount] = useState(0);
  const [latency, setLatency] = useState("0.00 ms");
  const [status, setStatus] = useState("READY");
  const [logs, setLogs] = useState(
    `// Vyom Runtime Overview (${isAndroid ? "Android JNI" : "Desktop Native"})\n` +
    "// Tap the IPC capsule or run a benchmark below.\n"
  );

  useEffect(() => {
    const unlisten = window.vyom?.on?.("server_alert", (data) => {
      setLogs(
        `// [EVENT // server_alert]\n` +
        `// Payload: ${JSON.stringify(data, null, 2)}`
      );
      setStatus("EVENT_RX");
    });
    return () => unlisten?.();
  }, []);

  const handlePulse = async () => {
    setCount((c) => c + 1);
    const t0 = performance.now();
    try {
      if (isAndroid && window.vyom?.path?.getSpecial) {
        await window.vyom.path.getSpecial("appData");
      } else if (window.vyom?.invoke) {
        await window.vyom.invoke("get_sysinfo");
      }
      setLatency(`${(performance.now() - t0).toFixed(2)} ms`);
    } catch {
      setLatency("ERR");
    }
  };

  const handleBenchmark10x = async () => {
    setStatus("SAMPLING");
    let out = "// Running 10x native IPC roundtrips...\n";
    const times = [];
    try {
      for (let i = 1; i <= 10; i++) {
        const t0 = performance.now();
        if (isAndroid && window.vyom?.path?.getSpecial) {
          await window.vyom.path.getSpecial("appData");
        } else {
          await window.vyom?.invoke?.("get_sysinfo");
        }
        const dt = performance.now() - t0;
        times.push(dt);
        out += `[${String(i).padStart(2, "0")}] roundtrip: ${dt.toFixed(3)} ms\n`;
      }
      const avg = times.reduce((a, b) => a + b, 0) / times.length;
      out += `// Average: ${avg.toFixed(3)} ms | Min: ${Math.min(...times).toFixed(3)} ms`;
      setLogs(out);
      setStatus("OK");
    } catch (err) {
      setLogs(`// Benchmark Error: ${err.message || err}`);
      setStatus("FAULT");
    }
  };

  const handlePulseCEvent = async () => {
    try {
      const res = await window.vyom?.invoke?.("trigger_alert");
      setStatus("EMITTED");
      setLogs((prev) => `${prev}\n// trigger_alert -> ${JSON.stringify(res)}`);
    } catch (err) {
      setLogs(`// Pulse C Error: ${err.message || err}`);
      setStatus("FAULT");
    }
  };

  const handleCopyLogs = async () => {
    try {
      if (window.vyom?.clipboard?.writeText) {
        await window.vyom.clipboard.writeText(logs);
      } else {
        await navigator.clipboard.writeText(logs);
      }
      setStatus("COPIED");
      setTimeout(() => setStatus("READY"), 1500);
    } catch {
      setStatus("COPY_ERR");
    }
  };

  return (
    <div>
      <section className="hero-banner">
        <div>
          <div className="hero-eyebrow">
            <span className="live-dot" />
            <span>REACT 19 + C11 RUNTIME &bull; {isAndroid ? "ANDROID" : "DESKTOP"}</span>
          </div>
          <h1 className="core-title">VYOM</h1>
          <p className="core-tagline">
            Weightless cross-platform runtime. Zero bundled Chromium — pure C11 + OS WebView.
          </p>
        </div>

        <button onClick={handlePulse} className="ipc-pill-btn">
          <div>
            <div className="ipc-pill-metric">{latency}</div>
            <div className="ipc-pill-sub">IPC PULSE (#{count})</div>
          </div>
          <span className="card-tag">TAP</span>
        </button>
      </section>

      <section className="specs-grid">
        <div className="spec-card">
          <span className="spec-label">FOOTPRINT</span>
          <h3 className="spec-heading">&lt; 100 KB Core</h3>
          <p className="spec-body">
            ~99 KB Linux ELF, 53 KB Android <code>libvyom.so</code>, ~180 KB full React APK.
          </p>
        </div>
        <div className="spec-card">
          <span className="spec-label">DISPATCH</span>
          <h3 className="spec-heading">Wyhash32 O(1)</h3>
          <p className="spec-body">
            Compile-time 32-bit switchboard routing IPC &amp; <code>vyom.conf</code> in 1 jump.
          </p>
        </div>
        <div className="spec-card">
          <span className="spec-label">TARGETS</span>
          <h3 className="spec-heading">4 Native Platforms</h3>
          <p className="spec-body">
            WebKitGTK 6.0 (Linux), WebView2 (Windows), WKWebView (macOS), JNI (Android).
          </p>
        </div>
      </section>

      <section className="console-card">
        <div className="card-header">
          <span className="card-title">Native IPC Console</span>
          <div className="btn-row">
            <button onClick={handleCopyLogs} className="btn" style={{ padding: "4px 10px", fontSize: "0.72rem" }}>
              Copy
            </button>
            <span className="status-pill">{status}</span>
          </div>
        </div>

        <div className="btn-row">
          <button onClick={handleBenchmark10x} className="btn btn-primary">
            Run 10x IPC Probe
          </button>
          {!isAndroid && (
            <button onClick={handlePulseCEvent} className="btn">
              Trigger C Event
            </button>
          )}
        </div>

        <pre className="console-box">{logs}</pre>
      </section>
    </div>
  );
}
