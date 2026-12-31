# Apple ImageWriter II on a modern Mac

<img src="docs/imagewriter.png" width="240" alt="An ImageWriter II with pin-feed paper">

A printer driver for the Apple ImageWriter II (1985). With a USB serial adapter, the printer shows up in the Print dialog of current macOS and prints from any app, on Intel and Apple silicon.

It is an ordinary CUPS driver: a filter that turns pages into ImageWriter graphics, a backend that talks to a serial port, and a printer description. There is no system extension.

## State

| | |
|---|---|
| Tried on a real ImageWriter II | text and shaded graphics at the best quality, page eject, printing from TextEdit. On an Intel Mac with macOS 26 and an M4 Mac with macOS 27, with a black ribbon and single sheets |
| Tried only on a simulated printer | the other qualities, color, canceling, several copies, A4 |
| Not tried at all | pin-feed paper, the SheetFeeder, the 15-inch ImageWriter and the ImageWriter LQ |

If you try one of these, please [tell us how it goes](https://github.com/codepoet80/Apple-ImageWriter2-ModernMac/issues).

## What you need

- **A USB serial adapter with hardware flow control.** The printer holds only 2K of data and says with its DTR line when it is full. The cable must bring that line to the adapter's CTS input. Without it, longer prints come out garbled. XON/XOFF isn't supported.
- **A cable** to the printer's round 8-pin socket (mini-DIN-8), wired for an ImageWriter.
- The printer's factory settings: 9600 baud (SW2-1 and SW2-2 closed) and hardware handshake (SW2-3 open).

Only a Keyspan USA-28X has been tried, with [Keyspan Serial](https://github.com/codepoet80/Keyspan-Serial), as macOS has no driver for it. That needs [Keyspan Serial **0.1.2**](https://github.com/codepoet80/Keyspan-Serial/releases) or later: earlier ones don't show their ports to the print system. Other adapters need only their own driver, if any.

## Install

Download the installer from [Releases](https://github.com/codepoet80/Apple-ImageWriter2-ModernMac/releases) and open it. It is signed and notarized, for macOS 11 or later.

Then add the printer in System Settings > Printers & Scanners. Choose the entry for the port that the printer is plugged into: an adapter with two sockets is listed twice.

If your adapter isn't listed, add the printer in Terminal:

    lpadmin -p ImageWriter_II -E -v imagewriter:/dev/cu.NAME -P "/Library/Printers/PPDs/Contents/Resources/Apple ImageWriter II.ppd"

Options go at the end of the address, after a `?` and joined with `&`:

- `baud=2400` (or 300, 1200), if the printer isn't set to 9600
- `reply=no`, if the cable has no line back from the printer

After installing a newer version, a printer that you added before keeps its old description, icon included. Delete the printer and add it again.

To remove it: delete the printer in System Settings, then `sudo /Library/Printers/ImageWriter/uninstall.sh`

## Print

Load paper and light the **Select** lamp. With single sheets, load the next one and press Select after each page.

| Option | |
|---|---|
| Quality | Best (160 × 144 dpi, two passes), Faster (160 × 72), Draft (80 × 72) |
| Shading | Automatic keeps text sharp and shades the rest. Or treat all as text, or all as a photo |
| Print Head | One direction for straighter lines, or both for speed. Automatic uses one direction at the best quality |
| Ribbon | Black, or the four-color ribbon |
| Paper Starts At | How far below the top edge of the sheet the print head is. **Nothing above that can be printed.** An inch is where paper sits when it is loaded as in the owner's manual |

## If something goes wrong

- **"No answer from an ImageWriter":** the Select lamp is off, the printer is out of paper, or it is on another port.
- **The printer isn't in the list, with a Keyspan adapter:** an older Keyspan Serial may still be running, and a second copy quits without a word. Quit it, then open 0.1.2 or later.
- **Prints start at the middle or the right, or pile up in one spot:** the carriage isn't moving as it should. Run the printer's own test, without the Mac: hold Form Feed while you switch it on. If that goes wrong too, unplug the printer and check that the head slides freely, that the rod is clean and that the paper thickness lever is right.
- **Garbled after the first lines:** the handshake line is missing. See *What you need*.

## Build and test

It needs Xcode's command line tools.

- `make` builds it all, `make pkg` also the installer
- `make release` signs it with your Developer ID and has Apple notarize it
- `make test` needs no printer: a simulated ImageWriter, `tests/iw2.py`, follows the commands and draws the page. The dots are compared with the ones that macOS wanted

## Security

The backend runs as root, as some of CUPS's own do, because the ports of Keyspan Serial can be opened only by their user. It opens only serial and terminal devices. It follows a link in `/Users/Shared/Serial Ports` only to a terminal of the user who made the link.

## Thanks and license

GPL, version 2 or later: see [LICENSE](LICENSE). The commands are from Apple's *ImageWriter II Technical Reference Manual*, preserved by the [Internet Archive](https://archive.org/details/AppleImageWriterIITechnicalReferenceManual).

Written with the help of Claude. Not made or supported by Apple.
