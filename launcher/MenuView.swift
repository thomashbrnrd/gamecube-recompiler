import SwiftUI

/// The grid of games, the page of the chosen one, and what shows behind a running game.
struct MenuView: View {
    @ObservedObject var library: Library
    @StateObject private var player = Player()
    @StateObject private var gamepad = Gamepad()
    @State private var selection = 0
    @State private var opened: Game?
    @State private var playFocused = true
    @State private var barFocus: BarButton?  // nil: the grid has the focus
    @State private var settingsOpen = false
    @State private var settingFocus = 0
    @AppStorage("appearance") private var appearance = "Light"
    @AppStorage("windowed") private var windowed = false
    @Namespace private var zoom

    private enum BarButton { case settings, quit }

    private static let columns = 4, rows = 3, perPage = columns * rows

    private var count: Int { library.games.count + 1 }  // the last tile adds games
    private var page: Int { selection / Self.perPage }
    private var pages: Int { (count + Self.perPage - 1) / Self.perPage }

    var body: some View {
        ZStack {
            Backdrop()
            VStack(spacing: 0) {
                grid
                statusBar
            }
            .accessibilityHidden(opened != nil || settingsOpen || player.playing != nil)
            if let opened { detail(opened).zIndex(1) }
            if settingsOpen { settingsScreen.zIndex(1) }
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
        } else if settingsOpen {
            switch action {
            case .up: settingFocus = max(settingFocus - 1, 0)
            case .down: settingFocus = min(settingFocus + 1, settings.count - 1)
            case .confirm: settings[settingFocus].action()
            case .back: showSettings(false)
            default: break
            }
        } else if let button = barFocus {
            switch action {
            case .left: barFocus = .settings
            case .right: barFocus = .quit
            case .up, .back: barFocus = nil
            case .confirm: press(button)
            case .down: break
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
        let target = x / Self.columns * Self.perPage + y * Self.columns + x % Self.columns
        if dy > 0 && (y == Self.rows || target >= count) {  // below the last game, the bar
            barFocus = slot % Self.columns < Self.columns / 2 ? .settings : .quit
            return
        }
        guard x >= 0, x < pages * Self.columns, y >= 0, target < count || x / Self.columns != page else { return }
        withAnimation(.snappy(duration: 0.25)) { selection = min(target, count - 1) }
    }

    private func open(_ index: Int) {
        selection = index
        guard index < library.games.count else { return library.addFolder() }
        playFocused = true
        withAnimation(.spring(duration: 0.4)) { opened = library.games[index] }
    }

    private func press(_ button: BarButton) {
        if button == .quit { NSApp.terminate(nil) } else { showSettings(true) }
    }

    private func showSettings(_ shown: Bool) {
        settingFocus = 0
        withAnimation(.snappy(duration: 0.25)) { settingsOpen = shown }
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
            .overlay(alignment: .leading) { if page > 0 { arrow(to: page - 1) } }
            .overlay(alignment: .trailing) { if page < pages - 1 { arrow(to: page + 1) } }
        }
    }

    private func arrow(to target: Int) -> some View {
        Image(systemName: target > page ? "arrowtriangle.right.fill" : "arrowtriangle.left.fill")
            .font(.system(size: 38))
            .foregroundStyle(Color.menuFocus.opacity(0.75))
            .frame(width: 70, height: 160)
            .contentShape(Rectangle())
            .onTapGesture { withAnimation(.snappy(duration: 0.25)) { selection = min(target * Self.perPage, count - 1) } }
            .accessibilityHidden(true)  // the games of the next page are one step to the right
    }

    @ViewBuilder private func slot(_ index: Int) -> some View {
        if index < count {
            let game = index < library.games.count ? library.games[index] : nil
            let focused = index == selection && barFocus == nil
            Group {
                if let game {
                    if opened?.id == game.id { Color.clear } else { Tile(game: game).matchedGeometryEffect(id: game.id, in: zoom) }
                } else {
                    AddTile(loading: library.loading)
                }
            }
            .overlay { RoundedRectangle(cornerRadius: 26).inset(by: -5).stroke(Color.menuFocus, lineWidth: focused ? 5 : 0) }
            .scaleEffect(focused ? 1.05 : 1)
            .zIndex(focused ? 1 : 0)
            .contentShape(Rectangle())
            .onHover { if $0 && opened == nil { withAnimation(.snappy(duration: 0.2)) { (selection, barFocus) = (index, nil) } } }
            .onTapGesture { open(index) }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(game?.title ?? "Add games")
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { open(index) }
        } else {
            EmptySlot()
        }
    }

    private var statusBar: some View {
        HStack {
            HStack(spacing: 24) {
                barButton(.settings, icon: "gearshape.fill", label: "Settings")
                Label(gamepad.names.isEmpty ? "No controller" : gamepad.names.joined(separator: ", "), systemImage: "gamecontroller.fill")
                    .font(.system(size: 17, weight: .medium, design: .rounded))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            VStack(spacing: 0) {  // the time in the hollow of the bar, the date on it
                TimelineView(.everyMinute) { now in
                    Text(now.date, format: .dateTime.hour().minute())
                        .font(.system(size: 50, weight: .medium, design: .rounded)).monospacedDigit().frame(height: 74)
                    Text(now.date, format: .dateTime.weekday().day().month())
                        .font(.system(size: 25, weight: .semibold, design: .rounded)).padding(.top, 16)
                }
                Spacer(minLength: 0)
            }
            barButton(.quit, icon: "power", label: "Quit").frame(maxWidth: .infinity, alignment: .trailing)
        }
        .foregroundStyle(.secondary)
        .padding(.horizontal, 44)
        .frame(height: 170)
        .background {
            BarShape().fill(LinearGradient(colors: [.barTop, .barBottom], startPoint: .top, endPoint: .bottom))
                .shadow(color: .black.opacity(0.18), radius: 8, y: -2)
            BarShape(closed: false).stroke(Color.menuFocus, lineWidth: 3)
        }
    }

    private func barButton(_ button: BarButton, icon: String, label: String) -> some View {
        let focused = barFocus == button
        return Image(systemName: icon)
            .font(.system(size: 32, weight: .semibold))
            .foregroundStyle(focused ? Color.menuFocus : .secondary)
            .frame(width: 96, height: 96)
            .background(LinearGradient(colors: [.slotTop, .slotBottom], startPoint: .top, endPoint: .bottom), in: Circle())
            .shadow(color: .black.opacity(0.2), radius: 4, y: 2)
            .overlay { Circle().stroke(Color.menuFocus.opacity(focused ? 1 : 0.7), lineWidth: focused ? 6 : 3) }
            .scaleEffect(focused ? 1.08 : 1)
            .animation(.snappy(duration: 0.2), value: focused)
            .contentShape(Circle())
            .onHover { barFocus = $0 ? button : nil }
            .onTapGesture { press(button) }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(label)
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { press(button) }
    }

    private struct Setting {
        let label: String, value: String, action: () -> Void
    }

    private var settings: [Setting] {
        let folders = library.folders.map { ($0 as NSString).abbreviatingWithTildeInPath }.joined(separator: ", ")
        return [
            Setting(label: "Add a games folder", value: folders, action: library.addFolder),
            Setting(label: "Look for new games", value: library.loading ? "Looking…" : "\(library.games.count) games", action: library.reload),
            Setting(label: "Download the pictures again", value: "") {
                Artwork.forget()
                library.reload()
            },
            Setting(label: "Appearance", value: appearance) {
                appearance = ["Automatic": "Light", "Light": "Dark"][appearance] ?? "Automatic"
                Delegate.applyAppearance()
            },
            Setting(label: "Full screen", value: windowed ? "Off" : "On") {
                windowed.toggle()
                NSApp.mainWindow?.toggleFullScreen(nil)
            },
            Setting(label: "Back to Menu", value: "") { showSettings(false) },
        ]
    }

    private var settingsScreen: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Settings").font(.system(size: 40, weight: .bold, design: .rounded)).padding(.bottom, 14)
            ForEach(Array(settings.enumerated()), id: \.offset) { index, setting in
                HStack {
                    Text(setting.label).fontWeight(.semibold)
                    Spacer()
                    Text(setting.value).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                }
                .font(.system(size: 22, design: .rounded))
                .padding(.horizontal, 28)
                .frame(height: 66)
                .background(.primary.opacity(0.07), in: RoundedRectangle(cornerRadius: 16))
                .overlay { RoundedRectangle(cornerRadius: 16).stroke(Color.menuFocus, lineWidth: index == settingFocus ? 4 : 0) }
                .contentShape(Rectangle())
                .onHover { if $0 { settingFocus = index } }
                .onTapGesture(perform: setting.action)
                .accessibilityElement(children: .combine)
                .accessibilityAddTraits(.isButton)
                .accessibilityAction(.default, setting.action)
            }
        }
        .frame(maxWidth: 780)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background { Backdrop() }
        .transition(.opacity)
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

/// A game's picture: its logo on its cover's illustration; failing that its disc's banner, or its title.
struct Tile: View {
    let game: Game
    var large = false

    var body: some View {
        GeometryReader { area in
            ZStack {
                background.frame(width: area.size.width, height: area.size.height).clipped()
                VStack(spacing: area.size.height * 0.07) {
                    if let logo = game.art.logo {
                        Image(nsImage: logo).resizable().interpolation(.high).scaledToFit()
                            .frame(width: area.size.width * (large ? 0.42 : 0.78), height: area.size.height * (large ? 0.45 : 0.68))
                            .shadow(color: .black.opacity(0.8), radius: 8)
                    } else if let banner = game.banner {
                        Image(nsImage: banner).resizable().interpolation(.high).aspectRatio(3, contentMode: .fit)
                            .clipShape(RoundedRectangle(cornerRadius: large ? 16 : 6))
                            .frame(width: area.size.width * (large ? 0.5 : 0.84))
                    }
                    if game.art.logo == nil && (large || game.banner == nil) {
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
        .clipShape(RoundedRectangle(cornerRadius: large ? 0 : 26))
        .overlay { if !large { RoundedRectangle(cornerRadius: 26).strokeBorder(Color.slotEdge, lineWidth: 3) } }
        .shadow(color: .black.opacity(0.25), radius: 6, y: 3)
    }

    @ViewBuilder private var background: some View {
        if let illustration = game.art.illustration {
            Image(nsImage: illustration).resizable().interpolation(.high).scaledToFill()
                .blur(radius: large ? 14 : 0, opaque: true)  // too small for a whole screen
                .overlay(.black.opacity(large ? 0.35 : 0.2))
        } else {
            let tint = Color(nsColor: game.tint)
            LinearGradient(colors: [tint.mix(with: .white, by: 0.18), tint.mix(with: .black, by: 0.4)], startPoint: .top, endPoint: .bottom)
        }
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
        .background { EmptySlot() }
    }
}

struct EmptySlot: View {
    var body: some View {
        RoundedRectangle(cornerRadius: 26)
            .fill(LinearGradient(colors: [.slotTop, .slotBottom], startPoint: .top, endPoint: .bottom))
            .strokeBorder(Color.slotEdge, lineWidth: 3)
    }
}

/// Fine horizontal lines, as on a television.
struct Backdrop: View {
    var body: some View {
        LinearGradient(colors: [.menuTop, .menuBottom], startPoint: .top, endPoint: .bottom)
            .overlay {
                Canvas { canvas, size in
                    var lines = Path()
                    for y in stride(from: 0, to: size.height, by: 5) { lines.addRect(CGRect(x: 0, y: y, width: size.width, height: 2)) }
                    canvas.fill(lines, with: .color(.primary.opacity(0.035)))
                }
            }
            .ignoresSafeArea()
    }
}

/// The bar at the bottom: high at both ends, for its buttons, and hollow in the middle.
struct BarShape: Shape {
    var closed = true

    func path(in area: CGRect) -> Path {
        let hollow = area.minY + 76, bend = area.width * 0.09
        let left = area.width * 0.24, right = area.width * 0.76
        var path = Path()
        path.move(to: CGPoint(x: area.minX, y: area.minY))
        path.addLine(to: CGPoint(x: left, y: area.minY))
        path.addCurve(to: CGPoint(x: left + 2 * bend, y: hollow), control1: CGPoint(x: left + bend, y: area.minY), control2: CGPoint(x: left + bend, y: hollow))
        path.addLine(to: CGPoint(x: right - 2 * bend, y: hollow))
        path.addCurve(to: CGPoint(x: right, y: area.minY), control1: CGPoint(x: right - bend, y: hollow), control2: CGPoint(x: right - bend, y: area.minY))
        path.addLine(to: CGPoint(x: area.maxX, y: area.minY))
        if closed {
            path.addLine(to: CGPoint(x: area.maxX, y: area.maxY))
            path.addLine(to: CGPoint(x: area.minX, y: area.maxY))
            path.closeSubpath()
        }
        return path
    }
}

extension Color {
    static let menuTop = adaptive(light: 0xFFFFFF, dark: 0x2B2E33)
    static let menuBottom = adaptive(light: 0xE9EBED, dark: 0x1B1D21)
    static let menuFocus = adaptive(light: 0x35B8E6, dark: 0x4CC8F2)
    static let barTop = adaptive(light: 0xDFE1E5, dark: 0x3A3E45)
    static let barBottom = adaptive(light: 0xC3C6CC, dark: 0x24272C)
    static let slotTop = adaptive(light: 0xF7F8F9, dark: 0x3A3D43)
    static let slotBottom = adaptive(light: 0xDCDEE1, dark: 0x2C2F34)
    static let slotEdge = adaptive(light: 0xB9BDC3, dark: 0x565B63)

    private static func adaptive(light: Int, dark: Int) -> Color {
        Color(nsColor: NSColor(name: nil) { appearance in
            let rgb = appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua ? dark : light
            return NSColor(srgbRed: CGFloat(rgb >> 16) / 255, green: CGFloat(rgb >> 8 & 255) / 255, blue: CGFloat(rgb & 255) / 255, alpha: 1)
        })
    }
}
