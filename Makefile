# make          build the filter, the backend and the PPD, for Intel and Apple silicon
# make pkg      also the installer, build/ImageWriter.pkg, not signed
# make release  the same, signed with your Developer ID and notarized by Apple (NOTARY: a notarytool keychain profile)
# make test     run a page through it all and draw what the printer would print
FLAGS = -arch x86_64 -arch arm64 -mmacosx-version-min=11.0 -O2 -Wall -Wextra -Wno-deprecated-declarations
PPD   = build/Apple ImageWriter II.ppd
ROOT  = build/root
NOTARY = notary
# How to sign the programs and the installer. By default only for this Mac
SIGN  = --sign -
PKGSIGN =

all: build/rastertoimagewriter build/imagewriter ppd
build/rastertoimagewriter: src/rastertoimagewriter.c
	@mkdir -p build
	clang $(FLAGS) $< -lcups -lcupsimage -o $@
build/imagewriter: src/backend.c
	@mkdir -p build
	clang $(FLAGS) $< -lcups -o $@
ppd: src/imagewriter.drv
	@mkdir -p build
	ppdc -d build src/imagewriter.drv 2>&1 | grep -v deprecated || true
	mv build/imagewr2.ppd "$(PPD)"
# Everything goes into a folder of its own; packaging/postinstall puts the backend and the PPD where CUPS looks for them
pkg: all
	rm -rf $(ROOT); mkdir -p $(ROOT)
	cp build/rastertoimagewriter build/imagewriter "$(PPD)" src/ImageWriter.icns packaging/uninstall.sh LICENSE $(ROOT)/
	strip -S $(ROOT)/rastertoimagewriter $(ROOT)/imagewriter
	codesign --force $(SIGN) $(ROOT)/rastertoimagewriter $(ROOT)/imagewriter
	chmod 755 $(ROOT) $(ROOT)/rastertoimagewriter $(ROOT)/imagewriter $(ROOT)/uninstall.sh
	pkgbuild --root $(ROOT) --scripts packaging/scripts --identifier com.codepoet80.imagewriter --version 1.0.2 \
		--install-location /Library/Printers/ImageWriter --ownership recommended $(PKGSIGN) build/ImageWriter.pkg
signed:
	"$(MAKE)" pkg SIGN='--options runtime --timestamp --sign "Developer ID Application"' PKGSIGN='--timestamp --sign "Developer ID Installer"'
	codesign --verify --strict $(ROOT)/imagewriter $(ROOT)/rastertoimagewriter
release: signed
	xcrun notarytool submit build/ImageWriter.pkg --keychain-profile "$(NOTARY)" --wait
	xcrun stapler staple build/ImageWriter.pkg
test: all
	tests/run.sh
clean:
	rm -rf build
.PHONY: all ppd test clean pkg signed release
