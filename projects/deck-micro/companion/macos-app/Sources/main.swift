import AppKit
import Foundation

@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate {
    private let client = DeckClient()
    private var windowController: StatusWindowController?
    private var availablePorts: [String] = []
    private var selectedPort: String?
    private var loadedConfig: DeckConfig!
    private var configSource: String = ""
    private var configWarning: String?
    private var isRunning = false
    private let portDefaultsKey = "DeckMicro.SelectedPort"

    func applicationDidFinishLaunching(_ notification: Notification) {
        buildMenus()

        let wc = StatusWindowController()
        windowController = wc

        wc.onToggleRun = { [weak self] in self?.toggleRun() }
        wc.onSelectPort = { [weak self] port in self?.selectPort(port) }
        wc.onRefreshPorts = { [weak self] in self?.rescanPorts(autoConnectIfStopped: false) }
        wc.onOpenConfig = { [weak self] in self?.openConfig() }
        wc.onReloadConfig = { [weak self] in self?.reloadConfig() }

        client.onSnapshot = { [weak self] snapshot in
            guard let self else { return }
            self.windowController?.apply(snapshot: snapshot, running: self.isRunning)
        }

        reloadConfigData()
        rescanPorts(autoConnectIfStopped: false)

        wc.showWindow(nil)
        NSApp.activate(ignoringOtherApps: true)

        startClient()
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        true
    }

    func applicationWillTerminate(_ notification: Notification) {
        client.stop()
    }

    private func buildMenus() {
        let mainMenu = NSMenu()

        // App menu
        let appMenuItem = NSMenuItem()
        let appMenu = NSMenu()
        appMenu.addItem(withTitle: "About Deck Micro", action: #selector(showAbout), keyEquivalent: "")
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Open Config…", action: #selector(menuOpenConfig), keyEquivalent: ",")
        appMenu.addItem(withTitle: "Reload Config", action: #selector(menuReloadConfig), keyEquivalent: "r")
        appMenu.addItem(withTitle: "Stop / Start Connection", action: #selector(menuToggleRun), keyEquivalent: ".")
        appMenu.addItem(.separator())
        appMenu.addItem(withTitle: "Quit Deck Micro", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        appMenuItem.submenu = appMenu
        mainMenu.addItem(appMenuItem)

        NSApp.mainMenu = mainMenu
    }

    private func reloadConfigData() {
        let loaded = DeckConfig.load()
        loadedConfig = loaded.config
        configSource = loaded.sourceURL?.path ?? ""
        configWarning = loaded.warning
    }

    private func rescanPorts(autoConnectIfStopped: Bool) {
        availablePorts = SerialPort.discoverPorts()
        let saved = UserDefaults.standard.string(forKey: portDefaultsKey)
        if let selectedPort, availablePorts.contains(selectedPort) {
            // keep current selection
        } else if let saved, availablePorts.contains(saved) {
            selectedPort = saved
        } else {
            selectedPort = availablePorts.first
        }
        windowController?.updatePorts(availablePorts, selected: selectedPort)
        if autoConnectIfStopped && !isRunning && selectedPort != nil {
            startClient()
        }
    }

    private func selectPort(_ port: String) {
        selectedPort = port
        UserDefaults.standard.set(port, forKey: portDefaultsKey)
        if isRunning {
            startClient()
        } else {
            var snap = DeckSnapshot.initial()
            snap.state = .stopped
            snap.port = port
            snap.baud = loadedConfig.resolvedBaud
            snap.configSource = configSource
            snap.configWarning = configWarning
            snap.detail = "Stopped"
            windowController?.apply(snapshot: snap, running: false)
        }
    }

    private func startClient() {
        rescanPorts(autoConnectIfStopped: false)
        guard let port = selectedPort else {
            isRunning = false
            var snap = DeckSnapshot.initial()
            snap.state = .noPort
            snap.baud = loadedConfig.resolvedBaud
            snap.configSource = configSource
            snap.configWarning = configWarning
            snap.detail = "Plug in the CYD via USB and click Rescan"
            windowController?.apply(snapshot: snap, running: false)
            return
        }
        isRunning = true
        client.start(
            port: port,
            config: loadedConfig,
            configSource: configSource,
            configWarning: configWarning
        )
    }

    private func stopClient() {
        isRunning = false
        client.stop()
    }

    private func toggleRun() {
        if isRunning {
            stopClient()
        } else {
            startClient()
        }
    }

    private func reloadConfig() {
        reloadConfigData()
        client.updateConfig(
            loadedConfig,
            configSource: configSource,
            configWarning: configWarning
        )
    }

    private func openConfig() {
        do {
            let url = try DeckConfig.ensureEditableConfigFile()
            reloadConfig()
            NSWorkspace.shared.open(url)
        } catch {
            let alert = NSAlert()
            alert.messageText = "Could not open config"
            alert.informativeText = error.localizedDescription
            alert.runModal()
        }
    }

    @objc private func showAbout() {
        let alert = NSAlert()
        alert.messageText = "Deck Micro"
        alert.informativeText = "Native USB-Serial companion for Great Bespoke CYD Deck Micro.\n\nOpens serial ports with DTR/RTS disabled and executes only allow-listed actions from deck-config.json."
        alert.runModal()
    }

    @objc private func menuOpenConfig() { openConfig() }
    @objc private func menuReloadConfig() { reloadConfig() }
    @objc private func menuToggleRun() { toggleRun() }
}

MainActor.assumeIsolated {
    let app = NSApplication.shared
    app.setActivationPolicy(.regular)
    let delegate = AppDelegate()
    app.delegate = delegate
    app.run()
}
