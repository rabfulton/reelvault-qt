# ReelVault - Film Collection Browser (Qt 6)
# Makefile wrapper around CMake

BUILD_DIR = build
TARGET = reelvault-qt
PREFIX ?= /usr

.PHONY: all configure clean install uninstall test

all: $(TARGET)

configure:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$(PREFIX)

$(TARGET): configure
	cmake --build $(BUILD_DIR) --parallel
	cp $(BUILD_DIR)/$(TARGET) ./$(TARGET).tmp && mv -f ./$(TARGET).tmp ./$(TARGET)

clean:
	rm -rf $(BUILD_DIR) $(TARGET)

install: $(TARGET)
	DESTDIR="$(DESTDIR)" cmake --install $(BUILD_DIR)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -f $(DESTDIR)$(PREFIX)/share/applications/$(TARGET).desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(TARGET).svg

test: configure
	cmake --build $(BUILD_DIR) --target test_reelvault --parallel
	ctest --test-dir $(BUILD_DIR) --output-on-failure
