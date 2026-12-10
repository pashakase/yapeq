import AppKit

let width = 1120, height = 396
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

final class Panel {
    var values: [Int32] = [0, 0, 0, 0, 0, -6]
    var volume = Int(volumePercent())

    func image() -> CGImage {
        let ctx = CGContext(
            data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
            space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
        defer { NSGraphicsContext.restoreGraphicsState() }
        box(0, 0, 1120, 396, NSColor(srgbRed: 0.045, green: 0.056, blue: 0.09, alpha: 1))
        let card = NSColor(srgbRed: 0.087, green: 0.105, blue: 0.15, alpha: 1)
        let grid = NSColor(white: 1, alpha: 0.105)
        for i in 0..<5 {
            let h = [12, 24, 38, 26, 16][i]
            box(36 + Double(i) * 7, 346 - Double(h) / 2, 4, Double(h), mint, 2)
        }
        label("WaveEQ", 84, 328, 29, .white, true)
        label("Выход", 621, 334, 17, dim)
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
    let outputMenu = NSPopUpButton(frame: NSRect(x: 696, y: 325, width: 390, height: 38))
    private var devices = [UInt32]()
    private var nextVolumeRead = Date.distantPast
    func setupMenu() {
        outputMenu.autoenablesItems = false
        outputMenu.controlSize = .large
        outputMenu.font = .systemFont(ofSize: 16)
        outputMenu.appearance = NSAppearance(named: .darkAqua)
        outputMenu.target = self
        outputMenu.action = #selector(changeDevice)
        outputMenu.setAccessibilityLabel("Устройство вывода")
        addSubview(outputMenu)
        refreshMenu()
        picture = panel.image()
    }

    private func refreshMenu() {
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
        if result != 0 {
            let alert = NSAlert()
            alert.messageText = "Не удалось переключить выход"
            alert.informativeText = "Проверьте подключение устройства. Код Core Audio: \(result)"
            if let window = window { alert.beginSheetModal(for: window) }
        }
    }

    var drag: Int?

    override func draw(_ dirtyRect: NSRect) {
        if let pic = picture { NSGraphicsContext.current!.cgContext.draw(pic, in: bounds) }
    }

    func tick() {
        if drag != 5 && Date() >= nextVolumeRead {
            nextVolumeRead = Date().addingTimeInterval(0.1)
            let level = Int(volumePercent())
            if level != panel.volume {
                panel.volume = level
                picture = panel.image()
                needsDisplay = true
            }
        }
        if currentOutput() == 0 {
            if settingsChanged {
                picture = panel.image()
                needsDisplay = true
            }
            return
        }
        if settingsChanged && updateEQ(panel.values) != 0 { settingsChanged = false }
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
        picture = panel.image()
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
