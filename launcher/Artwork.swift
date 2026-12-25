import AppKit
import Vision

/// A game's cover art and logo, fetched once from GameTDB (by disc ID) and libretro-thumbnails (by name), then kept in
/// the player's own files. They belong to the games' publishers: never in the repository, nor in the app.
struct Artwork {
    var illustration: NSImage?  // a part of the cover without writing
    var logo: NSImage?

    private static let folder = Library.folder.appending(path: "Art")

    private static func file(_ id: String, _ kind: String) -> URL { folder.appending(path: "\(id)-\(kind).png") }

    static func kept(_ id: String) -> Artwork {
        Artwork(illustration: NSImage(contentsOf: file(id, "illustration")), logo: NSImage(contentsOf: file(id, "logo")))
    }

    static func forget() { try? FileManager.default.removeItem(at: folder) }

    /// Downloads what is missing, and tells of each game that got something. Without a connection, nothing happens.
    static func fetchMissing(_ games: [Game], found: @escaping @MainActor (String, Artwork) -> Void) async {
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        for wii in [false, true] {
            let missing = games.filter { $0.wii == wii && ($0.art.illustration == nil || $0.art.logo == nil) }
            let logos = missing.contains { $0.art.logo == nil } ? await Logos(wii: wii) : nil
            await withTaskGroup(of: Void.self) { group in
                for game in missing {
                    group.addTask {
                        var changed = false
                        if game.art.illustration == nil, let sleeve = await cover(game.id), let data = await illustration(sleeve) {
                            changed = keep(data, game.id, "illustration")
                        }
                        if game.art.logo == nil, let data = await logos?.logo(for: game) { changed = keep(data, game.id, "logo") || changed }
                        if changed { await found(game.id, kept(game.id)) }
                    }
                }
            }
        }
    }

    private static func keep(_ data: Data, _ id: String, _ kind: String) -> Bool {
        (try? data.write(to: file(id, kind), options: .atomic)) != nil
    }

    private static func cover(_ id: String) async -> Data? {
        let region = Array(id)[3]
        for language in region == "E" ? ["US"] : region == "J" ? ["JA"] : ["EN", "FR", "DE", "ES", "IT"] {
            if let data = await png("https://art.gametdb.com/wii/coverfullHQ/\(language)/\(id).png") { return data }
        }
        return nil
    }

    static func download(_ address: String) async -> Data? {
        guard let url = URL(string: address), let (data, response) = try? await URLSession.shared.data(from: url),
              (response as? HTTPURLResponse)?.statusCode == 200 else { return nil }
        return data
    }

    static func png(_ address: String) async -> Data? {
        guard let data = await download(address), NSBitmapImageRep(data: data) != nil else { return nil }
        return data
    }

    /// The picture is the whole sleeve, unfolded: back, spine, front. The logo goes over the illustration, so the printed
    /// title must stay out of it: of all the heights on the front, the one with the least writing, or near the middle.
    private static func illustration(_ sleeve: Data) async -> Data? {
        await withCheckedContinuation { done in vision.async { done.resume(returning: crop(sleeve)) } }
    }

    private static let vision = DispatchQueue(label: "vision")  // one at a time: side by side, its requests wait for each other forever

    private static func crop(_ sleeve: Data) -> Data? {
        guard let sleeve = NSBitmapImageRep(data: sleeve)?.cgImage else { return nil }
        let width = Double(sleeve.width) * 0.42, height = Double(sleeve.height)
        guard let front = sleeve.cropping(to: CGRect(x: Double(sleeve.width) * 0.555, y: 0, width: width, height: height)) else { return nil }
        let words = VNRecognizeTextRequest(), shapes = VNDetectTextRectanglesRequest()  // the second sees fancier lettering
        try? VNImageRequestHandler(cgImage: front).perform([words, shapes])
        let writing = (words.results ?? []).map(\.boundingBox) + (shapes.results ?? []).map(\.boundingBox)  // from 0 to 1, y up
        let part = width / 1.6 / height
        func cost(_ top: Double) -> Double {
            let area = CGRect(x: 0, y: 1 - top - part, width: 1, height: part)
            return writing.map { $0.intersection(area) }.reduce(abs(top - 0.47) * 0.02) { $0 + ($1.isNull ? 0 : $1.width * $1.height) }
        }
        let top = stride(from: 0.1, through: 0.56, by: 0.02).min { cost($0) < cost($1) }!
        return front.cropping(to: CGRect(x: 0, y: top * height, width: width, height: part * height))
            .flatMap { NSBitmapImageRep(cgImage: $0).representation(using: .png, properties: [:]) }
    }
}

/// The logos libretro-thumbnails has for a console, found by the game's name.
private struct Logos {
    private struct List: Decodable {
        struct Entry: Decodable { let path: String }
        let tree: [Entry]
    }

    private let repository: String
    private let paths: [String: [String]]  // name without its region, simplified -> files

    init?(wii: Bool) async {
        repository = "libretro-thumbnails/" + (wii ? "Nintendo_-_Wii" : "Nintendo_-_GameCube")
        guard let data = await Artwork.download("https://api.github.com/repos/\(repository)/git/trees/master:Named_Logos"),
              let list = try? JSONDecoder().decode(List.self, from: data) else { return nil }
        paths = Dictionary(grouping: list.tree.map(\.path), by: Self.simplified)
    }

    func logo(for game: Game) async -> Data? {
        guard let files = game.names.lazy.compactMap({ paths[Self.simplified($0)] }).first else { return nil }
        let region = ["E": "USA", "J": "Japan"][Array(game.id)[3]] ?? "Europe"
        let file = files.first { $0.contains(region) } ?? files[0]
        guard let data = await Artwork.download(address(file)) else { return nil }
        if NSBitmapImageRep(data: data) != nil { return data }
        return await Artwork.png(address(String(decoding: data, as: UTF8.self)))  // a link to another file of the folder
    }

    private func address(_ file: String) -> String {
        let name = file.addingPercentEncoding(withAllowedCharacters: .alphanumerics) ?? file
        return "https://raw.githubusercontent.com/\(repository)/master/Named_Logos/\(name)"
    }

    /// "Legend of Zelda, The - Four Swords Adventures (Europe).png" -> "legendofzeldafourswordsadventures"
    private static func simplified(_ name: String) -> String {
        name.replacing(#/\s*[(\[].*|\.png$/#, with: "").folding(options: [.diacriticInsensitive, .caseInsensitive], locale: nil)
            .split { !$0.isLetter && !$0.isNumber }.filter { $0 != "the" }.joined()
    }
}
