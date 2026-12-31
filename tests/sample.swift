// Draws the test page: sample.swift OUT.pdf
import AppKit
var box = CGRect(x: 0, y: 0, width: 612, height: 792)
let c = CGContext(URL(fileURLWithPath: CommandLine.arguments[1]) as CFURL, mediaBox: &box, nil)!
func text(_ s: String, _ x: CGFloat, _ y: CGFloat, _ font: String, _ size: CGFloat, _ color: NSColor = .black) {
	NSAttributedString(string: s, attributes: [.font: NSFont(name: font, size: size) ?? .systemFont(ofSize: size), .foregroundColor: color]).draw(at: NSPoint(x: x, y: y))
}
c.beginPDFPage(nil)
NSGraphicsContext.current = NSGraphicsContext(cgContext: c, flipped: false)
text("Hello from 2026.", 54, 690, "Times-Bold", 36)
text("Apple ImageWriter II on a current Mac", 54, 668, "Helvetica", 14)
var y: CGFloat = 640
for s in [8, 9, 10, 12, 14, 18] as [CGFloat] { text("\(Int(s)) point: The quick brown fox jumps over the lazy dog. 0123456789", 54, y, "Times-Roman", s); y -= s * 1.35 + 3 }
text("Courier 10: if (x < y) { printf(\"%d\\n\", x); }", 54, y, "Courier", 10); y -= 14
text("Geneva 9 and Monaco 9:", 54, y, "Geneva", 9); text("il1 O0 {}[]", 180, y, "Monaco", 9)
c.setLineWidth(0.5); c.stroke(CGRect(x: 54, y: 380, width: 504, height: 90))
for i in 0..<21 { c.setFillColor(gray: CGFloat(i) / 20, alpha: 1); c.fill(CGRect(x: 60 + CGFloat(i) * 23.4, y: 430, width: 23.4, height: 34)) }
let g = CGGradient(colorSpace: CGColorSpaceCreateDeviceGray(), colorComponents: [0, 1, 1, 1], locations: [0, 1], count: 2)!
c.saveGState(); c.clip(to: CGRect(x: 60, y: 386, width: 491, height: 34)); c.drawLinearGradient(g, start: CGPoint(x: 60, y: 0), end: CGPoint(x: 551, y: 0), options: []); c.restoreGState()
for (i, col) in [NSColor.red, .green, .blue, .cyan, .magenta, .yellow, .orange, .purple].enumerated() { col.setFill(); NSBezierPath(ovalIn: NSRect(x: 60 + i * 62, y: 310, width: 54, height: 54)).fill() }
for i in 0..<40 { let a = CGFloat(i) * .pi / 40; c.setStrokeColor(gray: 0, alpha: 1); c.move(to: CGPoint(x: 306, y: 180)); c.addLine(to: CGPoint(x: 306 + 200 * cos(a), y: 180 + 110 * sin(a))) }
c.strokePath()
text("The box is at the edges of what can be printed", 180, 40, "Helvetica", 9)
c.setLineWidth(1); c.stroke(box.insetBy(dx: 19, dy: 19))
c.endPDFPage(); c.closePDF()
