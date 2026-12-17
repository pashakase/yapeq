import AppKit
import Accelerate

let width = 1120, height = 700, block = 1920
let mint = NSColor(srgbRed: 0.31, green: 0.94, blue: 0.8, alpha: 1)
let violet = NSColor(srgbRed: 0.72, green: 0.63, blue: 1, alpha: 1)
let dim = NSColor(white: 0.68, alpha: 1)

func box(_ x: Double, _ y: Double, _ w: Double, _ h: Double, _ color: NSColor, _ r: Double = 0) {
    color.setFill()
    NSBezierPath(roundedRect: NSRect(x: x, y: y, width: w, height: h), xRadius: r, yRadius: r)
        .fill()
}

func label(
    _ s: String, _ x: Double, _ y: Double, _ size: Double, _ color: NSColor = .white,
    _ bold: Bool = false, _ center: Bool = false
) {
    let a: [NSAttributedString.Key: Any] = [
        .font: NSFont.systemFont(ofSize: size, weight: bold ? .semibold : .regular),
        .foregroundColor: color,
    ]
    let str = s as NSString
    str.draw(
        at: NSPoint(x: x - (center ? str.size(withAttributes: a).width / 2 : 0), y: y),
        withAttributes: a)
}

final class Spectrum {
    var history = [Float](repeating: 0, count: 4096)
    var level = [Double](repeating: 0, count: 108)
    let fft = vDSP.FFT(log2n: 12, radix: .radix2, ofType: DSPSplitComplex.self)!
    let window = vDSP.window(
        ofType: Float.self, usingSequence: .hanningNormalized, count: 4096, isHalfWindow: false)

    func feed(_ s: [Float], _ offset: Int) {
        history.removeFirst(block)
        for i in 0..<block { history.append((s[4 * i + offset] + s[4 * i + offset + 1]) * 0.5) }
        let a = vDSP.multiply(history, window)
        var r = [Float](repeating: 0, count: 2048), im = r
        for i in 0..<2048 { r[i] = a[2 * i]; im[i] = a[2 * i + 1] }
        r.withUnsafeMutableBufferPointer { rp in
            im.withUnsafeMutableBufferPointer { ip in
                var z = DSPSplitComplex(realp: rp.baseAddress!, imagp: ip.baseAddress!)
                fft.forward(input: z, output: &z)
            }
        }
        func bin(_ j: Int) -> Int {
            Int((30 * pow(666.667, Double(j) / 108) * 4096 / 48000).rounded())
        }
        for j in level.indices {
            let lo = bin(j), hi = max(lo + 1, bin(j + 1))
            var peak: Float = 0
            for k in lo..<hi { peak = max(peak, r[k] * r[k] + im[k] * im[k]) }
            let db = 10 * log10(Double(peak) + 1e-12) - 20 * log10(4096.0)
            level[j] = max(level[j] - 0.045, min(1, max(0, (db + 84) / 84)))
        }
    }
}

final class Panel {
    var values: [Int32] = [0, 0, 0, 0, 0, -6]
    let before = Spectrum(), after = Spectrum()
    var volume = Int(volumePercent())

    func image(_ samples: [Float]) -> CGImage {
        before.feed(samples, 0)
        after.feed(samples, 2)
        let ctx = CGContext(
            data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
            space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
        defer { NSGraphicsContext.restoreGraphicsState() }
        box(0, 0, 1120, 700, NSColor(srgbRed: 0.045, green: 0.056, blue: 0.09, alpha: 1))
        let card = NSColor(srgbRed: 0.087, green: 0.105, blue: 0.15, alpha: 1)
        let grid = NSColor(white: 1, alpha: 0.105)
        for i in 0..<5 {
            let h = [12, 24, 38, 26, 16][i]
            box(36 + Double(i) * 7, 650 - Double(h) / 2, 4, Double(h), mint, 2)
        }
        label("WaveEQ", 84, 632, 29, .white, true)
        label("Выход", 621, 638, 17, dim)
        box(32, 306, 1056, 293, card, 20)
        label("Спектр", 56, 551, 22, .white, true)
        label("●   До EQ", 802, 554, 15, violet, true)
        label("●   После EQ", 929, 554, 15, mint, true)
        for j in 0...4 {
            let y = 357 + Double(j) * 43
            box(101, y, 957, 1, grid)
            label(j == 4 ? "0 дБ" : "−\((4-j)*21)", 54, y - 8, 13, dim)
        }
        for f in [30, 80, 250, 1000, 4000, 12000, 20000] {
            let x = 101 + 957 * log(Double(f) / 30) / log(666.667)
            label(f >= 1000 ? "\(f/1000) к" : "\(f)", x, 324, 13, dim, false, true)
        }
        for i in 0..<108 {
            let x = 101 + Double(i) * 8.86
            let a = before.level[i] * 172, b = after.level[i] * 172
            box(x, 357, 6.6, b, mint, 2)
            box(x, 357 + a, 6.6, 2.5, violet, 1)
        }
        let bands = ["Бас", "Теплота", "Вокал", "Чёткость", "Воздух"]
        let frequencies = ["80 Гц", "250 Гц", "1 кГц", "4 кГц", "12 кГц"]
        for i in 0..<5 {
            let x = 32 + Double(i) * 160
            let center = x + 74
            box(x, 28, 148, 258, card, 18)
            label(bands[i], center, 246, 18, .white, true, true)
            label(frequencies[i], center, 223, 14, dim, false, true)
            let y = 148 + Double(values[i]) * 5
            box(center - 4, 88, 8, 120, grid, 4)
            box(center - 4, min(y, 148), 8, abs(y - 148), mint, 4)
            box(center - 31, 148, 62, 1, grid)
            box(center - 23, y - 6, 46, 12, mint, 6)
            let value = values[i] == 0 ? "0 дБ" : String(format: "%+d дБ", values[i])
            label(value, center, 44, 18, mint, true, true)
        }
        box(832, 28, 256, 258, card, 18)
        label("Громкость", 960, 243, 21, .white, true, true)
        let y = 83 + Double(max(0, volume)) * 1.36
        box(951, 83, 18, 136, grid, 9)
        box(951, 83, 18, y - 83, violet, 9)
        box(917, y - 10, 86, 20, violet, 10)
        label(volume < 0 ? "Недоступно" : "\(volume) %", 960, 40, 22, violet, true, true)
        return ctx.makeImage()!
    }
}

final class Screen: NSView, NSMenuDelegate {
    let panel = Panel()
    var picture: CGImage?
    var settingsChanged = false
    let outputMenu = NSPopUpButton(frame: NSRect(x: 696, y: 629, width: 390, height: 38))
    private var devices = [UInt32]()
    private var nextVolumeRead = Date.distantPast
    private var nextRefresh = Date.distantPast

    private var menuOpen = false

    func menuWillOpen(_ menu: NSMenu) { menuOpen = true }

    func menuDidClose(_ menu: NSMenu) { menuOpen = false }

    func setupMenu() {
        outputMenu.menu?.delegate = self
        outputMenu.autoenablesItems = false
        outputMenu.controlSize = .large
        outputMenu.font = .systemFont(ofSize: 16)
        outputMenu.appearance = NSAppearance(named: .darkAqua)
        outputMenu.target = self
        outputMenu.action = #selector(changeDevice)
        outputMenu.setAccessibilityLabel("Устройство вывода")
        addSubview(outputMenu)
        refreshMenu()
        picture = panel.image(buffer)
    }

    private func refreshMenu() {
        nextRefresh = Date().addingTimeInterval(1)
        let count = refreshOutputs()
        guard count >= 0 else { return }
        let ids = (0..<Int(count)).map { outputID(UInt32($0)) }
        let selected = currentOutput()
        let names = ids.map { String(cString: outputName($0)) }
        let missing = !ids.contains(selected)
        let prompt =
            ids.isEmpty
            ? "Подключите наушники или динамики"
            : (selected == 0 ? "Выберите наушники или динамики" : "Выход отключён. Выберите другой")
        let titles = missing ? [prompt] + names : names
        if ids != devices || outputMenu.itemTitles != titles {
            devices = ids
            outputMenu.removeAllItems()
            for (index, title) in titles.enumerated() {
                let item = NSMenuItem(title: title, action: nil, keyEquivalent: "")
                item.isEnabled = !missing || index > 0
                outputMenu.menu?.addItem(item)
            }
        }
        outputMenu.selectItem(at: ids.firstIndex(of: selected) ?? 0)
    }

    @objc private func changeDevice() {
        let index = outputMenu.indexOfSelectedItem - (outputMenu.numberOfItems - devices.count)
        guard devices.indices.contains(index) else { return }
        let result = selectOutput(devices[index])
        refreshMenu()
        filled = 0
        if result != 0 {
            let alert = NSAlert()
            alert.messageText = "Не удалось переключить выход"
            alert.informativeText = "Проверьте подключение устройства. Код Core Audio: \(result)"
            if let window = window { alert.beginSheetModal(for: window) }
        }
    }

    var buffer = [Float](repeating: 0, count: block * 4)
    var filled = 0
    var drag: Int?

    override func draw(_ dirtyRect: NSRect) {
        if let pic = picture { NSGraphicsContext.current!.cgContext.draw(pic, in: bounds) }
    }

    func tick() {
        if Date() >= nextRefresh && !menuOpen { refreshMenu() }
        if drag != 5 && Date() >= nextVolumeRead {
            nextVolumeRead = Date().addingTimeInterval(0.1)
            let level = Int(volumePercent())
            if level != panel.volume {
                panel.volume = level
                picture = panel.image(buffer)
                needsDisplay = true
            }
        }
        if currentOutput() == 0 {
            if settingsChanged {
                picture = panel.image(buffer)
                needsDisplay = true
            }
            return
        }
        if settingsChanged && updateEQ(panel.values) != 0 { settingsChanged = false }
        for _ in 0..<8 {
            let count = buffer.withUnsafeMutableBufferPointer {
                pull($0.baseAddress! + 4 * filled, UInt32(block - filled))
            }
            filled += Int(count)
            if filled < block { break }
            filled = 0
            let pic = panel.image(buffer)
            picture = pic
            needsDisplay = true
        }
    }

    override func mouseDown(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        if (832...1088).contains(p.x) && (73...229).contains(p.y) {
            drag = 5
        } else if (32..<832).contains(p.x) && (80...216).contains(p.y) {
            drag = Int((p.x - 32) / 160)
        } else {
            return
        }
        mouseDragged(with: event)
    }

    override func mouseDragged(with event: NSEvent) {
        guard let i = drag else { return }
        let y = convert(event.locationInWindow, from: nil).y
        if i == 5 {
            let level = Int(max(0, min(100, (y - 83) / 1.36)).rounded())
            if changeVolume(Int32(level)) == 0 { panel.volume = level }
        } else {
            panel.values[i] = Int32(max(-12, min(12, (y - 148) / 5)).rounded())
            settingsChanged = true
        }
        picture = panel.image(buffer)
        needsDisplay = true
    }

    override func mouseUp(with event: NSEvent) { drag = nil }
}

final class Controller: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var window: NSWindow!
    var screen: Screen!
    var timer: Timer?

    func applicationDidFinishLaunching(_ note: Notification) {
        let result = connectEQ()
        if result != 0 {
            let alert = NSAlert()
            alert.messageText = "Не удалось подключить WaveEQ (\(result))"
            alert.informativeText =
                "Проверьте, доступно ли устройство WaveEQ в настройках звука macOS."
            alert.runModal()
            NSApp.terminate(nil)
            return
        }
        let frame = NSRect(x: 0, y: 0, width: width, height: height)
        window = NSWindow(
            contentRect: frame, styleMask: [.titled, .closable, .miniaturizable],
            backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.title = "WaveEQ"
        screen = Screen(frame: frame)
        screen.setupMenu()
        window.contentView = screen
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        timer = Timer(timeInterval: 0.02, repeats: true) { _ in
            autoreleasepool { self.screen.tick() }
        }
        RunLoop.main.add(timer!, forMode: .common)
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        NSApp.terminate(nil)
        return false
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        timer?.invalidate()
        disconnectEQ()
        return .terminateNow
    }
}

@main struct Studio {
    static func main() {
        let app = NSApplication.shared
        let controller = Controller()
        app.delegate = controller
        app.setActivationPolicy(.regular)
        withExtendedLifetime(controller) { app.run() }
    }
}
