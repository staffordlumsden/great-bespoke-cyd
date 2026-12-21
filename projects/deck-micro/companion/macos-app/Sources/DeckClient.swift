import Darwin
import Foundation

enum DeckConnectionState: String {
    case stopped = "Stopped"
    case noPort = "No Serial Port"
    case connecting = "Connecting…"
    case waitingForCYD = "Waiting for CYD"
    case connected = "Connected"
    case reconnecting = "Reconnecting…"
}

struct DeckSnapshot {
    var state: DeckConnectionState
    var port: String
    var baud: Int
    var appVersion: String
    var activeProfile: String
    var connectedAt: Date?
    var lastActionID: String
    var lastActionOK: Bool?
    var lastActionError: String
    var lastActionAt: Date?
    var actionCount: Int
    var lastRTTms: Int?
    var configSource: String
    var configWarning: String?
    var detail: String

    static func initial() -> DeckSnapshot {
        DeckSnapshot(
            state: .stopped,
            port: "",
            baud: 115200,
            appVersion: "",
            activeProfile: "",
            connectedAt: nil,
            lastActionID: "",
            lastActionOK: nil,
            lastActionError: "",
            lastActionAt: nil,
            actionCount: 0,
            lastRTTms: nil,
            configSource: "",
            configWarning: nil,
            detail: ""
        )
    }
}

final class DeckClient {
    private static let protoVersion = 1
    private static let maxLineLen = 1024
    private static let pingInterval: TimeInterval = 10.0
    private static let helloRetryInterval: TimeInterval = 3.0
    private static let linkTimeout: TimeInterval = 30.0
    private static let reconnectDelay: TimeInterval = 2.0

    var onSnapshot: ((DeckSnapshot) -> Void)?

    private let stateLock = NSLock()
    private let writeLock = NSLock()
    private let actionQueue = DispatchQueue(label: "au.bespoke.cyd.deckmicro.actions", qos: .userInitiated)
    private let workerQueue = DispatchQueue(label: "au.bespoke.cyd.deckmicro.serial", qos: .utility)

    private var generation: UInt64 = 0
    private var activeStopFlag = false
    private var wakePipe: [Int32] = [-1, -1]
    private var activeSerial: SerialPort?
    private var currentConfig = DeckConfig.load().config
    private var snapshot = DeckSnapshot.initial()
    private var lastPingTS: Int64 = 0
    private var lastPingSentAt: Date?

    func start(port: String, config: DeckConfig, configSource: String, configWarning: String?) {
        stopInternal()

        let myGen: UInt64
        var pipeFDs: [Int32] = [0, 0]
        if pipe(&pipeFDs) == 0 {
            _ = fcntl(pipeFDs[0], F_SETFL, O_NONBLOCK)
            _ = fcntl(pipeFDs[1], F_SETFL, O_NONBLOCK)
        } else {
            pipeFDs = [-1, -1]
        }

        stateLock.lock()
        generation &+= 1
        myGen = generation
        activeStopFlag = false
        wakePipe = pipeFDs
        currentConfig = config
        snapshot.state = .connecting
        snapshot.port = port
        snapshot.baud = config.resolvedBaud
        snapshot.appVersion = ""
        snapshot.activeProfile = ""
        snapshot.connectedAt = nil
        snapshot.lastRTTms = nil
        snapshot.configSource = configSource
        snapshot.configWarning = configWarning
        snapshot.detail = "Opening serial port (DTR/RTS off)…"
        let initialSnap = snapshot
        stateLock.unlock()

        emit(initialSnap)

        let wakeRead = pipeFDs[0]
        workerQueue.async { [weak self] in
            self?.runLoop(generation: myGen, port: port, wakeReadFD: wakeRead)
        }
    }

    func stop() {
        let port: String
        let baud: Int
        let configSource: String
        let configWarning: String?
        let lastActionID: String
        let lastActionOK: Bool?
        let lastActionError: String
        let lastActionAt: Date?
        let actionCount: Int

        stateLock.lock()
        port = snapshot.port
        baud = snapshot.baud
        configSource = snapshot.configSource
        configWarning = snapshot.configWarning
        lastActionID = snapshot.lastActionID
        lastActionOK = snapshot.lastActionOK
        lastActionError = snapshot.lastActionError
        lastActionAt = snapshot.lastActionAt
        actionCount = snapshot.actionCount
        stateLock.unlock()

        stopInternal()

        stateLock.lock()
        snapshot.state = .stopped
        snapshot.port = port
        snapshot.baud = baud
        snapshot.connectedAt = nil
        snapshot.lastRTTms = nil
        snapshot.configSource = configSource
        snapshot.configWarning = configWarning
        snapshot.lastActionID = lastActionID
        snapshot.lastActionOK = lastActionOK
        snapshot.lastActionError = lastActionError
        snapshot.lastActionAt = lastActionAt
        snapshot.actionCount = actionCount
        snapshot.detail = "Stopped — serial port released"
        let snap = snapshot
        stateLock.unlock()
        emit(snap)
    }

    func updateConfig(_ config: DeckConfig, configSource: String, configWarning: String?) {
        let serialToPush: SerialPort?
        let snap: DeckSnapshot
        stateLock.lock()
        currentConfig = config
        snapshot.baud = config.resolvedBaud
        snapshot.configSource = configSource
        snapshot.configWarning = configWarning
        serialToPush = activeSerial
        snap = snapshot
        stateLock.unlock()
        emit(snap)

        if let serialToPush {
            sendState(serial: serialToPush, config: config)
        }
    }

    private func stopInternal() {
        var writeWake: Int32 = -1
        stateLock.lock()
        generation &+= 1
        activeStopFlag = true
        writeWake = wakePipe[1]
        stateLock.unlock()

        if writeWake >= 0 {
            var byte: UInt8 = 1
            _ = Darwin.write(writeWake, &byte, 1)
        }
        // Wait synchronously on the serial queue? Never block indefinitely on main;
        // draining takes <10ms because poll() wakes immediately on wakePipe.
        let done = DispatchSemaphore(value: 0)
        workerQueue.async {
            done.signal()
        }
        _ = done.wait(timeout: .now() + .seconds(2))

        stateLock.lock()
        let oldPipe = wakePipe
        wakePipe = [-1, -1]
        stateLock.unlock()
        if oldPipe[0] >= 0 { Darwin.close(oldPipe[0]) }
        if oldPipe[1] >= 0 { Darwin.close(oldPipe[1]) }
    }

    private func isCancelled(_ myGen: UInt64) -> Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return activeStopFlag || generation != myGen
    }

    private func sleepInterruptible(seconds: TimeInterval, wakeReadFD: Int32, myGen: UInt64) {
        let deadline = Date().addingTimeInterval(seconds)
        while !isCancelled(myGen) {
            let rem = deadline.timeIntervalSinceNow
            if rem <= 0 { return }
            let ms = Int32(min(max(rem * 1000.0, 20), 250))
            if wakeReadFD >= 0 {
                var pfd = pollfd(fd: wakeReadFD, events: Int16(POLLIN), revents: 0)
                let ret = poll(&pfd, 1, ms)
                if ret > 0 && (pfd.revents & Int16(POLLIN)) != 0 {
                    return
                }
            } else {
                usleep(useconds_t(ms) * 1000)
            }
        }
    }

    private func runLoop(generation myGen: UInt64, port: String, wakeReadFD: Int32) {
        while !isCancelled(myGen) {
            let cfg = readConfig()
            let serial = SerialPort()
            do {
                try serial.open(path: port, baud: cfg.resolvedBaud)
                guard !isCancelled(myGen) else {
                    serial.close()
                    return
                }

                stateLock.lock()
                activeSerial = serial
                snapshot.state = .waitingForCYD
                snapshot.port = port
                snapshot.baud = cfg.resolvedBaud
                snapshot.connectedAt = nil
                snapshot.lastRTTms = nil
                snapshot.detail = "Port open — waiting for Deck Micro handshake"
                let openSnap = snapshot
                stateLock.unlock()
                emit(openSnap)

                try sendHello(serial: serial, config: cfg)
                sendState(serial: serial, config: cfg)

                var lastHelloSent = Date()
                var lastPingSent = Date()
                var lastRxAt: Date? = nil

                while !isCancelled(myGen) {
                    let waitResult = serial.waitReadable(timeoutMs: 250, wakeFD: wakeReadFD)
                    if waitResult == .woken {
                        break
                    }
                    if waitResult == .error {
                        throw SerialPort.SerialError.eof
                    }
                    if waitResult == .serialReadable {
                        let lines = try serial.readLines()
                        for line in lines {
                            guard let msg = parseJSON(line) else { continue }
                            lastRxAt = Date()
                            handleMessage(msg, serial: serial, myGen: myGen)
                        }
                    }

                    let now = Date()
                    let isLinked: Bool
                    stateLock.lock()
                    isLinked = snapshot.state == .connected
                    stateLock.unlock()

                    if isLinked {
                        if let rx = lastRxAt, now.timeIntervalSince(rx) >= Self.linkTimeout {
                            stateLock.lock()
                            snapshot.state = .waitingForCYD
                            snapshot.connectedAt = nil
                            snapshot.lastRTTms = nil
                            snapshot.detail = "Link timed out — waiting for CYD"
                            let timeoutSnap = snapshot
                            stateLock.unlock()
                            emit(timeoutSnap)
                            lastHelloSent = .distantPast
                        } else if now.timeIntervalSince(lastPingSent) >= Self.pingInterval {
                            lastPingSent = now
                            let ts = Int64(now.timeIntervalSince1970)
                            stateLock.lock()
                            lastPingTS = ts
                            lastPingSentAt = now
                            stateLock.unlock()
                            try sendJSON(serial: serial, ["type": "ping", "ts": ts])
                        }
                    } else if now.timeIntervalSince(lastHelloSent) >= Self.helloRetryInterval {
                        lastHelloSent = now
                        let latestCfg = readConfig()
                        try sendHello(serial: serial, config: latestCfg)
                    }
                }
            } catch {
                if !isCancelled(myGen) {
                    stateLock.lock()
                    snapshot.state = .reconnecting
                    snapshot.connectedAt = nil
                    snapshot.lastRTTms = nil
                    snapshot.detail = "\(error.localizedDescription) — retrying"
                    let errSnap = snapshot
                    stateLock.unlock()
                    emit(errSnap)
                }
            }

            writeLock.lock()
            serial.close()
            writeLock.unlock()

            stateLock.lock()
            if activeSerial === serial {
                activeSerial = nil
            }
            stateLock.unlock()

            if !isCancelled(myGen) {
                sleepInterruptible(seconds: Self.reconnectDelay, wakeReadFD: wakeReadFD, myGen: myGen)
            }
        }
    }

    private func readConfig() -> DeckConfig {
        stateLock.lock()
        defer { stateLock.unlock() }
        return currentConfig
    }

    private func parseJSON(_ line: String) -> [String: Any]? {
        guard let data = line.data(using: .utf8),
              let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any]
        else {
            return nil
        }
        return obj
    }

    private func sendHello(serial: SerialPort, config: DeckConfig) throws {
        try sendJSON(serial: serial, [
            "type": "hello",
            "proto": Self.protoVersion,
            "host_id": config.resolvedHostID,
            "os": "darwin",
            "profile": config.resolvedProfile,
            "token_ok": true,
        ])
    }

    private func sendState(serial: SerialPort, config: DeckConfig) {
        let tiles = config.resolvedStateTiles.map { tile -> [String: Any] in
            [
                "id": tile.id,
                "label": tile.label,
                "active": tile.active,
                "color": tile.color,
            ]
        }
        guard !tiles.isEmpty else { return }
        try? sendJSON(serial: serial, [
            "type": "state",
            "profile": config.resolvedProfile,
            "tiles": tiles,
        ])
    }

    private func sendJSON(serial: SerialPort, _ payload: [String: Any]) throws {
        guard JSONSerialization.isValidJSONObject(payload),
              var data = try? JSONSerialization.data(withJSONObject: payload, options: [])
        else {
            return
        }
        data.append(0x0A)
        guard data.count <= Self.maxLineLen else { return }
        writeLock.lock()
        defer { writeLock.unlock() }
        try serial.writeLine(data)
    }

    private func markConnected(profile: String? = nil, appVer: String? = nil) {
        let snap: DeckSnapshot
        stateLock.lock()
        if snapshot.state != .connected {
            snapshot.state = .connected
            snapshot.connectedAt = Date()
            snapshot.detail = ""
        }
        if let profile, !profile.isEmpty {
            snapshot.activeProfile = profile
        }
        if let appVer, !appVer.isEmpty {
            snapshot.appVersion = appVer
        }
        snap = snapshot
        stateLock.unlock()
        emit(snap)
    }

    private func handleMessage(_ msg: [String: Any], serial: SerialPort, myGen: UInt64) {
        guard let type = msg["type"] as? String else { return }
        switch type {
        case "hello_ack":
            let profile = msg["active_profile"] as? String
            let appVer = msg["app_ver"] as? String
            markConnected(profile: profile, appVer: appVer)
            sendState(serial: serial, config: readConfig())
        case "ping":
            markConnected()
            let ts = (msg["ts"] as? NSNumber)?.int64Value ?? 0
            try? sendJSON(serial: serial, ["type": "pong", "ts": ts])
        case "pong":
            let ts = (msg["ts"] as? NSNumber)?.int64Value ?? 0
            var rtt: Int?
            stateLock.lock()
            if ts == lastPingTS, let sent = lastPingSentAt {
                rtt = max(0, Int(Date().timeIntervalSince(sent) * 1000.0))
                snapshot.lastRTTms = rtt
            }
            if snapshot.state != .connected {
                snapshot.state = .connected
                snapshot.connectedAt = Date()
                snapshot.detail = ""
            }
            let snap = snapshot
            stateLock.unlock()
            emit(snap)
        case "tap":
            let seq = (msg["seq"] as? NSNumber)?.intValue ?? 0
            let profile = msg["profile"] as? String
            let actionID = (msg["action_id"] as? String) ?? ""
            guard Self.isValidID(actionID) else {
                try? sendJSON(serial: serial, ["type": "ack", "seq": seq, "ok": false, "error": "invalid_action_id"])
                return
            }
            markConnected(profile: profile)

            stateLock.lock()
            snapshot.lastActionID = actionID
            snapshot.lastActionOK = nil
            snapshot.lastActionError = ""
            snapshot.lastActionAt = Date()
            snapshot.actionCount += 1
            let pendingSnap = snapshot
            stateLock.unlock()
            emit(pendingSnap)

            let cfg = readConfig()
            actionQueue.async { [weak self] in
                guard let self, !self.isCancelled(myGen) else { return }
                let (ok, err): (Bool, String)
                if actionID == "deck.refresh_state" {
                    self.sendState(serial: serial, config: cfg)
                    ok = true
                    err = ""
                } else {
                    (ok, err) = Self.executeAction(actionID: actionID, config: cfg)
                }

                self.stateLock.lock()
                self.snapshot.lastActionOK = ok
                self.snapshot.lastActionError = ok ? "" : err
                self.snapshot.lastActionAt = Date()
                let doneSnap = self.snapshot
                self.stateLock.unlock()
                self.emit(doneSnap)

                try? self.sendJSON(serial: serial, [
                    "type": "ack",
                    "seq": seq,
                    "ok": ok,
                    "error": ok ? "" : err,
                ])
            }
        default:
            break
        }
    }

    private static func isValidID(_ id: String) -> Bool {
        guard !id.isEmpty, id.utf8.count < 48, !id.contains("..") else { return false }
        for byte in id.utf8 {
            let ok = (byte >= 65 && byte <= 90)
                || (byte >= 97 && byte <= 122)
                || (byte >= 48 && byte <= 57)
                || byte == 46 || byte == 95 || byte == 45
            if !ok { return false }
        }
        return true
    }

    private static func executeAction(actionID: String, config: DeckConfig) -> (Bool, String) {
        guard let spec = config.resolvedActions[actionID] else {
            return (false, "action_not_allowed")
        }
        let kind = spec.kind ?? "command"
        switch kind {
        case "command":
            guard let argv = spec.argv, !argv.isEmpty else {
                return (false, "invalid_argv")
            }
            return runProcess(executable: argv[0], arguments: Array(argv.dropFirst()), timeout: 15.0)
        case "open_app":
            guard let app = spec.app, !app.isEmpty else {
                return (false, "invalid_app")
            }
            return runProcess(executable: "/usr/bin/open", arguments: ["-a", app], timeout: 10.0)
        default:
            return (false, "unsupported_kind")
        }
    }

    private static func runProcess(executable: String, arguments: [String], timeout: TimeInterval) -> (Bool, String) {
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: executable)
        proc.arguments = arguments
        proc.standardOutput = FileHandle.nullDevice
        proc.standardError = FileHandle.nullDevice

        let done = DispatchSemaphore(value: 0)
        proc.terminationHandler = { _ in done.signal() }

        do {
            try proc.run()
        } catch {
            return (false, String(error.localizedDescription.prefix(60)))
        }

        if done.wait(timeout: .now() + timeout) == .timedOut {
            proc.terminate()
            return (false, "timeout")
        }
        return proc.terminationStatus == 0 ? (true, "") : (false, "exit_\(proc.terminationStatus)")
    }

    private func emit(_ snap: DeckSnapshot) {
        DispatchQueue.main.async { [weak self] in
            self?.onSnapshot?(snap)
        }
    }
}
