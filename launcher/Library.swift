import AppKit

struct Game: Identifiable {
    let id: String
    let title: String
    let names: [String]  // all those known for it, to look its logo up
    let wii: Bool
    let disc: URL
    let nativeReadable: Bool
    let banner: NSImage?
    let tint: NSColor
    var art: Artwork
}

/// The discs found in the player's folders, one entry per game.
@MainActor
final class Library: ObservableObject {
    @Published private(set) var games: [Game] = []
    @Published private(set) var loading = true

    nonisolated static let folder = FileManager.default.homeDirectoryForCurrentUser.appending(path: "Library/Application Support/Mako")

    private(set) var folders: [String] {
        get { UserDefaults.standard.stringArray(forKey: "folders") ?? [NSHomeDirectory() + "/roms"] }
        set { UserDefaults.standard.set(newValue, forKey: "folders") }
    }

    func reload() {
        let folders = folders
        loading = true
        Task {
            games = await Task.detached { Self.scan(folders) }.value
            loading = false
            await Artwork.fetchMissing(games) { id, art in
                guard let index = self.games.firstIndex(where: { $0.id == id }) else { return }
                self.games[index].art = art
            }
        }
    }

    func addFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.message = "Choose the folder that holds your GameCube and Wii discs"
        guard panel.runModal() == .OK, let path = panel.url?.path else { return }
        if !folders.contains(path) { folders.append(path) }
        reload()
    }

    nonisolated private static func scan(_ folders: [String]) -> [Game] {
        var found: [String: Game] = [:]
        for folder in folders {
            let files = FileManager.default.enumerator(at: URL(filePath: folder), includingPropertiesForKeys: nil, options: .skipsHiddenFiles)
            while let url = files?.nextObject() as? URL {
                guard ["iso", "gcm", "rvz", "wbfs"].contains(url.pathExtension.lowercased()), let game = read(url) else { continue }
                if found[game.id].map({ !$0.nativeReadable && game.nativeReadable }) ?? true { found[game.id] = game }
            }
        }
        return found.values.sorted { $0.title.localizedStandardCompare($1.title) == .orderedAscending }
    }

    nonisolated private static func read(_ url: URL) -> Game? {
        var info = DiscInfo()
        var pixels = Data(count: Int(kBannerWidth * kBannerHeight) * 4)
        guard pixels.withUnsafeMutableBytes({ read_disc_info(url.path, &info, $0.bindMemory(to: UInt8.self).baseAddress) }) else { return nil }
        let id = text(info.id), readable = info.native_readable
        if !readable {  // the image kept for the native build, if any, tells more
            var other = DiscInfo()
            let path = folder.appending(path: "Native/\(id)/disc").path
            if pixels.withUnsafeMutableBytes({ read_disc_info(path, &other, $0.bindMemory(to: UInt8.self).baseAddress) }) { info = other }
        }
        let name = url.deletingPathExtension().lastPathComponent, header = text(info.header_title)
        var title = text(info.title).split(whereSeparator: \.isWhitespace).joined(separator: " ")
        if title.isEmpty {  // the file's name, without "(Europe)" and the like, unless it is only an ID
            title = name.hasPrefix(id) ? header : name.replacing(#/\s*[(\[].*/#, with: "").replacing(" - ", with: ": ")
        }
        return Game(id: id, title: title, names: [name, title, header], wii: info.wii, disc: url, nativeReadable: readable,
                    banner: info.has_banner ? image(pixels) : nil, tint: info.has_banner ? average(pixels) : color(for: id), art: .kept(id))
    }

    nonisolated private static func text<T>(_ field: T) -> String {
        withUnsafeBytes(of: field) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
    }

    nonisolated private static func image(_ rgba: Data) -> NSImage? {
        let (width, height) = (Int(kBannerWidth), Int(kBannerHeight))
        guard let provider = CGDataProvider(data: rgba as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: 4 * width,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
        else { return nil }
        return NSImage(cgImage: image, size: NSSize(width: width, height: height))
    }

    nonisolated private static func average(_ rgba: Data) -> NSColor {
        var sum = [0, 0, 0]
        for i in stride(from: 0, to: rgba.count, by: 4) { for c in 0..<3 { sum[c] += Int(rgba[i + c]) } }
        let scale = 255 * CGFloat(rgba.count / 4)
        return NSColor(srgbRed: CGFloat(sum[0]) / scale, green: CGFloat(sum[1]) / scale, blue: CGFloat(sum[2]) / scale, alpha: 1)
    }

    /// Without a picture, a colour of its own, the same at each launch.
    nonisolated private static func color(for id: String) -> NSColor {
        let hash = id.utf8.reduce(7) { ($0 * 31 + Int($1)) % 360 }
        return NSColor(hue: CGFloat(hash) / 360, saturation: 0.55, brightness: 0.6, alpha: 1)
    }
}
