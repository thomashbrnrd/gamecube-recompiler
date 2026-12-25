import AppKit
import GameController

enum Action { case left, right, up, down, confirm, back }

/// Controllers and keyboard, as actions. While a game runs, only the way back to the menu is watched.
@MainActor
final class Gamepad: ObservableObject {
    @Published private(set) var names: [String] = []
    var onAction: (Action) -> Void = { _ in }
    var onQuitGame: () -> Void = {}
    var inGame = false { didSet { schedule() } }

    private var timer: Timer?
    private var held: Action?
    private var nextRepeat = 0.0
    private var quitSince: Double?

    init() {
        GCController.shouldMonitorBackgroundEvents = true  // the way back works with the game in front
        for name in [Notification.Name.GCControllerDidConnect, .GCControllerDidDisconnect] {
            NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
                Task { @MainActor in self.refresh() }
            }
        }
        NSEvent.addLocalMonitorForEvents(matching: .keyDown) { event in
            let keys: [UInt16: Action] = [123: .left, 124: .right, 125: .down, 126: .up, 36: .confirm, 49: .confirm, 53: .back]
            guard !event.modifierFlags.contains(.command), let action = keys[event.keyCode] else { return event }
            MainActor.assumeIsolated { self.onAction(action) }
            return nil
        }
        refresh()
        schedule()
    }

    private var pads: [GCExtendedGamepad] { GCController.controllers().compactMap(\.extendedGamepad) }

    private func refresh() {
        names = GCController.controllers().filter { $0.extendedGamepad != nil }.map { $0.vendorName ?? "Controller" }
        for pad in pads {  // macOS would take screenshots, or open its own overlay
            for button in [pad.buttonMenu, pad.buttonOptions, pad.buttonHome] { button?.preferredSystemGestureState = .disabled }
        }
    }

    private func schedule() {
        timer?.invalidate()
        quitSince = nil
        held = .confirm  // a button still down from the last screen does not count
        nextRepeat = .infinity
        timer = Timer.scheduledTimer(withTimeInterval: inGame ? 0.1 : 1 / 60, repeats: true) { _ in
            MainActor.assumeIsolated { self.poll() }
        }
    }

    private func poll() {
        let now = ProcessInfo.processInfo.systemUptime
        if inGame {
            let asked = pads.contains { $0.buttonMenu.isPressed
                && ($0.buttonOptions?.isPressed ?? false || $0.leftShoulder.isPressed && $0.rightShoulder.isPressed) }
            guard asked else { return quitSince = nil }
            if quitSince == nil { quitSince = now }
            if now - quitSince! >= 1 { onQuitGame() }
            return
        }
        guard NSApp.isActive else { return held = .confirm }
        let action = pads.lazy.compactMap(Self.action).first
        if action != held {
            held = action
            nextRepeat = now + 0.4
            if let action { onAction(action) }
        } else if let action, action != .confirm, action != .back, now >= nextRepeat {
            nextRepeat = now + 0.12
            onAction(action)
        }
    }

    private static func action(_ pad: GCExtendedGamepad) -> Action? {
        if pad.buttonA.isPressed || pad.buttonMenu.isPressed { return .confirm }
        if pad.buttonB.isPressed { return .back }
        let x = pad.dpad.xAxis.value + pad.leftThumbstick.xAxis.value, y = pad.dpad.yAxis.value + pad.leftThumbstick.yAxis.value
        guard max(abs(x), abs(y)) > 0.55 else { return nil }
        return abs(x) > abs(y) ? (x > 0 ? .right : .left) : (y > 0 ? .up : .down)
    }
}
