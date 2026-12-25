# Mako for macOS, beta

Your GameCube and Wii games on your Mac, with a console menu and a controller. A first beta: expect rough edges.

## You need

- A Mac with Apple silicon (M1 or later) and macOS 15 or later.
- Dolphin, a free app that runs the games: https://dolphin-emu.org/download/
- Copies of games you own, as .iso, .gcm, .rvz or .wbfs files. No game comes with Mako.
- A controller. The PS5 one is the best tested.

## Install

1. Install Dolphin and open it once.
2. Drag Mako into Applications.
3. Open Mako. macOS blocks it the first time, because this beta is not signed with an Apple developer account. Go to System Settings > Privacy & Security, scroll down, and click "Open Anyway" next to Mako.
4. Choose the folder with your games. The covers come by themselves, with an Internet connection.
5. Pair your controller in System Settings > Bluetooth. On the PS5 one, hold Create and the PS button until it flashes.

To leave a game, hold the two small middle buttons for a second, or press Cmd-Q.

## Good to know

- In this beta, every game runs with Dolphin. Translated games, the project's experiment, are not included yet.
- Wii games that need a Wii Remote must first be set up in Dolphin. GameCube games, and Wii games that accept a GameCube controller, work straight away.
- Saves are Dolphin's own, in their usual place.
- To find covers, Mako sends the games' disc IDs to GameTDB and reads a list on GitHub. Nothing else leaves your Mac.
