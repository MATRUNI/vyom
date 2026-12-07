CC := gcc
CFLAGS ?= -Wall -Wextra -O2 -std=c11
DEBUG_CFLAGS ?= -Wall -Wextra -g -O0 -std=c11 -DDEBUG

SRC_DIR := src
INCLUDE_DIR := include
BUILD_DIR := build

ifeq ($(OS), Windows_NT)
    PLATFORM := windows
    EXE := .exe
    WINDRES ?= windres
    RES_OBJ := $(BUILD_DIR)/app_res.o
    PKG_CFLAGS :=
    PKG_LIBS := -luser32 -lgdi32 -lole32 -lshlwapi -lcomdlg32 -lshell32
    TEST_FLAGS := -Wall -Wextra -g -O1 -std=c11
    MKDIR = mkdir -p $(1)
    RM = rm -rf $(1) 
    RUN_EMBED = ./$(BUILD_DIR)/embed$(EXE)
    RUN_TARGET = ./$(TARGET)
else
    UNAME_S := $(shell uname -s)
    ifeq ($(UNAME_S), Linux)
        PLATFORM := linux
        EXE :=
        PKGS := webkitgtk-6.0 gtk4
        PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
        PKG_LIBS := $(shell pkg-config --libs $(PKGS))
    else ifeq ($(UNAME_S), Darwin)
        PLATFORM := macos
        EXE :=
        PKG_CFLAGS :=
        PKG_LIBS := -framework Cocoa -framework WebKit -framework CoreServices
    endif
    TEST_FLAGS := -Wall -Wextra -g -O1 -std=c11 -fsanitize=address,undefined
    MKDIR = mkdir -p $(1)
    RM = rm -rf $(1)
    RUN_EMBED = ./$(BUILD_DIR)/embed
    RUN_TARGET = ./$(TARGET)
endif

TARGET := $(BUILD_DIR)/app$(EXE)
EMBED_BIN := $(BUILD_DIR)/embed$(EXE)

# Common source files in src/ (main.c, engine/*.c, commands/*.c)
COMMON_SRCS := $(wildcard $(SRC_DIR)/*.c) \
               $(wildcard $(SRC_DIR)/engine/*.c) \
               $(wildcard $(SRC_DIR)/commands/*.c)
PLATFORM_SRCS := $(wildcard $(SRC_DIR)/platform/$(PLATFORM)/*.c) $(wildcard $(SRC_DIR)/platform/$(PLATFORM)/*.m)
SRCS := $(COMMON_SRCS) $(PLATFORM_SRCS)

# Convert src/foo.c -> build/foo.o and src/platform/... -> build/platform/...
OBJS := $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(filter %.c, $(SRCS))) \
        $(patsubst $(SRC_DIR)/%.m, $(BUILD_DIR)/%.o, $(filter %.m, $(SRCS)))

.PHONY: all run dev debug release package clean test

all: $(TARGET)

# 1. Compile the self-hosted embed tool
$(EMBED_BIN): tools/embed.c | $(BUILD_DIR)
	@$(CC) $(CFLAGS) $< -o $@

# 2. Generate bridge.h whenever assets/bridge.js changes
$(BUILD_DIR)/bridge.h: assets/bridge.js $(EMBED_BIN) | $(BUILD_DIR)
	@$(RUN_EMBED) assets/bridge.js $@ bridge_js

$(BUILD_DIR)/app_res.o: assets/app.rc assets/icon.ico | $(BUILD_DIR)
	@echo   [RC]    $<
	@$(WINDRES) $< -O coff -o $@

$(TARGET): $(OBJS) $(RES_OBJ) | $(BUILD_DIR)
	@echo   [LD]    $@
	@$(CC) $(CFLAGS) $(OBJS) $(RES_OBJ) $(LDFLAGS) $(PKG_LIBS) -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c $(BUILD_DIR)/bridge.h | $(BUILD_DIR)
	@$(call MKDIR,$(dir $@))
	@echo   [CC]    $<
	@$(CC) $(CFLAGS) -I$(INCLUDE_DIR) -I$(BUILD_DIR) $(PKG_CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.m $(BUILD_DIR)/bridge.h | $(BUILD_DIR)
	@$(call MKDIR,$(dir $@))
	@echo   [OBJC]  $<
	@$(CC) $(CFLAGS) -fobjc-arc -I$(INCLUDE_DIR) -I$(BUILD_DIR) $(PKG_CFLAGS) -c $< -o $@

$(BUILD_DIR):
	@$(call MKDIR,$(BUILD_DIR))

# Quick run command
run: $(TARGET)
	@echo   [RUN]   $(TARGET)
	@$(RUN_TARGET)

# Live dev mode: starts Vite dev server, launches app with -DVYOM_DEV, cleans up on exit
dev: CFLAGS := $(DEBUG_CFLAGS) -DVYOM_DEV
dev:
	@$(call RM,$(BUILD_DIR)/main.o)
	@$(MAKE) --no-print-directory CFLAGS="$(CFLAGS)" $(TARGET)
	@echo   [DEV]   Starting Vite dev server on http://localhost:5173 ...
	@./frontend/node_modules/.bin/vite frontend --port 5173 --strictPort & \
	VITE_PID=$$!; \
	cleanup() { pkill -P $$VITE_PID 2>/dev/null || true; kill $$VITE_PID 2>/dev/null || true; wait $$VITE_PID 2>/dev/null || true; }; \
	trap cleanup EXIT INT TERM; \
	node -e 'const http=require("http");(function poll(){http.get("http://localhost:5173",r=>{process.exit(0)}).on("error",()=>setTimeout(poll,150))})()'; \
	echo "  [DEV]   Launching $(TARGET)..."; \
	$(RUN_TARGET) || true

# Debug build with symbols (-g) and no optimizations (-O0)
debug: CFLAGS := $(DEBUG_CFLAGS)
debug: clean $(TARGET)

# Release build: strips all debug symbols and dead code
ifeq ($(PLATFORM),macos)
release: CFLAGS += -Os
release: LDFLAGS += -Wl,-dead_strip
else
release: CFLAGS += -s -Os -ffunction-sections -fno-asynchronous-unwind-tables
release: LDFLAGS += -Wl,--gc-sections
endif
release: clean $(TARGET)

# Cross-platform package bundle (reuses release + frontend Vite build)
package: release
ifneq ($(SKIP_FRONTEND),1)
	@echo   [PKG]   Building frontend dist/...
	@npm --prefix frontend run build
endif
ifeq ($(PLATFORM),linux)
	@echo   [PKG]   Staging Debian package...
	@$(call RM,$(BUILD_DIR)/deb)
	@mkdir -p $(BUILD_DIR)/deb/DEBIAN \
	          $(BUILD_DIR)/deb/opt/vyom \
	          $(BUILD_DIR)/deb/usr/bin \
	          $(BUILD_DIR)/deb/usr/share/applications \
	          $(BUILD_DIR)/deb/usr/share/icons/hicolor/512x512/apps
	@cp $(TARGET) $(BUILD_DIR)/deb/opt/vyom/vyom
	@cp -r dist $(BUILD_DIR)/deb/opt/vyom/dist
	@cp assets/icon.png $(BUILD_DIR)/deb/usr/share/icons/hicolor/512x512/apps/com.vyom.app.png
	@printf '%s\n' \
	  '#!/bin/sh' \
	  'cd /opt/vyom || exit 1' \
	  'exec ./vyom "$$@"' > $(BUILD_DIR)/deb/usr/bin/vyom
	@chmod 755 $(BUILD_DIR)/deb/usr/bin/vyom $(BUILD_DIR)/deb/opt/vyom/vyom
	@printf '%s\n' \
	  '[Desktop Entry]' \
	  'Name=Vyom' \
	  'Comment=Ultra-lightweight native desktop runtime' \
	  'Exec=/usr/bin/vyom' \
	  'Icon=com.vyom.app' \
	  'Type=Application' \
	  'Categories=Utility;' \
	  'StartupWMClass=com.vyom.app' > $(BUILD_DIR)/deb/usr/share/applications/com.vyom.app.desktop
	@desktop-file-validate $(BUILD_DIR)/deb/usr/share/applications/com.vyom.app.desktop
	@printf '%s\n' \
	  'Package: vyom' \
	  'Version: 0.1.0' \
	  'Section: utils' \
	  'Priority: optional' \
	  'Architecture: amd64' \
	  'Maintainer: Himanshu Yadav <h.uyadav2004@gmail.com>' \
	  'Depends: libgtk-4-1, libwebkitgtk-6.0-4' \
	  'Description: Ultra-lightweight C11 + WebView desktop runtime' > $(BUILD_DIR)/deb/DEBIAN/control
	@dpkg-deb --root-owner-group --build $(BUILD_DIR)/deb $(BUILD_DIR)/vyom_0.1.0_amd64.deb
	@ls -lh $(BUILD_DIR)/vyom_0.1.0_amd64.deb
else ifeq ($(PLATFORM),macos)
	@echo   [PKG]   Staging macOS .app bundle...
	@$(call RM,$(BUILD_DIR)/Vyom.app $(BUILD_DIR)/Vyom.iconset $(BUILD_DIR)/Vyom-0.1.0-macOS.zip)
	@mkdir -p $(BUILD_DIR)/Vyom.app/Contents/MacOS \
	          $(BUILD_DIR)/Vyom.app/Contents/Resources/assets \
	          $(BUILD_DIR)/Vyom.iconset
	@cp $(TARGET) $(BUILD_DIR)/Vyom.app/Contents/MacOS/vyom-bin
	@strip -x $(BUILD_DIR)/Vyom.app/Contents/MacOS/vyom-bin
	@cp -r dist $(BUILD_DIR)/Vyom.app/Contents/Resources/dist
	@cp assets/icon.png $(BUILD_DIR)/Vyom.app/Contents/Resources/assets/icon.png
	@printf '%s\n' \
	  '#!/bin/sh' \
	  'cd "$$(dirname "$$0")/../Resources" || exit 1' \
	  'exec ../MacOS/vyom-bin "$$@"' > $(BUILD_DIR)/Vyom.app/Contents/MacOS/vyom
	@chmod 755 $(BUILD_DIR)/Vyom.app/Contents/MacOS/vyom $(BUILD_DIR)/Vyom.app/Contents/MacOS/vyom-bin
	@sips -z 16 16     assets/icon.png --out $(BUILD_DIR)/Vyom.iconset/icon_16x16.png >/dev/null
	@sips -z 32 32     assets/icon.png --out $(BUILD_DIR)/Vyom.iconset/icon_32x32.png >/dev/null
	@sips -z 128 128   assets/icon.png --out $(BUILD_DIR)/Vyom.iconset/icon_128x128.png >/dev/null
	@sips -z 256 256   assets/icon.png --out $(BUILD_DIR)/Vyom.iconset/icon_256x256.png >/dev/null
	@iconutil -c icns $(BUILD_DIR)/Vyom.iconset -o $(BUILD_DIR)/Vyom.app/Contents/Resources/vyom.icns
	@printf '%s\n' \
	  '<?xml version="1.0" encoding="UTF-8"?>' \
	  '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' \
	  '<plist version="1.0"><dict>' \
	  '  <key>CFBundleName</key><string>Vyom</string>' \
	  '  <key>CFBundleDisplayName</key><string>Vyom</string>' \
	  '  <key>CFBundleIdentifier</key><string>com.vyom.app</string>' \
	  '  <key>CFBundleVersion</key><string>0.1.0</string>' \
	  '  <key>CFBundleShortVersionString</key><string>0.1.0</string>' \
	  '  <key>CFBundleExecutable</key><string>vyom</string>' \
	  '  <key>CFBundleIconFile</key><string>vyom</string>' \
	  '  <key>CFBundlePackageType</key><string>APPL</string>' \
	  '  <key>NSHighResolutionCapable</key><true/>' \
	  '</dict></plist>' > $(BUILD_DIR)/Vyom.app/Contents/Info.plist
	@ditto -c -k --sequesterRsrc --keepParent $(BUILD_DIR)/Vyom.app $(BUILD_DIR)/Vyom-0.1.0-macOS.zip
	@ls -lh $(BUILD_DIR)/Vyom-0.1.0-macOS.zip
else ifeq ($(PLATFORM),windows)
	@echo   [PKG]   Staging Windows portable bundle...
	@$(call RM,$(BUILD_DIR)/Vyom-0.1.0-win64 $(BUILD_DIR)/Vyom-0.1.0-win64.zip)
	@mkdir -p $(BUILD_DIR)/Vyom-0.1.0-win64
	@cp $(TARGET) $(BUILD_DIR)/Vyom-0.1.0-win64/vyom.exe
	@cp -r dist $(BUILD_DIR)/Vyom-0.1.0-win64/dist
	@powershell.exe -NoProfile -Command "Compress-Archive -Force -Path '$(BUILD_DIR)/Vyom-0.1.0-win64/*' -DestinationPath '$(BUILD_DIR)/Vyom-0.1.0-win64.zip'"
	@ls -lh $(BUILD_DIR)/Vyom-0.1.0-win64.zip
endif

# Unit tests for pure C11 engine (ASan + UBSan on Linux/macOS)
test: $(BUILD_DIR)
	@echo   [TEST]  Compiling engine suite...
	@$(CC) $(TEST_FLAGS) -I$(INCLUDE_DIR) $(PKG_CFLAGS) tests/test_engine.c $(wildcard $(SRC_DIR)/engine/*.c) -o $(BUILD_DIR)/test_engine$(EXE)
	@./$(BUILD_DIR)/test_engine$(EXE)

clean:
	@echo   [CLEAN] Removing $(BUILD_DIR)/
	@$(call RM,$(BUILD_DIR))
