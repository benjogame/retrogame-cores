import Foundation
import StikJIT

/// Extensión sin pantalla que activa el JIT de BENJA. Va aparte porque un proceso no puede depurarse a sí mismo.
///
/// BENJA le pasa en `userInfo`: «pid» (su proceso), «emparejamiento» (archivo de emparejamiento) y, si hay que
/// volver a bajar la imagen de desarrollador, «reiniciar». La petición termina cuando BENJA suelta el depurador.
@objc(AyudanteJIT)
final class AyudanteJIT: NSObject, NSExtensionRequestHandling {
    /// StikJIT bloquea y va por pasos ordenados: siempre la misma cola.
    private static let queue = DispatchQueue(label: "benja.ayudante-jit", qos: .userInitiated)

    func beginRequest(with context: NSExtensionContext) {
        let info = (context.inputItems.first as? NSExtensionItem)?.userInfo ?? [:]
        let pid = (info["pid"] as? NSNumber)?.int32Value ?? 0
        let pairing = info["emparejamiento"] as? Data
        let reset = (info["reiniciar"] as? NSNumber)?.boolValue ?? false
        Self.queue.async {
            do {
                guard pid > 0, let pairing, !pairing.isEmpty else { throw Failure("BENJA no envió el archivo de emparejamiento.") }
                try Self.enable(pid: pid, pairing: pairing, reset: reset)
                context.completeRequest(returningItems: nil, completionHandler: nil)
            } catch {
                context.cancelRequest(withError: NSError(domain: "AyudanteJIT", code: Self.code(error),
                                                         userInfo: [NSLocalizedDescriptionKey: error.localizedDescription]))
            }
        }
    }

    private static func enable(pid: Int32, pairing: Data, reset: Bool) throws {
        let fm = FileManager.default
        let library = fm.urls(for: .libraryDirectory, in: .userDomainMask)[0].appendingPathComponent("StikJIT", isDirectory: true)
        try fm.createDirectory(at: library, withIntermediateDirectories: true)
        let paths = DDIPaths.default(in: library)
        if reset { try StikJIT.resetCachedDDI(at: paths) }

        // El emparejamiento da control del iPad: copia temporal, cifrada y borrada al terminar.
        let file = fm.temporaryDirectory.appendingPathComponent("\(UUID().uuidString).plist")
        try pairing.write(to: file, options: [.atomic, .completeFileProtection])
        defer { try? fm.removeItem(at: file) }

        // BENJA siempre habla el protocolo de universal.js y espera al script: se ejecuta en cualquier iPad.
        try StikJIT.enableJIT(targetPID: pid, pairingFile: file, ddiPaths: paths, script: .universal, forceScript: true)
    }

    /// 1 = no se llega al iPad (VPN local), 2 = emparejamiento, 3 = imagen de desarrollador, 0 = otro.
    private static func code(_ error: Error) -> Int {
        guard let e = error as? StikJITError else { return 0 }
        switch e {
        case .deviceNotReady: return 1
        case .pairingFile: return 2
        case .ddiDownload, .ddiFilesMissing, .ddiNotMounted: return 3
        default: return 0
        }
    }

    private struct Failure: LocalizedError {
        let errorDescription: String?
        init(_ text: String) { errorDescription = text }
    }
}
