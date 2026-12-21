import Foundation

struct DeckActionSpec: Decodable {
    let kind: String?
    let argv: [String]?
    let app: String?
}

struct DeckStateTile: Codable {
    let id: String
    let label: String
    let active: Bool
    let color: String
}

struct DeckConfig: Decodable {
    let host_id: String?
    let profile: String?
    let baud: Int?
    let actions: [String: DeckActionSpec]?
    let state_tiles: [DeckStateTile]?

    var resolvedHostID: String {
        let value = (host_id ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        return value.isEmpty ? "mac_home" : value
    }

    var resolvedProfile: String {
        let value = (profile ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        return value.isEmpty ? resolvedHostID : value
    }

    var resolvedBaud: Int {
        guard let baud, baud == 115200 || baud == 460800 else {
            return 115200
        }
        return baud
    }

    var resolvedActions: [String: DeckActionSpec] {
        actions ?? [:]
    }

    var resolvedStateTiles: [DeckStateTile] {
        Array((state_tiles ?? []).prefix(8))
    }

    static var repoConfigURL: URL {
        let env = ProcessInfo.processInfo.environment
        if let custom = env["DECK_MICRO_CONFIG"], !custom.isEmpty {
            return URL(fileURLWithPath: custom)
        }
        return URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
            .appendingPathComponent("artifacts/private/deck-config.json")
    }
    static var repoExampleURL: URL {
        return URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
            .appendingPathComponent("companion/config.example.json")
    }

    static var appSupportConfigURL: URL {
        let fm = FileManager.default
        let base = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support", isDirectory: true)
        return base
            .appendingPathComponent("DeckMicro", isDirectory: true)
            .appendingPathComponent("deck-config.json")
    }

    static let defaultJSON = """
    {
      "host_id": "mac_home",
      "profile": "mac_home",
      "baud": 115200,
      "actions": {
        "app.open_terminal": {
          "kind": "open_app",
          "app": "Terminal"
        },
        "sys.status_ping": {
          "kind": "command",
          "argv": ["/usr/bin/true"]
        },
        "dev.run_build": {
          "kind": "command",
          "argv": ["/bin/echo", "build-triggered"]
        },
        "audio.mic_toggle": {
          "kind": "command",
          "argv": ["/bin/echo", "mic-toggle-placeholder"]
        },
        "sys.lock_screen": {
          "kind": "command",
          "argv": ["/bin/echo", "lock-placeholder"]
        }
      },
      "state_tiles": [
        { "id": "audio.mic_toggle", "label": "Mute", "active": false, "color": "blue" },
        { "id": "sys.status_ping", "label": "Status", "active": true, "color": "green" }
      ]
    }
    """

    static func locateExisting() -> URL? {
        let fm = FileManager.default
        if fm.fileExists(atPath: repoConfigURL.path) {
            return repoConfigURL
        }
        if fm.fileExists(atPath: appSupportConfigURL.path) {
            return appSupportConfigURL
        }
        return nil
    }

    static func load() -> (config: DeckConfig, sourceURL: URL?, warning: String?) {
        let decoder = JSONDecoder()
        if let url = locateExisting() {
            do {
                let data = try Data(contentsOf: url)
                let cfg = try decoder.decode(DeckConfig.self, from: data)
                return (cfg, url, nil)
            } catch {
                let fallback = try! decoder.decode(DeckConfig.self, from: Data(defaultJSON.utf8))
                return (fallback, url, "Config error: \(error.localizedDescription)")
            }
        }
        let fallback = try! decoder.decode(DeckConfig.self, from: Data(defaultJSON.utf8))
        return (fallback, nil, nil)
    }

    static func ensureEditableConfigFile() throws -> URL {
        if let existing = locateExisting() {
            return existing
        }
        let fm = FileManager.default
        let target = appSupportConfigURL
        let dir = target.deletingLastPathComponent()
        try fm.createDirectory(at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        let data: Data
        if fm.fileExists(atPath: repoExampleURL.path), let example = try? Data(contentsOf: repoExampleURL) {
            data = example
        } else {
            data = Data((defaultJSON + "\n").utf8)
        }
        try data.write(to: target, options: .atomic)
        try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: target.path)
        return target
    }
}
