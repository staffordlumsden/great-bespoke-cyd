import AppKit
import Foundation

@MainActor
final class StatusWindowController: NSWindowController {
    private let statusDot = NSView()
    private let statusLabel = NSTextField(labelWithString: "Starting…")
    private let versionLabel = NSTextField(labelWithString: "")
    private let subtitleLabel = NSTextField(labelWithString: "")

    private let timeValue = NSTextField(labelWithString: "—")
    private let profileValue = NSTextField(labelWithString: "—")
    private let lastFuncValue = NSTextField(labelWithString: "—")
    private let lastResultValue = NSTextField(labelWithString: "—")
    private let metricsValue = NSTextField(labelWithString: "0 · —")
    private let configHintLabel = NSTextField(labelWithString: "")

    private let portPopup = NSPopUpButton(frame: .zero, pullsDown: false)
    private let refreshPortsButton = NSButton()
    private let configButton = NSButton()
    private let reloadButton = NSButton()
    private let toggleButton = NSButton()

    private var timer: Timer?
    private var latestSnapshot = DeckSnapshot.initial()
    private var isRunning = false
    private let timeFormatter: DateFormatter = {
        let df = DateFormatter()
        df.dateFormat = "HH:mm:ss"
        return df
    }()

    var onToggleRun: (() -> Void)?
    var onSelectPort: ((String) -> Void)?
    var onRefreshPorts: (() -> Void)?
    var onOpenConfig: (() -> Void)?
    var onReloadConfig: (() -> Void)?

    convenience init() {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 372, height: 306),
            styleMask: [.titled, .closable, .miniaturizable],
            backing: .buffered,
            defer: false
        )
        window.title = "Deck Micro"
        window.isReleasedWhenClosed = false
        window.center()
        self.init(window: window)
        buildUI()
        startClock()
    }

    deinit {
        timer?.invalidate()
    }

    private func buildUI() {
        guard let contentView = window?.contentView else { return }

        let root = NSStackView()
        root.orientation = .vertical
        root.alignment = .leading
        root.spacing = 12
        root.edgeInsets = NSEdgeInsets(top: 16, left: 18, bottom: 16, right: 18)
        root.translatesAutoresizingMaskIntoConstraints = false
        contentView.addSubview(root)

        NSLayoutConstraint.activate([
            root.topAnchor.constraint(equalTo: contentView.topAnchor),
            root.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
            root.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),
            root.bottomAnchor.constraint(equalTo: contentView.bottomAnchor),
        ])

        // Header
        let headerRow = NSStackView()
        headerRow.orientation = .horizontal
        headerRow.alignment = .centerY
        headerRow.spacing = 8
        headerRow.translatesAutoresizingMaskIntoConstraints = false

        statusDot.wantsLayer = true
        statusDot.layer?.cornerRadius = 5.5
        statusDot.layer?.backgroundColor = NSColor.systemGray.cgColor
        statusDot.translatesAutoresizingMaskIntoConstraints = false
        NSLayoutConstraint.activate([
            statusDot.widthAnchor.constraint(equalToConstant: 11),
            statusDot.heightAnchor.constraint(equalToConstant: 11),
        ])

        statusLabel.font = .systemFont(ofSize: 16, weight: .semibold)
        statusLabel.textColor = .labelColor

        let headerSpacer = NSView()
        headerSpacer.setContentHuggingPriority(.defaultLow, for: .horizontal)

        versionLabel.font = .monospacedSystemFont(ofSize: 11, weight: .medium)
        versionLabel.textColor = .secondaryLabelColor
        versionLabel.alignment = .right

        headerRow.addArrangedSubview(statusDot)
        headerRow.addArrangedSubview(statusLabel)
        headerRow.addArrangedSubview(headerSpacer)
        headerRow.addArrangedSubview(versionLabel)

        subtitleLabel.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        subtitleLabel.textColor = .secondaryLabelColor
        subtitleLabel.lineBreakMode = .byTruncatingMiddle

        let headerBlock = NSStackView(views: [headerRow, subtitleLabel])
        headerBlock.orientation = .vertical
        headerBlock.alignment = .leading
        headerBlock.spacing = 3
        headerBlock.translatesAutoresizingMaskIntoConstraints = false

        // Card with key/value rows
        let card = NSBox()
        card.boxType = .custom
        card.cornerRadius = 10
        card.borderWidth = 1
        card.borderColor = .separatorColor
        card.fillColor = .controlBackgroundColor
        card.contentViewMargins = NSSize(width: 12, height: 10)
        card.translatesAutoresizingMaskIntoConstraints = false

        let grid = NSGridView(views: [
            [makeKey("Time connected"), configureValue(timeValue, monospaced: true)],
            [makeKey("Profile"), configureValue(profileValue, monospaced: true)],
            [makeKey("Last function"), configureValue(lastFuncValue, monospaced: true)],
            [makeKey("Last result"), configureValue(lastResultValue, monospaced: false)],
            [makeKey("Actions / Ping"), configureValue(metricsValue, monospaced: true)],
        ])
        grid.rowSpacing = 7
        grid.columnSpacing = 12
        grid.column(at: 0).xPlacement = .leading
        grid.column(at: 1).xPlacement = .trailing
        grid.translatesAutoresizingMaskIntoConstraints = false

        if let cardContent = card.contentView {
            cardContent.addSubview(grid)
            NSLayoutConstraint.activate([
                grid.topAnchor.constraint(equalTo: cardContent.topAnchor),
                grid.leadingAnchor.constraint(equalTo: cardContent.leadingAnchor),
                grid.trailingAnchor.constraint(equalTo: cardContent.trailingAnchor),
                grid.bottomAnchor.constraint(equalTo: cardContent.bottomAnchor),
            ])
        }

        // Port selector row
        let portRow = NSStackView()
        portRow.orientation = .horizontal
        portRow.alignment = .centerY
        portRow.spacing = 6
        portRow.translatesAutoresizingMaskIntoConstraints = false

        let portLabel = makeKey("Port")
        portLabel.setContentHuggingPriority(.required, for: .horizontal)

        portPopup.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        portPopup.controlSize = .small
        portPopup.target = self
        portPopup.action = #selector(portChanged(_:))
        portPopup.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)

        refreshPortsButton.bezelStyle = .rounded
        refreshPortsButton.controlSize = .small
        if let symbol = NSImage(systemSymbolName: "arrow.clockwise", accessibilityDescription: "Rescan serial ports") {
            refreshPortsButton.image = symbol
        } else {
            refreshPortsButton.title = "↻"
        }
        refreshPortsButton.toolTip = "Rescan serial ports"
        refreshPortsButton.target = self
        refreshPortsButton.action = #selector(refreshPortsClicked(_:))

        portRow.addArrangedSubview(portLabel)
        portRow.addArrangedSubview(portPopup)
        portRow.addArrangedSubview(refreshPortsButton)

        // Subtle config status note
        configHintLabel.font = .systemFont(ofSize: 10.5, weight: .regular)
        configHintLabel.textColor = .tertiaryLabelColor
        configHintLabel.lineBreakMode = .byTruncatingMiddle

        // Action row
        let footerRow = NSStackView()
        footerRow.orientation = .horizontal
        footerRow.alignment = .centerY
        footerRow.spacing = 8
        footerRow.translatesAutoresizingMaskIntoConstraints = false

        configButton.title = "Config…"
        configButton.bezelStyle = .rounded
        configButton.target = self
        configButton.action = #selector(openConfigClicked(_:))

        reloadButton.title = "Reload"
        reloadButton.bezelStyle = .rounded
        reloadButton.target = self
        reloadButton.action = #selector(reloadConfigClicked(_:))

        let footerSpacer = NSView()
        footerSpacer.setContentHuggingPriority(.defaultLow, for: .horizontal)

        toggleButton.title = "Stop"
        toggleButton.bezelStyle = .rounded
        toggleButton.keyEquivalent = ""
        toggleButton.bezelColor = .systemRed
        toggleButton.font = .systemFont(ofSize: 13, weight: .semibold)
        toggleButton.target = self
        toggleButton.action = #selector(toggleClicked(_:))
        NSLayoutConstraint.activate([
            toggleButton.widthAnchor.constraint(greaterThanOrEqualToConstant: 86),
        ])

        footerRow.addArrangedSubview(configButton)
        footerRow.addArrangedSubview(reloadButton)
        footerRow.addArrangedSubview(footerSpacer)
        footerRow.addArrangedSubview(toggleButton)

        root.addArrangedSubview(headerBlock)
        root.addArrangedSubview(card)
        root.addArrangedSubview(portRow)
        root.addArrangedSubview(configHintLabel)
        root.addArrangedSubview(footerRow)

        NSLayoutConstraint.activate([
            headerBlock.widthAnchor.constraint(equalTo: root.widthAnchor, constant: -36),
            headerRow.widthAnchor.constraint(equalTo: headerBlock.widthAnchor),
            subtitleLabel.widthAnchor.constraint(equalTo: headerBlock.widthAnchor),
            card.widthAnchor.constraint(equalTo: root.widthAnchor, constant: -36),
            portRow.widthAnchor.constraint(equalTo: root.widthAnchor, constant: -36),
            configHintLabel.widthAnchor.constraint(equalTo: root.widthAnchor, constant: -36),
            footerRow.widthAnchor.constraint(equalTo: root.widthAnchor, constant: -36),
        ])
    }

    private func makeKey(_ title: String) -> NSTextField {
        let label = NSTextField(labelWithString: title)
        label.font = .systemFont(ofSize: 12, weight: .medium)
        label.textColor = .secondaryLabelColor
        return label
    }

    private func configureValue(_ label: NSTextField, monospaced: Bool) -> NSTextField {
        label.font = monospaced
            ? .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
            : .systemFont(ofSize: 12, weight: .medium)
        label.textColor = .labelColor
        label.alignment = .right
        label.lineBreakMode = .byTruncatingMiddle
        label.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        return label
    }

    private func startClock() {
        timer = Timer.scheduledTimer(withTimeInterval: 1.0, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.refreshElapsed()
            }
        }
    }

    func updatePorts(_ ports: [String], selected: String?) {
        portPopup.removeAllItems()
        if ports.isEmpty {
            portPopup.addItem(withTitle: "No USB serial port found")
            portPopup.isEnabled = false
            return
        }
        portPopup.isEnabled = true
        for port in ports {
            portPopup.addItem(withTitle: port)
        }
        if let selected, let idx = ports.firstIndex(of: selected) {
            portPopup.selectItem(at: idx)
        }
    }

    func apply(snapshot: DeckSnapshot, running: Bool) {
        latestSnapshot = snapshot
        isRunning = running

        statusLabel.stringValue = snapshot.state.rawValue
        statusDot.layer?.backgroundColor = color(for: snapshot.state).cgColor

        if !snapshot.appVersion.isEmpty {
            versionLabel.stringValue = "Deck \(snapshot.appVersion)"
        } else {
            versionLabel.stringValue = ""
        }

        if !snapshot.port.isEmpty {
            subtitleLabel.stringValue = "\(snapshot.port) · \(snapshot.baud) baud"
        } else if !snapshot.detail.isEmpty {
            subtitleLabel.stringValue = snapshot.detail
        } else {
            subtitleLabel.stringValue = "No serial port selected"
        }

        profileValue.stringValue = snapshot.activeProfile.isEmpty ? "—" : snapshot.activeProfile

        if !snapshot.lastActionID.isEmpty {
            lastFuncValue.stringValue = snapshot.lastActionID
            lastFuncValue.toolTip = snapshot.lastActionID
            let stamp = snapshot.lastActionAt.map { timeFormatter.string(from: $0) } ?? ""
            if let ok = snapshot.lastActionOK {
                if ok {
                    lastResultValue.stringValue = stamp.isEmpty ? "OK" : "OK · \(stamp)"
                    lastResultValue.textColor = .systemGreen
                } else {
                    let err = snapshot.lastActionError.isEmpty ? "error" : snapshot.lastActionError
                    lastResultValue.stringValue = stamp.isEmpty ? "ERR (\(err))" : "ERR (\(err)) · \(stamp)"
                    lastResultValue.textColor = .systemRed
                }
            } else {
                lastResultValue.stringValue = stamp.isEmpty ? "Running…" : "Running · \(stamp)"
                lastResultValue.textColor = .systemOrange
            }
        } else {
            lastFuncValue.stringValue = "—"
            lastFuncValue.toolTip = nil
            lastResultValue.stringValue = "—"
            lastResultValue.textColor = .labelColor
        }

        let rttText = snapshot.lastRTTms.map { "\($0) ms" } ?? "—"
        metricsValue.stringValue = "\(snapshot.actionCount) · \(rttText)"

        if !snapshot.detail.isEmpty && snapshot.state != .connected {
            configHintLabel.stringValue = snapshot.detail
            configHintLabel.textColor = snapshot.state == .reconnecting ? .systemOrange : .secondaryLabelColor
        } else if let warning = snapshot.configWarning, !warning.isEmpty {
            configHintLabel.stringValue = warning
            configHintLabel.textColor = .systemOrange
        } else if !snapshot.configSource.isEmpty {
            configHintLabel.stringValue = "Config: \(snapshot.configSource)"
            configHintLabel.textColor = .tertiaryLabelColor
            configHintLabel.toolTip = snapshot.configSource
        } else {
            configHintLabel.stringValue = "Config: built-in defaults (click Config… to customise)"
            configHintLabel.textColor = .tertiaryLabelColor
        }

        if running {
            toggleButton.title = "Stop"
            toggleButton.bezelColor = .systemRed
        } else {
            toggleButton.title = "Start"
            toggleButton.bezelColor = .controlAccentColor
        }

        refreshElapsed()
    }

    private func refreshElapsed() {
        guard latestSnapshot.state == .connected, let connectedAt = latestSnapshot.connectedAt else {
            timeValue.stringValue = "—"
            return
        }
        let secs = max(0, Int(Date().timeIntervalSince(connectedAt)))
        let h = secs / 3600
        let m = (secs % 3600) / 60
        let s = secs % 60
        timeValue.stringValue = String(format: "%02d:%02d:%02d", h, m, s)
    }

    private func color(for state: DeckConnectionState) -> NSColor {
        switch state {
        case .connected:
            return .systemGreen
        case .waitingForCYD, .connecting:
            return .systemOrange
        case .reconnecting:
            return .systemYellow
        case .stopped, .noPort:
            return .systemGray
        }
    }

    @objc private func toggleClicked(_ sender: Any?) {
        onToggleRun?()
    }

    @objc private func portChanged(_ sender: Any?) {
        guard let title = portPopup.selectedItem?.title, title.hasPrefix("/dev/") else { return }
        onSelectPort?(title)
    }

    @objc private func refreshPortsClicked(_ sender: Any?) {
        onRefreshPorts?()
    }

    @objc private func openConfigClicked(_ sender: Any?) {
        onOpenConfig?()
    }

    @objc private func reloadConfigClicked(_ sender: Any?) {
        onReloadConfig?()
    }
}
