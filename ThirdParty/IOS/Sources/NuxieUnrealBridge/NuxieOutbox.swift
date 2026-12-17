import Foundation

/// Bounded observational traffic with separately reserved reply, checkout, and standalone capacity.
final class NuxieOutbox {
  private struct StandaloneEventEntry {
    let message: String
    let sessionId: String?
    let isAwaitedOrStore: Bool
  }

  private static let standaloneMethods: Set<String> = [
    "nuxPreload", "nuxPresent", "nuxUpdateResources", "nuxSetColorScheme",
    "nuxUpdateHandlers", "nuxDismiss", "nuxDetach", "completeNuxExternCall",
    "completeNuxStoreProduct", "completeNuxStoreHas", "completeNuxStoreStatus",
  ]
  private let lock = NSLock()
  private var admittedCloud: [String: String] = [:]
  private var admittedStandalone: [String: String] = [:]
  private var replies: [String: String] = [:]
  private var replyOrder: [String] = []
  private var checkout: [String] = []
  private var standaloneEvents: [StandaloneEventEntry] = []
  private var standaloneOutcomes: [String] = []
  private var closedStandaloneSessions: [String] = []
  private var closedStandaloneSessionSet: Set<String> = []
  private var events: [String] = []
  private var features: String?
  private var overflow: String?

  func admit(_ id: String, method: String = "query") -> Bool {
    lock.withLock {
      guard admittedCloud[id] == nil, admittedStandalone[id] == nil else { return false }
      if Self.standaloneMethods.contains(method) {
        let capacity: Int
        switch method {
        case "nuxDetach": capacity = 132
        case "completeNuxExternCall", "completeNuxStoreProduct", "completeNuxStoreHas", "completeNuxStoreStatus":
          capacity = 128
        default: capacity = 64
        }
        guard admittedStandalone.count < capacity else { return false }
        admittedStandalone[id] = method
        return true
      }
      let capacity: Int
      switch method {
      case "configure", "shutdown", "identify", "reset": capacity = 132
      case "completePurchase", "completeRestore": capacity = 128
      default: capacity = 64
      }
      guard admittedCloud.count < capacity else { return false }
      admittedCloud[id] = method; return true
    }
  }

  @discardableResult func offer(_ message: String) -> Bool {
    guard let data = message.data(using: .utf8),
      let envelope = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return false }
    return lock.withLock {
      if let id = envelope["requestId"] as? String {
        guard (admittedCloud[id] != nil || admittedStandalone[id] != nil), replies[id] == nil else { return false }
        if admittedCloud[id] == "shutdown", envelope["error"] == nil {
          let preservedIds = Set(admittedStandalone.keys)
          admittedCloud.removeAll()
          admittedCloud[id] = "shutdown"
          replies = replies.filter { preservedIds.contains($0.key) }
          replyOrder = replyOrder.filter { preservedIds.contains($0) }
          checkout.removeAll(); events.removeAll(); features = nil; overflow = nil
        }
        replies[id] = message; replyOrder.append(id)
      } else if (envelope["standalone"] as? Bool) == true {
        let name = envelope["name"] as? String ?? ""
        let payload = envelope["payload"] as? [String: Any]
        let rawSessionId = payload?["sessionId"] as? String
        let sessionId = (rawSessionId?.isEmpty == false) ? rawSessionId : nil
        if name == "nuxOutcome" {
          // Fence closed sessions against late awaited/store callbacks and purge
          // any already-queued awaited store/extern requests for this session
          // while preserving fire-and-forget send callbacks.
          if let sessionId {
            if closedStandaloneSessionSet.insert(sessionId).inserted {
              closedStandaloneSessions.append(sessionId)
              while closedStandaloneSessions.count > 256 {
                closedStandaloneSessionSet.remove(closedStandaloneSessions.removeFirst())
              }
            }
            standaloneEvents.removeAll { $0.sessionId == sessionId && $0.isAwaitedOrStore }
          }
          // Reserve dedicated terminal outcome delivery so a burst of extern
          // events can never drop a session's final outcome.
          standaloneOutcomes.append(message)
        } else {
          let isAwaitedOrStore: Bool
          if name == "nuxStoreRequest" {
            isAwaitedOrStore = true
          } else if name == "nuxExternCall", let payload {
            if let awaited = payload["awaited"] as? Bool {
              isAwaitedOrStore = awaited
            } else {
              isAwaitedOrStore = (payload["kind"] as? String) == "source"
            }
          } else {
            isAwaitedOrStore = false
          }
          if isAwaitedOrStore, let sessionId, closedStandaloneSessionSet.contains(sessionId) {
            return true
          }
          guard standaloneEvents.count < 256 else { return false }
          standaloneEvents.append(StandaloneEventEntry(
            message: message,
            sessionId: sessionId,
            isAwaitedOrStore: isAwaitedOrStore
          ))
        }
      } else {
        switch envelope["name"] as? String {
        case "purchase", "restore":
          guard checkout.count < 64 else { return false }
          checkout.append(message)
        case "features": features = message
        default:
          if events.count >= 256 {
            events.removeFirst()
            var notice = envelope
            notice["name"] = "overflow"; notice["payload"] = [String: Any]()
            if let bytes = try? JSONSerialization.data(withJSONObject: notice) {
              overflow = String(decoding: bytes, as: UTF8.self)
            }
          }
          events.append(message)
        }
      }
      return true
    }
  }

  func poll() -> String? {
    lock.withLock {
      if !replyOrder.isEmpty {
        let id = replyOrder.removeFirst()
        admittedCloud.removeValue(forKey: id)
        admittedStandalone.removeValue(forKey: id)
        return replies.removeValue(forKey: id)
      }
      if !checkout.isEmpty { return checkout.removeFirst() }
      if !standaloneOutcomes.isEmpty { return standaloneOutcomes.removeFirst() }
      if !standaloneEvents.isEmpty { return standaloneEvents.removeFirst().message }
      if let value = overflow { overflow = nil; return value }
      if let value = features { features = nil; return value }
      return events.isEmpty ? nil : events.removeFirst()
    }
  }

  func clear() {
    lock.withLock {
      admittedCloud.removeAll(); admittedStandalone.removeAll(); replies.removeAll(); replyOrder.removeAll()
      checkout.removeAll(); standaloneEvents.removeAll(); standaloneOutcomes.removeAll()
      closedStandaloneSessions.removeAll(); closedStandaloneSessionSet.removeAll(); events.removeAll()
      features = nil; overflow = nil
    }
  }
}
