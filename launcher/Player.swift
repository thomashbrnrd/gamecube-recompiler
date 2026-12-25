import AppKit

/// Runs a game: its native build when there is one, Dolphin otherwise. The player is not told which.
@MainActor
final class Player: ObservableObject {
    @Published private(set) var playing: Game?
    @Published var problem: String?
    private var process: Process?
    private var stopping = false

    /// Builds are found in Native/<ID>: "game", the executable, and possibly "disc", an image it can read
    /// (launcher/register_native.py).
    private static func command(for game: Game) -> (URL, [String])? {
        let files = FileManager.default
        let native = Library.folder.appending(path: "Native/\(game.id)")
        let own = native.appending(path: "disc")
        let binary = native.appending(path: "game").resolvingSymlinksInPath()
        let disc = files.fileExists(atPath: own.path) ? own.resolvingSymlinksInPath() : game.nativeReadable ? game.disc : nil
        if let disc, files.isExecutableFile(atPath: binary.path) {
            return (binary, ["--disc", disc.path, "--render", "--fullscreen"])
        }
        guard let app = NSWorkspace.shared.urlForApplication(withBundleIdentifier: "org.dolphin-emu.dolphin") else { return nil }
        // The player's own Dolphin, with its saves and controllers; only these settings change, for this launch.
        // It opens on the screen where its window was last: no option changes that.
        let settings = ["Dolphin.Display.Fullscreen=True", "Dolphin.Interface.ConfirmStop=False", "Graphics.Settings.ShowFPS=False"]
        return (app.appending(path: "Contents/MacOS/Dolphin"), ["-b"] + settings.flatMap { ["-C", $0] } + ["-e", game.disc.path])
    }

    func play(_ game: Game) {
        guard process == nil else { return }
        guard let (binary, arguments) = Self.command(for: game) else {
            problem = "This game needs Dolphin, which is not installed. Get it at dolphin-emu.org."
            return
        }
        let process = Process()
        process.executableURL = binary
        process.arguments = arguments
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        process.terminationHandler = { ended in
            let failed = ended.terminationReason == .uncaughtSignal || ended.terminationStatus != 0
            Task { @MainActor in self.ended(failed: failed) }
        }
        do { try process.run() } catch {
            problem = "\(game.title) could not start: \(error.localizedDescription)"
            return
        }
        self.process = process
        stopping = false
        playing = game
        bringToFront(process.processIdentifier)
    }

    /// Asks the game to quit, as closing its window does, so that it finishes writing its save.
    func stop() {
        guard let process, !stopping else { return }
        stopping = true
        process.terminate()
        DispatchQueue.main.asyncAfter(deadline: .now() + 10) {
            if process.isRunning { kill(process.processIdentifier, SIGKILL) }
        }
    }

    private func ended(failed: Bool) {
        if failed && !stopping, let playing { problem = "\(playing.title) stopped unexpectedly." }
        process = nil
        playing = nil
        NSApp.activate()
    }

    /// macOS leaves the launcher in front until it gives its place up, and the game takes a moment to be an app.
    private func bringToFront(_ pid: pid_t) {
        Task {
            for _ in 0..<40 {
                try? await Task.sleep(for: .milliseconds(250))
                guard process?.processIdentifier == pid else { return }
                guard let app = NSRunningApplication(processIdentifier: pid), app.isFinishedLaunching else { continue }
                if app.isActive { return }
                NSApp.yieldActivation(to: app)
                app.activate()
            }
        }
    }
}
