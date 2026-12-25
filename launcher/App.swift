import SwiftUI

@main
struct MakoApp: App {
    @NSApplicationDelegateAdaptor private var delegate: Delegate
    @StateObject private var library = Library()

    var body: some Scene {
        Window("Mako", id: "menu") { MenuView(library: library).frame(minWidth: 800, minHeight: 500) }
            .defaultSize(width: 1280, height: 800)
            .windowStyle(.hiddenTitleBar)
            .commands {
                CommandGroup(replacing: .newItem) {
                    Button("Add Games Folder…") { library.addFolder() }.keyboardShortcut("o")
                    Button("Look for New Games") { library.reload() }.keyboardShortcut("r")
                }
            }
    }
}

final class Delegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ notification: Notification) {
        Self.applyAppearance()
        if UserDefaults.standard.bool(forKey: "windowed") { return }  // "Mako -windowed YES", to work on it
        DispatchQueue.main.async {
            guard let window = NSApp.windows.first(where: \.canBecomeMain), !window.styleMask.contains(.fullScreen) else { return }
            window.toggleFullScreen(nil)
        }
    }

    static func applyAppearance() {
        let name = UserDefaults.standard.string(forKey: "appearance")
        NSApp.appearance = name == "Automatic" ? nil : NSAppearance(named: name == "Dark" ? .darkAqua : .aqua)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
