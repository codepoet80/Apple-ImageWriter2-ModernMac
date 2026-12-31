// A small test in the left half of the page: half.swift OUT.pdf
import AppKit
var box = CGRect(x: 0, y: 0, width: 612, height: 792)
let c = CGContext(URL(fileURLWithPath: CommandLine.arguments[1]) as CFURL, mediaBox: &box, nil)!
func text(_ s: String, _ x: CGFloat, _ y: CGFloat, _ font: String, _ size: CGFloat) {
	NSAttributedString(string: s, attributes: [.font: NSFont(name: font, size: size) ?? .systemFont(ofSize: size)]).draw(at: NSPoint(x: x, y: y))
}
c.beginPDFPage(nil)
NSGraphicsContext.current = NSGraphicsContext(cgContext: c, flipped: false)
text("Hello from 2026", 40, 738, "Times-Bold", 24)
text("ImageWriter II, 12 point Times. 0123456789", 40, 720, "Times-Roman", 12)
for i in 0..<9 { c.setFillColor(gray: CGFloat(i) / 8, alpha: 1); c.fill(CGRect(x: 40 + CGFloat(i) * 24, y: 694, width: 24, height: 18)) }
c.setLineWidth(1); c.stroke(CGRect(x: 34, y: 688, width: 240, height: 80))
c.endPDFPage(); c.closePDF()
