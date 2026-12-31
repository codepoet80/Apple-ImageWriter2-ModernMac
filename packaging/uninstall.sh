#!/bin/bash
# sudo /Library/Printers/ImageWriter/uninstall.sh     First remove the printer in System Settings
[ "$(id -u)" = 0 ] || { echo "Run this with sudo"; exit 1; }
rm -f /usr/libexec/cups/backend/imagewriter "/Library/Printers/PPDs/Contents/Resources/Apple ImageWriter II.ppd"
rm -rf /Library/Printers/ImageWriter
pkgutil --forget com.codepoet80.imagewriter
