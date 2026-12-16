import Foundation
import Combine
@_spi(Testing) import Nuxie

@objc(NuxieUnrealRuntime)
public final class NuxieUnrealRuntime: NSObject {
  private let eventLock = NSLock()
  private var eventContext: (session: String, generation: String)?
  private var emitter: ((String) -> Bool)?
  @objc public var emit: ((String) -> Bool)? {
    get { eventLock.withLock { emitter } }
    set { eventLock.withLock { emitter = newValue } }
  }
  private var session: String?
  private var snapshotSubscription: AnyCancellable?
  private static weak var owner: NuxieUnrealRuntime?
  private static var configurationKey: String?
  private lazy var purchases = NuxiePurchaseDelegateBridge { [weak self] name, payload in
    self?.send(name, payload) ?? false
  }
  @MainActor private lazy var delegate = NuxieDelegateBridge { [weak self] name, payload in _ = self?.send(name, payload) }

  @objc public func invalidate() {
    Task { @MainActor in
      self.snapshotSubscription?.cancel()
      self.purchases.cancelPending()
      self.session = nil
      self.eventLock.withLock { self.eventContext = nil }
      self.emit = nil
      if Self.owner === self {
        NuxieSDK.shared.delegate = nil
        Self.owner = nil
      }
    }
  }

  @discardableResult private func send(_ name: String, _ payload: [String: Any]) -> Bool {
    // Capture the generation before crossing threads; never relabel an already queued event.
    let (context, callback) = eventLock.withLock { (eventContext, emitter) }
    guard let context, let callback,
      let json = try? encode(["session": context.session, "identityGeneration": context.generation,
        "name": name, "payload": payload]) else { return false }
    return callback(json)
  }

  @MainActor private func snapshot(_ value: FeatureInfo.Snapshot) -> [String: Any] {
    eventLock.withLock { eventContext = session.map { ($0, String(value.identityGeneration)) } }
    return ["identityGeneration": String(value.identityGeneration), "revision": String(value.revision),
     "state": String(describing: value.state), "all": value.all.mapValues(featureAccessDictionary)]
  }

  @objc public func invoke(_ method: String, arguments: [String: Any],
    resolve: @escaping (Any?) -> Void, reject: @escaping (String, String, NSError?) -> Void) {
    Task { @MainActor in
      do {
        if method != "configure" {
          guard Self.owner === self, let session = self.session, arguments["session"] as? String == session else {
            throw failure("sessionExpired", "Configure Nuxie in this Unreal runtime before calling its API")
          }
        }
        let sdk = NuxieSDK.shared
        switch method {
        case "configure":
          let input = try object(arguments["configuration"])
          guard input["contract"] as? Int == 1 else { throw failure("incompatibleBridge", "Rebuild the app with the matching Nuxie native module") }
          let session = try required(input, "session")
          let apiKey = try required(input, "apiKey")
          var keyInput = input; keyInput.removeValue(forKey: "session")
          let key = try encode(keyInput)
          if let owner = Self.owner, owner !== self { throw failure("engineAlreadyAttached", "Another runtime owns Nuxie") }
          if let previous = Self.configurationKey, previous != key { throw failure("alreadyConfigured", "Shutdown before changing Nuxie configuration") }
          if sdk.isSetup && Self.configurationKey == nil { throw failure("alreadyConfigured", "Nuxie was configured outside Unreal") }
          Self.owner = self
          self.session = session
          self.purchases.cancelPending()
          self.snapshotSubscription?.cancel()
          let config = NuxieConfiguration(apiKey: apiKey)
          config.environment = input["environment"] as? String == "development" ? .development : .production
          switch input["logLevel"] as? String {
          case "verbose": config.logLevel = .verbose
          case "debug": config.logLevel = .debug
          case "info": config.logLevel = .info
          case "error": config.logLevel = .error
          case "none": config.logLevel = .none
          default: config.logLevel = .warning
          }
          config.experiencesEnabled = input["experiencesEnabled"] as? Bool ?? true
          config.purchaseHandlingMode = input["purchaseHandlingMode"] as? String == "observer" ? .observer : .full
          config.purchaseDelegate = input["externalBilling"] as? Bool == true ? self.purchases : nil
          try applyHostTestingEndpoint(input, to: config)
          sdk.delegate = self.delegate
          if sdk.isSetup { sdk.setPurchaseDelegate(config.purchaseDelegate) }
          else { try sdk.setup(with: config) }
          Self.configurationKey = key
          self.snapshotSubscription = sdk.features.$snapshot.sink { [weak self] value in
            guard let self else { return }
            self.send("features", self.snapshot(value))
          }
          resolve(try encode(["contract": 1, "session": session, "nativeVersion": sdk.version,
            "snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "shutdown":
          self.eventLock.withLock { self.eventContext = nil }
          self.snapshotSubscription?.cancel()
          self.purchases.cancelPending()
          await sdk.shutdown()
          sdk.delegate = nil
          self.session = nil; Self.owner = nil; Self.configurationKey = nil
          resolve(nil)
        case "identify":
          let options = try object(arguments["properties"])
          sdk.identify(try required(arguments, "customerId"), userProperties: options["properties"] as? [String: Any],
            userPropertiesSetOnce: options["propertiesSetOnce"] as? [String: Any])
          resolve(try encode(["snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "reset":
          await sdk.reset()
          resolve(try encode(["snapshot": self.snapshot(sdk.features.snapshot), "identity": identityDictionary()]))
        case "getIdentity": resolve(try encode(["distinctId": sdk.getDistinctId(), "anonymousId": sdk.getAnonymousId(), "isIdentified": sdk.isIdentified]))
        case "trigger": sdk.trigger(try required(arguments, "event"), properties: try object(arguments["properties"])); resolve(nil)
        case "dismiss": await sdk.dismiss(); resolve(nil)
        case "navigate":
          let rawURL = try required(arguments, "url")
          guard let url = URL(string: rawURL) else { throw failure("invalidArgument", "Invalid navigation URL") }
          resolve(try encode(["handled": sdk.navigate(to: url)]))
        case "hasFeature":
          let options = try object(arguments["options"])
          let requiredBalance = try positiveInt(options["requiredBalance"], default: 1, key: "requiredBalance")
          let refresh = options["refresh"] as? Bool ?? false
          let access = try await sdk.hasFeature(try required(arguments, "featureId"),
            requiredBalance: requiredBalance, refresh: refresh)
          resolve(try encode(featureAccessDictionary(access)))
        case "spendFeature":
          let options = try object(arguments["options"])
          let amount = try positiveInt(options["amount"], default: 1, key: "amount")
          let operation = try required(options, "operation")
          let result = try await sdk.spendFeature(try required(arguments, "featureId"),
            amount: amount, operation: operation)
          resolve(try encode(spendResultDictionary(result)))
        case "refreshFeatures":
          let features = try await sdk.refreshFeatures()
          resolve(try encode(["all": features.mapValues(featureAccessDictionary)]))
        case "completePurchase": self.purchases.completePurchase(requestId: try required(arguments, "requestId"), payload: try object(arguments["result"])); resolve(nil)
        case "completeRestore": self.purchases.completeRestore(requestId: try required(arguments, "requestId"), payload: try object(arguments["result"])); resolve(nil)
        default: throw failure("invalidMethod", "Unsupported bridge method")
        }
      } catch {
        if method == "configure", !NuxieSDK.shared.isSetup {
          self.snapshotSubscription?.cancel(); self.purchases.cancelPending()
          self.session = nil
      self.eventLock.withLock { self.eventContext = nil }
          if Self.owner === self { Self.owner = nil; NuxieSDK.shared.delegate = nil }
        }
        let error = error as NSError
        reject(error.userInfo["code"] as? String ?? "nativeError", error.localizedDescription, error)
      }
    }
  }
}

private func failure(_ code: String, _ message: String) -> NSError {
  NSError(domain: "ai.nuxie.unreal", code: 1, userInfo: ["code": code, NSLocalizedDescriptionKey: message])
}
private func required(_ object: [String: Any], _ key: String) throws -> String {
  guard let value = object[key] as? String, !value.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
    throw failure("invalidArgument", "Missing or empty \(key)")
  }
  return value
}
private func positiveInt(_ raw: Any?, default fallback: Int, key: String) throws -> Int {
  guard let raw, !(raw is NSNull) else { return fallback }
  guard let number = raw as? NSNumber, CFGetTypeID(number) != CFBooleanGetTypeID() else {
    throw failure("invalidArgument", "Expected integer \(key)")
  }
  let double = number.doubleValue
  guard double.isFinite, double == floor(double), double >= 1, double <= Double(Int32.max) else {
    throw failure("invalidArgument", "Expected positive 32-bit integer \(key)")
  }
  return Int(double)
}
private func object(_ raw: Any?) throws -> [String: Any] {
  guard let raw = raw as? String, let data = raw.data(using: .utf8),
    let value = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
    throw failure("invalidArgument", "Expected a JSON object")
  }
  return value
}
private func encode(_ value: [String: Any]) throws -> String {
  String(decoding: try JSONSerialization.data(withJSONObject: value, options: [.sortedKeys]), as: UTF8.self)
}

@MainActor private func identityDictionary() -> [String: Any] {
  let sdk = NuxieSDK.shared
  return ["distinctId": sdk.getDistinctId(), "anonymousId": sdk.getAnonymousId(), "isIdentified": sdk.isIdentified]
}

// Private transport input: only a non-Shipping Unreal Development host emits this field.
func applyHostTestingEndpoint(_ input: [String: Any], to configuration: NuxieConfiguration) throws {
  guard let value = input["testingApiEndpoint"] else { return }
  guard input["environment"] as? String == "development",
    let endpoint = value as? String, let url = URL(string: endpoint),
    ["http", "https"].contains(url.scheme?.lowercased() ?? ""),
    let host = url.host, !host.isEmpty, url.user == nil, url.password == nil else {
    throw failure("invalidArgument", "Local testing requires a Development environment and an HTTP(S) endpoint")
  }
  configuration.testingOverrides.apiEndpoint = url
}
