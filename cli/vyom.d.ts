export interface VyomWindowAPI {
  minimize(): Promise<void>;
  toggleMaximize(): Promise<void>;
  close(): Promise<void>;
  startDrag(): Promise<void>;
  startResize(edge?: "n" | "s" | "e" | "w" | "ne" | "nw" | "se" | "sw"): Promise<void>;
  center(): Promise<void>;
  setSize(width: number, height: number): Promise<void>;
  getSize(): Promise<{ width: number; height: number }>;
  setPosition(x: number, y: number): Promise<void>;
  getPosition(): Promise<{ x: number; y: number }>;
  setAlwaysOnTop(flag: boolean): Promise<void>;
  setResizable(flag: boolean): Promise<void>;
  setMinSize(width: number, height: number): Promise<void>;
  setMaxSize(width: number, height: number): Promise<void>;
  setTitle(title: string): Promise<void>;
  isMaximized(): Promise<boolean>;
  isMinimized(): Promise<boolean>;
  setFullscreen(fullscreen: boolean): Promise<void>;
  isFullscreen(): Promise<boolean>;
  setFocus(): Promise<void>;
  requestUserAttention(critical?: boolean): Promise<void>;
  getMonitors(): Promise<Array<{ name: string; x: number; y: number; width: number; height: number; scale: number; primary: boolean }>>;
}

export interface VyomDialogAPI {
  openFile(): Promise<{ canceled: boolean; path: string | null }>;
  saveFile(defaultName?: string): Promise<{ canceled: boolean; path: string | null }>;
  openDirectory(title?: string): Promise<{ canceled: boolean; path: string | null }>;
  message(title: string, message: string, type?: "info" | "warning" | "error"): Promise<{ success: boolean }>;
  confirm(title: string, message: string): Promise<{ confirmed: boolean }>;
}

export interface VyomFsAPI {
  fileInfo(path: string): Promise<{ exists: boolean; isDir: boolean; size: number; mtime: number }>;
  readChunk(path: string, offset?: number, length?: number): Promise<{ offset: number; length: number; total: number; eof: boolean; data: string }>;
  writeTextFile(path: string, content: string, append?: boolean): Promise<{ success: boolean; bytesWritten: number }>;
  readDir(path: string, options?: { offset?: number; limit?: number }): Promise<Array<{ name: string; isDir: boolean; size: number }>>;
  createFile(path: string): Promise<{ success: boolean }>;
  createDir(path: string): Promise<{ success: boolean }>;
  remove(path: string): Promise<{ success: boolean }>;
  rename(from: string, to: string): Promise<{ success: boolean }>;
  move(from: string, to: string): Promise<{ success: boolean }>;
  copy(src: string, dst: string): Promise<{ success: boolean }>;
  getDrives(): Promise<Array<{ name: string; mount: string; totalBytes: number; freeBytes: number }>>;
  watch(path: string, options?: { recursive?: boolean }): Promise<{ watchId: number }>;
  unwatch(watchId: number): Promise<{ success: boolean }>;
}

export interface VyomVaultAPI {
  set(key: string, value: string): Promise<boolean>;
  get(key: string): Promise<string | null>;
  remove(key: string): Promise<boolean>;
  keys(): Promise<string[]>;
  clear(): Promise<boolean>;
}

export interface VyomProcessAPI {
  exec(cmd: string, args?: string[], timeoutMs?: number): Promise<{ exitCode: number; timedOut: boolean; stdout: string; stderr: string }>;
  spawn(cmd: string, args?: string[]): Promise<{ pid: number }>;
  kill(pid: number): Promise<{ success: boolean }>;
  write(pid: number, data: string): Promise<{ success: boolean }>;
  closeStdin(pid: number): Promise<{ success: boolean }>;
}

export interface VyomAPI {
  invoke<T = unknown>(cmd: string, args?: Record<string, unknown>): Promise<T>;
  on(event: string, callback: (data: unknown) => void): () => void;
  off(event: string, callback: (data: unknown) => void): void;
  window: VyomWindowAPI;
  dialog: VyomDialogAPI;
  fs: VyomFsAPI;
  clipboard: {
    writeText(text: string): Promise<boolean>;
    readText(): Promise<string>;
    clear(): Promise<boolean>;
    hasText(): Promise<boolean>;
  };
  path: {
    getSpecial(name: "home" | "appData" | "localAppData" | "desktop" | "documents" | "downloads" | "pictures" | "videos" | "music" | "temp"): Promise<string | null>;
    getAll(): Promise<Record<string, string>>;
  };
  notification: {
    send(title: string, body: string): Promise<void>;
  };
  tray: {
    create(tooltip: string, icon?: string): Promise<void>;
    setTooltip(tooltip: string): Promise<void>;
    setMenu(items: Array<{ id: string; label: string; separator?: boolean }>): Promise<void>;
    destroy(): Promise<void>;
  };
  process: VyomProcessAPI;
  vault: VyomVaultAPI;
  shell: {
    openExternal(url: string): Promise<boolean>;
  };
  os: {
    info(): Promise<{
      platform: "linux" | "windows" | "macos" | "android";
      arch: "x64" | "arm64" | "arm" | "x86" | "unknown";
      hostname: string;
      cpus: number;
      totalMem: number;
      freeMem: number;
      rssBytes: number;
      uptimeSeconds: number;
    }>;
    getMemory(): Promise<{ totalMem: number; freeMem: number; rssBytes: number }>;
    uptime(): Promise<number>;
  };
  http: {
    request(options: {
      url: string;
      method?: string;
      headers?: Record<string, string>;
      body?: string;
      timeoutMs?: number;
    }): Promise<{
      status: number;
      durationMs: number;
      headers: Record<string, string>;
      body: string;
      error: string | null;
    }>;
  };
}

declare global {
  interface Window {
    vyom: VyomAPI;
  }
}
