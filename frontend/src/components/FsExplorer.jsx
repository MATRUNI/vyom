import React, { useState, useEffect } from "react";

const SANDBOX_DIR = "sandbox";

const FolderIcon = () => (
  <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
    <path d="M22 19a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h5l2 3h9a2 2 0 0 1 2 2z" />
  </svg>
);

const FileIcon = () => (
  <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
    <path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z" />
    <polyline points="14 2 14 8 20 8" />
  </svg>
);

const EditIcon = () => (
  <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
    <path d="M11 4H4a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7" />
    <path d="M18.5 2.5a2.121 2.121 0 0 1 3 3L12 15l-4 1 1-4 9.5-9.5z" />
  </svg>
);

const TrashIcon = () => (
  <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
    <polyline points="3 6 5 6 21 6" />
    <path d="M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6" />
    <path d="M10 11v6M14 11v6" />
  </svg>
);

export default function FsExplorer() {
  const [sandboxDir, setSandboxDir] = useState(SANDBOX_DIR);
  const [entries, setEntries] = useState([]);
  const [loading, setLoading] = useState(false);
  const [newItemName, setNewItemName] = useState("");
  const [selectedFile, setSelectedFile] = useState(null);
  const [fileContent, setFileContent] = useState("");
  const [statusMessage, setStatusMessage] = useState("Initializing...");
  const [watchId, setWatchId] = useState(null);
  const [watchLogs, setWatchLogs] = useState("// Toggle Watcher to stream live inotify events.\n");
  const [renamingItem, setRenamingItem] = useState(null);
  const [renameValue, setRenameValue] = useState("");

  const resolveSandboxDir = async () => {
    if (window.vyom?.path?.getSpecial) {
      try {
        if (/Android/i.test(navigator.userAgent)) {
          const appData = await window.vyom.path.getSpecial("appData");
          if (appData) return `${appData}/com.vyom.app/sandbox`;
        } else {
          const localAppData = await window.vyom.path.getSpecial("localAppData") || await window.vyom.path.getSpecial("appData");
          if (localAppData) return `${localAppData}/com.vyom.app/sandbox`;
        }
      } catch (err) {
        console.error("[sandbox path]", err);
      }
    }
    return SANDBOX_DIR;
  };

  const initSandbox = async (dir) => {
    try {
      if (window.vyom?.fs) {
        const parent = dir.replace(/\/[^/]+$/, "");
        if (parent && parent !== dir) {
          const pInfo = await window.vyom.fs.fileInfo(parent);
          if (!pInfo?.exists) await window.vyom.fs.createDir(parent);
        }
        const info = await window.vyom.fs.fileInfo(dir);
        if (!info?.exists) {
          await window.vyom.fs.createDir(dir);
          await window.vyom.fs.writeTextFile(
            `${dir}/welcome.txt`,
            "Welcome to Vyom File System Sandbox!\n\nCreate, rename, chunk-read, watch, and delete files safely.\n"
          );
          await window.vyom.fs.writeTextFile(
            `${dir}/config.json`,
            '{\n  "runtime": "Vyom C11",\n  "sandboxed": true\n}\n'
          );
        }
      }
    } catch (err) {
      console.error("[sandbox init]", err);
    }
  };

  const loadDirectory = async () => {
    setLoading(true);
    try {
      const dir = await resolveSandboxDir();
      setSandboxDir(dir);
      setStatusMessage(`Scanning ${dir}...`);
      await initSandbox(dir);
      const list = (await window.vyom?.fs?.readDir?.(dir, { offset: 0, limit: 100 })) || [];
      const sorted = [...list].sort((a, b) =>
        a.isDir === b.isDir ? a.name.localeCompare(b.name) : a.isDir ? -1 : 1
      );
      setEntries(sorted);
      setStatusMessage(`${list.length} item(s)`);
    } catch (err) {
      setStatusMessage(`Scan failed: ${err.message || err}`);
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    loadDirectory();
    const unlisten = window.vyom?.on?.("fs:watch", (ev) => {
      setWatchLogs((prev) => `[${new Date().toLocaleTimeString()}] ${ev.event}: ${ev.path}\n${prev}`);
    });
    return () => unlisten?.();
  }, []);

  const handleToggleWatch = async () => {
    try {
      if (watchId !== null) {
        await window.vyom?.fs?.unwatch?.(watchId);
        setWatchId(null);
        setWatchLogs((prev) => `// Watcher stopped (#${watchId})\n${prev}`);
      } else {
        const id = await window.vyom?.fs?.watch?.(sandboxDir, true);
        setWatchId(id);
        setWatchLogs(`// Watching ${sandboxDir} (id=${id})...\n`);
      }
    } catch (err) {
      setWatchLogs(`// Watch error: ${err.message || err}`);
    }
  };

  const handleCreateFile = async () => {
    const trimmed = newItemName.trim().replace(/^\/+/, "");
    if (!trimmed) return;
    try {
      await window.vyom?.fs?.createFile?.(`${sandboxDir}/${trimmed}`);
      setNewItemName("");
      loadDirectory();
    } catch (err) {
      setStatusMessage(`Create failed: ${err.message || err}`);
    }
  };

  const handleCreateDir = async () => {
    const trimmed = newItemName.trim().replace(/^\/+/, "");
    if (!trimmed) return;
    try {
      await window.vyom?.fs?.createDir?.(`${sandboxDir}/${trimmed}`);
      setNewItemName("");
      loadDirectory();
    } catch (err) {
      setStatusMessage(`Create failed: ${err.message || err}`);
    }
  };

  const handleRemove = async (name) => {
    const confirmed = window.vyom?.dialog?.confirm
      ? await window.vyom.dialog.confirm({ title: "Delete Item", message: `Delete "${name}" from sandbox?` })
      : window.confirm(`Delete "${name}" from sandbox?`);
    if (!confirmed) return;
    try {
      await window.vyom?.fs?.remove?.(`${sandboxDir}/${name}`);
      if (selectedFile === name) {
        setSelectedFile(null);
        setFileContent("");
      }
      loadDirectory();
    } catch (err) {
      setStatusMessage(`Remove failed: ${err.message || err}`);
    }
  };

  const handleStartRename = (name) => {
    setRenamingItem(name);
    setRenameValue(name);
  };

  const handleSubmitRename = async (name) => {
    const trimmed = renameValue.trim().replace(/^\/+/, "");
    setRenamingItem(null);
    if (!trimmed || trimmed === name) return;
    try {
      await window.vyom?.fs?.rename?.(`${sandboxDir}/${name}`, `${sandboxDir}/${trimmed}`);
      if (selectedFile === name) setSelectedFile(trimmed);
      loadDirectory();
    } catch (err) {
      setStatusMessage(`Rename failed: ${err.message || err}`);
    }
  };

  const handleViewFile = async (name) => {
    setSelectedFile(name);
    setFileContent("Reading via vyom.fs.readChunk()...");
    try {
      const chunk = await window.vyom?.fs?.readChunk?.(`${sandboxDir}/${name}`, 0, 16384);
      setFileContent(chunk.data || "// (Empty file)");
      setStatusMessage(`Read ${chunk.length} B from ${name}`);
    } catch (err) {
      setFileContent(`Error: ${err.message || err}`);
    }
  };

  return (
    <div>
      <div className="page-header">
        <div>
          <h2 className="page-title">File System Sandbox</h2>
          <p className="page-subtitle">
            Playground at <code className="md-inline-code">{sandboxDir}/</code>
          </p>
        </div>
        <span className="status-pill">{statusMessage}</span>
      </div>

      <div className="fs-toolbar">
        <input
          type="text"
          className="input"
          placeholder="New filename or folder..."
          value={newItemName}
          onChange={(e) => setNewItemName(e.target.value)}
          onKeyDown={(e) => e.key === "Enter" && handleCreateFile()}
        />
        <button onClick={handleCreateFile} className="btn btn-primary">+ File</button>
        <button onClick={handleCreateDir} className="btn">+ Folder</button>
        <button onClick={loadDirectory} className="btn">Refresh</button>
      </div>

      <div className="fs-grid">
        <div className="fs-panel">
          <div className="fs-panel-header">
            <span>ITEMS ({entries.length})</span>
            <span style={{ color: "var(--emerald)" }}>{sandboxDir}/</span>
          </div>
          <div className="fs-list">
            {loading ? (
              <div className="fs-empty">Scanning...</div>
            ) : entries.length === 0 ? (
              <div className="fs-empty">Sandbox is empty.</div>
            ) : (
              entries.map((item) => (
                <div
                  key={item.name}
                  className={`fs-item ${selectedFile === item.name ? "selected" : ""}`}
                  onClick={() => !item.isDir && renamingItem !== item.name && handleViewFile(item.name)}
                >
                  {renamingItem === item.name ? (
                    <div className="btn-row" style={{ width: "100%", flexWrap: "nowrap" }} onClick={(e) => e.stopPropagation()}>
                      <input
                        className="input"
                        value={renameValue}
                        autoFocus
                        onChange={(e) => setRenameValue(e.target.value)}
                        onKeyDown={(e) => {
                          if (e.key === "Enter") handleSubmitRename(item.name);
                          if (e.key === "Escape") setRenamingItem(null);
                        }}
                      />
                      <button className="btn btn-primary" style={{ padding: "5px 10px" }} onClick={() => handleSubmitRename(item.name)}>
                        Save
                      </button>
                      <button className="btn" style={{ padding: "5px 10px" }} onClick={() => setRenamingItem(null)}>
                        Cancel
                      </button>
                    </div>
                  ) : (
                    <>
                      <div className="fs-item-meta">
                        <span className={`fs-item-icon ${item.isDir ? "dir" : ""}`}>
                          {item.isDir ? <FolderIcon /> : <FileIcon />}
                        </span>
                        <span className="fs-item-name">{item.name}</span>
                        <span className="fs-item-size">{item.isDir ? "DIR" : `${item.size} B`}</span>
                      </div>
                      <div className="btn-row" style={{ gap: "2px", flexWrap: "nowrap" }}>
                        <button
                          className="fs-icon-btn"
                          onClick={(e) => { e.stopPropagation(); handleStartRename(item.name); }}
                          title="Rename"
                        >
                          <EditIcon />
                        </button>
                        <button
                          className="fs-icon-btn danger"
                          onClick={(e) => { e.stopPropagation(); handleRemove(item.name); }}
                          title="Delete"
                        >
                          <TrashIcon />
                        </button>
                      </div>
                    </>
                  )}
                </div>
              ))
            )}
          </div>
        </div>

        <div className="fs-panel">
          <div className="fs-panel-header">
            <span>CHUNK PREVIEW</span>
            <span style={{ color: "var(--accent)" }}>{selectedFile || "None"}</span>
          </div>
          <pre className="fs-preview-content">
            {fileContent || "// Tap a file to stream its contents via vyom.fs.readChunk()."}
          </pre>
        </div>
      </div>

      <div className="fs-watch-card">
        <div className="card-header">
          <span className="card-title">Live FS Watcher (inotify)</span>
          <button
            onClick={handleToggleWatch}
            className={`btn ${watchId !== null ? "btn-danger" : "btn-primary"}`}
            style={{ padding: "4px 10px", fontSize: "0.75rem" }}
          >
            {watchId !== null ? "Stop Watching" : "Start Watching"}
          </button>
        </div>
        <pre className="console-box" style={{ minHeight: "80px", maxHeight: "150px", marginTop: 0 }}>
          {watchLogs}
        </pre>
      </div>
    </div>
  );
}
