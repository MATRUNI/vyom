import React, { useState, useEffect } from "react";
import Titlebar from "./components/Titlebar";
import TelemetryHero from "./components/TelemetryHero";
import Playground from "./components/Playground";
import FsExplorer from "./components/FsExplorer";
import DocsViewer from "./components/DocsViewer";

const TABS = [
  { id: "telemetry", label: "Overview" },
  { id: "playground", label: "Playground" },
  { id: "fs", label: "Files" },
  { id: "docs", label: "Docs" },
];

function TabIcon({ id }) {
  const props = { width: 18, height: 18, viewBox: "0 0 24 24", fill: "none", stroke: "currentColor", strokeWidth: 1.75, strokeLinecap: "round", strokeLinejoin: "round" };
  if (id === "telemetry") {
    return (
      <svg {...props}>
        <rect x="3" y="3" width="7" height="9" rx="1.5" />
        <rect x="14" y="3" width="7" height="5" rx="1.5" />
        <rect x="14" y="12" width="7" height="9" rx="1.5" />
        <rect x="3" y="16" width="7" height="5" rx="1.5" />
      </svg>
    );
  }
  if (id === "playground") {
    return (
      <svg {...props}>
        <polygon points="13 2 3 14 12 14 11 22 21 10 12 10 13 2" />
      </svg>
    );
  }
  if (id === "fs") {
    return (
      <svg {...props}>
        <path d="M22 19a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h5l2 3h9a2 2 0 0 1 2 2z" />
      </svg>
    );
  }
  return (
    <svg {...props}>
      <path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z" />
      <polyline points="14 2 14 8 20 8" />
      <line x1="8" y1="13" x2="16" y2="13" />
      <line x1="8" y1="17" x2="13" y2="17" />
    </svg>
  );
}

function getInitialTab() {
  const hash = window.location.hash.replace("#/", "").replace("#", "");
  if (TABS.some((t) => t.id === hash)) return hash;
  const path = window.location.pathname.replace(/^\//, "");
  if (TABS.some((t) => t.id === path)) return path;
  return "telemetry";
}

export default function App() {
  const [activeTab, setActiveTab] = useState(getInitialTab);

  const handleTabChange = (tab) => {
    setActiveTab(tab);
    window.location.hash = `/${tab}`;
  };

  useEffect(() => {
    const onUrl = () => setActiveTab(getInitialTab());
    window.addEventListener("hashchange", onUrl);
    window.addEventListener("popstate", onUrl);
    return () => {
      window.removeEventListener("hashchange", onUrl);
      window.removeEventListener("popstate", onUrl);
    };
  }, []);

  return (
    <div className="app-container">
      <div className="app-watermark" aria-hidden="true">व्योम</div>
      <Titlebar tabs={TABS} activeTab={activeTab} setActiveTab={handleTabChange} />

      <div className="app-scroll">
        <main className="app-main">
          <div style={{ display: activeTab === "telemetry" ? "block" : "none" }}>
            <TelemetryHero />
          </div>
          <div style={{ display: activeTab === "playground" ? "block" : "none" }}>
            <Playground />
          </div>
          <div style={{ display: activeTab === "fs" ? "block" : "none" }}>
            <FsExplorer />
          </div>
          <div style={{ display: activeTab === "docs" ? "block" : "none" }}>
            <DocsViewer />
          </div>
        </main>

        <footer className="telemetry-footer">
          <div className="footer-data">
            <span>FRONTEND: <strong>React 19</strong></span>
            <span>&bull;</span>
            <span>RUNTIME: <strong>Vyom C11</strong></span>
            <span>&bull;</span>
            <span>ENGINE: <strong>&lt; 100 KB</strong></span>
          </div>
        </footer>
      </div>

      <nav className="mobile-nav" aria-label="Mobile Navigation">
        {TABS.map((tab) => (
          <button
            key={tab.id}
            className={`mobile-nav-btn ${activeTab === tab.id ? "active" : ""}`}
            onClick={() => handleTabChange(tab.id)}
          >
            <TabIcon id={tab.id} />
            <span>{tab.label}</span>
          </button>
        ))}
      </nav>
    </div>
  );
}
