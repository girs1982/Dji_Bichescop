.DEFAULT_GOAL := all
.PHONY: all test run install deps
deps:
	sudo apt-get install -y build-essential pkg-config libgtk-3-dev libwebkit2gtk-4.1-dev libjson-glib-dev libfftw3-dev libhackrf-dev hackrf libiio-dev libiio-utils libad9361-dev

all:
	$(MAKE) -C linux_gui all

test:
	$(MAKE) -C linux_gui test
	$(MAKE) -C native test

run: all
	./linux_gui/droneid

install: all
	install -d "$(HOME)/.local/opt/droneid/native" "$(HOME)/.local/opt/droneid/linux_gui" "$(HOME)/.local/bin"
	install -m755 native/droneid_rx "$(HOME)/.local/opt/droneid/native/"
	install -m755 linux_gui/droneid linux_gui/pluto "$(HOME)/.local/opt/droneid/linux_gui/"
	install -m644 linux_gui/map.html linux_gui/models.json linux_gui/README.md "$(HOME)/.local/opt/droneid/linux_gui/"
	ln -sfn "$(HOME)/.local/opt/droneid/linux_gui/droneid" "$(HOME)/.local/bin/droneid"
