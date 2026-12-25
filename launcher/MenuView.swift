import SwiftUI

/// The grid of games, the page of the chosen one, and what shows behind a running game.
struct MenuView: View {
    @ObservedObject var library: Library
    @StateObject private var player = Player()
    @StateObject private var gamepad = Gamepad()
    @State private var selection = 0
    @State private var opened: Game?
    @State private var playFocused = true
    @Namespace private var zoom

    private static let columns = 4, rows = 3, perPage = columns * rows

    private var count: Int { library.games.count + 1 }  // the last tile adds games
    private var page: Int { selection / Self.perPage }
    private var pages: Int { (count + Self.perPage - 1) / Self.perPage }

    var body: some View {
        ZStack {
            LinearGradient(colors: [Color.menuTop, Color.menuBottom], startPoint: .top, endPoint: .bottom).ignoresSafeArea()
            VStack(spacing: 0) {
                grid
                statusBar
            }
            .accessibilityHidden(opened != nil || player.playing != nil)
            if let opened { detail(opened).zIndex(1) }
            if let game = player.playing { runningScreen(game).zIndex(2) }
            if let problem = player.problem { message(problem).zIndex(3) }
        }
        .onAppear {
            gamepad.onQuitGame = player.stop
            gamepad.onAction = handle
            library.reload()
        }
        .onChange(of: player.playing?.id) { _, id in gamepad.inGame = id != nil }
        .onChange(of: library.games.count) { selection = min(selection, count - 1) }
    }

    // MARK: Actions

    private func handle(_ action: Action) {
        if player.problem != nil {
            if action == .confirm || action == .back { player.problem = nil }
        } else if player.playing != nil {
            if action == .confirm { player.stop() }  // the launcher is only in front if the player came back to it
        } else if let game = opened {
            switch action {
            case .left: playFocused = false
            case .right: playFocused = true
            case .back: close()
            case .confirm: playFocused ? player.play(game) : close()
            default: break
            }
        } else {
            switch action {
            case .left: move(-1, 0)
            case .right: move(1, 0)
            case .up: move(0, -1)
            case .down: move(0, 1)
            case .confirm: open(selection)
            case .back: break
            }
        }
    }

    private func move(_ dx: Int, _ dy: Int) {
        let slot = selection % Self.perPage
        let x = page * Self.columns + slot % Self.columns + dx, y = slot / Self.columns + dy
        guard x >= 0, x < pages * Self.columns, y >= 0, y < Self.rows else { return }
        let target = x / Self.columns * Self.perPage + y * Self.columns + x % Self.columns
        if target >= count && x / Self.columns == page { return }
        withAnimation(.snappy(duration: 0.25)) { selection = min(target, count - 1) }
    }

    private func open(_ index: Int) {
        selection = index
        guard index < library.games.count else { return library.addFolder() }
        playFocused = true
        withAnimation(.spring(duration: 0.4)) { opened = library.games[index] }
    }

    private func close() { withAnimation(.spring(duration: 0.35)) { opened = nil } }

    // MARK: Screens

    private var grid: some View {
        GeometryReader { area in
            let gap = area.size.width * 0.018
            let width = min((area.size.width * 0.86 - gap * 3) / 4, (area.size.height * 0.88 - gap * 2) / 3 * 1.6)
            VStack(spacing: gap) {
                ForEach(0..<Self.rows, id: \.self) { row in
                    HStack(spacing: gap) {
                        ForEach(0..<Self.columns, id: \.self) { column in
                            slot(page * Self.perPage + row * Self.columns + column).frame(width: width, height: width / 1.6)
                        }
                    }
                }
            }
            .id(page)
            .transition(.opacity)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
    }

    @ViewBuilder private func slot(_ index: Int) -> some View {
        if index < count {
            let game = index < library.games.count ? library.games[index] : nil
            Group {
                if let game {
                    if opened?.id == game.id { Color.clear } else { Tile(game: game).matchedGeometryEffect(id: game.id, in: zoom) }
                } else {
                    AddTile(loading: library.loading)
                }
            }
            .overlay { RoundedRectangle(cornerRadius: 18).inset(by: -5).stroke(Color.menuFocus, lineWidth: index == selection ? 5 : 0) }
            .scaleEffect(index == selection ? 1.05 : 1)
            .zIndex(index == selection ? 1 : 0)
            .contentShape(Rectangle())
            .onHover { if $0 && opened == nil { withAnimation(.snappy(duration: 0.2)) { selection = index } } }
            .onTapGesture { open(index) }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(game?.title ?? "Add games")
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { open(index) }
        } else {
            RoundedRectangle(cornerRadius: 18).fill(.primary.opacity(0.05))
        }
    }

    private var statusBar: some View {
        HStack {
            Label(gamepad.names.isEmpty ? "No controller connected" : gamepad.names.joined(separator: ", "), systemImage: "gamecontroller.fill")
                .frame(maxWidth: .infinity, alignment: .leading)
            HStack(spacing: 10) {
                if pages > 1 {
                    ForEach(0..<pages, id: \.self) { Circle().fill(.primary.opacity($0 == page ? 0.8 : 0.2)).frame(width: 9) }
                }
            }
            TimelineView(.everyMinute) { Text($0.date, format: .dateTime.hour().minute()) }
                .monospacedDigit()
                .frame(maxWidth: .infinity, alignment: .trailing)
        }
        .font(.system(size: 20, weight: .medium, design: .rounded))
        .foregroundStyle(.secondary)
        .padding(.horizontal, 48)
        .frame(height: 76)
        .background(.primary.opacity(0.05))
    }

    private func detail(_ game: Game) -> some View {
        ZStack {
            Tile(game: game, large: true).matchedGeometryEffect(id: game.id, in: zoom).ignoresSafeArea()
            VStack {
                Spacer()
                HStack(spacing: 28) {
                    choice("Back to Menu", focused: !playFocused, action: close)
                    choice("Play", focused: playFocused) { player.play(game) }
                }
                .padding(.bottom, 70)
            }
        }
    }

    private func choice(_ label: String, focused: Bool, action: @escaping () -> Void) -> some View {
        Text(label)
            .font(.system(size: 26, weight: .semibold, design: .rounded))
            .foregroundStyle(focused ? .black : .white)
            .frame(width: 270, height: 68)
            .background(focused ? AnyShapeStyle(.white) : AnyShapeStyle(.black.opacity(0.35)), in: Capsule())
            .scaleEffect(focused ? 1.06 : 1)
            .animation(.snappy(duration: 0.2), value: focused)
            .onHover { if $0 { playFocused = label == "Play" } }
            .onTapGesture(perform: action)
            .accessibilityAddTraits(.isButton)
            .accessibilityAction(.default, action)
    }

    private func runningScreen(_ game: Game) -> some View {
        VStack(spacing: 26) {
            Text(game.title).font(.system(size: 40, weight: .bold, design: .rounded))
            Text("To come back to the menu, hold both small middle buttons of the controller for a second.")
                .font(.system(size: 20, design: .rounded)).opacity(0.7)
            choice("Quit Game", focused: true, action: player.stop)
        }
        .multilineTextAlignment(.center)
        .foregroundStyle(.white)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(.black)
    }

    private func message(_ text: String) -> some View {
        VStack(spacing: 30) {
            Text(text).font(.system(size: 26, weight: .medium, design: .rounded)).multilineTextAlignment(.center)
            choice("OK", focused: true) { player.problem = nil }
        }
        .foregroundStyle(.white)
        .padding(50)
        .frame(maxWidth: 720)
        .background(Color(white: 0.12), in: RoundedRectangle(cornerRadius: 30))
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(.black.opacity(0.6))
    }
}

/// A game's picture: its disc's banner, or its title when there is none.
struct Tile: View {
    let game: Game
    var large = false

    var body: some View {
        GeometryReader { area in
            let tint = Color(nsColor: game.tint)
            ZStack {
                LinearGradient(colors: [tint.mix(with: .white, by: 0.18), tint.mix(with: .black, by: 0.4)], startPoint: .top, endPoint: .bottom)
                VStack(spacing: area.size.height * 0.07) {
                    if let banner = game.banner {
                        Image(nsImage: banner).resizable().interpolation(.high).aspectRatio(3, contentMode: .fit)
                            .clipShape(RoundedRectangle(cornerRadius: large ? 16 : 6))
                            .frame(width: area.size.width * (large ? 0.5 : 0.84))
                    }
                    if large || game.banner == nil {
                        Text(game.title)
                            .font(.system(size: large ? 52 : area.size.width * 0.095, weight: .bold, design: .rounded))
                            .multilineTextAlignment(.center)
                            .minimumScaleFactor(0.5)
                            .foregroundStyle(.white)
                            .shadow(radius: 3, y: 1)
                            .padding(.horizontal, area.size.width * 0.07)
                    }
                }
                .padding(.bottom, large ? 90 : 0)
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: large ? 0 : 18))
        .shadow(color: .black.opacity(0.25), radius: 6, y: 3)
    }
}

struct AddTile: View {
    let loading: Bool

    var body: some View {
        VStack(spacing: 10) {
            if loading { ProgressView() } else { Image(systemName: "plus").font(.system(size: 34, weight: .semibold)) }
            Text(loading ? "Looking for games" : "Add games").font(.system(size: 20, weight: .medium, design: .rounded))
        }
        .foregroundStyle(.secondary)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(.primary.opacity(0.07), in: RoundedRectangle(cornerRadius: 18))
    }
}

extension Color {
    static let menuTop = adaptive(light: 0xF6FAFB, dark: 0x0F3145)
    static let menuBottom = adaptive(light: 0xD5E5EA, dark: 0x061822)
    static let menuFocus = adaptive(light: 0x12A594, dark: 0x5FE0D0)

    private static func adaptive(light: Int, dark: Int) -> Color {
        Color(nsColor: NSColor(name: nil) { appearance in
            let rgb = appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua ? dark : light
            return NSColor(srgbRed: CGFloat(rgb >> 16) / 255, green: CGFloat(rgb >> 8 & 255) / 255, blue: CGFloat(rgb & 255) / 255, alpha: 1)
        })
    }
}
