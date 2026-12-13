import React, { useState, useEffect } from "react";

export default function Titlebar({ tabs, activeTab, setActiveTab }) {
  const [appTitle, setAppTitle] = useState("NATIVE STUDIO");

  useEffect(() => {
    const onTitle = (e) => {
      if (e.detail) setAppTitle(e.detail);
    };
    window.addEventListener("vyom:titlechange", onTitle);
    return () => window.removeEventListener("vyom:titlechange", onTitle);
  }, []);

  const handleDrag = (e) => {
    if (e.button === 0 && e.target.closest("button") === null) {
      window.vyom?.window?.startDrag?.();
    }
  };

  return (
    <header className="titlebar" onMouseDown={handleDrag}>
      <div className="titlebar-drag">
        <div className="brand">
          <svg className="brand-glyph" viewBox="0 0 24 24" fill="none" stroke="currentColor">
            <circle cx="12" cy="12" r="9" strokeWidth="1.5" opacity="0.4" />
            <path d="M7 8 L12 17 L17 8" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" />
            <circle cx="12" cy="12" r="2" fill="currentColor" />
          </svg>
          <span className="brand-name">VYOM</span>
          <span className="brand-badge">{appTitle}</span>
        </div>

        <nav className="titlebar-nav">
          {tabs.map((tab) => (
            <button
              key={tab.id}
              className={`titlebar-tab ${activeTab === tab.id ? "active" : ""}`}
              onClick={() => setActiveTab(tab.id)}
            >
              {tab.label}
            </button>
          ))}
        </nav>
      </div>

      <div className="titlebar-controls">
        <button className="win-btn" onClick={() => window.vyom?.window?.minimize?.()} title="Minimize">
          <svg viewBox="0 0 12 12"><line x1="2" y1="6" x2="10" y2="6" stroke="currentColor" strokeWidth="1.2" /></svg>
        </button>
        <button className="win-btn" onClick={() => window.vyom?.window?.toggleMaximize?.()} title="Maximize">
          <svg viewBox="0 0 12 12"><rect x="2.5" y="2.5" width="7" height="7" fill="none" stroke="currentColor" strokeWidth="1.2" /></svg>
        </button>
        <button className="win-btn win-btn-close" onClick={() => window.vyom?.window?.close?.()} title="Close">
          <svg viewBox="0 0 12 12"><path d="M2.5 2.5 L9.5 9.5 M9.5 2.5 L2.5 9.5" stroke="currentColor" strokeWidth="1.2" /></svg>
        </button>
      </div>
    </header>
  );
}
