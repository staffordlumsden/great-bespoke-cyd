import Darwin
import Foundation

final class SerialPort {
    private static let kTIOCEXCL: UInt = 0x2000_740D
    private static let kTIOCMBIC: UInt = 0x8004_746B
    private static let kIOSSIOSPEED: UInt = 0x8008_5402
    private static let kTIOCM_DTR: CInt = 0x2
    private static let kTIOCM_RTS: CInt = 0x4
    private static let maxLineLen = 1024

    enum SerialError: LocalizedError {
        case openFailed(String, Int32)
        case configFailed(String, Int32)
        case ioError(Int32)
        case eof

        var errorDescription: String? {
            switch self {
            case let .openFailed(path, code):
                return "Open \(path) failed: \(String(cString: strerror(code)))"
            case let .configFailed(step, code):
                return "\(step) failed: \(String(cString: strerror(code)))"
            case let .ioError(code):
                return "Serial I/O: \(String(cString: strerror(code)))"
            case .eof:
                return "Device disconnected"
            }
        }
    }

    private(set) var fd: Int32 = -1
    private(set) var openPath: String = ""
    private var readBuffer = Data()
    private var dropping = false

    static func discoverPorts() -> [String] {
        let fm = FileManager.default
        guard let entries = try? fm.contentsOfDirectory(atPath: "/dev") else {
            return []
        }
        let prefixes = [
            "cu.usbserial-",
            "cu.SLAB_USBtoUART",
            "cu.wchusbserial",
            "cu.usbmodem",
        ]
        let matched = entries
            .filter { name in prefixes.contains(where: { name.hasPrefix($0) }) }
            .sorted()
            .map { "/dev/\($0)" }
        return matched
    }

    func open(path: String, baud: Int) throws {
        close()
        let rawFD = Darwin.open(path, O_RDWR | O_NOCTTY | O_NONBLOCK)
        guard rawFD >= 0 else {
            throw SerialError.openFailed(path, errno)
        }
        fd = rawFD

        // Clear DTR/RTS immediately to avoid pulsing ESP32 reset / download mode.
        lowerModemLines()

        if ioctl(fd, Self.kTIOCEXCL) != 0 {
            let code = errno
            close()
            throw SerialError.configFailed("TIOCEXCL", code)
        }

        var options = termios()
        if tcgetattr(fd, &options) != 0 {
            let code = errno
            close()
            throw SerialError.configFailed("tcgetattr", code)
        }

        cfmakeraw(&options)
        options.c_cflag &= ~tcflag_t(PARENB | CSTOPB | CSIZE | CRTSCTS | HUPCL)
        options.c_cflag |= tcflag_t(CS8 | CREAD | CLOCAL)
        options.c_iflag &= ~tcflag_t(IXON | IXOFF | IXANY)
        options.c_lflag = 0
        options.c_oflag = 0
        options.c_cc.16 = 0 // VMIN
        options.c_cc.17 = 0 // VTIME

        if baud == 115200 {
            cfsetspeed(&options, speed_t(B115200))
        }

        if tcsetattr(fd, TCSANOW, &options) != 0 {
            let code = errno
            close()
            throw SerialError.configFailed("tcsetattr", code)
        }

        var speed = speed_t(baud)
        if ioctl(fd, Self.kIOSSIOSPEED, &speed) != 0 && baud != 115200 {
            let code = errno
            close()
            throw SerialError.configFailed("IOSSIOSPEED", code)
        }

        lowerModemLines()
        tcflush(fd, TCIFLUSH)
        openPath = path
        readBuffer.removeAll(keepingCapacity: true)
        dropping = false
    }

    private func lowerModemLines() {
        guard fd >= 0 else { return }
        var bits: CInt = Self.kTIOCM_DTR | Self.kTIOCM_RTS
        _ = ioctl(fd, Self.kTIOCMBIC, &bits)
    }

    func close() {
        if fd >= 0 {
            lowerModemLines()
            Darwin.close(fd)
            fd = -1
        }
        openPath = ""
        readBuffer.removeAll(keepingCapacity: false)
        dropping = false
    }

    enum WaitResult {
        case serialReadable
        case woken
        case timeout
        case error
    }

    func waitReadable(timeoutMs: Int32, wakeFD: Int32) -> WaitResult {
        guard fd >= 0 else { return .error }
        var fds = [
            pollfd(fd: fd, events: Int16(POLLIN), revents: 0),
            pollfd(fd: wakeFD, events: Int16(POLLIN), revents: 0),
        ]
        let ret = poll(&fds, nfds_t(fds.count), timeoutMs)
        if ret == 0 {
            if !openPath.isEmpty && access(openPath, F_OK) != 0 {
                return .error
            }
            return .timeout
        }
        if ret < 0 {
            return errno == EINTR ? .timeout : .error
        }
        if (fds[1].revents & Int16(POLLIN)) != 0 {
            return .woken
        }
        if (fds[0].revents & Int16(POLLHUP | POLLERR | POLLNVAL)) != 0 && (fds[0].revents & Int16(POLLIN)) == 0 {
            return .error
        }
        if (fds[0].revents & Int16(POLLIN)) != 0 {
            return .serialReadable
        }
        return .timeout
    }

    func readLines() throws -> [String] {
        guard fd >= 0 else { throw SerialError.eof }
        var temp = [UInt8](repeating: 0, count: 512)
        var lines: [String] = []

        while true {
            let n = Darwin.read(fd, &temp, temp.count)
            if n < 0 {
                if errno == EAGAIN || errno == EWOULDBLOCK {
                    break
                }
                if errno == EINTR {
                    continue
                }
                throw SerialError.ioError(errno)
            }
            if n == 0 {
                // With VMIN=0 and VTIME=0 on a POSIX tty, 0 means no data available right now.
                break
            }

            for i in 0..<n {
                let ch = temp[i]
                if ch == 0x0A { // '\n'
                    if dropping {
                        dropping = false
                        readBuffer.removeAll(keepingCapacity: true)
                        continue
                    }
                    while let last = readBuffer.last, last == 0x0D { // '\r'
                        readBuffer.removeLast()
                    }
                    if !readBuffer.isEmpty {
                        let line = String(decoding: readBuffer, as: UTF8.self)
                        readBuffer.removeAll(keepingCapacity: true)
                        lines.append(line)
                    }
                } else if dropping {
                    continue
                } else if readBuffer.count + 1 >= Self.maxLineLen {
                    dropping = true
                    readBuffer.removeAll(keepingCapacity: true)
                } else {
                    readBuffer.append(ch)
                }
            }
        }
        return lines
    }

    func writeLine(_ data: Data) throws {
        guard fd >= 0 else { throw SerialError.eof }
        try data.withUnsafeBytes { raw in
            guard let base = raw.baseAddress else { return }
            var offset = 0
            var eagainRetries = 0
            while offset < data.count {
                let n = Darwin.write(fd, base.advanced(by: offset), data.count - offset)
                if n < 0 {
                    if errno == EINTR { continue }
                    if errno == EAGAIN || errno == EWOULDBLOCK {
                        eagainRetries += 1
                        if eagainRetries > 250 {
                            throw SerialError.ioError(ETIMEDOUT)
                        }
                        usleep(2000)
                        continue
                    }
                    throw SerialError.ioError(errno)
                }
                eagainRetries = 0
                offset += n
            }
        }
    }
}
